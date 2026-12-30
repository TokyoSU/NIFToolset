#include "NifDocument.h"
#include "Guard.h"
#include <NiDataStream.h>
#include <NiExtraData.h>
#include <NiNode.h>
#include <NiObjectNET.h>
#include <NiRenderObject.h>
#include <filesystem>
#include <fstream>
#include <windows.h>

namespace
{
	// Without the factory of the renderer the meshes get plain memory, and keep the access written in the file. They are
	// not given the default material of the renderer either.
	struct SPlainStreams
	{
		NiDataStreamFactory* m_pkFactory = NiDataStream::GetFactory();
		bool m_bMaterial = NiRenderObject::GetStreamingAppliesDefaultMaterial();
		SPlainStreams()
		{
			NiDataStream::SetFactory(nullptr);
			NiRenderObject::SetStreamingAppliesDefaultMaterial(false);
		}
		~SPlainStreams()
		{
			NiDataStream::SetFactory(m_pkFactory);
			NiRenderObject::SetStreamingAppliesDefaultMaterial(m_bMaterial);
		}
	};

	bool WriteFile(const std::string& kPath, const char* pcData, size_t uiSize)
	{
		const std::string kTemporary = kPath + ".tmp";
		{
			std::ofstream kFile(kTemporary, std::ios::binary);
			if (!kFile.write(pcData, uiSize) || !kFile.flush())
			{
				kFile.close();
				DeleteFileA(kTemporary.c_str());
				return false;
			}
		}
		if (MoveFileExA(kTemporary.c_str(), kPath.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
			return true;
		DeleteFileA(kTemporary.c_str());
		return false;
	}

	std::string BackupName(const std::string& kPath)
	{
		SYSTEMTIME kTime;
		GetLocalTime(&kTime);
		char acDate[64];
		sprintf_s(acDate, ".%04u%02u%02u-%02u%02u%02u", kTime.wYear, kTime.wMonth, kTime.wDay, kTime.wHour, kTime.wMinute, kTime.wSecond);
		std::string kBackup = kPath + acDate + ".bak";
		for (int i = 2; std::filesystem::exists(kBackup); ++i)
			kBackup = kPath + acDate + "-" + std::to_string(i) + ".bak";
		return kBackup;
	}

	constexpr size_t MAX_STEPS = 100;
	constexpr size_t MAX_STEP_BYTES = 512u << 20;
}

bool CNifDocument::Load(const std::vector<char>& kBytes, std::vector<NiObjectPtr>& kRoots, std::string& kError)
{
	bool bLoaded = false;
	SPlainStreams kPlain;
	if (!Guard([&]
	{
		CNifStream kStream;
		unsigned int uiRead = 0;
		bLoaded = kStream.LoadBytes(kBytes, uiRead);
		if (!bLoaded)
			kError = kStream.GetLastErrorMessage();
		for (unsigned int ui = 0; bLoaded && ui < kStream.GetObjectCount(); ++ui)
			if (NiObject* pkObject = kStream.GetObjectAt(ui))
				kRoots.push_back(pkObject);
	}, kError))
		return false;
	return bLoaded;
}

bool CNifDocument::Write(CBytes& kBytes, std::string& kError)
{
	bool bWritten = false;
	auto spBytes = std::make_shared<std::vector<char>>();
	if (!Guard([&]
	{
		CNifStream kStream;
		for (NiObject* pkRoot : m_kRoots)
			kStream.InsertObject(pkRoot);
		bWritten = kStream.SaveBytes(*spBytes);
		m_kWritten = std::move(kStream.m_kBlocks);
	}, kError))
		return false;
	if (!bWritten)
		kError = "NiStream n'a pas pu écrire le fichier.";
	kBytes = spBytes;
	return bWritten;
}

void CNifDocument::Adopt(const CBytes& kBytes)
{
	m_kBytes = kBytes;
	++m_uiRevision;
	m_kBlocks.assign(m_kWritten.size(), {});
	m_kIndices.clear();
	for (size_t ui = 0; ui < m_kWritten.size(); ++ui)
	{
		SNifBlock& kBlock = m_kBlocks[ui];
		kBlock.m_pkObject = m_kWritten[ui].m_pkObject;
		kBlock.m_uiSize = m_kWritten[ui].m_uiSize;
		kBlock.m_kLinks = m_kWritten[ui].m_kLinks;
		// The name in the file: without the arguments behind \1, and NiDataStream whatever its memory.
		char acType[256] = {};
		kBlock.m_pkObject->GetStreamableRTTIName(acType, sizeof(acType));
		kBlock.m_kType = std::string(acType).substr(0, std::string(acType).find('\1'));
		m_kIndices[kBlock.m_pkObject] = (int)ui;
		NiFixedString kName;
		if (NiObjectNET* pkNamed = NiDynamicCast(NiObjectNET, kBlock.m_pkObject))
			kName = pkNamed->GetName();
		else if (NiExtraData* pkExtra = NiDynamicCast(NiExtraData, kBlock.m_pkObject))
			kName = pkExtra->GetName();
		if (kName.Exists())
			kBlock.m_kName = (const char*)kName;
	}
	// The tree: the scene graph as Gamebryo has it, then whoever points first to the other blocks.
	std::vector<char> kSeen(m_kBlocks.size(), 0);
	std::vector<unsigned int> kQueue;
	for (NiObject* pkRoot : m_kRoots)
		if (const int iRoot = FindBlock(pkRoot); iRoot >= 0 && !kSeen[iRoot])
		{
			kSeen[iRoot] = 1;
			kQueue.push_back((unsigned int)iRoot);
		}
	for (size_t ui = 0; ui < m_kBlocks.size(); ++ui)
		if (NiAVObject* pkObject = NiDynamicCast(NiAVObject, m_kBlocks[ui].m_pkObject); pkObject && pkObject->GetParent() && !kSeen[ui])
			m_kBlocks[ui].m_iParent = FindBlock(pkObject->GetParent());
	for (size_t uiNext = 0; uiNext < kQueue.size(); ++uiNext)
	{
		const unsigned int uiBlock = kQueue[uiNext];
		for (unsigned int uiLink : m_kBlocks[uiBlock].m_kLinks)
		{
			if (uiLink >= m_kBlocks.size() || kSeen[uiLink])
				continue;
			SNifBlock& kChild = m_kBlocks[uiLink];
			if (kChild.m_iParent >= 0 && kChild.m_iParent != (int)uiBlock)
				continue;
			kSeen[uiLink] = 1;
			kChild.m_iParent = (int)uiBlock;
			m_kBlocks[uiBlock].m_kChildren.push_back(uiLink);
			kQueue.push_back(uiLink);
		}
	}
}

int CNifDocument::FindBlock(const NiObject* pkObject) const
{
	const auto kFound = m_kIndices.find(pkObject);
	return kFound == m_kIndices.end() ? -1 : kFound->second;
}

bool CNifDocument::Open(const std::string& kPath, std::string& kError)
{
	CNifDocument kNew;
	kNew.m_kPath = kPath;
	if (!ReadBytes(kPath, kNew.m_kOriginal))
	{
		kError = "Le fichier ne peut pas être ouvert.";
		return false;
	}
	if (!ReadNifHeader(kNew.m_kOriginal, kNew.m_kHeader))
	{
		kError = kNew.m_kHeader.m_uiVersion ?
			"L'en-tête du fichier (version " + kNew.m_kHeader.VersionText() + ") n'est pas lisible par NIFToolset." :
			"Ce n'est pas un fichier NIF ou KF.";
		return false;
	}
	CBytes kBytes;
	if (!kNew.Load(kNew.m_kOriginal, kNew.m_kRoots, kError) || !kNew.Write(kBytes, kError))
	{
		if (kError.empty())
			kError = "NIFToolset n'a pas pu lire le fichier.";
		return false;
	}
	kNew.Adopt(kBytes);
	kNew.m_kSavedBytes = kBytes;
	kNew.m_uiRevision += m_uiRevision;
	*this = std::move(kNew);
	return true;
}

void CNifDocument::New()
{
	CNifDocument kNew;
	NiNode* pkRoot = NiNew NiNode;
	pkRoot->SetName("Scene Root");
	kNew.m_kRoots.push_back(pkRoot);
	CBytes kBytes;
	std::string kError;
	if (!kNew.Write(kBytes, kError))
		return;
	kNew.Adopt(kBytes);
	kNew.m_uiRevision += m_uiRevision;
	*this = std::move(kNew);
}

bool CNifDocument::Save(const std::string& kPath, std::string& kError, std::string& kBackup)
{
	kBackup.clear();
	std::error_code kCode;
	const bool bSamePath = !m_kPath.empty() && std::filesystem::equivalent(kPath, m_kPath, kCode);
	const bool bUnchanged = !IsDirty() && !m_kOriginal.empty();
	if (bUnchanged && bSamePath)
		return true;
	if (std::filesystem::exists(kPath))
	{
		const std::string kCopy = BackupName(kPath);
		if (!CopyFileA(kPath.c_str(), kCopy.c_str(), TRUE))
		{
			kError = "La copie de sauvegarde n'a pas pu être faite : le fichier n'a pas été touché.";
			return false;
		}
		kBackup = kCopy;
	}
	const std::vector<char> kData = bUnchanged ? m_kOriginal : *m_kBytes;
	if (!WriteFile(kPath, kData.data(), kData.size()))
	{
		kError = "Le fichier n'a pas pu être écrit (dossier protégé, disque plein ou fichier utilisé).";
		return false;
	}
	std::vector<char> kBack;
	if (!ReadBytes(kPath, kBack) || kBack != kData)
	{
		kError = "Le fichier relu ne correspond pas à ce qui a été écrit.";
		return false;
	}
	m_kPath = kPath;
	m_kOriginal = std::move(kBack);
	m_kHeader = {};
	ReadNifHeader(m_kOriginal, m_kHeader);
	m_kSavedBytes = m_kBytes;
	return true;
}

bool CNifDocument::Change(const std::string& kLabel, const std::function<bool(std::string&)>& pfnChange, std::string& kError,
	const std::string& kMerge)
{
	const CBytes kBefore = m_kBytes;
	bool bDone = false;
	CBytes kAfter;
	{
		SPlainStreams kPlain;	// a mesh made here is plain too
		if (!Guard([&] { bDone = pfnChange(kError); }, kError))
			bDone = false;
	}
	if (bDone)
		bDone = Write(kAfter, kError);
	if (bDone)
	{
		std::vector<NiObjectPtr> kRead;
		bDone = Load(*kAfter, kRead, kError);
		if (!bDone)
			kError = "Le fichier ne serait plus lisible après ce changement. " + kError;
	}
	if (!bDone)
	{
		Restore(kBefore);
		return false;
	}
	if (*kAfter == *kBefore)
	{
		Adopt(kBefore);
		return true;
	}
	if (kMerge.empty() || m_kUndo.empty() || m_kUndo.back().m_kMerge != kMerge)
		m_kUndo.push_back({kLabel, kMerge, kBefore});
	m_kRedo.clear();
	size_t uiBytes = 0;
	for (const SStep& kStep : m_kUndo)
		uiBytes += kStep.m_kBytes->size();
	while (m_kUndo.size() > 1 && (m_kUndo.size() > MAX_STEPS || uiBytes > MAX_STEP_BYTES))
	{
		uiBytes -= m_kUndo.front().m_kBytes->size();
		m_kUndo.pop_front();
	}
	Adopt(kAfter);
	return true;
}

void CNifDocument::Restore(const CBytes& kBytes)
{
	std::string kError;
	std::vector<NiObjectPtr> kRoots;
	if (!Load(*kBytes, kRoots, kError))
		return;
	m_kRoots = std::move(kRoots);
	CBytes kWritten;
	Write(kWritten, kError);	// for the blocks
	Adopt(kBytes);
}

bool CNifDocument::Undo()
{
	if (m_kUndo.empty())
		return false;
	const SStep kStep = m_kUndo.back();
	m_kUndo.pop_back();
	m_kRedo.push_back({kStep.m_kLabel, {}, m_kBytes});
	Restore(kStep.m_kBytes);
	return true;
}

bool CNifDocument::Redo()
{
	if (m_kRedo.empty())
		return false;
	const SStep kStep = m_kRedo.back();
	m_kRedo.pop_back();
	m_kUndo.push_back({kStep.m_kLabel, {}, m_kBytes});
	Restore(kStep.m_kBytes);
	return true;
}
