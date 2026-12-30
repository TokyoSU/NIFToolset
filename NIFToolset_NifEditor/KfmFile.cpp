#include "KfmFile.h"
#include "Lang.h"
#include "Guard.h"
#include "NifDocument.h"
#include <NiKFMTool.h>
#include <NiSequenceData.h>
#include <algorithm>
#include <filesystem>
#include <windows.h>

namespace
{
	std::string Text(const NiFixedString& kText)
	{
		return kText.Exists() ? (const char*)kText : "";
	}

	NiFixedString Fixed(const std::string& kText)
	{
		return kText.empty() ? NiFixedString() : NiFixedString(kText.c_str());
	}
}

const char* KfmTransitionName(int iType)
{
	static const char* const s_apcNames[] = {"Mélange", "Morph", "Fondu", "Chaîne", "Par défaut (synchro)", "Par défaut (sans synchro)", "Invalide"};
	return iType >= 0 && iType < (int)std::size(s_apcNames) ? Tr(s_apcNames[iType]) : "?";
}

std::string KfmPath(const std::string& kKfmPath, const std::string& kFile)
{
	const std::filesystem::path kIn = kFile;
	return (kIn.is_absolute() ? kIn : std::filesystem::path(kKfmPath).parent_path() / kIn).lexically_normal().string();
}

bool LoadKfm(const std::string& kPath, SKfm& kKfm, std::vector<std::string>& kMissing, std::string& kError)
{
	SKfm kNew;
	bool bRead = false;
	if (!Guard([&]
	{
		NiKFMToolPtr spTool = NiNew NiKFMTool;
		const NiKFMTool::KFM_RC eResult = spTool->LoadFile(kPath.c_str());
		if (eResult != NiKFMTool::KFM_SUCCESS)
		{
			kError = NiKFMTool::LookupReturnCode(eResult);
			return;
		}
		kNew.m_kModel = Text(spTool->GetModelPath());
		kNew.m_kRoot = Text(spTool->GetModelRoot());
		kNew.m_iSyncType = spTool->GetDefaultSyncTransType();
		kNew.m_iOtherType = spTool->GetDefaultNonSyncTransType();
		kNew.m_fSyncDuration = spTool->GetDefaultSyncTransDuration();
		kNew.m_fOtherDuration = spTool->GetDefaultNonSyncTransDuration();
		unsigned int* puiIds = nullptr;
		unsigned int uiCount = 0;
		spTool->GetSequenceIDs(puiIds, uiCount);
		for (unsigned int ui = 0; ui < uiCount; ++ui)
		{
			NiKFMTool::Sequence* pkSequence = spTool->GetSequence(puiIds[ui]);
			SKfmSequence kSequence;
			kSequence.m_uiId = puiIds[ui];
			kSequence.m_kFile = Text(pkSequence->GetFilename());
			kSequence.m_kName = Text(pkSequence->GetSequenceName());
			if (kSequence.m_kName.empty())
			{
				const std::vector<std::string> kNames = ReadSequenceNames(KfmPath(kPath, kSequence.m_kFile));
				const int iPlace = pkSequence->GetAnimIndex();
				if (iPlace >= 0 && iPlace < (int)kNames.size())
					kSequence.m_kName = kNames[iPlace];
				else
					kMissing.push_back(std::to_string(kSequence.m_uiId) + " : " + kSequence.m_kFile);
			}
			NiTMapIterator kPos = pkSequence->GetTransitions().GetFirstPos();
			while (kPos)
			{
				unsigned int uiTo = 0;
				NiKFMTool::Transition* pkTransition = nullptr;
				pkSequence->GetTransitions().GetNext(kPos, uiTo, pkTransition);
				SKfmTransition kTransition;
				kTransition.m_uiTo = uiTo;
				kTransition.m_iType = pkTransition->GetStoredType();
				if (kTransition.m_iType != NiKFMTool::TYPE_DEFAULT_SYNC && kTransition.m_iType != NiKFMTool::TYPE_DEFAULT_NONSYNC)
				{
					kTransition.m_fDuration = pkTransition->GetDuration();
					for (unsigned int uj = 0; uj < pkTransition->GetBlendPairs().GetSize(); ++uj)
					{
						const NiKFMTool::Transition::BlendPair* pkPair = pkTransition->GetBlendPairs().GetAt(uj);
						kTransition.m_kBlends.push_back({Text(pkPair->GetStartKey()), Text(pkPair->GetTargetKey())});
					}
					for (unsigned int uj = 0; uj < pkTransition->GetChainInfo().GetSize(); ++uj)
						kTransition.m_kChain.push_back({pkTransition->GetChainInfo().GetAt(uj).GetSequenceID(), pkTransition->GetChainInfo().GetAt(uj).GetDuration()});
				}
				kSequence.m_kTransitions.push_back(std::move(kTransition));
			}
			std::sort(kSequence.m_kTransitions.begin(), kSequence.m_kTransitions.end(),
				[](const SKfmTransition& kA, const SKfmTransition& kB) { return kA.m_uiTo < kB.m_uiTo; });
			kNew.m_kSequences.push_back(std::move(kSequence));
		}
		NiFree(puiIds);
		std::sort(kNew.m_kSequences.begin(), kNew.m_kSequences.end(),
			[](const SKfmSequence& kA, const SKfmSequence& kB) { return kA.m_uiId < kB.m_uiId; });
		puiIds = nullptr;
		uiCount = 0;
		spTool->GetGroupIDs(puiIds, uiCount);
		for (unsigned int ui = 0; ui < uiCount; ++ui)
		{
			NiKFMTool::SequenceGroup* pkGroup = spTool->GetSequenceGroup(puiIds[ui]);
			SKfmGroup kGroup;
			kGroup.m_uiId = puiIds[ui];
			kGroup.m_kName = Text(pkGroup->GetName());
			for (unsigned int uj = 0; uj < pkGroup->GetSequenceInfo().GetSize(); ++uj)
			{
				const auto& kInfo = pkGroup->GetSequenceInfo().GetAt(uj);
				kGroup.m_kMembers.push_back({kInfo.GetSequenceID(), kInfo.GetPriority(), kInfo.GetWeight(), kInfo.GetEaseInTime(),
					kInfo.GetEaseOutTime(), kInfo.GetSynchronizeSequenceID(), kInfo.GetAdditive()});
			}
			kNew.m_kGroups.push_back(std::move(kGroup));
		}
		NiFree(puiIds);
		std::sort(kNew.m_kGroups.begin(), kNew.m_kGroups.end(), [](const SKfmGroup& kA, const SKfmGroup& kB) { return kA.m_uiId < kB.m_uiId; });
		bRead = true;
	}, kError) || !bRead)
		return false;
	kKfm = std::move(kNew);
	return true;
}

bool SaveKfm(const std::string& kPath, const SKfm& kKfm, std::string& kError, std::string& kBackup)
{
	kBackup.clear();
	for (const SKfmSequence& kSequence : kKfm.m_kSequences)
		if (kSequence.m_kName.empty())
		{
			kError = Tr("La séquence ") + std::to_string(kSequence.m_uiId) + Tr(" n'a pas de nom : le jeu ne la trouverait pas.");
			return false;
		}
	const std::string kTemporary = kPath + ".tmp";
	bool bWritten = false;
	if (!Guard([&]
	{
		NiKFMToolPtr spTool = NiNew NiKFMTool;
		// The folder of the file, for the paths to stay as they are.
		spTool->SetBaseKFMPath((std::filesystem::path(kPath).parent_path().string() + "\\").c_str());
		spTool->SetModelPath(Fixed(kKfm.m_kModel));
		spTool->SetModelRoot(Fixed(kKfm.m_kRoot));
		spTool->SetDefaultSyncTransType((NiKFMTool::TransitionType)kKfm.m_iSyncType);
		spTool->SetDefaultNonSyncTransType((NiKFMTool::TransitionType)kKfm.m_iOtherType);
		spTool->SetDefaultSyncTransDuration(kKfm.m_fSyncDuration);
		spTool->SetDefaultNonSyncTransDuration(kKfm.m_fOtherDuration);
		NiKFMTool::KFM_RC eResult = NiKFMTool::KFM_SUCCESS;
		auto pfnCheck = [&](NiKFMTool::KFM_RC eNew)
		{
			if (eResult == NiKFMTool::KFM_SUCCESS)
				eResult = eNew;
		};
		for (const SKfmSequence& kSequence : kKfm.m_kSequences)
			pfnCheck(spTool->AddSequence(kSequence.m_uiId, Fixed(kSequence.m_kFile), Fixed(kSequence.m_kName)));
		for (const SKfmSequence& kSequence : kKfm.m_kSequences)
			for (const SKfmTransition& kTransition : kSequence.m_kTransitions)
			{
				pfnCheck(spTool->AddTransition(kSequence.m_uiId, kTransition.m_uiTo, (NiKFMTool::TransitionType)kTransition.m_iType, kTransition.m_fDuration));
				NiKFMTool::Transition* pkTransition = spTool->GetTransition(kSequence.m_uiId, kTransition.m_uiTo);
				if (!pkTransition)
					continue;
				for (const auto& [kStart, kTarget] : kTransition.m_kBlends)
					pkTransition->GetBlendPairs().Add(NiNew NiKFMTool::Transition::BlendPair(Fixed(kStart), Fixed(kTarget)));
				for (const auto& [uiId, fDuration] : kTransition.m_kChain)
					pkTransition->GetChainInfo().Add(NiKFMTool::Transition::ChainInfo(uiId, fDuration));
			}
		for (const SKfmGroup& kGroup : kKfm.m_kGroups)
		{
			pfnCheck(spTool->AddSequenceGroup(kGroup.m_uiId, Fixed(kGroup.m_kName)));
			for (const SKfmMember& kMember : kGroup.m_kMembers)
				if (NiKFMTool::SequenceGroup* pkGroup = spTool->GetSequenceGroup(kGroup.m_uiId))
					pkGroup->GetSequenceInfo().Add(NiKFMTool::SequenceGroup::SequenceInfo(kMember.m_uiId, kMember.m_iPriority, kMember.m_fWeight,
						kMember.m_fEaseIn, kMember.m_fEaseOut, kMember.m_uiSynchronize, kMember.m_bAdditive));
		}
		if (eResult == NiKFMTool::KFM_SUCCESS)
			eResult = spTool->SaveFile(kTemporary.c_str());
		if (eResult != NiKFMTool::KFM_SUCCESS)
			kError = NiKFMTool::LookupReturnCode(eResult);
		bWritten = eResult == NiKFMTool::KFM_SUCCESS;
	}, kError))
		bWritten = false;
	// Read back before it takes the place of the old one.
	SKfm kBack;
	std::vector<std::string> kMissing;
	if (bWritten && (!LoadKfm(kTemporary, kBack, kMissing, kError) || !(kBack == kKfm)))
	{
		if (kError.empty())
			kError = Tr("Le fichier relu ne correspond pas à ce qui a été écrit.");
		bWritten = false;
	}
	if (bWritten)
		bWritten = PutInPlace(kTemporary, kPath, kError, kBackup);
	if (!bWritten)
		DeleteFileA(kTemporary.c_str());
	return bWritten;
}
