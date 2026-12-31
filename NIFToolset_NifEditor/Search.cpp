#include "Search.h"
#include "Lang.h"
#include "MaterialCopy.h"
#include "Messages.h"
#include <NiProperty.h>
#include <algorithm>
#include <imgui.h>
#include <imgui_internal.h>
#include <imgui_stdlib.h>

namespace
{
	bool Contains(const std::string& kText, const std::string& kPart)
	{
		return std::search(kText.begin(), kText.end(), kPart.begin(), kPart.end(),
			[](char a, char b) { return tolower((unsigned char)a) == tolower((unsigned char)b); }) != kText.end();
	}

	void ClassCombo(const char* pcName, const std::vector<std::string>& kClasses, std::string& kClass)
	{
		if (!ImGui::BeginCombo(pcName, kClass.empty() ? Tr("Choisir...") : kClass.c_str(), ImGuiComboFlags_HeightLarge))
			return;
		for (const std::string& k : kClasses)
			if (ImGui::Selectable(k.c_str(), k == kClass))
				kClass = k;
		ImGui::EndCombo();
	}
}

void CSearch::Filter()
{
	const std::string kKey = std::to_string(m_iKind) + m_kText;
	if (kKey == m_kFiltered)
		return;
	m_kFiltered = kKey;
	m_kFound.clear();
	if (m_kText.empty())
		return;
	const std::vector<SIndexed>& kFiles = m_kIndex.GetFiles();
	for (size_t ui = 0; ui < kFiles.size(); ++ui)
	{
		SFound kFound{ui, {}, -1, true};
		const auto Look = [&](const std::vector<std::string>& kTexts)
		{
			for (const std::string& k : kTexts)
				if (Contains(k, m_kText) && ++kFound.m_iMore == 0)
					kFound.m_kFirst = k;
		};
		if (m_iKind == KIND_ALL || m_iKind == KIND_TEXTURE)
			Look(kFiles[ui].m_kTextures);
		if (m_iKind == KIND_ALL || m_iKind == KIND_TYPE)
			Look(kFiles[ui].m_kTypes);
		if (m_iKind == KIND_ALL || m_iKind == KIND_OTHER)
			Look(kFiles[ui].m_kOthers);
		if (kFound.m_iMore >= 0)
			m_kFound.push_back(std::move(kFound));
	}
}

std::string CSearch::Draw(HWND hWnd, const CSettings& kSettings, const CNifDocument& kDocument, int iSelected)
{
	std::string kResult;
	// In the layouts from before this window, it goes with the tree.
	if (const ImGuiWindow* pkTree = ImGui::FindWindowByName("###Blocs"); pkTree && pkTree->DockId)
		ImGui::SetNextWindowDockID(pkTree->DockId, ImGuiCond_FirstUseEver);
	if (ImGui::Begin(Title("Recherche").c_str(), nullptr, ImGuiWindowFlags_NoFocusOnAppearing))
	{
		if (kSettings.m_kFolder.empty())
			ImGui::TextWrapped("%s", Tr("Choisis d'abord un dossier dans l'onglet Dossier."));
		else
		{
			ImGui::TextDisabled("%s", kSettings.m_kFolder.c_str());
			ImGui::SetItemTooltip("%s", Tr("Le dossier de l'onglet Dossier"));
			const char* const apcKinds[] = {Tr("Partout"), Tr("Textures"), Tr("Types de blocs"), Tr("Noms et shaders")};
			ImGui::SetNextItemWidth(-FLT_MIN);
			ImGui::Combo("##genre", &m_iKind, apcKinds, IM_ARRAYSIZE(apcKinds));
			bool bAgain = ImGui::Checkbox(Tr("Sous-dossiers"), &m_bUnder);
			const char* const pcSearch = Tr("Chercher");
			ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x - ImGui::CalcTextSize(pcSearch).x - ImGui::GetStyle().FramePadding.x * 2 - ImGui::GetStyle().ItemSpacing.x);
			bool bSearch = ImGui::InputTextWithHint("##texte", Tr("Une texture, un type de bloc, un nom..."), &m_kText, ImGuiInputTextFlags_EnterReturnsTrue);
			ImGui::SameLine();
			// Reads the files again, for they may have changed.
			const bool bButton = ImGui::Button(pcSearch);
			if (m_kFolder != kSettings.m_kFolder && m_kIndex.IsStarted())
				m_kIndex.Stop();
			bAgain &= m_kIndex.IsStarted();
			if (bAgain || bButton || (bSearch && !m_kIndex.IsStarted()))
			{
				m_kFolder = kSettings.m_kFolder;
				m_kFound.clear();
				m_kFiltered.clear();
				m_kIndex.Start(m_kFolder, m_bUnder);
			}
			if (m_kIndex.IsReady())
				DrawList(kResult, kDocument.GetPath());
			else if (m_kIndex.IsStarted())
			{
				const size_t uiFound = m_kIndex.GetFound(), uiDone = m_kIndex.GetDone();
				ImGui::ProgressBar(uiFound ? (float)uiDone / uiFound : 0.0f, ImVec2(-FLT_MIN, 0.0f), (std::to_string(uiDone) + " / " + std::to_string(uiFound)).c_str());
			}
			else
				ImGui::TextWrapped("%s", Tr("Trouve les fichiers qui se servent d'une texture, d'un type de bloc ou d'un shader, puis change-les tous ensemble."));
		}
	}
	ImGui::End();
	DrawBatch(hWnd, kDocument, iSelected);
	return kResult;
}

void CSearch::DrawList(std::string& kResult, const std::string& kOpen)
{
	Filter();
	const std::vector<SIndexed>& kFiles = m_kIndex.GetFiles();
	if (m_kText.empty())
	{
		ImGui::Text(Tr("%zu fichier(s) lu(s). Écris ce que tu cherches."), kFiles.size());
		return;
	}
	size_t uiChecked = 0;
	for (const SFound& k : m_kFound)
		uiChecked += k.m_bChecked;
	bool bAll = uiChecked && uiChecked == m_kFound.size();
	if (ImGui::Checkbox("##tous", &bAll))
		for (SFound& k : m_kFound)
			k.m_bChecked = bAll;
	ImGui::SetItemTooltip("%s", Tr("Coche ou décoche tous les fichiers"));
	ImGui::SameLine();
	ImGui::Text(Tr("%zu sur %zu fichier(s)"), m_kFound.size(), kFiles.size());
	ImGui::BeginDisabled(!uiChecked);
	if (ImGui::Button((std::string(Tr("Modifier")) + " (" + std::to_string(uiChecked) + ")...###modifier").c_str()))
		m_bOpenBatch = true;
	ImGui::EndDisabled();
	if (ImGui::BeginChild("liste"))
	{
		ImGuiListClipper kClipper;
		kClipper.Begin((int)m_kFound.size());
		while (kClipper.Step())
			for (int i = kClipper.DisplayStart; i < kClipper.DisplayEnd; ++i)
			{
				SFound& kFound = m_kFound[i];
				const SIndexed& kFile = kFiles[kFound.m_uiFile];
				ImGui::PushID(i);
				ImGui::Checkbox("##coche", &kFound.m_bChecked);
				ImGui::SameLine();
				if (ImGui::Selectable(kFile.m_kName.c_str(), kFile.m_kPath == kOpen))
					kResult = kFile.m_kPath;
				ImGui::SetItemTooltip("%s\n%s%s", kFile.m_kPath.c_str(), kFound.m_kFirst.c_str(), kFound.m_iMore ? (" + " + std::to_string(kFound.m_iMore)).c_str() : "");
				ImGui::PopID();
			}
	}
	ImGui::EndChild();
}

void CSearch::Launch(const CNifDocument& kDocument, int iSelected, bool bWrite)
{
	m_kBatch.m_kClass = m_kBatch.m_eWork == BATCH_ADD ? m_kAddClass : m_kRemoveClass;
	m_kBatch.m_kClip = nullptr;
	if (m_kBatch.m_eWork == BATCH_ADD && m_bLikeSelected)
	{
		// From the object that has it.
		std::string kError;
		int iLeft = 0;
		const NiProperty* pkProperty = NiDynamicCast(NiProperty, kDocument.GetBlocks()[iSelected].m_pkObject);
		if (!CopyMaterial(kDocument, kDocument.GetBlocks()[iSelected].m_iParent, m_kBatch.m_kClip, iLeft, kError, pkProperty->Type()))
		{
			Messages::Show(NiImGui::LEVEL_ERROR, Tr("Modifier plusieurs fichiers"), kError);
			return;
		}
	}
	std::vector<SBatchFile> kFiles;
	for (const SFound& k : m_kFound)
		if (k.m_bChecked)
		{
			SBatchFile& kFile = kFiles.emplace_back();
			kFile.m_kPath = m_kIndex.GetFiles()[k.m_uiFile].m_kPath;
			kFile.m_kName = m_kIndex.GetFiles()[k.m_uiFile].m_kName;
		}
	m_kRun.Start(m_kBatch, std::move(kFiles), bWrite, kDocument.IsDirty() ? kDocument.GetPath() : "");
}

void CSearch::Tell()
{
	std::string kText = std::to_string(m_kRun.m_iChanges) + (m_kRun.HasWritten() ? Tr(" changement(s) dans ") : Tr(" changement(s) possible(s) dans ")) +
		std::to_string(m_kRun.m_iFiles) + Tr(" fichier(s)");
	if (m_kRun.m_iKept)
		kText += "\n" + std::to_string(m_kRun.m_iKept) + Tr(" gardé(s) : une séquence d'animation s'en sert");
	if (m_kRun.m_iFailed)
		kText += "\n" + std::to_string(m_kRun.m_iFailed) + Tr(" fichier(s) laissé(s) : voir la liste");
	Messages::Notify(m_kRun.m_iFailed ? NiImGui::LEVEL_WARNING : m_kRun.HasWritten() ? NiImGui::LEVEL_SUCCESS : NiImGui::LEVEL_INFO, kText);
	for (const SBatchFile& kFile : m_kRun.GetFiles())
	{
		if (kFile.m_iChanges < 0)
			Messages::Log(NiImGui::LEVEL_WARNING, kFile.m_kPath + " : " + kFile.m_kText);
		if (!kFile.m_kBackup.empty())
			m_kWritten.push_back(kFile.m_kPath);
	}
}

void CSearch::DrawBatch(HWND hWnd, const CNifDocument& kDocument, int iSelected)
{
	const char* const pcTitle = Tr("Modifier plusieurs fichiers");
	if (m_bOpenBatch)
	{
		ImGui::OpenPopup(pcTitle);
		m_kRun.Start({}, {}, false, {});
		m_kProperties = NifRules::GetClasses(SLOT_PROPERTY);
		m_kRemovable.clear();
		for (const ESlot eSlot : BATCH_SLOTS)
			for (const std::string& k : NifRules::GetClasses(eSlot))
				m_kRemovable.push_back(k);
		std::sort(m_kRemovable.begin(), m_kRemovable.end());
		// What was searched is what will change.
		for (const SFound& k : m_kFound)
			if (std::find(m_kRemovable.begin(), m_kRemovable.end(), k.m_kFirst) != m_kRemovable.end())
				m_kRemoveClass = k.m_kFirst;
			else if (const size_t uiDot = k.m_kFirst.rfind('.'); uiDot != std::string::npos && m_iKind != KIND_OTHER)
				m_kBatch.m_kFrom = k.m_kFirst;
	}
	m_bOpenBatch = false;
	const float fUnit = ImGui::GetFontSize();
	const ImVec2 kScreen = ImGui::GetMainViewport()->WorkSize;
	ImGui::SetNextWindowSize(ImVec2((std::min)(fUnit * 46.0f, kScreen.x), (std::min)(fUnit * 32.0f, kScreen.y)), ImGuiCond_Appearing);
	ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
	if (!ImGui::BeginPopupModal(pcTitle, nullptr, ImGuiWindowFlags_NoSavedSettings))
		return;
	if (m_kRun.IsRunning() && m_kRun.Step())
		Tell();
	size_t uiChecked = 0;
	for (const SFound& k : m_kFound)
		uiChecked += k.m_bChecked;

	ImGui::BeginDisabled(m_kRun.IsRunning());
	int iWork = m_kBatch.m_eWork;
	bool bChanged = ImGui::RadioButton(Tr("Remplacer une texture"), &iWork, BATCH_TEXTURE);
	ImGui::SameLine();
	bChanged |= ImGui::RadioButton(Tr("Ajouter une propriété"), &iWork, BATCH_ADD);
	ImGui::SameLine();
	bChanged |= ImGui::RadioButton(Tr("Retirer un type de bloc"), &iWork, BATCH_REMOVE);
	m_kBatch.m_eWork = (EBatch)iWork;
	ImGui::Separator();
	bool bGood = false;
	if (iWork == BATCH_TEXTURE)
	{
		ImGui::SetNextItemWidth(fUnit * 24.0f);
		ImGui::InputText(Tr("Texture à remplacer"), &m_kBatch.m_kFrom);
		ImGui::SetNextItemWidth(fUnit * 24.0f);
		ImGui::InputText(Tr("Nouvelle texture"), &m_kBatch.m_kTo);
		ImGui::TextDisabled("%s", Tr("Le nom entier du fichier, avec son extension. Sans dossier, celui de chaque texture est gardé."));
		bGood = !m_kBatch.m_kFrom.empty() && !m_kBatch.m_kTo.empty() && m_kBatch.m_kFrom != m_kBatch.m_kTo;
	}
	else if (iWork == BATCH_ADD)
	{
		const NiProperty* pkSelected = iSelected >= 0 && iSelected < (int)kDocument.GetBlocks().size() && kDocument.GetBlocks()[iSelected].m_iParent >= 0 ?
			NiDynamicCast(NiProperty, kDocument.GetBlocks()[iSelected].m_pkObject) : nullptr;
		m_bLikeSelected &= pkSelected != nullptr;
		if (m_bLikeSelected)
			m_kAddClass = kDocument.GetBlocks()[iSelected].m_kType;
		ImGui::SetNextItemWidth(fUnit * 20.0f);
		ImGui::BeginDisabled(m_bLikeSelected);
		ClassCombo(Tr("Propriété"), m_kProperties, m_kAddClass);
		ImGui::EndDisabled();
		ImGui::BeginDisabled(!pkSelected);
		ImGui::Checkbox(Tr("La même que le bloc choisi dans le fichier ouvert, avec ses réglages"), &m_bLikeSelected);
		ImGui::EndDisabled();
		if (!pkSelected)
			ImGui::SetItemTooltip("%s", Tr("Choisis d'abord une propriété dans l'onglet Blocs"));
		ImGui::Checkbox(Tr("Remplacer celle des maillages qui en ont déjà une"), &m_kBatch.m_bReplace);
		ImGui::TextDisabled("%s", Tr("Chaque maillage de chaque fichier la reçoit."));
		bGood = !m_kAddClass.empty();
	}
	else
	{
		ImGui::SetNextItemWidth(fUnit * 20.0f);
		ClassCombo(Tr("Type à retirer"), m_kRemovable, m_kRemoveClass);
		ImGui::TextDisabled("%s", Tr("Propriétés, extra data, contrôleurs et collisions. Ce qu'une séquence d'animation joue est gardé."));
		bGood = !m_kRemoveClass.empty();
	}
	ImGui::EndDisabled();

	if (m_kRun.IsRunning())
	{
		if (ImGui::Button(Tr("Arrêter")))
		{
			m_kRun.Stop();
			Tell();
		}
		ImGui::SameLine();
		ImGui::ProgressBar((float)m_kRun.GetDone() / m_kRun.GetFiles().size(), ImVec2(-FLT_MIN, 0.0f),
			(std::to_string(m_kRun.GetDone()) + " / " + std::to_string(m_kRun.GetFiles().size())).c_str());
	}
	else
	{
		ImGui::BeginDisabled(!bGood);
		if (ImGui::Button(Tr("Essayer sans écrire")))
			Launch(kDocument, iSelected, false);
		ImGui::SetItemTooltip("%s", Tr("Montre ce qui changerait, sans toucher aux fichiers"));
		ImGui::SameLine();
		if (ImGui::Button((std::string(Tr("Appliquer à ")) + std::to_string(uiChecked) + Tr(" fichier(s)") + "###appliquer").c_str()))
			Launch(kDocument, iSelected, true);
		ImGui::SetItemTooltip("%s", Tr("Une copie de chaque fichier changé est gardée à côté de lui"));
		ImGui::EndDisabled();
		ImGui::SameLine();
		ImGui::BeginDisabled(m_kRun.GetWritten().empty());
		if (ImGui::Button(Tr("Remettre les fichiers d'avant")))
		{
			int iFailed = 0;
			for (const SBatchFile& kFile : m_kRun.GetWritten())
				m_kWritten.push_back(kFile.m_kPath);
			const int iBack = m_kRun.Restore(iFailed);
			Messages::Notify(iFailed ? NiImGui::LEVEL_WARNING : NiImGui::LEVEL_SUCCESS, std::to_string(iBack) + Tr(" fichier(s) remis comme avant") +
				(iFailed ? "\n" + std::to_string(iFailed) + Tr(" fichier(s) laissé(s) : ils ont changé depuis") : ""));
		}
		ImGui::EndDisabled();
		ImGui::SameLine();
		if (ImGui::Button(Tr("Fermer")))
			ImGui::CloseCurrentPopup();
	}
	if (m_kRun.GetDone() && ImGui::BeginTable("fichiers", 2, ImGuiTableFlags_ScrollY | ImGuiTableFlags_RowBg | ImGuiTableFlags_Resizable | ImGuiTableFlags_BordersInnerV))
	{
		ImGui::TableSetupColumn(Tr("Fichier"), ImGuiTableColumnFlags_WidthStretch, 0.55f);
		ImGui::TableSetupColumn(Tr("Résultat"), ImGuiTableColumnFlags_WidthStretch, 0.45f);
		ImGui::TableSetupScrollFreeze(0, 1);
		ImGui::TableHeadersRow();
		ImGuiListClipper kClipper;
		kClipper.Begin((int)m_kRun.GetDone());
		while (kClipper.Step())
			for (int i = kClipper.DisplayStart; i < kClipper.DisplayEnd; ++i)
			{
				const SBatchFile& kFile = m_kRun.GetFiles()[i];
				ImGui::TableNextRow();
				ImGui::TableNextColumn();
				ImGui::TextUnformatted(kFile.m_kName.c_str());
				ImGui::TableNextColumn();
				if (kFile.m_iChanges < 0)
				{
					ImGui::TextColored(NiImGui::LevelColor(NiImGui::LEVEL_ERROR), "%s", kFile.m_kText.c_str());
					ImGui::SetItemTooltip("%s", kFile.m_kText.c_str());
				}
				else if (kFile.m_iChanges)
					ImGui::TextColored(NiImGui::LevelColor(NiImGui::LEVEL_SUCCESS), Tr("%d changement(s)"), kFile.m_iChanges);
				else
					ImGui::TextDisabled("%s", kFile.m_iKept ? Tr("gardé pour une séquence") : Tr("rien à changer"));
			}
		ImGui::EndTable();
	}
	ImGui::EndPopup();
}
