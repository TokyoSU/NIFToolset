#include "SelfTest.h"
#include "Editor.h"
#include "Batch.h"
#include "MaterialCopy.h"
#include <NiSourceTexture.h>
#include "NifClipboard.h"
#include <NiCommonSemantics.h>
#include <NiControllerManager.h>
#include <NiDataStreamElementLock.h>
#include <NiMesh.h>
#include <NiSequenceData.h>
#include <NiSkinningMeshModifier.h>
#include <filesystem>
#include <fstream>
#include <set>
#include <sstream>
#include <imgui.h>

int TestEdits(const std::string& kPath, const std::string& kReport)
{
	std::ofstream kOut(kReport, std::ios::app);
	int iFailed = 0, iAdded = 0, iRefused = 0;
	auto pfnFail = [&](const std::string& kText)
	{
		++iFailed;
		kOut << kPath << "\t" << kText << std::endl;
	};
	CNifDocument kDocument;
	std::string kError, kBackup;
	if (!kDocument.Open(kPath, kError))
	{
		pfnFail("open: " + kError);
		return iFailed;
	}
	// One block of each class is enough.
	std::set<std::string> kSeen;
	for (unsigned int uiBlock = 0; uiBlock < kDocument.GetBlocks().size(); ++uiBlock)
	{
		const std::string kType = kDocument.GetBlocks()[uiBlock].m_kType;
		if (!kSeen.insert(kType).second)
			continue;
		for (int iSlot = 0; iSlot < SLOT_COUNT; ++iSlot)
			for (const SChoice& kChoice : NifRules::GetChoices(kDocument.GetBlocks()[uiBlock].m_pkObject, (ESlot)iSlot))
			{
				if (kChoice.m_eVerdict == VERDICT_REFUSED)
				{
					++iRefused;
					continue;
				}
				const std::string kCase = kChoice.m_kClass + " in " + kType + ": ";
				const CBytes kBefore = kDocument.GetBytes();
				NiObject* pkNew = nullptr;
				kError.clear();
				if (!kDocument.Change("add", [&](std::string& kWhy)
				{
					pkNew = NifRules::Add(kDocument.GetBlocks()[uiBlock].m_pkObject, (ESlot)iSlot, kChoice.m_kClass, kWhy);
					return pkNew != nullptr;
				}, kError))
				{
					pfnFail(kCase + "add " + kError);
					continue;
				}
				++iAdded;
				ReadFields(pkNew);
				if (kDocument.FindBlock(pkNew) < 0)
					pfnFail(kCase + "not written");
				const int iParent = kDocument.FindBlock(pkNew) < 0 ? -1 : kDocument.GetBlocks()[kDocument.FindBlock(pkNew)].m_iParent;
				NiObject* pkParent = iParent < 0 ? nullptr : kDocument.GetBlocks()[iParent].m_pkObject;
				if (!pkParent || !kDocument.Change("remove", [&](std::string& kWhy) { return NifRules::Remove(kDocument, pkParent, pkNew, kWhy); }, kError))
					pfnFail(kCase + "remove " + kError);
				else if (kDocument.GetBytes()->size() != kBefore->size())
					pfnFail(kCase + "leaves " + std::to_string((int)kDocument.GetBytes()->size() - (int)kBefore->size()) + " bytes");
				while (kDocument.GetBytes() != kBefore && kDocument.Undo())
					;
				if (*kDocument.GetBytes() != *kBefore)
					pfnFail(kCase + "undo");
			}
	}
	// An unchanged file is saved as it was, and the one it replaces is kept.
	const std::string kCopy = kReport + ".copy.nif";
	std::vector<char> kOriginal, kSaved;
	ReadBytes(kPath, kOriginal);
	std::error_code kCode;
	std::filesystem::remove(kCopy, kCode);
	if (!kDocument.Save(kCopy, kError, kBackup) || !ReadBytes(kCopy, kSaved) || kSaved != kOriginal || !kBackup.empty())
		pfnFail("save " + kError);
	kDocument.New();
	if (!kDocument.Save(kCopy, kError, kBackup) || !ReadBytes(kBackup, kSaved) || kSaved != kOriginal)
		pfnFail("backup " + kError);
	std::filesystem::remove(kBackup, kCode);
	std::filesystem::remove(kCopy, kCode);
	// A block of each class, copied and pasted in the same file and in an empty one.
	int iCopied = 0, iKept = 0;
	kSeen.clear();
	if (kDocument.Open(kPath, kError))
		for (int iBlock = 0; iBlock < (int)kDocument.GetBlocks().size(); ++iBlock)
		{
			const SNifBlock kBlock = kDocument.GetBlocks()[iBlock];
			if (!kSeen.insert(kBlock.m_kType).second)
				continue;
			SNifCopy kCopy;
			kError.clear();
			if (!CopyBlock(kDocument, iBlock, kCopy, kError))
			{
				++iKept;
				continue;
			}
			const CBytes kBefore = kDocument.GetBytes();
			for (int i = 0; i < 2; ++i)
			{
				CNifDocument kEmpty;
				kEmpty.New();
				CNifDocument& kTo = i ? kEmpty : kDocument;
				kError.clear();
				if (PasteBlock(kTo, i ? 0 : kBlock.m_iParent < 0 ? 0 : kBlock.m_iParent, kCopy, "paste", kError) >= 0)
					++iCopied;
				else if (!i)
					pfnFail("paste " + kBlock.m_kType + ": " + kError);
				else
					++iKept;
			}
			while (kDocument.GetBytes() != kBefore && kDocument.Undo())
				;
			if (*kDocument.GetBytes() != *kBefore)
				pfnFail("paste " + kBlock.m_kType + ": undo");
		}
	// The changes for many files: each one, then again, when nothing must be left to do.
	int iBatch = 0;
	if (kDocument.Open(kPath, kError))
	{
		std::vector<SBatch> kBatches;
		for (const SNifBlock& kBlock : kDocument.GetBlocks())
			if (NiSourceTexture* pkTexture = NiDynamicCast(NiSourceTexture, kBlock.m_pkObject); pkTexture && pkTexture->GetFilename().Exists())
				kBatches.push_back({BATCH_TEXTURE, std::filesystem::path((const char*)pkTexture->GetFilename()).filename().string(), "another.dds"});
		for (const std::string& kClass : NifRules::GetClasses(SLOT_PROPERTY))
			for (int i = 0; i < 2; ++i)
			{
				SBatch kAdd{BATCH_ADD, {}, {}, kClass};
				kAdd.m_bReplace = i == 1;
				kBatches.push_back(kAdd);
			}
		std::set<std::string> kTypes;
		for (const SNifBlock& kBlock : kDocument.GetBlocks())
			for (const ESlot eSlot : BATCH_SLOTS)
				if (const std::vector<std::string> kClasses = NifRules::GetClasses(eSlot);
					std::find(kClasses.begin(), kClasses.end(), kBlock.m_kType) != kClasses.end() && kTypes.insert(kBlock.m_kType).second)
					kBatches.push_back({BATCH_REMOVE, {}, {}, kBlock.m_kType});
		const auto Count = [&](const std::string& kType)
		{
			return std::count_if(kDocument.GetBlocks().begin(), kDocument.GetBlocks().end(), [&](const SNifBlock& k) { return k.m_kType == kType; });
		};
		for (const SBatch& kBatch : kBatches)
		{
			const std::string kCase = "batch " + std::to_string(kBatch.m_eWork) + " " + kBatch.m_kFrom + kBatch.m_kClass + ": ";
			const CBytes kBefore = kDocument.GetBytes();
			int iLeft = 0, iAgain = 0;
			kError.clear();
			const int iChanges = ApplyBatch(kDocument, kBatch, iLeft, kError);
			if (iChanges < 0 || (kBatch.m_eWork == BATCH_TEXTURE && !iChanges))
				pfnFail(kCase + std::to_string(iChanges) + " " + kError);
			if (iChanges > 0 && *kDocument.GetBytes() == *kBefore && !kBatch.m_bReplace)
				pfnFail(kCase + "nothing changed");
			if (kBatch.m_eWork == BATCH_TEXTURE)
				for (const SNifBlock& kBlock : kDocument.GetBlocks())
					if (NiSourceTexture* pk = NiDynamicCast(NiSourceTexture, kBlock.m_pkObject); pk && pk->GetFilename().Exists() &&
						std::string((const char*)pk->GetFilename()).ends_with("another.dds") && (pk->GetSourcePixelData() || pk->GetPersistentSourceRendererData()))
						pfnFail(kCase + "the old image is still there");
			if (kBatch.m_eWork == BATCH_REMOVE && !iLeft && Count(kBatch.m_kClass))
				pfnFail(kCase + std::to_string(Count(kBatch.m_kClass)) + " left");
			if (!kBatch.m_bReplace && ApplyBatch(kDocument, kBatch, iAgain, kError))
				pfnFail(kCase + "changes again");
			iBatch += (std::max)(iChanges, 0);
			while (kDocument.GetBytes() != kBefore && kDocument.Undo())
				;
			if (*kDocument.GetBytes() != *kBefore)
				pfnFail(kCase + "undo");
		}
	}
	int iMaterial = 0;
	if (kDocument.Open(kPath, kError))
		iMaterial = CMaterials().Test(kDocument, pfnFail);
	kOut << kPath << "\tdone: " << iCopied << " pasted, " << iKept << " not, " << iMaterial << " in materials, " << iBatch << " in batches, " << iAdded << " added, " << iRefused << " refused, " << iFailed << " failed" << std::endl;
	return iFailed;
}

static int WritePlaces(const std::string& kNif, const std::string& kKfmPath, std::ofstream& kOut)
{
	std::string kError;
	SKfm kKfm;
	std::vector<std::string> kMissing;
	if (!kKfmPath.empty() && !LoadKfm(kKfmPath, kKfm, kMissing, kError))
		return 1;
	SPlainStreams kPlain;
	for (int iSequence = -1; iSequence < (int)kKfm.m_kSequences.size(); ++iSequence)
	{
		std::vector<char> kData;
		unsigned int uiRead = 0;
		CNifStream kStream, kAnimation;
		if (!ReadBytes(kNif, kData) || !kStream.LoadBytes(kData, uiRead))
			return 1;
		NiNodePtr spRoot = NiVerifyStaticCast(NiNode, kStream.GetObjectAt(0));
		float fEnd = 0.0f;
		if (iSequence >= 0)
		{
			if (!ReadBytes(KfmPath(kKfmPath, kKfm.m_kSequences[iSequence].m_kFile), kData) || !kAnimation.LoadBytes(kData, uiRead))
				return 1;
			NiSequenceData* pkSequence = NiVerifyStaticCast(NiSequenceData, kAnimation.GetObjectAt(iSequence));
			NiControllerManager* pkManager = NiNew NiControllerManager(spRoot);
			pkManager->AddSequenceData(pkSequence);
			pkManager->ActivateSequence(pkSequence);
			fEnd = pkSequence->GetDuration();
		}
		for (float fTime = 0.0f; fTime < fEnd || fTime == 0.0f; fTime += 0.5f)
		{
			spRoot->Update(fTime);
			const std::string kAt = (iSequence < 0 ? "rest" : kKfm.m_kSequences[iSequence].m_kName) + "\t" + std::to_string(fTime) + "\t";
			for (NiObject* pkObject : kStream.ListObjects())
				if (NiAVObject* pk = NiDynamicCast(NiAVObject, pkObject))
				{
					const NiPoint3& k = pk->GetWorldTranslate();
					kOut << "node\t" << kAt << (const char*)pk->GetName() << "\t" << k.x << " " << k.y << " " << k.z << "\n";
				}
			for (NiObject* pkObject : kStream.ListObjects())
			{
				NiMesh* pkMesh = NiDynamicCast(NiMesh, pkObject);
				if (!pkMesh)
					continue;
				NiPoint3 kMin(1.0e9f, 1.0e9f, 1.0e9f), kMax = -kMin;
				const auto Take = [&](const NiPoint3& k)
				{
					for (int i = 0; i < 3; ++i)
					{
						kMin[i] = (std::min)(kMin[i], k[i]);
						kMax[i] = (std::max)(kMax[i], k[i]);
					}
				};
				using S = NiCommonSemantics;
				const NiUInt8 ucRead = NiDataStream::LOCK_TOOL_READ;
				if (NiSkinningMeshModifier* pkSkin = NiGetModifier(NiSkinningMeshModifier, pkMesh))
				{
					NiDataStreamElementLock kPlaces(pkMesh, S::POSITION_BP(), 0, NiDataStreamElement::F_FLOAT32_3, ucRead), kWeights(pkMesh, S::BLENDWEIGHT(), 0,
						NiDataStreamElement::F_FLOAT32_3, ucRead), kBlend(pkMesh, S::BLENDINDICES(), 0, NiDataStreamElement::F_UINT8_4, ucRead),
						kBones(pkMesh, S::BONE_PALETTE(), 0, NiDataStreamElement::F_UINT16_1, ucRead);
					for (unsigned int uiPart = 0; uiPart < pkMesh->GetSubmeshCount(); ++uiPart)
					{
						auto itPlace = kPlaces.begin<NiPoint3>(uiPart);
						auto itWeight = kWeights.begin<NiPoint3>(uiPart);
						auto itBlend = kBlend.begin<std::array<NiUInt8, 4>>(uiPart);
						auto itBone = kBones.begin<NiUInt16>(uiPart);
						for (unsigned int ui = 0; ui < kPlaces.count(uiPart); ++ui)
						{
							const float af[4] = {itWeight[ui].x, itWeight[ui].y, itWeight[ui].z, 1.0f - itWeight[ui].x - itWeight[ui].y - itWeight[ui].z};
							NiPoint3 kSum(0.0f, 0.0f, 0.0f);
							for (int i = 0; i < 4; ++i)
							{
								const int iBone = itBone[itBlend[ui][i]];
								if (af[i] > 0.0f)
									kSum += (pkSkin->GetBones()[iBone]->GetWorldTransform() * (pkSkin->GetSkinToBoneTransforms()[iBone] * itPlace[ui])) * af[i];
							}
							Take(kSum);
						}
					}
				}
				else
				{
					NiDataStreamElementLock kPlaces(pkMesh, S::POSITION(), 0, NiDataStreamElement::F_FLOAT32_3, ucRead);
					for (unsigned int uiPart = 0; uiPart < pkMesh->GetSubmeshCount(); ++uiPart)
					{
						auto itPlace = kPlaces.begin<NiPoint3>(uiPart);
						for (unsigned int ui = 0; ui < kPlaces.count(uiPart); ++ui)
							Take(pkMesh->GetWorldTransform() * itPlace[ui]);
					}
				}
				kOut << "box\t" << kAt << (const char*)pkMesh->GetName() << "\t" << kMin.x << " " << kMin.y << " " << kMin.z << "\t" << kMax.x << " " << kMax.y << " " << kMax.z << "\n";
			}
		}
	}
	return 0;
}

int TestImport(const std::string& kModel, const std::string& kNif, const std::string& kReport)
{
	std::ofstream kOut(kReport);
	SImportResult kResult;
	std::string kError;
	if (!ImportModel(kModel, kNif, SImportOptions(), [](const std::string&, const std::vector<char>&, const std::string&, bool) { return false; }, kResult, kError))
	{
		kOut << "failed " << kError << std::endl;
		return 1;
	}
	for (const std::string& kLost : kResult.m_kLost)
		kOut << "lost " << kLost << "\n";
	return WritePlaces(kNif, kResult.m_kKfm, kOut);
}

int TestReplace(const std::string& kNif, const std::string& kModel, const std::string& kCopy, const std::string& kKfm, const std::string& kReport)
{
	std::ofstream kOut(kReport);
	CNifDocument kDocument;
	std::string kError, kBackup;
	std::vector<std::string> kLost;
	if (!kDocument.Open(kNif, kError))
		return 1;
	const size_t uiBlocks = kDocument.GetBlocks().size();
	NiMesh* pkMesh = nullptr;
	for (const SNifBlock& kBlock : kDocument.GetBlocks())
		if (!pkMesh)
			pkMesh = NiDynamicCast(NiMesh, kBlock.m_pkObject);
	if (!pkMesh || !kDocument.Change("replace", [&](std::string& kWhy) { return ReplaceMesh(pkMesh, kModel, SReplaceOptions(), kLost, kWhy); }, kError) ||
		!kDocument.Save(kCopy, kError, kBackup))
	{
		kOut << "failed " << kError << std::endl;
		return 1;
	}
	kOut << "blocks " << uiBlocks << " " << kDocument.GetBlocks().size() << "\n";
	for (const std::string& k : kLost)
		kOut << "lost " << k << "\n";
	return WritePlaces(kCopy, kKfm, kOut);
}

bool CScript::Step(CEditor& kEditor)
{
	ImGuiIO& kIO = ImGui::GetIO();
	if (m_kCommand.empty())
	{
		std::string kLine;
		if (!std::getline(m_kFile, kLine))
			return false;
		std::istringstream kWords(kLine);
		kWords >> m_kCommand >> std::ws;
		std::getline(kWords, m_kText);
		std::istringstream kNumbers(m_kText);
		for (float& f : m_af)
			kNumbers >> f;
		m_iFrame = 0;
	}
	const int i = m_iFrame++;
	bool bDone = false;
	if (m_kCommand == "click" || m_kCommand == "right" || m_kCommand == "double")
	{
		const int iButton = m_kCommand == "right" ? 1 : 0;
		kIO.AddMousePosEvent(m_af[0], m_af[1]);
		if (i == 2 || i == 4 || (m_kCommand == "double" && (i == 6 || i == 8)))
			kIO.AddMouseButtonEvent(iButton, i == 2 || i == 6);
		bDone = i == 12;
	}
	else if (m_kCommand == "drag")
	{
		const float f = std::clamp((i - 3) / 10.0f, 0.0f, 1.0f);
		kIO.AddMousePosEvent(m_af[0] + (m_af[2] - m_af[0]) * f, m_af[1] + (m_af[3] - m_af[1]) * f);
		if (i == 2 || i == 15)
			kIO.AddMouseButtonEvent(0, i == 2);
		bDone = i == 17;
	}
	else if (m_kCommand == "wheel")
	{
		kIO.AddMouseWheelEvent(0.0f, m_af[0]);
		bDone = true;
	}
	else if (m_kCommand == "text")
	{
		kIO.AddInputCharactersUTF8(m_kText.c_str());
		bDone = true;
	}
	else if (m_kCommand == "key" || m_kCommand == "ctrl")
	{
		ImGuiKey eKey = ImGuiKey_None;
		for (int iKey = ImGuiKey_NamedKey_BEGIN; iKey < ImGuiKey_NamedKey_END; ++iKey)
			if (m_kText == ImGui::GetKeyName((ImGuiKey)iKey))
				eKey = (ImGuiKey)iKey;
		if (m_kCommand == "ctrl" && (i == 0 || i == 6))
			kIO.AddKeyEvent(ImGuiMod_Ctrl, i == 0);
		if (i == 2 || i == 4)
			kIO.AddKeyEvent(eKey, i == 2);
		bDone = i == 8;
	}
	else if (m_kCommand == "select")
	{
		kEditor.Select((int)m_af[0]);
		bDone = true;
	}
	else if (m_kCommand == "open")
	{
		kEditor.Open(m_kText);
		bDone = true;
	}
	else if (m_kCommand == "wait")
		bDone = i >= (int)m_af[0];
	else if (m_kCommand == "shot")
	{
		if (i == 2)
			kEditor.Capture(m_kText);
		bDone = i == 4;
	}
	else if (m_kCommand == "quit")
		return false;
	else
		bDone = true;
	if (bDone)
		m_kCommand.clear();
	return true;
}
