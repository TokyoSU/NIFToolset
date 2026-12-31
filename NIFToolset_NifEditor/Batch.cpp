#include "Batch.h"
#include "Lang.h"
#include "MaterialCopy.h"
#include "Shaders.h"
#include <NiObjectNET.h>
#include <NiRenderObject.h>
#include <NiSourceTexture.h>
#include <algorithm>
#include <chrono>
#include <windows.h>

namespace
{
	std::string Same(std::string kPath)
	{
		for (char& c : kPath)
			c = c == '/' ? '\\' : (char)tolower((unsigned char)c);
		return kPath;
	}

	int RenameTextures(CNifDocument& kDocument, const SBatch& kBatch)
	{
		const std::string kFrom = Same(kBatch.m_kFrom);
		int iChanges = 0;
		// First, for the images inside the file go away, but are still in the blocks.
		std::vector<NiSourceTexture*> kTextures;
		for (const SNifBlock& kBlock : kDocument.GetBlocks())
			if (NiSourceTexture* pkTexture = NiDynamicCast(NiSourceTexture, kBlock.m_pkObject); pkTexture && pkTexture->GetFilename().Exists())
				kTextures.push_back(pkTexture);
		for (NiSourceTexture* pkTexture : kTextures)
		{
			const std::string kFile = (const char*)pkTexture->GetFilename();
			const size_t uiName = kFile.find_last_of("\\/") + 1;		// 0 without a folder
			std::string kNew;
			if (Same(kFile) == kFrom)
				kNew = kBatch.m_kTo;
			else if (kFrom.find('\\') == std::string::npos && Same(kFile.substr(uiName)) == kFrom)
				kNew = kBatch.m_kTo.find_first_of("\\/") == std::string::npos ? kFile.substr(0, uiName) + kBatch.m_kTo : kBatch.m_kTo;
			if (kNew.empty() || kNew == kFile)
				continue;
			SetTextureFile(pkTexture, kNew);
			++iChanges;
		}
		return iChanges;
	}

	bool HasManaged(NiObjectNET* pkObject)
	{
		for (NiTimeController* pk = pkObject ? pkObject->GetControllers() : nullptr; pk; pk = pk->GetNext())
			if (IsManaged(pk))
				return true;
		return false;
	}

	int AddProperty(CNifDocument& kDocument, const SBatch& kBatch, std::vector<CNifDocument>& kKeep, int& iKept, std::string& kError)
	{
		const NiObjectPtr spSample = CNifStream::CreateByName(kBatch.m_kClass.c_str());
		NiProperty* pkSample = NiDynamicCast(NiProperty, spSample);
		if (!pkSample)
		{
			kError = Tr("NIFToolset n'a pas pu créer un ") + kBatch.m_kClass + ".";
			return -1;
		}
		const int iType = pkSample->Type();
		int iChanges = 0;
		// First, for what is replaced on the way is gone, but still in the blocks.
		std::vector<NiAVObject*> kObjects;
		for (const SNifBlock& kBlock : kDocument.GetBlocks())
			if (NiIsKindOf(NiRenderObject, kBlock.m_pkObject))
				kObjects.push_back(NiVerifyStaticCast(NiAVObject, kBlock.m_pkObject));
		for (NiAVObject* pkObject : kObjects)
		{
			bool bHas = false;
			for (NiAVObject* pk = pkObject; pk && !bHas; pk = pk->GetParent())
				bHas = pk->GetProperty(iType) != nullptr;
			if (bHas && !kBatch.m_bReplace)
				continue;
			if (NiProperty* pkOld = pkObject->GetProperty(iType))
			{
				if (HasManaged(pkOld))
				{
					++iKept;
					continue;
				}
				pkObject->DetachProperty(pkOld);
			}
			SPasted kPasted;
			std::string kWhy;
			if (kBatch.m_kClip)
			{
				if (!PasteMaterial({pkObject}, kBatch.m_kClip, kKeep, kPasted, kError, true))
					return -1;
			}
			else if (!NifRules::Add(pkObject, SLOT_PROPERTY, kBatch.m_kClass, kWhy))
				continue;
			++iChanges;
		}
		return iChanges;
	}

	int RemoveBlocks(CNifDocument& kDocument, const SBatch& kBatch, int& iKept, std::string& kError)
	{
		std::vector<std::pair<NiObjectPtr, NiObjectPtr>> kGone;		// the holder and the block, which may have several
		const auto IsGone = [&](NiObject* pkObject)
		{
			const int iBlock = kDocument.FindBlock(pkObject);
			return iBlock >= 0 && kDocument.GetBlocks()[iBlock].m_kType == kBatch.m_kClass;
		};
		for (const SNifBlock& kBlock : kDocument.GetBlocks())
		{
			NiObjectNET* pkHolder = NiDynamicCast(NiObjectNET, kBlock.m_pkObject);
			if (!pkHolder)
				continue;
			// The controllers of an object are a chain: it only points to the first.
			for (NiTimeController* pk = pkHolder->GetControllers(); pk; pk = pk->GetNext())
				if (IsGone(pk))
					IsManaged(pk) ? (void)++iKept : kGone.push_back({pkHolder, pk});
			for (const unsigned int uiLink : kBlock.m_kLinks)
			{
				NiObject* pkBlock = uiLink < kDocument.GetBlocks().size() ? kDocument.GetBlocks()[uiLink].m_pkObject : nullptr;
				if (!pkBlock || !IsGone(pkBlock) || NiIsKindOf(NiTimeController, pkBlock))
					continue;
				const ESlot eSlot = NifRules::FindSlot(pkHolder, pkBlock);
				if (std::find(std::begin(BATCH_SLOTS), std::end(BATCH_SLOTS), eSlot) == std::end(BATCH_SLOTS))
					continue;
				if (HasManaged(NiDynamicCast(NiObjectNET, pkBlock)))
					++iKept;
				else
					kGone.push_back({pkHolder, pkBlock});
			}
		}
		for (const auto& [spHolder, spBlock] : kGone)
			if (!NifRules::Remove(kDocument, spHolder, spBlock, kError))
				return -1;
		return (int)kGone.size();
	}
}

int ApplyBatch(CNifDocument& kDocument, const SBatch& kBatch, int& iKept, std::string& kError)
{
	std::vector<CNifDocument> kKeep;	// until the end of the change
	int iChanges = 0;
	iKept = 0;
	if (!kDocument.Change("batch", [&](std::string& kWhy)
	{
		iChanges = kBatch.m_eWork == BATCH_TEXTURE ? RenameTextures(kDocument, kBatch) :
			kBatch.m_eWork == BATCH_ADD ? AddProperty(kDocument, kBatch, kKeep, iKept, kWhy) : RemoveBlocks(kDocument, kBatch, iKept, kWhy);
		return iChanges >= 0;
	}, kError))
		return -1;
	return iChanges;
}

void CBatchRun::Start(const SBatch& kBatch, std::vector<SBatchFile> kFiles, bool bWrite, const std::string& kSkip)
{
	m_kBatch = kBatch;
	m_kFiles = std::move(kFiles);
	m_bWrite = bWrite;
	m_kSkip = kSkip;
	m_uiNext = 0;
	m_iFiles = m_iChanges = m_iFailed = m_iKept = 0;
	if (bWrite)
		m_kWritten.clear();
}

bool CBatchRun::Step()
{
	const auto kStart = std::chrono::steady_clock::now();
	while (IsRunning())
	{
		SBatchFile& kFile = m_kFiles[m_uiNext++];
		Do(kFile);
		m_iFiles += kFile.m_iChanges > 0;
		m_iChanges += (std::max)(kFile.m_iChanges, 0);
		m_iFailed += kFile.m_iChanges < 0;
		m_iKept += kFile.m_iKept;
		if (!kFile.m_kBackup.empty())
			m_kWritten.push_back(kFile);
		if (!IsRunning())
			return true;
		if (std::chrono::steady_clock::now() - kStart > std::chrono::milliseconds(60))
			break;
	}
	return false;
}

void CBatchRun::Do(SBatchFile& kFile)
{
	kFile.m_iChanges = -1;
	if (!m_kSkip.empty() && Same(kFile.m_kPath) == Same(m_kSkip))
	{
		kFile.m_kText = Tr("Ouvert dans l'éditeur avec des changements non enregistrés");
		return;
	}
	CNifDocument kDocument;
	std::string kError;
	if (!kDocument.Open(kFile.m_kPath, kError))
	{
		kFile.m_kText = kError;
		return;
	}
	const int iChanges = ApplyBatch(kDocument, m_kBatch, kFile.m_iKept, kError);
	if (iChanges > 0 && kDocument.GetHeader().m_uiVersion == NiStream::GetVersion(20, 3, 2, 3))
	{
		kFile.m_kText = Tr("Format X-Legend 20.3.2.3 : à changer dans l'éditeur, car des données seraient perdues");
		return;
	}
	if (iChanges < 0 || (iChanges && m_bWrite && !kDocument.Save(kFile.m_kPath, kError, kFile.m_kBackup)))
	{
		kFile.m_kText = kError.empty() ? Tr("Gamebryo a refusé ce changement.") : kError;
		return;
	}
	kFile.m_iChanges = iChanges;
	std::error_code kCode;
	if (!kFile.m_kBackup.empty())
		kFile.m_kWritten = std::filesystem::last_write_time(kFile.m_kPath, kCode);
}

int CBatchRun::Restore(int& iFailed)
{
	int iBack = 0;
	iFailed = 0;
	for (const SBatchFile& kFile : m_kWritten)
	{
		std::error_code kCode;
		if (std::filesystem::last_write_time(kFile.m_kPath, kCode) == kFile.m_kWritten && !kCode &&
			CopyFileA(kFile.m_kBackup.c_str(), kFile.m_kPath.c_str(), FALSE))
			++iBack;
		else
			++iFailed;
	}
	m_kWritten.clear();
	return iBack;
}
