#include "Editor.h"
#include <NiImGuiRenderer.h>
#include <NiNode.h>
#include <dxsdk-d3dx/d3dx9.h>
#include <imgui.h>
#include <imgui_internal.h>
#include <imgui_stdlib.h>
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <commdlg.h>

namespace
{
	const char* const FILE_TYPES = "Fichiers NIF et KF\0*.nif;*.kf\0Tous les fichiers\0*.*\0";

	std::string FileName(const std::string& kPath)
	{
		return std::filesystem::path(kPath).filename().string();
	}

	std::string AskFile(HWND hWnd, bool bSave, const std::string& kCurrent)
	{
		char acPath[MAX_PATH] = {};
		if (bSave && kCurrent.size() < MAX_PATH)
			strcpy_s(acPath, kCurrent.c_str());
		OPENFILENAMEA kAsk = {sizeof(kAsk)};
		kAsk.hwndOwner = hWnd;
		kAsk.lpstrFilter = FILE_TYPES;
		kAsk.lpstrFile = acPath;
		kAsk.nMaxFile = MAX_PATH;
		kAsk.lpstrDefExt = "nif";
		// Its own question on overwriting is enough: the old file is kept beside.
		kAsk.Flags = OFN_NOCHANGEDIR | OFN_HIDEREADONLY | (bSave ? OFN_OVERWRITEPROMPT : OFN_FILEMUSTEXIST);
		return (bSave ? GetSaveFileNameA(&kAsk) : GetOpenFileNameA(&kAsk)) ? acPath : "";
	}

	bool Contains(const std::string& kText, const std::string& kPart)
	{
		return std::search(kText.begin(), kText.end(), kPart.begin(), kPart.end(),
			[](char a, char b) { return tolower((unsigned char)a) == tolower((unsigned char)b); }) != kText.end();
	}

	ImVec4 TypeColor(NiObject* pkObject)
	{
		if (NiIsKindOf(NiRenderObject, pkObject))
			return ImVec4(0.55f, 0.85f, 0.60f, 1.0f);
		if (NiIsKindOf(NiAVObject, pkObject))
			return ImVec4(0.90f, 0.90f, 0.92f, 1.0f);
		if (NiIsKindOf(NiProperty, pkObject))
			return ImVec4(0.50f, 0.75f, 1.00f, 1.0f);
		if (NiIsKindOf(NiExtraData, pkObject))
			return ImVec4(0.95f, 0.80f, 0.45f, 1.0f);
		if (NiIsKindOf(NiTimeController, pkObject))
			return ImVec4(0.90f, 0.60f, 0.90f, 1.0f);
		return ImVec4(0.62f, 0.65f, 0.70f, 1.0f);
	}
}

bool CEditor::Create(HWND hWnd, unsigned int uiWidth, unsigned int uiHeight, std::string& kError)
{
	m_hWnd = hWnd;
	if (!m_kView.Create(hWnd, uiWidth, uiHeight, kError))
		return false;
	char acExe[MAX_PATH] = {};
	GetModuleFileNameA(nullptr, acExe, MAX_PATH);
	const std::string kLayout = (std::filesystem::path(acExe).parent_path() / "NifEditor-2.ini").string();
	m_bNewLayout = !std::filesystem::exists(kLayout);
	if (!NiImGui::Create(m_kView.GetRenderer(), hWnd, kLayout))
	{
		kError = "Dear ImGui";
		return false;
	}
	return true;
}

void CEditor::Shutdown()
{
	NiImGui::Shutdown(m_kView.GetRenderer());
	m_kGraph.Reset();
	m_kView.Shutdown();
	m_kDocument = CNifDocument();
}

NiObject* CEditor::GetSelected() const
{
	return m_iSelected >= 0 && m_iSelected < (int)m_kDocument.GetBlocks().size() ? m_kDocument.GetBlocks()[m_iSelected].m_pkObject : nullptr;
}

void CEditor::Select(int iBlock)
{
	m_iSelected = iBlock;
	m_bScrollToSelected = true;
	m_bShowAdd = false;
}

bool CEditor::Open(const std::string& kPath)
{
	std::string kError;
	if (!m_kDocument.Open(kPath, kError))
	{
		NiImGui::ShowMessage(NiImGui::LEVEL_ERROR, "Ouverture impossible", FileName(kPath) + "\n\n" + kError);
		return false;
	}
	Select(m_kDocument.GetBlocks().empty() ? -1 : 0);
	m_kGraph.Reset();
	m_kView.Sync(m_kDocument, true);
	if (!m_kView.GetError().empty())
		NiImGui::Notify(NiImGui::LEVEL_WARNING, "La vue 3D n'a pas pu afficher ce fichier : " + m_kView.GetError());
	else if (!m_kView.GetMissingTextures().empty())
		NiImGui::Notify(NiImGui::LEVEL_WARNING, std::to_string(m_kView.GetMissingTextures().size()) + " texture(s) introuvable(s)");
	if (m_kDocument.GetHeader().m_uiVersion == NiStream::GetVersion(20, 3, 2, 3))
		NiImGui::Notify(NiImGui::LEVEL_WARNING, "Format X-Legend 20.3.2.3 : ses données propres à X-Legend ne seraient pas gardées à l'enregistrement.");
	return true;
}

std::string CEditor::Rescue() const
{
	if (!m_kDocument.IsOpen() || !m_kDocument.IsDirty())
		return {};
	const std::string kPath = (m_kDocument.GetPath().empty() ? (std::filesystem::temp_directory_path() / "Nouveau").string() :
		m_kDocument.GetPath()) + ".recupere.nif";
	std::ofstream kFile(kPath, std::ios::binary);
	return kFile.write(m_kDocument.GetBytes()->data(), m_kDocument.GetBytes()->size()) ? kPath : "";
}

void CEditor::AskThen(std::function<void()> pfnNext)
{
	if (!m_kDocument.IsOpen() || !m_kDocument.IsDirty())
	{
		pfnNext();
		return;
	}
	NiImGui::ShowMessage(NiImGui::LEVEL_WARNING, "Changements non enregistrés", "Enregistrer les changements avant de continuer ?",
		{"Enregistrer", "Ne pas enregistrer", "Annuler"}, [this, pfnNext](int iButton)
	{
		if (iButton == 0)
			Save(false, pfnNext);
		else if (iButton == 1)
			pfnNext();
	});
}

void CEditor::AskOpen()
{
	const std::string kPath = AskFile(m_hWnd, false, {});
	if (!kPath.empty())
		Open(kPath);
}

void CEditor::Save(bool bAsk, std::function<void()> pfnNext)
{
	if (!m_kDocument.IsOpen())
		return;
	std::string kPath = m_kDocument.GetPath();
	if (bAsk || kPath.empty())
		kPath = AskFile(m_hWnd, true, kPath);
	if (kPath.empty())
		return;
	const unsigned int uiNewest = NiStream::GetVersion(NIF_MAJOR_VERSION, NIF_MINOR_VERSION, NIF_PATCH_VERSION, NIF_INTERNAL_VERSION);
	const unsigned int uiVersion = m_kDocument.GetHeader().m_uiVersion;
	if (m_kDocument.IsDirty() && uiVersion && uiVersion != uiNewest)
	{
		NiImGui::ShowMessage(NiImGui::LEVEL_WARNING, "Changement de version", "Ce fichier est en version " + m_kDocument.GetHeader().VersionText() +
			". NIFToolset écrit en version " GAMEBRYO_NIF_VERSION_STRING " : l'ancien client du jeu ne pourra plus le lire.\n\n"
			"Le fichier remplacé est gardé à côté.", {"Enregistrer", "Annuler"}, [this, kPath, pfnNext](int iButton)
		{
			if (iButton == 0)
				SaveTo(kPath, pfnNext);
		});
		return;
	}
	SaveTo(kPath, pfnNext);
}

void CEditor::SaveTo(const std::string& kPath, const std::function<void()>& pfnNext)
{
	std::string kError, kBackup;
	if (!m_kDocument.Save(kPath, kError, kBackup))
	{
		NiImGui::ShowMessage(NiImGui::LEVEL_ERROR, "Enregistrement impossible", FileName(kPath) + "\n\n" + kError);
		return;
	}
	NiImGui::Notify(NiImGui::LEVEL_SUCCESS, FileName(kPath) + " enregistré" + (kBackup.empty() ? "" : "\nCopie : " + FileName(kBackup)));
	if (pfnNext)
		pfnNext();
}

bool CEditor::Change(const std::string& kLabel, const std::function<bool(std::string&)>& pfnChange, const std::string& kMerge)
{
	NiObject* pkSelected = GetSelected();
	std::string kError;
	const int iBefore = m_iSelected;
	if (!m_kDocument.Change(kLabel, pfnChange, kError, kMerge))
	{
		m_iSelected = iBefore < (int)m_kDocument.GetBlocks().size() ? iBefore : -1;
		NiImGui::ShowMessage(NiImGui::LEVEL_ERROR, "Changement refusé", kLabel + "\n\n" + (kError.empty() ? "Gamebryo a refusé ce changement." : kError));
		return false;
	}
	m_iSelected = m_kDocument.FindBlock(pkSelected);
	return true;
}

void CEditor::Undo(bool bRedo)
{
	const char* pcLabel = bRedo ? m_kDocument.RedoLabel() : m_kDocument.UndoLabel();
	if (!pcLabel)
		return;
	NiImGui::Notify(NiImGui::LEVEL_INFO, (bRedo ? "Rétabli : " : "Annulé : ") + std::string(pcLabel));
	bRedo ? m_kDocument.Redo() : m_kDocument.Undo();
	if (m_iSelected >= (int)m_kDocument.GetBlocks().size())
		m_iSelected = -1;
	m_bShowAdd = false;
}

void CEditor::RemoveSelected()
{
	NiObject* pkBlock = GetSelected();
	if (!pkBlock)
		return;
	const int iParent = m_kDocument.GetBlocks()[m_iSelected].m_iParent;
	Remove(iParent < 0 ? nullptr : m_kDocument.GetBlocks()[iParent].m_pkObject, pkBlock);
}

void CEditor::Remove(NiObject* pkParent, NiObject* pkBlock)
{
	const SNifBlock kBlock = m_kDocument.GetBlocks()[m_kDocument.FindBlock(pkBlock)];
	const size_t uiBefore = m_kDocument.GetBlocks().size();
	if (!Change("Retirer " + kBlock.m_kType, [=, this](std::string& kError) { return NifRules::Remove(m_kDocument, pkParent, pkBlock, kError); }))
		return;
	Select(m_kDocument.FindBlock(pkParent));
	const size_t uiRemoved = uiBefore - (std::min)(uiBefore, m_kDocument.GetBlocks().size());
	NiImGui::Notify(NiImGui::LEVEL_INFO, uiRemoved ? kBlock.m_kType + " retiré (" + std::to_string(uiRemoved) + " bloc(s) en moins)" :
		kBlock.m_kType + " retiré ici ; un autre bloc s'en sert encore");
}

void CEditor::ShowAdd(ESlot eSlot)
{
	NiObject* pkParent = GetSelected();
	if (!NifRules::HasSlot(pkParent, eSlot))
		return;
	m_eAddSlot = eSlot;
	m_kChoices = NifRules::GetChoices(pkParent, eSlot);
	m_kAddClass.clear();
	m_kAddFilter.clear();
	m_bShowAdd = true;
}

void CEditor::SetTitle()
{
	std::string kTitle = "NIF Editor";
	if (m_kDocument.IsOpen())
		kTitle = (m_kDocument.IsDirty() ? "* " : "") + (m_kDocument.GetPath().empty() ? "Nouveau" : FileName(m_kDocument.GetPath())) + " - " + kTitle;
	if (kTitle != m_kTitle)
		SetWindowTextA(m_hWnd, kTitle.c_str());
	m_kTitle = kTitle;
}

void CEditor::DrawMenu()
{
	if (!ImGui::BeginMainMenuBar())
		return;
	if (ImGui::BeginMenu("Fichier"))
	{
		if (ImGui::MenuItem("Nouveau", "Ctrl+N"))
			AskThen([this] { m_kDocument.New(); Select(0); m_kGraph.Reset(); m_kView.Sync(m_kDocument, true); });
		if (ImGui::MenuItem("Ouvrir...", "Ctrl+O"))
			AskThen([this] { AskOpen(); });
		ImGui::Separator();
		if (ImGui::MenuItem("Enregistrer", "Ctrl+S", false, m_kDocument.IsOpen()))
			Save(false);
		if (ImGui::MenuItem("Enregistrer sous...", "Ctrl+Maj+S", false, m_kDocument.IsOpen()))
			Save(true);
		ImGui::Separator();
		if (ImGui::MenuItem("Quitter", "Alt+F4"))
			Quit();
		ImGui::EndMenu();
	}
	if (ImGui::BeginMenu("Édition"))
	{
		const std::string kUndo = "Annuler" + (m_kDocument.UndoLabel() ? " : " + std::string(m_kDocument.UndoLabel()) : "");
		const std::string kRedo = "Rétablir" + (m_kDocument.RedoLabel() ? " : " + std::string(m_kDocument.RedoLabel()) : "");
		if (ImGui::MenuItem((kUndo + "###annuler").c_str(), "Ctrl+Z", false, m_kDocument.UndoLabel() != nullptr))
			Undo(false);
		if (ImGui::MenuItem((kRedo + "###retablir").c_str(), "Ctrl+Y", false, m_kDocument.RedoLabel() != nullptr))
			Undo(true);
		ImGui::Separator();
		if (ImGui::BeginMenu("Ajouter au bloc choisi", GetSelected() != nullptr))
		{
			for (int i = 0; i < SLOT_COUNT; ++i)
				if (NifRules::HasSlot(GetSelected(), (ESlot)i) && ImGui::MenuItem((SlotName((ESlot)i) + std::string("...")).c_str()))
					ShowAdd((ESlot)i);
			ImGui::EndMenu();
		}
		if (ImGui::MenuItem("Retirer le bloc choisi", "Suppr", false, GetSelected() != nullptr))
			RemoveSelected();
		ImGui::EndMenu();
	}
	if (ImGui::BeginMenu("Affichage"))
	{
		if (ImGui::MenuItem("Centrer sur le bloc choisi", "F", false, GetSelected() != nullptr))
			m_kView.Focus(m_iSelected);
		if (ImGui::MenuItem("Centrer sur le modèle", "Origine", false, m_kDocument.IsOpen()))
			m_kView.Focus(-1);
		ImGui::Separator();
		if (ImGui::MenuItem("Replacer les fenêtres"))
			m_bNewLayout = true;
		ImGui::EndMenu();
	}
	ImGui::EndMainMenuBar();
}

void CEditor::DrawBlock(unsigned int uiBlock)
{
	const SNifBlock& kBlock = m_kDocument.GetBlocks()[uiBlock];
	ImGui::PushID((int)uiBlock);
	ImGuiTreeNodeFlags uiFlags = ImGuiTreeNodeFlags_OpenOnArrow | ImGuiTreeNodeFlags_OpenOnDoubleClick | ImGuiTreeNodeFlags_SpanAvailWidth;
	if (kBlock.m_kChildren.empty())
		uiFlags |= ImGuiTreeNodeFlags_Leaf;
	if ((int)uiBlock == m_iSelected)
		uiFlags |= ImGuiTreeNodeFlags_Selected;
	if (kBlock.m_iParent < 0)
		uiFlags |= ImGuiTreeNodeFlags_DefaultOpen;
	if (m_bScrollToSelected && m_iSelected >= 0)
		for (int i = m_kDocument.GetBlocks()[m_iSelected].m_iParent; i >= 0; i = m_kDocument.GetBlocks()[i].m_iParent)
			if (i == (int)uiBlock)
				ImGui::SetNextItemOpen(true);
	ImGui::PushStyleColor(ImGuiCol_Text, TypeColor(kBlock.m_pkObject));
	const bool bOpen = ImGui::TreeNodeEx("##bloc", uiFlags, "%u  %s", uiBlock, kBlock.m_kType.c_str());
	ImGui::PopStyleColor();
	if (ImGui::IsItemClicked() && !ImGui::IsItemToggledOpen())
	{
		m_iSelected = (int)uiBlock;
		m_bShowAdd = false;
	}
	if (m_bScrollToSelected && (int)uiBlock == m_iSelected)
		ImGui::SetScrollHereY();
	if (ImGui::BeginPopupContextItem())
	{
		m_iSelected = (int)uiBlock;
		for (int i = 0; i < SLOT_COUNT; ++i)
			if (NifRules::HasSlot(kBlock.m_pkObject, (ESlot)i) && ImGui::MenuItem(("Ajouter : " + std::string(SlotName((ESlot)i))).c_str()))
				ShowAdd((ESlot)i);
		ImGui::Separator();
		if (ImGui::MenuItem("Centrer la vue", "F"))
			m_kView.Focus(m_iSelected);
		const bool bRemove = ImGui::MenuItem("Retirer", "Suppr");
		ImGui::EndPopup();
		if (bRemove)
		{
			// The blocks have changed: the rest of the tree waits for the next frame.
			if (bOpen)
				ImGui::TreePop();
			ImGui::PopID();
			RemoveSelected();
			return;
		}
	}
	if (!kBlock.m_kName.empty())
	{
		ImGui::SameLine();
		ImGui::TextDisabled("%s", kBlock.m_kName.c_str());
	}
	if (bOpen)
	{
		const unsigned int uiRevision = m_kDocument.GetRevision();
		for (size_t ui = 0; uiRevision == m_kDocument.GetRevision() && ui < m_kDocument.GetBlocks()[uiBlock].m_kChildren.size(); ++ui)
			DrawBlock(m_kDocument.GetBlocks()[uiBlock].m_kChildren[ui]);
		ImGui::TreePop();
	}
	ImGui::PopID();
}

void CEditor::DrawTree()
{
	if (ImGui::Begin("Blocs"))
	{
		ImGui::SetNextItemWidth(-FLT_MIN);
		ImGui::InputTextWithHint("##filtre", "Chercher un type, un nom ou un numéro", &m_kFilter);
		ImGui::BeginChild("arbre");
		const unsigned int uiRevision = m_kDocument.GetRevision();
		if (!m_kDocument.IsOpen())
			ImGui::TextWrapped("Ouvre un fichier .nif ou .kf, ou dépose-le dans la fenêtre.");
		else if (m_kFilter.empty())
		{
			for (unsigned int ui = 0; uiRevision == m_kDocument.GetRevision() && ui < m_kDocument.GetBlocks().size(); ++ui)
				if (m_kDocument.GetBlocks()[ui].m_iParent < 0)
					DrawBlock(ui);
		}
		else
			for (unsigned int ui = 0; ui < m_kDocument.GetBlocks().size(); ++ui)
			{
				const SNifBlock& kBlock = m_kDocument.GetBlocks()[ui];
				if (!Contains(kBlock.m_kType, m_kFilter) && !Contains(kBlock.m_kName, m_kFilter) && std::to_string(ui) != m_kFilter)
					continue;
				ImGui::PushStyleColor(ImGuiCol_Text, TypeColor(kBlock.m_pkObject));
				if (ImGui::Selectable((std::to_string(ui) + "  " + kBlock.m_kType + "  " + kBlock.m_kName).c_str(), (int)ui == m_iSelected))
					m_iSelected = (int)ui;
				ImGui::PopStyleColor();
			}
		m_bScrollToSelected = false;
		ImGui::EndChild();
	}
	ImGui::End();
}

void CEditor::DrawPanel()
{
	std::optional<SPropertyChange> kChange;
	if (ImGui::Begin("Propriétés"))
	{
		if (NiObject* pkObject = GetSelected())
		{
			const SNifBlock& kBlock = m_kDocument.GetBlocks()[m_iSelected];
			ImGui::TextColored(TypeColor(pkObject), "%s", kBlock.m_kType.c_str());
			ImGui::SameLine();
			ImGui::TextDisabled("bloc %d, %u octets", m_iSelected, kBlock.m_uiSize);
			bool bAny = false;
			for (int i = 0; i < SLOT_COUNT; ++i)
				bAny |= NifRules::HasSlot(pkObject, (ESlot)i);
			if (bAny && ImGui::Button("Ajouter un bloc..."))
				ImGui::OpenPopup("ajouter");
			if (ImGui::BeginPopup("ajouter"))
			{
				for (int i = 0; i < SLOT_COUNT; ++i)
					if (NifRules::HasSlot(pkObject, (ESlot)i) && ImGui::MenuItem(SlotName((ESlot)i)))
						ShowAdd((ESlot)i);
				ImGui::EndPopup();
			}
			kChange = DrawProperties(pkObject);
			if (!kBlock.m_kLinks.empty() && ImGui::CollapsingHeader("Liens"))
				for (size_t ui = 0; ui < kBlock.m_kLinks.size(); ++ui)
				{
					const unsigned int uiLink = kBlock.m_kLinks[ui];
					if (uiLink >= m_kDocument.GetBlocks().size())
						continue;
					const SNifBlock& kOther = m_kDocument.GetBlocks()[uiLink];
					ImGui::PushID((int)ui);
					if (ImGui::Selectable((std::to_string(uiLink) + "  " + kOther.m_kType + "  " + kOther.m_kName).c_str()))
						Select((int)uiLink);
					ImGui::PopID();
				}
		}
		else
			ImGui::TextDisabled("Aucun bloc choisi.");
	}
	ImGui::End();
	if (kChange)
		Change(kChange->m_kLabel, [&](std::string&) { kChange->m_pfnApply(); return true; }, kChange->m_kMerge);
}

void CEditor::DrawGraph()
{
	std::optional<SGraphAction> kAction;
	if (ImGui::Begin("Nodes") && m_kDocument.IsOpen())
		kAction = m_kGraph.Draw(m_kDocument, m_iSelected);
	ImGui::End();
	if (!kAction)
		return;
	switch (kAction->m_eKind)
	{
	case SGraphAction::SELECT:
		Select(m_kDocument.FindBlock(kAction->m_pkBlock));
		break;
	case SGraphAction::ADD:
		Select(m_kDocument.FindBlock(kAction->m_pkParent));
		ShowAdd(kAction->m_eSlot);
		break;
	case SGraphAction::LINK:
		if (Change(std::string("Relier ") + kAction->m_pkBlock->GetRTTI()->GetName(), [&](std::string& kError)
			{ return NifRules::Link(kAction->m_pkParent, kAction->m_eSlot, kAction->m_pkBlock, kError); }))
			NiImGui::Notify(NiImGui::LEVEL_SUCCESS, "Blocs reliés");
		break;
	case SGraphAction::REMOVE:
		Remove(kAction->m_pkParent, kAction->m_pkBlock);
		break;
	}
}

void CEditor::DrawAdd()
{
	if (!m_bShowAdd)
		return;
	const float fUnit = ImGui::GetFontSize();
	ImGui::SetNextWindowSize(ImVec2(fUnit * 42, fUnit * 28), ImGuiCond_FirstUseEver);
	ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_FirstUseEver, ImVec2(0.5f, 0.5f));
	bool bAdd = false;
	NiObject* pkParent = GetSelected();
	if (ImGui::Begin("Ajouter un bloc", &m_bShowAdd, ImGuiWindowFlags_NoDocking) && pkParent)
	{
		ImGui::Text("%s pour le bloc %d, %s", SlotName(m_eAddSlot), m_iSelected, pkParent->GetRTTI()->GetName());
		ImGui::SetNextItemWidth(-FLT_MIN);
		ImGui::InputTextWithHint("##filtre", "Chercher un type", &m_kAddFilter);
		if (ImGui::BeginTable("types", 2, ImGuiTableFlags_ScrollY | ImGuiTableFlags_RowBg | ImGuiTableFlags_Resizable,
			ImVec2(0, -ImGui::GetFrameHeightWithSpacing() * 1.3f)))
		{
			ImGui::TableSetupColumn("Type", ImGuiTableColumnFlags_WidthStretch, 0.4f);
			ImGui::TableSetupColumn("Compatibilité", ImGuiTableColumnFlags_WidthStretch, 0.6f);
			ImGui::TableSetupScrollFreeze(0, 1);
			ImGui::TableHeadersRow();
			for (const SChoice& kChoice : m_kChoices)
			{
				if (!Contains(kChoice.m_kClass, m_kAddFilter))
					continue;
				ImGui::TableNextRow();
				ImGui::TableNextColumn();
				const bool bRefused = kChoice.m_eVerdict == VERDICT_REFUSED;
				ImGui::BeginDisabled(bRefused);
				if (ImGui::Selectable(kChoice.m_kClass.c_str(), m_kAddClass == kChoice.m_kClass,
					ImGuiSelectableFlags_SpanAllColumns | ImGuiSelectableFlags_AllowDoubleClick))
				{
					m_kAddClass = kChoice.m_kClass;
					bAdd = ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left);
				}
				ImGui::EndDisabled();
				ImGui::TableNextColumn();
				ImGui::PushStyleColor(ImGuiCol_Text, NiImGui::LevelColor(bRefused ? NiImGui::LEVEL_ERROR :
					kChoice.m_eVerdict == VERDICT_WARNING ? NiImGui::LEVEL_WARNING : NiImGui::LEVEL_SUCCESS));
				ImGui::TextWrapped("%s", kChoice.m_eVerdict == VERDICT_GOOD ? "Compatible" : kChoice.m_kReason.c_str());
				ImGui::PopStyleColor();
			}
			ImGui::EndTable();
		}
		ImGui::BeginDisabled(m_kAddClass.empty());
		bAdd |= ImGui::Button("Ajouter");
		ImGui::EndDisabled();
		ImGui::SameLine();
		if (ImGui::Button("Fermer"))
			m_bShowAdd = false;
	}
	ImGui::End();
	if (!bAdd || !pkParent)
		return;
	NiObject* pkNew = nullptr;
	const std::string kClass = m_kAddClass;
	if (Change("Ajouter " + kClass, [&](std::string& kError)
	{
		pkNew = NifRules::Add(pkParent, m_eAddSlot, kClass, kError);
		return pkNew != nullptr;
	}))
	{
		NiImGui::Notify(NiImGui::LEVEL_SUCCESS, kClass + " ajouté");
		Select(m_kDocument.FindBlock(pkNew));
	}
	m_bShowAdd = false;
}

void CEditor::DrawViewOptions()
{
	if (ImGui::Begin("Vue"))
	{
		if (ImGui::Button(m_kView.m_bPlaying ? "Pause" : "Lecture"))
			m_kView.m_bPlaying = !m_kView.m_bPlaying;
		ImGui::SameLine();
		if (ImGui::Button("Début"))
			m_kView.m_fTime = 0.0f;
		ImGui::SameLine();
		ImGui::SetNextItemWidth(ImGui::GetFontSize() * 12);
		ImGui::SliderFloat("Temps", &m_kView.m_fTime, 0.0f, (std::max)(1.0f, (std::max)(m_kView.GetEndTime(), m_kView.m_fTime)), "%.2f s");
		ImGui::Checkbox("Grille", &m_kView.m_bGrid);
		ImGui::SameLine();
		ImGui::Checkbox("Nodes et os", &m_kView.m_bBones);
		ImGui::SameLine();
		bool bAgain = ImGui::Checkbox("Fil de fer", &m_kView.m_bWireframe);
		ImGui::SameLine();
		bAgain |= ImGui::Checkbox("Objets cachés", &m_kView.m_bHidden);
		ImGui::SameLine();
		ImGui::ColorEdit3("Fond", &m_kView.m_kBackground.x, ImGuiColorEditFlags_NoInputs);
		if (bAgain)
			m_kView.Reload();
		if (!m_kView.GetError().empty())
			ImGui::TextColored(NiImGui::LevelColor(NiImGui::LEVEL_ERROR), "%s", m_kView.GetError().c_str());
		if (!m_kView.GetMissingTextures().empty() && ImGui::TreeNode("Textures introuvables"))
		{
			for (const std::string& kName : m_kView.GetMissingTextures())
				ImGui::BulletText("%s", kName.c_str());
			ImGui::TreePop();
		}
	}
	ImGui::End();
}

void CEditor::DrawStatus()
{
	if (ImGui::BeginViewportSideBar("##etat", ImGui::GetMainViewport(), ImGuiDir_Down, ImGui::GetFrameHeight(),
		ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_MenuBar) && ImGui::BeginMenuBar())
	{
		if (m_kDocument.IsOpen())
			ImGui::Text("%s   |   version %s   |   %zu blocs   |   %.1f Ko   |   %.0f images/s",
				m_kDocument.GetPath().empty() ? "Nouveau fichier" : m_kDocument.GetPath().c_str(),
				m_kDocument.GetHeader().m_uiVersion ? m_kDocument.GetHeader().VersionText().c_str() : "-", m_kDocument.GetBlocks().size(),
				m_kDocument.GetBytes()->size() / 1024.0, ImGui::GetIO().Framerate);
		ImGui::EndMenuBar();
	}
	ImGui::End();
}

void CEditor::HandleView(const ImVec4& kArea)
{
	const ImGuiIO& kIO = ImGui::GetIO();
	if (kIO.WantCaptureMouse || kIO.MousePos.x < kArea.x || kArea.z <= kIO.MousePos.x || kIO.MousePos.y < kArea.y || kArea.w <= kIO.MousePos.y)
		return;
	if (kIO.MouseWheel != 0.0f)
		m_kView.Zoom(kIO.MouseWheel);
	if (ImGui::IsMouseDragging(ImGuiMouseButton_Middle, 0.0f) || (kIO.KeyShift && ImGui::IsMouseDragging(ImGuiMouseButton_Left)))
		m_kView.Pan(kIO.MouseDelta.x, kIO.MouseDelta.y);
	else if (ImGui::IsMouseDragging(ImGuiMouseButton_Left) || ImGui::IsMouseDragging(ImGuiMouseButton_Right))
		m_kView.Orbit(kIO.MouseDelta.x, kIO.MouseDelta.y);
	else if (ImGui::IsMouseReleased(ImGuiMouseButton_Left) && kIO.MouseDownDurationPrev[0] < 0.4f &&
		kIO.MouseDragMaxDistanceSqr[0] < kIO.MouseDragThreshold * kIO.MouseDragThreshold)
	{
		const int iBlock = m_kView.Pick(kIO.MousePos.x, kIO.MousePos.y);
		if (iBlock >= 0)
			Select(iBlock);
	}
}

void CEditor::HandleKeys()
{
	if (NiImGui::IsMessageShown() || ImGui::GetIO().WantTextInput)
		return;
	const bool bCtrl = ImGui::GetIO().KeyCtrl, bShift = ImGui::GetIO().KeyShift;
	if (bCtrl && ImGui::IsKeyPressed(ImGuiKey_S, false))
		Save(bShift);
	else if (bCtrl && ImGui::IsKeyPressed(ImGuiKey_O, false))
		AskThen([this] { AskOpen(); });
	else if (bCtrl && ImGui::IsKeyPressed(ImGuiKey_N, false))
		AskThen([this] { m_kDocument.New(); Select(0); m_kGraph.Reset(); m_kView.Sync(m_kDocument, true); });
	else if (bCtrl && (ImGui::IsKeyPressed(ImGuiKey_Y) || (bShift && ImGui::IsKeyPressed(ImGuiKey_Z))))
		Undo(true);
	else if (bCtrl && ImGui::IsKeyPressed(ImGuiKey_Z))
		Undo(false);
	else if (!bCtrl && ImGui::IsKeyPressed(ImGuiKey_Delete, false))
	{
		if (const std::optional<SGraphAction> kCut = m_kGraph.TakeSelectedLink(m_kDocument))
			Remove(kCut->m_pkParent, kCut->m_pkBlock);
		else
			RemoveSelected();
	}
	else if (!bCtrl && ImGui::IsKeyPressed(ImGuiKey_F, false))
		m_kView.Focus(m_iSelected);
	else if (!bCtrl && ImGui::IsKeyPressed(ImGuiKey_Home, false))
		m_kView.Focus(-1);
}

void CEditor::Frame(float fSeconds)
{
	SetTitle();
	m_kView.Sync(m_kDocument, false);
	m_kView.Advance(fSeconds);
	NiDX9Renderer* pkRenderer = m_kView.GetRenderer();
	if (!pkRenderer->BeginFrame())
		return;
	pkRenderer->BeginUsingDefaultRenderTargetGroup(NiRenderer::CLEAR_ALL);
	NiImGui::BeginFrame();
	DrawMenu();
	DrawStatus();

	const ImGuiID uiDock = ImGui::DockSpaceOverViewport(0, nullptr, ImGuiDockNodeFlags_PassthruCentralNode);
	if (m_bNewLayout)
	{
		m_bNewLayout = false;
		ImGui::DockBuilderRemoveNodeChildNodes(uiDock);
		ImGuiID uiCenter = uiDock;
		const ImGuiID uiLeft = ImGui::DockBuilderSplitNode(uiCenter, ImGuiDir_Left, 0.24f, nullptr, &uiCenter);
		const ImGuiID uiRight = ImGui::DockBuilderSplitNode(uiCenter, ImGuiDir_Right, 0.34f, nullptr, &uiCenter);
		const ImGuiID uiDown = ImGui::DockBuilderSplitNode(uiCenter, ImGuiDir_Down, 0.42f, nullptr, &uiCenter);
		ImGui::DockBuilderDockWindow("Blocs", uiLeft);
		ImGui::DockBuilderDockWindow("Propriétés", uiRight);
		ImGui::DockBuilderDockWindow("Nodes", uiDown);
		ImGui::DockBuilderDockWindow("Vue", uiDown);
		ImGui::DockBuilderFinish(uiDock);
		m_iFramesToFocus = 3;
	}
	ImVec4 kArea(0, 0, ImGui::GetIO().DisplaySize.x, ImGui::GetIO().DisplaySize.y);
	if (const ImGuiDockNode* pkCenter = ImGui::DockBuilderGetCentralNode(uiDock))
		kArea = ImVec4(pkCenter->Pos.x, pkCenter->Pos.y, pkCenter->Pos.x + pkCenter->Size.x, pkCenter->Pos.y + pkCenter->Size.y);

	m_kView.Draw(kArea);
	m_kView.DrawOverlay(ImGui::GetBackgroundDrawList(), m_iSelected);
	DrawTree();
	DrawPanel();
	DrawViewOptions();
	DrawGraph();
	DrawAdd();
	if (m_iFramesToFocus > 0 && --m_iFramesToFocus == 0)
		ImGui::SetWindowFocus("Nodes");
	HandleView(kArea);
	HandleKeys();
	NiImGui::EndFrame();
	pkRenderer->EndUsingRenderTargetGroup();
	pkRenderer->EndFrame();
	if (!m_kCapture.empty())
	{
		IDirect3DSurface9* pkSurface = nullptr;
		if (SUCCEEDED(pkRenderer->GetD3DDevice()->GetBackBuffer(0, 0, D3DBACKBUFFER_TYPE_MONO, &pkSurface)))
		{
			D3DXSaveSurfaceToFileA(m_kCapture.c_str(), D3DXIFF_PNG, pkSurface, nullptr, nullptr);
			pkSurface->Release();
		}
		m_kCapture.clear();
	}
	pkRenderer->DisplayFrame();
}
