#include "Animations.h"
#include "Lang.h"
#include "Dialogs.h"
#include "Messages.h"
#include <NiKFMTool.h>
#include <NiSequenceData.h>
#include <algorithm>
#include <filesystem>
#include <imgui.h>
#include <imgui_stdlib.h>

namespace
{
	const char* const KF_TYPES = "Animations KF|*.kf|Tous les fichiers|*.*";

	bool TransitionType(const char* pcLabel, int& iType, int iMost)
	{
		bool bEdited = false;
		if (ImGui::BeginCombo(pcLabel, KfmTransitionName(iType)))
		{
			for (int i = 0; i < iMost; ++i)
				if (ImGui::Selectable(KfmTransitionName(i), i == iType) && i != iType)
				{
					iType = i;
					bEdited = true;
				}
			ImGui::EndCombo();
		}
		return bEdited;
	}
}

void CAnimations::Reset()
{
	*this = CAnimations();
}

bool CAnimations::Open(const std::string& kPath, std::string& kError)
{
	CAnimations kNew;
	std::vector<std::string> kMissing;
	if (!LoadKfm(kPath, kNew.m_kKfm, kMissing, kError))
		return false;
	kNew.m_kPath = kPath;
	kNew.m_kSaved = kNew.m_kKfm;
	*this = std::move(kNew);
	if (!kMissing.empty())
		Messages::Notify(NiImGui::LEVEL_WARNING, std::to_string(kMissing.size()) + Tr(" séquence(s) sans fichier .kf, par exemple ") + kMissing[0]);
	return true;
}

bool CAnimations::Save(std::string& kError, std::string& kBackup)
{
	kBackup.clear();
	if (!IsDirty())
		return true;
	if (!SaveKfm(m_kPath, m_kKfm, kError, kBackup))
		return false;
	m_kSaved = m_kKfm;
	return true;
}

void CAnimations::Undo(bool bRedo)
{
	std::deque<SKfm>& kFrom = bRedo ? m_kRedo : m_kUndo;
	std::deque<SKfm>& kTo = bRedo ? m_kUndo : m_kRedo;
	if (kFrom.empty())
		return;
	kTo.push_back(m_kKfm);
	m_kKfm = kFrom.back();
	kFrom.pop_back();
	m_iPlaying = -1;
	if (m_iSelected >= (int)m_kKfm.m_kSequences.size())
		m_iSelected = -1;
}

const CAnimations::SFile& CAnimations::GetFile(const std::string& kPath)
{
	const auto kFound = m_kFiles.find(kPath);
	if (kFound != m_kFiles.end())
		return kFound->second;
	SFile& kFile = m_kFiles[kPath];
	std::vector<char> kData;
	if (ReadBytes(kPath, kData))
	{
		kFile.m_kNames = ReadSequenceNames(kPath);
		kFile.m_kBytes = std::make_shared<const std::vector<char>>(std::move(kData));
	}
	return kFile;
}

void CAnimations::Play(CNifView& kView, const SKfmSequence& kSequence)
{
	const SFile& kFile = GetFile(KfmPath(m_kPath, kSequence.m_kFile));
	const auto kFound = std::find(kFile.m_kNames.begin(), kFile.m_kNames.end(), kSequence.m_kName);
	if (!kFile.m_kBytes || kFound == kFile.m_kNames.end())
	{
		Messages::Notify(NiImGui::LEVEL_ERROR, !kFile.m_kBytes ? Tr("Fichier introuvable : ") + kSequence.m_kFile :
			Tr("« ") + kSequence.m_kName + Tr(" » n'est pas dans ") + kSequence.m_kFile);
		return;
	}
	kView.Play(kFile.m_kBytes, (int)(kFound - kFile.m_kNames.begin()));
}

void CAnimations::AddFile(const std::string& kPath, SKfm& kKfm)
{
	const SFile& kFile = GetFile(kPath);
	if (kFile.m_kNames.empty())
	{
		Messages::Show(NiImGui::LEVEL_ERROR, Tr("Aucune séquence"), Tr("Ce fichier ne contient pas de séquence d'animation :\n") + kPath);
		return;
	}
	std::error_code kCode;
	std::filesystem::path kRelative = std::filesystem::relative(kPath, std::filesystem::path(m_kPath).parent_path(), kCode);
	const std::string kText = kCode || kRelative.empty() ? kPath : (*kRelative.begin() == ".." || kRelative.is_absolute() ? "" : ".\\") + kRelative.string();
	int iAdded = 0;
	for (const std::string& kName : kFile.m_kNames)
	{
		const bool bThere = std::any_of(kKfm.m_kSequences.begin(), kKfm.m_kSequences.end(), [&](const SKfmSequence& kSequence)
			{ return kSequence.m_kName == kName && KfmPath(m_kPath, kSequence.m_kFile) == KfmPath(m_kPath, kText); });
		if (bThere)
			continue;
		SKfmSequence kSequence;
		kSequence.m_uiId = kKfm.m_kSequences.empty() ? 0 : kKfm.m_kSequences.back().m_uiId + 1;
		kSequence.m_kFile = kText;
		kSequence.m_kName = kName;
		kKfm.m_kSequences.push_back(kSequence);
		m_iSelected = (int)kKfm.m_kSequences.size() - 1;
		++iAdded;
	}
	Messages::Notify(iAdded ? NiImGui::LEVEL_SUCCESS : NiImGui::LEVEL_INFO, iAdded ? std::to_string(iAdded) + Tr(" séquence(s) ajoutée(s)") :
		Tr("Les séquences de ce fichier y sont déjà"));
}

void CAnimations::DrawSequences(HWND hWnd, CNifView& kView, SKfm& kKfm)
{
	ImGui::SetNextItemWidth(ImGui::GetFontSize() * 14);
	ImGui::InputTextWithHint("##filtre", Tr("Chercher une séquence"), &m_kFilter);
	ImGui::SameLine();
	if (ImGui::Button(Tr("Ajouter un .kf...")))
	{
		const std::string kPath = AskFile(hWnd, false, {}, KF_TYPES, "kf");
		if (!kPath.empty())
			AddFile(kPath, kKfm);
	}
	ImGui::SameLine();
	ImGui::BeginDisabled(m_iSelected < 0);
	if (ImGui::Button(Tr("Retirer")) && m_iSelected < (int)kKfm.m_kSequences.size())
	{
		// The others do not go to it any more.
		const unsigned int uiId = kKfm.m_kSequences[m_iSelected].m_uiId;
		kKfm.m_kSequences.erase(kKfm.m_kSequences.begin() + m_iSelected);
		for (SKfmSequence& kSequence : kKfm.m_kSequences)
			std::erase_if(kSequence.m_kTransitions, [&](const SKfmTransition& kTransition)
			{
				return kTransition.m_uiTo == uiId || std::any_of(kTransition.m_kChain.begin(), kTransition.m_kChain.end(),
					[&](const auto& kLink) { return kLink.first == uiId; });
			});
		for (SKfmGroup& kGroup : kKfm.m_kGroups)
			std::erase_if(kGroup.m_kMembers, [&](const SKfmMember& kMember) { return kMember.m_uiId == uiId; });
		m_iSelected = m_iPlaying = -1;
	}
	ImGui::EndDisabled();
	if (!ImGui::BeginTable("sequences", 3, ImGuiTableFlags_ScrollY | ImGuiTableFlags_RowBg | ImGuiTableFlags_Resizable | ImGuiTableFlags_BordersInnerV))
		return;
	ImGui::TableSetupColumn(Tr("Numéro"), ImGuiTableColumnFlags_WidthFixed, ImGui::GetFontSize() * 4);
	ImGui::TableSetupColumn(Tr("Nom"));
	ImGui::TableSetupColumn(Tr("Fichier"));
	ImGui::TableSetupScrollFreeze(0, 1);
	ImGui::TableHeadersRow();
	for (int i = 0; i < (int)kKfm.m_kSequences.size(); ++i)
	{
		const SKfmSequence& kSequence = kKfm.m_kSequences[i];
		if (!m_kFilter.empty() && kSequence.m_kName.find(m_kFilter) == std::string::npos && kSequence.m_kFile.find(m_kFilter) == std::string::npos &&
			std::to_string(kSequence.m_uiId) != m_kFilter)
			continue;
		ImGui::TableNextRow();
		ImGui::TableNextColumn();
		ImGui::PushID(i);
		if (ImGui::Selectable((std::to_string(kSequence.m_uiId) + (i == m_iPlaying ? "  >" : "")).c_str(), i == m_iSelected, ImGuiSelectableFlags_SpanAllColumns))
		{
			m_iSelected = m_iPlaying = i;
			Play(kView, kSequence);
		}
		ImGui::PopID();
		ImGui::TableNextColumn();
		if (kSequence.m_kName.empty())
			ImGui::TextColored(NiImGui::LevelColor(NiImGui::LEVEL_ERROR), Tr("sans nom"));
		else
			ImGui::TextUnformatted(kSequence.m_kName.c_str());
		ImGui::TableNextColumn();
		ImGui::TextUnformatted(kSequence.m_kFile.c_str());
	}
	ImGui::EndTable();
}

void CAnimations::DrawSequence(SKfm& kKfm)
{
	ImGui::PushItemWidth(ImGui::GetContentRegionAvail().x * 0.55f);
	if (ImGui::CollapsingHeader(Tr("Modèle et réglages")))
	{
		ImGui::InputText(Tr("Modèle"), &kKfm.m_kModel);
		ImGui::InputText(Tr("Racine"), &kKfm.m_kRoot);
		TransitionType(Tr("Transition synchro"), kKfm.m_iSyncType, NiKFMTool::TYPE_CHAIN);
		ImGui::DragFloat(Tr("Durée synchro (s)"), &kKfm.m_fSyncDuration, 0.01f, 0.0f, 100.0f);
		TransitionType(Tr("Transition sans synchro"), kKfm.m_iOtherType, NiKFMTool::TYPE_CHAIN);
		ImGui::DragFloat(Tr("Durée sans synchro (s)"), &kKfm.m_fOtherDuration, 0.01f, 0.0f, 100.0f);
		ImGui::TextDisabled(Tr("%zu groupe(s) de séquences"), kKfm.m_kGroups.size());
	}
	if (m_iSelected < 0 || m_iSelected >= (int)kKfm.m_kSequences.size())
	{
		ImGui::PopItemWidth();
		ImGui::TextDisabled(Tr("Choisis une séquence."));
		return;
	}
	SKfmSequence& kSequence = kKfm.m_kSequences[m_iSelected];
	ImGui::SeparatorText(Tr("Séquence"));
	int iId = (int)kSequence.m_uiId;
	if (ImGui::InputInt(Tr("Numéro"), &iId, 1, 10, ImGuiInputTextFlags_EnterReturnsTrue) && iId >= 0 && iId != (int)kSequence.m_uiId)
	{
		const unsigned int uiOld = kSequence.m_uiId, uiNew = (unsigned int)iId;
		if (std::any_of(kKfm.m_kSequences.begin(), kKfm.m_kSequences.end(), [&](const SKfmSequence& k) { return k.m_uiId == uiNew; }))
			Messages::Notify(NiImGui::LEVEL_ERROR, Tr("Le numéro ") + std::to_string(uiNew) + Tr(" est déjà pris"));
		else
		{
			// What pointed to it follows.
			for (SKfmSequence& kOther : kKfm.m_kSequences)
			{
				if (kOther.m_uiId == uiOld)
					kOther.m_uiId = uiNew;
				for (SKfmTransition& kTransition : kOther.m_kTransitions)
				{
					if (kTransition.m_uiTo == uiOld)
						kTransition.m_uiTo = uiNew;
					for (auto& kLink : kTransition.m_kChain)
						if (kLink.first == uiOld)
							kLink.first = uiNew;
				}
				std::sort(kOther.m_kTransitions.begin(), kOther.m_kTransitions.end(),
					[](const SKfmTransition& kA, const SKfmTransition& kB) { return kA.m_uiTo < kB.m_uiTo; });
			}
			for (SKfmGroup& kGroup : kKfm.m_kGroups)
				for (SKfmMember& kMember : kGroup.m_kMembers)
				{
					if (kMember.m_uiId == uiOld)
						kMember.m_uiId = uiNew;
					if (kMember.m_uiSynchronize == uiOld)
						kMember.m_uiSynchronize = uiNew;
				}
			std::sort(kKfm.m_kSequences.begin(), kKfm.m_kSequences.end(), [](const SKfmSequence& kA, const SKfmSequence& kB) { return kA.m_uiId < kB.m_uiId; });
			m_iPlaying = -1;
			for (int i = 0; i < (int)kKfm.m_kSequences.size(); ++i)
				if (kKfm.m_kSequences[i].m_uiId == uiNew)
					m_iSelected = i;
			ImGui::PopItemWidth();
			return;
		}
	}
	ImGui::InputText(Tr("Nom"), &kSequence.m_kName);
	ImGui::InputText(Tr("Fichier"), &kSequence.m_kFile);
	ImGui::PopItemWidth();
	ImGui::SeparatorText(Tr("Transitions"));
	if (ImGui::Button(Tr("Ajouter vers...")))
		ImGui::OpenPopup("vers");
	if (ImGui::BeginPopup("vers"))
	{
		for (const SKfmSequence& kOther : kKfm.m_kSequences)
		{
			const bool bThere = std::any_of(kSequence.m_kTransitions.begin(), kSequence.m_kTransitions.end(),
				[&](const SKfmTransition& kTransition) { return kTransition.m_uiTo == kOther.m_uiId; });
			if (bThere || &kOther == &kSequence)
				continue;
			if (ImGui::MenuItem((std::to_string(kOther.m_uiId) + "  " + kOther.m_kName).c_str()))
			{
				SKfmTransition kTransition;
				kTransition.m_uiTo = kOther.m_uiId;
				kTransition.m_iType = NiKFMTool::TYPE_DEFAULT_NONSYNC;
				kSequence.m_kTransitions.push_back(kTransition);
				std::sort(kSequence.m_kTransitions.begin(), kSequence.m_kTransitions.end(),
					[](const SKfmTransition& kA, const SKfmTransition& kB) { return kA.m_uiTo < kB.m_uiTo; });
				break;
			}
		}
		ImGui::EndPopup();
	}
	if (!ImGui::BeginTable("transitions", 4, ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY | ImGuiTableFlags_BordersInnerV))
		return;
	ImGui::TableSetupColumn(Tr("Vers"), ImGuiTableColumnFlags_WidthStretch, 0.35f);
	ImGui::TableSetupColumn("Type", ImGuiTableColumnFlags_WidthStretch, 0.4f);
	ImGui::TableSetupColumn(Tr("Durée (s)"), ImGuiTableColumnFlags_WidthStretch, 0.25f);
	ImGui::TableSetupColumn("", ImGuiTableColumnFlags_WidthFixed, ImGui::GetFontSize() * 1.8f);
	ImGui::TableSetupScrollFreeze(0, 1);
	ImGui::TableHeadersRow();
	int iRemove = -1;
	for (int i = 0; i < (int)kSequence.m_kTransitions.size(); ++i)
	{
		SKfmTransition& kTransition = kSequence.m_kTransitions[i];
		ImGui::PushID(i);
		ImGui::TableNextRow();
		ImGui::TableNextColumn();
		std::string kName = Tr("introuvable");
		for (const SKfmSequence& kOther : kKfm.m_kSequences)
			if (kOther.m_uiId == kTransition.m_uiTo)
				kName = kOther.m_kName;
		ImGui::Text("%u  %s", kTransition.m_uiTo, kName.c_str());
		ImGui::TableNextColumn();
		ImGui::SetNextItemWidth(-FLT_MIN);
		// A chain has its own list, which is kept but not changed here.
		if (kTransition.m_iType == NiKFMTool::TYPE_CHAIN)
			ImGui::Text(Tr("Chaîne (%zu)"), kTransition.m_kChain.size());
		else
		{
			int iType = kTransition.m_iType;
			if (ImGui::BeginCombo("##type", KfmTransitionName(iType)))
			{
				for (const int iChoice : {(int)NiKFMTool::TYPE_BLEND, (int)NiKFMTool::TYPE_MORPH, (int)NiKFMTool::TYPE_CROSSFADE,
					(int)NiKFMTool::TYPE_DEFAULT_SYNC, (int)NiKFMTool::TYPE_DEFAULT_NONSYNC})
					if (ImGui::Selectable(KfmTransitionName(iChoice), iChoice == iType))
					{
						kTransition.m_iType = iChoice;
						if (iChoice != NiKFMTool::TYPE_BLEND)
							kTransition.m_kBlends.clear();
						if (iChoice >= NiKFMTool::TYPE_DEFAULT_SYNC)
							kTransition.m_fDuration = 0.0f;
					}
				ImGui::EndCombo();
			}
		}
		ImGui::TableNextColumn();
		if (kTransition.m_iType >= NiKFMTool::TYPE_DEFAULT_SYNC)
			ImGui::TextDisabled("%.2f", kTransition.m_iType == NiKFMTool::TYPE_DEFAULT_SYNC ? kKfm.m_fSyncDuration : kKfm.m_fOtherDuration);
		else
		{
			ImGui::SetNextItemWidth(-FLT_MIN);
			ImGui::DragFloat("##duree", &kTransition.m_fDuration, 0.01f, 0.0f, 100.0f, "%.2f");
		}
		ImGui::TableNextColumn();
		if (ImGui::SmallButton("x"))
			iRemove = i;
		ImGui::PopID();
	}
	ImGui::EndTable();
	if (iRemove >= 0)
		kSequence.m_kTransitions.erase(kSequence.m_kTransitions.begin() + iRemove);
}

void CAnimations::DrawFileSequences(const CNifDocument& kDocument, CNifView& kView)
{
	int iSequence = 0;
	for (unsigned int ui = 0; ui < kDocument.GetBlocks().size(); ++ui)
	{
		NiSequenceData* pkSequence = NiDynamicCast(NiSequenceData, kDocument.GetBlocks()[ui].m_pkObject);
		if (!pkSequence)
			continue;
		ImGui::PushID(iSequence);
		if (ImGui::Selectable((std::string(pkSequence->GetName().Exists() ? (const char*)pkSequence->GetName() : "?") + (iSequence == m_iPlaying ? "  >" : "")).c_str(),
			iSequence == m_iPlaying))
		{
			m_iPlaying = iSequence;
			kView.Play(kDocument.GetBytes(), iSequence);
		}
		ImGui::SameLine();
		ImGui::TextDisabled(Tr("%.2f s, %u courbe(s)"), pkSequence->GetDurationDivFreq(), pkSequence->GetNumEvaluators());
		ImGui::PopID();
		++iSequence;
	}
	if (!iSequence)
		ImGui::TextWrapped(Tr("Ouvre un .kfm ou un .kf, ou dépose-le dans la fenêtre."));
}

void CAnimations::Draw(HWND hWnd, const CNifDocument& kDocument, CNifView& kView)
{
	if (!ImGui::Begin(Title("Animations").c_str()))
	{
		m_bFocused = false;
		ImGui::End();
		return;
	}
	m_bFocused = ImGui::IsWindowFocused(ImGuiFocusedFlags_ChildWindows);
	if (kView.IsPlaying())
	{
		if (ImGui::Button(Tr("Arrêter")))
		{
			kView.Stop();
			m_iPlaying = -1;
		}
		ImGui::SameLine();
	}
	if (!IsOpen())
	{
		ImGui::TextDisabled(Tr("Clique une séquence pour la jouer."));
		DrawFileSequences(kDocument, kView);
		ImGui::End();
		return;
	}
	ImGui::Text("%s%s", IsDirty() ? "* " : "", std::filesystem::path(m_kPath).filename().string().c_str());
	ImGui::SameLine();
	ImGui::TextDisabled(Tr("%zu séquences. Clique pour jouer."), m_kKfm.m_kSequences.size());

	SKfm kKfm = m_kKfm;
	if (ImGui::BeginTable("cotes", 2, ImGuiTableFlags_Resizable | ImGuiTableFlags_BordersInnerV, ImGui::GetContentRegionAvail()))
	{
		ImGui::TableNextRow();
		ImGui::TableNextColumn();
		ImGui::BeginChild("liste");
		DrawSequences(hWnd, kView, kKfm);
		ImGui::EndChild();
		ImGui::TableNextColumn();
		ImGui::BeginChild("details");
		DrawSequence(kKfm);
		ImGui::EndChild();
		ImGui::EndTable();
	}
	// One step for Undo while the same widget is held.
	if (!(kKfm == m_kKfm))
	{
		if (!m_bChanging)
		{
			m_kUndo.push_back(m_kKfm);
			m_kRedo.clear();
			if (m_kUndo.size() > 100)
				m_kUndo.pop_front();
		}
		m_bChanging = ImGui::IsAnyItemActive();
		m_kKfm = std::move(kKfm);
	}
	else if (!ImGui::IsAnyItemActive())
		m_bChanging = false;
	ImGui::End();
}
