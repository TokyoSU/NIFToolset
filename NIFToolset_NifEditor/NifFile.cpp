#include "NifFile.h"
#include "Lang.h"
#include "Guard.h"
#include "KfmFile.h"
#include <NiKFMTool.h>
#include <NiMemStream.h>
#include <NiSequenceData.h>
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
	kHeader.m_kText.assign(kData.data(), i);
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
		kHeader.m_bLittleEndian = ucLittleEndian != 0;
		if (!ucLittleEndian)
			return bGood;
	}
	unsigned int uiUser = 0;
	if (uiVersion >= NiStream::GetVersion(10, 0, 1, 8))
		pfnRead(uiUser);
	kHeader.m_uiUserVersion = uiUser;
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
		if (!bGood || uiLength > kData.size() - i)
			return false;
		kHeader.m_kStrings.emplace_back(kData.data() + i, uiLength);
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

bool WriteBytes(const std::string& kPath, const std::vector<char>& kData)
{
	std::ofstream kFile(kPath, std::ios::binary);
	if (kFile.write(kData.data(), kData.size()) && kFile.flush())
		return true;
	kFile.close();
	DeleteFileA(kPath.c_str());
	return false;
}

bool PutInPlace(const std::string& kNew, const std::string& kPath, std::string& kError, std::string& kBackup)
{
	kBackup.clear();
	if (std::filesystem::exists(kPath))
	{
		SYSTEMTIME kTime;
		GetLocalTime(&kTime);
		char acDate[64];
		sprintf_s(acDate, ".%04u%02u%02u-%02u%02u%02u", kTime.wYear, kTime.wMonth, kTime.wDay, kTime.wHour, kTime.wMinute, kTime.wSecond);
		std::string kCopy = kPath + acDate + ".bak";
		for (int i = 2; std::filesystem::exists(kCopy); ++i)
			kCopy = kPath + acDate + "-" + std::to_string(i) + ".bak";
		if (!CopyFileA(kPath.c_str(), kCopy.c_str(), TRUE))
		{
			kError = Tr("La copie de sauvegarde n'a pas pu être faite : le fichier n'a pas été touché.");
			DeleteFileA(kNew.c_str());
			return false;
		}
		kBackup = kCopy;
	}
	if (MoveFileExA(kNew.c_str(), kPath.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
		return true;
	kError = Tr("Le fichier n'a pas pu être remplacé (dossier protégé ou fichier utilisé).");
	DeleteFileA(kNew.c_str());
	return false;
}

std::vector<std::string> ReadSequenceNames(const std::string& kPath)
{
	std::vector<std::string> kNames;
	std::vector<char> kData;
	std::string kError;
	unsigned int uiRead = 0;
	if (!ReadBytes(kPath, kData))
		return kNames;
	Guard([&]
	{
		CNifStream kStream;
		if (!kStream.LoadBytes(kData, uiRead))
			return;
		for (unsigned int ui = 0; ui < kStream.GetObjectCount(); ++ui)
			if (NiSequenceData* pkSequence = NiDynamicCast(NiSequenceData, kStream.GetObjectAt(ui)))
				kNames.push_back(pkSequence->GetName().Exists() ? (const char*)pkSequence->GetName() : "");
	}, kError);
	return kNames;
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

	// Through the plain data of the editor, to a file beside the report.
	std::string CheckKfm(const std::string& kPath, const std::string& kTemporary)
	{
		SKfm kFirst, kSecond;
		std::vector<std::string> kMissing, kNone;
		std::string kError, kBackup;
		if (!LoadKfm(kPath, kFirst, kMissing, kError))
			return "LOAD " + kError;
		const std::string kCopy = kTemporary + ".kfm";
		DeleteFileA(kCopy.c_str());
		if (!kMissing.empty())
			return "MISSING " + std::to_string(kMissing.size()) + " of " + std::to_string(kFirst.m_kSequences.size()) + " " + kMissing[0];
		if (!SaveKfm(kCopy, kFirst, kError, kBackup))
			return "SAVE " + kError;
		return LoadKfm(kCopy, kSecond, kNone, kError) && kFirst == kSecond ? "TYPES" : "DIFFERS";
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
