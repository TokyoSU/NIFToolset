#include "NifFile.h"
#include "Guard.h"
#include <NiKFMTool.h>
#include <NiMemStream.h>
#include <filesystem>
#include <fstream>
#include <algorithm>
#include <windows.h>

std::string SNifHeader::VersionText() const
{
	char ac[32];
	sprintf_s(ac, "%u.%u.%u.%u", m_uiVersion >> 24, (m_uiVersion >> 16) & 255, (m_uiVersion >> 8) & 255, m_uiVersion & 255);
	return ac;
}

bool ReadNifHeader(const std::vector<char>& kData, SNifHeader& kHeader)
{
	size_t i = 0;
	while (i < kData.size() && i < 128 && kData[i] != '\n')
		++i;
	if (i >= kData.size() || kData[i] != '\n')
		return false;
	++i;
	bool bGood = true;
	auto pfnRead = [&](auto& kValue)
	{
		if (i + sizeof(kValue) > kData.size())
		{
			bGood = false;
			return;
		}
		memcpy(&kValue, &kData[i], sizeof(kValue));
		i += sizeof(kValue);
	};
	pfnRead(kHeader.m_uiVersion);
	const unsigned int uiVersion = kHeader.m_uiVersion;
	if (uiVersion >= NiStream::GetVersion(20, 0, 0, 3))
	{
		unsigned char ucLittleEndian = 1;
		pfnRead(ucLittleEndian);
		if (!ucLittleEndian)
			return bGood;
	}
	unsigned int uiUser = 0;
	if (uiVersion >= NiStream::GetVersion(10, 0, 1, 8))
		pfnRead(uiUser);
	pfnRead(kHeader.m_uiBlocks);
	if (uiVersion < NiStream::GetVersion(5, 0, 0, 1) || uiVersion == NiStream::GetVersion(20, 3, 2, 3))
		return bGood;
	if (uiVersion >= NiStream::GetVersion(20, 9, 0, 1))
	{
		unsigned int uiMeta = 0;
		pfnRead(uiMeta);
		i += uiMeta;
	}
	unsigned short usTypes = 0;
	pfnRead(usTypes);
	std::vector<std::string> kNames;
	for (unsigned int ui = 0; bGood && ui < usTypes; ++ui)
	{
		unsigned int uiLength = 0;
		pfnRead(uiLength);
		if (!bGood || uiLength > kData.size() - i)
			return false;
		std::string kName(&kData[i], uiLength);
		// A data stream carries its usage and its access behind \1.
		kNames.push_back(kName.substr(0, kName.find('\1')));
		i += uiLength;
	}
	for (unsigned int ui = 0; bGood && ui < kHeader.m_uiBlocks; ++ui)
	{
		unsigned short usType = 0;
		pfnRead(usType);
		usType &= 0x7fff;
		if (!bGood || usType >= kNames.size())
			return false;
		++kHeader.m_kTypes[kNames[usType]];
		kHeader.m_kBlockTypes.push_back(kNames[usType]);
	}
	if (!bGood || uiVersion < NiStream::GetVersion(20, 2, 0, 5))
		return bGood;
	for (unsigned int ui = 0; bGood && ui < kHeader.m_uiBlocks; ++ui)
	{
		unsigned int uiSize = 0;
		pfnRead(uiSize);
		kHeader.m_kBlockSizes.push_back(uiSize);
	}
	unsigned int uiStrings = 0, uiLongest = 0, uiGroups = 0;
	pfnRead(uiStrings);
	pfnRead(uiLongest);
	for (unsigned int ui = 0; bGood && ui < uiStrings; ++ui)
	{
		unsigned int uiLength = 0;
		pfnRead(uiLength);
		i += uiLength;
	}
	pfnRead(uiGroups);
	kHeader.m_uiFirstBlock = i + uiGroups * sizeof(unsigned int);
	return bGood;
}

std::vector<std::string> CNifStream::GetClassNames()
{
	std::vector<std::string> kNames;
	NiTMapIterator kPos = ms_pkLoaders->GetFirstPos();
	while (kPos)
	{
		const char* pcName = nullptr;
		CreateFunction pfnCreate = nullptr;
		ms_pkLoaders->GetNext(kPos, pcName, pfnCreate);
		kNames.push_back(pcName);
	}
	std::sort(kNames.begin(), kNames.end());
	return kNames;
}

NiObject* CNifStream::CreateByName(const char* pcName)
{
	CreateFunction pfnCreate = nullptr;
	return ms_pkLoaders->GetAt(pcName, pfnCreate) && pfnCreate ? pfnCreate(nullptr, 0) : nullptr;
}

bool CNifStream::SaveStream()
{
	// Some files of the game have an empty root, which NiStream reads but cannot write.
	for (unsigned int ui = 0; ui < m_kTopObjects.GetSize(); ++ui)
		if (NiObject* pkObject = m_kTopObjects.GetAt(ui))
			pkObject->RegisterStreamables(*this);
	m_kObjectSizes.SetSize(m_kObjects.GetSize());
	SaveHeader();
	SaveMetaData();
	SaveRTTI();
	const unsigned int uiSizes = PreSaveObjectSizeTable();
	SaveFixedStringTable();
	UpdateObjectGroups();
	SaveObjectGroups();
	m_kBlocks.clear();
	for (unsigned int ui = 0; ui < m_kObjects.GetSize(); ++ui)
	{
		NiObject* pkObject = m_kObjects.GetAt(ui);
		m_kBlocks.push_back({pkObject, 0, {}});
		const unsigned int uiStart = m_pkOstr->GetPosition();
		pkObject->SaveBinary(*this);
		m_kBlocks.back().m_uiSize = m_pkOstr->GetPosition() - uiStart;
		m_kObjectSizes.SetAt(ui, m_kBlocks.back().m_uiSize);
	}
	m_bBlocksDone = true;
	SaveTopLevelObjects();
	m_bBlocksDone = false;
	SaveObjectSizeTable(uiSizes);
	m_kObjects.RemoveAll();
	m_kRegisterMap.RemoveAll();
	return true;
}

void CNifStream::SaveLinkID(const NiObject* pkObject)
{
	if (!m_bBlocksDone && !m_kBlocks.empty() && pkObject)
		m_kBlocks.back().m_kLinks.push_back(GetLinkIDFromObject(pkObject));
	NiStream::SaveLinkID(pkObject);
}

std::vector<NiObject*> CNifStream::ListObjects()
{
	for (unsigned int ui = 0; ui < m_kTopObjects.GetSize(); ++ui)
		if (NiObject* pkObject = m_kTopObjects.GetAt(ui))
			pkObject->RegisterStreamables(*this);
	std::vector<NiObject*> kObjects;
	for (unsigned int ui = 0; ui < m_kObjects.GetSize(); ++ui)
		kObjects.push_back(m_kObjects.GetAt(ui));
	m_kObjects.RemoveAll();
	m_kRegisterMap.RemoveAll();
	m_kFixedStrings.RemoveAll();
	return kObjects;
}

bool CNifStream::LoadBytes(const std::vector<char>& kData, unsigned int& uiRead)
{
	NiMemStream kStream(kData.data(), (unsigned int)kData.size());
	const bool bLoaded = Load(&kStream);
	uiRead = kStream.GetPosition();
	return bLoaded;
}

bool CNifStream::SaveBytes(std::vector<char>& kData)
{
	NiMemStream kStream;
	if (!Save(&kStream))
		return false;
	const char* pcData = (const char*)kStream.Str();	// freezes the buffer: it is ours to free
	kData.assign(pcData, pcData + kStream.GetSize());
	kStream.Freeze(false);
	return true;
}

bool ReadBytes(const std::string& kPath, std::vector<char>& kData)
{
	std::ifstream kFile(kPath, std::ios::binary | std::ios::ate);
	if (!kFile)
		return false;
	kData.resize((size_t)kFile.tellg());
	kFile.seekg(0);
	return (bool)kFile.read(kData.data(), kData.size());
}

namespace
{
	std::string CheckBytes(const std::vector<char>& kFirst, SNifHeader& kHeader)
	{
		if (!ReadNifHeader(kFirst, kHeader))
			return "HEADER";
		unsigned int uiRead = 0;
		std::vector<char> kSecond, kThird;
		std::string kResult;
		{
			CNifStream kStream;
			if (!kStream.LoadBytes(kFirst, uiRead))
				return std::string("LOAD ") + kStream.GetLastErrorMessage();
			if (uiRead != kFirst.size())
				kResult += "UNREAD " + std::to_string((int)kFirst.size() - (int)uiRead) + "; ";
			if (!kStream.SaveBytes(kSecond))
				return "SAVE";
		}
		{
			CNifStream kStream;
			if (!kStream.LoadBytes(kSecond, uiRead))
				return std::string("RELOAD ") + kStream.GetLastErrorMessage();
			if (!kStream.SaveBytes(kThird))
				return "RESAVE";
		}
		if (kSecond != kThird)
		{
			SNifHeader kNew;
			ReadNifHeader(kSecond, kNew);
			std::map<std::string, std::string> kPlaces;	// type of the block -> offsets in it
			size_t uiBlock = kNew.m_uiFirstBlock;
			for (size_t ui = 0; ui < kNew.m_kBlockSizes.size(); uiBlock += kNew.m_kBlockSizes[ui++])
				for (size_t i = uiBlock; i < uiBlock + kNew.m_kBlockSizes[ui] && i < kThird.size(); ++i)
					if (kSecond[i] != kThird[i] && kPlaces[kNew.m_kBlockTypes[ui]].size() < 40)
						kPlaces[kNew.m_kBlockTypes[ui]] += " " + std::to_string(i - uiBlock);
			kResult += "DIFFERS " + std::to_string(kSecond.size()) + "/" + std::to_string(kThird.size());
			for (auto& [kName, kOffsets] : kPlaces)
				kResult += " " + kName + kOffsets;
			kResult += "; ";
		}
		SNifHeader kNew;
		ReadNifHeader(kSecond, kNew);
		std::map<std::string, int> kDelta;
		for (auto& [kName, iCount] : kHeader.m_kTypes)
			kDelta[kName] -= iCount;
		for (auto& [kName, iCount] : kNew.m_kTypes)
			kDelta[kName] += iCount;
		kResult += "TYPES";
		for (auto& [kName, iCount] : kDelta)
			if (iCount)
				kResult += " " + kName + (iCount > 0 ? "+" : "") + std::to_string(iCount);
		return kResult;
	}

	// NiKFMTool only writes files: two of them beside the report.
	std::string CheckKfm(const std::string& kPath, const std::string& kTemporary)
	{
		const std::string akPaths[] = {kPath, kTemporary + "1.kfm", kTemporary + "2.kfm"};
		std::vector<char> akData[3];
		for (int i = 0; i < 3; ++i)
		{
			NiKFMToolPtr spTool = NiNew NiKFMTool;
			if (spTool->LoadFile(akPaths[i].c_str()) != NiKFMTool::KFM_SUCCESS)
				return "LOAD " + std::to_string(i);
			if (i < 2 && spTool->SaveFile(akPaths[i + 1].c_str()) != NiKFMTool::KFM_SUCCESS)
				return "SAVE " + std::to_string(i);
			ReadBytes(akPaths[i], akData[i]);
		}
		if (akData[1] != akData[2])
			return "DIFFERS";
		return akData[0] == akData[1] ? "TYPES same as the original" : "TYPES";
	}

	void CheckInto(const std::string* pkPath, const std::string* pkReport, const std::vector<char>* pkData, SNifHeader* pkHeader,
		std::string* pkResult)
	{
		if (pkPath->ends_with(".kfm"))
			*pkResult = CheckKfm(*pkPath, *pkReport);
		else
		*pkResult = CheckBytes(*pkData, *pkHeader);
	}
}

int CheckFolder(const std::string& kFolder, const std::string& kReport, int iPart, int iParts)
{
	std::ofstream kOut(kReport);
	int iBad = 0, iFile = 0;
	for (auto& kEntry : std::filesystem::recursive_directory_iterator(kFolder))
	{
		std::string kExtension = kEntry.path().extension().string();
		for (char& c : kExtension)
			c = (char)tolower(c);
		if (kExtension != ".nif" && kExtension != ".kf" && kExtension != ".kfm")
			continue;
		if (iFile++ % iParts != iPart)
			continue;
		std::vector<char> kData;
		SNifHeader kHeader;
		std::string kResult = "CRASH";
		const std::string kPath = kEntry.path().string();
		if (!ReadBytes(kPath, kData))
			kResult = "OPEN";
		else
			Guard([&] { CheckInto(&kPath, &kReport, &kData, &kHeader, &kResult); }, kResult);
		if (kResult.rfind("TYPES", 0) != 0)
			++iBad;
		kOut << kPath << '\t' << kHeader.VersionText() << '\t' << kResult << std::endl;
	}
	return iBad;
}
