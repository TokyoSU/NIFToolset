#include "Editor.h"
#include "Lang.h"
#include "Collisions.h"
#include "Dialogs.h"
#include "KfmFile.h"
#include "Messages.h"
#include "NifClipboard.h"
#include "Preview.h"
#include <NiImGuiRenderer.h>
#include <NiNode.h>
#include <dxsdk-d3dx/d3dx9.h>
#include <imgui.h>
#include <imgui_internal.h>
#include <imgui_stdlib.h>
#include <NiMesh.h>
#include <NiMultiTargetTransformController.h>
#include <NiSkinningMeshModifier.h>
#include <NiTransformController.h>
#include <algorithm>
#include <filesystem>
#include <windows.h>
#include <shellapi.h>
#include <map>
#include <fstream>

namespace
{
	const char* const FILE_TYPES = "Modèles et animations|*.nif;*.kf;*.kfm|Tous les fichiers|*.*";

	std::string FileName(const std::string& kPath)
	{
		return std::filesystem::path(kPath).filename().string();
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
	const std::string kLayout = m_kSettings.GetLayoutFile();
	m_bNewLayout = !std::filesystem::exists(kLayout);
	if (!NiImGui::Create(m_kView.GetRenderer(), hWnd, kLayout))
	{
		kError = "Dear ImGui";
		return false;
	}
	Preview::Start(&m_kDocument, &m_kView);
	char acWindows[MAX_PATH] = {};
	GetWindowsDirectoryA(acWindows, MAX_PATH);
	const std::string kIcons = std::string(acWindows) + "\\Fonts\\segmdl2.ttf";
	if (std::filesystem::is_regular_file(kIcons))
		m_pkIcons = ImGui::GetIO().Fonts->AddFontFromFileTTF(kIcons.c_str(), 16.0f);
	return true;
}

void CEditor::Shutdown()
{
	m_kMaterials.Shutdown();
	Preview::Stop();
	NiImGui::Shutdown(m_kView.GetRenderer());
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

namespace
{
	const char* const MODEL_TYPES = "Modèles 3D|*.gltf;*.glb;*.fbx|Tous les fichiers|*.*";

	// With all its mipmaps, and with an alpha only when the image uses one.
	bool ToDds(IDirect3DDevice9* pkDevice, const std::string& kFrom, const std::vector<char>& kBytes, const std::string& kTo, bool bNormals)
	{
		const auto Load = [&](D3DFORMAT eFormat, UINT uiLevels, IDirect3DTexture9** ppkTexture)
		{
			return SUCCEEDED(kBytes.empty() ?
				D3DXCreateTextureFromFileExA(pkDevice, kFrom.c_str(), D3DX_DEFAULT, D3DX_DEFAULT, uiLevels, 0, eFormat, D3DPOOL_SYSTEMMEM,
					D3DX_DEFAULT, D3DX_DEFAULT, 0, nullptr, nullptr, ppkTexture) :
				D3DXCreateTextureFromFileInMemoryEx(pkDevice, kBytes.data(), (UINT)kBytes.size(), D3DX_DEFAULT, D3DX_DEFAULT, uiLevels, 0, eFormat,
					D3DPOOL_SYSTEMMEM, D3DX_DEFAULT, D3DX_DEFAULT, 0, nullptr, nullptr, ppkTexture));
		};
		IDirect3DTexture9* pkTexture = nullptr;
		if (!Load(D3DFMT_A8R8G8B8, 1, &pkTexture))
			return false;
		bool bAlpha = false;
		D3DSURFACE_DESC kSize;
		D3DLOCKED_RECT kLock;
		pkTexture->GetLevelDesc(0, &kSize);
		if (SUCCEEDED(pkTexture->LockRect(0, &kLock, nullptr, D3DLOCK_READONLY)))
		{
			for (UINT uiY = 0; uiY < kSize.Height && !bAlpha; ++uiY)
				for (UINT uiX = 0; uiX < kSize.Width && !bAlpha; ++uiX)
					bAlpha = ((const unsigned char*)kLock.pBits)[uiY * kLock.Pitch + uiX * 4 + 3] < 250;
			pkTexture->UnlockRect(0);
		}
		pkTexture->Release();
		pkTexture = nullptr;
		if (!Load(bNormals ? D3DFMT_X8R8G8B8 : bAlpha ? D3DFMT_DXT5 : D3DFMT_DXT1, D3DX_DEFAULT, &pkTexture))
			return false;
		const bool bSaved = SUCCEEDED(D3DXSaveTextureToFileA(kTo.c_str(), D3DXIFF_DDS, pkTexture, nullptr));
		pkTexture->Release();
		return bSaved;
	}

	bool IsModel(const std::string& kPath)
	{
		std::string kExtension = std::filesystem::path(kPath).extension().string();
		for (char& c : kExtension)
			c = (char)tolower((unsigned char)c);
		return kExtension == ".gltf" || kExtension == ".glb" || kExtension == ".fbx";
	}
}

void CEditor::ShowImport(const std::string& kPath)
{
	m_kImport = kPath;
	m_kImportTo = std::filesystem::path(kPath).replace_extension(".nif").string();
	m_eImport = IMPORT_NEW;
	m_kReplaceOptions.m_kMesh.clear();
	m_kImportMeshes.clear();
	m_bOpenImport = true;
}

// Only a plain mesh: the particles make their own triangles.
static bool CanReplace(const NiObject* pkObject)
{
	return pkObject && pkObject->GetRTTI() == &NiMesh::ms_RTTI;
}

void CEditor::AskReplace()
{
	const std::string kPath = AskFile(m_hWnd, false, {}, MODEL_TYPES, "gltf");
	if (kPath.empty() || !IsModel(kPath))
		return;
	ShowImport(kPath);
	m_eImport = IMPORT_REPLACE;
}

bool CEditor::ImportReplace()
{
	if (!CanReplace(GetSelected()))
		return false;
	NiMesh* pkMesh = NiVerifyStaticCast(NiMesh, GetSelected());
	std::vector<std::string> kLost;
	m_kReplaceOptions.m_fScale = m_kImportOptions.m_fScale;
	if (!Change(Tr("Remplacer le maillage"), [&](std::string& kError) { return ReplaceMesh(pkMesh, m_kImport, m_kReplaceOptions, kLost, kError); }))
		return false;
	Messages::Notify(NiImGui::LEVEL_SUCCESS, Tr("Maillage remplacé par ") + FileName(m_kImport));
	if (!kLost.empty())
	{
		std::string kText;
		for (const std::string& k : kLost)
			kText += "- " + k + "\n";
		Messages::Show(NiImGui::LEVEL_INFO, Tr("Maillage remplacé"), kText);
	}
	return true;
}

void CEditor::Import()
{
	const CToDds pfnToDds = [this](const std::string& kFrom, const std::vector<char>& kBytes, const std::string& kTo, bool bNormals)
		{ return ToDds(m_kView.GetRenderer()->GetD3DDevice(), kFrom, kBytes, kTo, bNormals); };
	SImportResult kResult;
	std::string kError;
	if (m_eImport == IMPORT_REPLACE)
	{
		ImportReplace();
		return;
	}
	if (m_eImport == IMPORT_INSIDE)
	{
		const NiNodePtr spNew = ImportNodes(m_kImport, m_kDocument.GetPath(), m_kImportOptions, pfnToDds, kResult, kError);
		if (!spNew)
		{
			Messages::Show(NiImGui::LEVEL_ERROR, Tr("Import impossible"), FileName(m_kImport) + "\n\n" + kError);
			return;
		}
		NiNode* pkParent = NiDynamicCast(NiNode, GetSelected());
		if (!pkParent || !Change(Tr("Importer ") + FileName(m_kImport), [&](std::string&) { pkParent->AttachChild(spNew); return true; }))
			return;
		Select(m_kDocument.FindBlock(spNew));
	}
	else if (!ImportModel(m_kImport, m_kImportTo, m_kImportOptions, pfnToDds, kResult, kError))
	{
		Messages::Show(NiImGui::LEVEL_ERROR, Tr("Import impossible"), FileName(m_kImport) + "\n\n" + kError);
		return;
	}
	else if (!Open(kResult.m_kKfm.empty() ? m_kImportTo : kResult.m_kKfm))
		return;
	std::string kText = FileName(m_kImport) + Tr(" importé");
	for (const std::string& kFile : kResult.m_kWritten)
		kText += Tr("\nÉcrit : ") + FileName(kFile);
	Messages::Notify(NiImGui::LEVEL_SUCCESS, kText);
	if (!kResult.m_kKept.empty() || !kResult.m_kLost.empty())
	{
		kText.clear();
		if (!kResult.m_kLost.empty())
			kText += Tr("N'a pas été repris :\n");
		for (const std::string& kLost : kResult.m_kLost)
			kText += "- " + kLost + "\n";
		if (!kResult.m_kKept.empty())
			kText += std::string(kText.empty() ? "" : "\n") + Tr("Ces textures existaient déjà et n'ont pas été remplacées :\n");
		for (const std::string& kFile : kResult.m_kKept)
			kText += "- " + kFile + "\n";
		Messages::Show(NiImGui::LEVEL_INFO, Tr("Modèle importé"), kText);
	}
}

// What the 3D view and Gamebryo met since the last image, said once.
void CEditor::TellProblems()
{
	if (m_kViewError != m_kView.GetError())
	{
		m_kViewError = m_kView.GetError();
		if (!m_kViewError.empty())
			Messages::Notify(NiImGui::LEVEL_ERROR, Tr("La vue 3D n'a pas pu afficher ce fichier : ") + m_kViewError);
	}
	if (const unsigned int uiProblems = Messages::TakeEngineProblems())
		Messages::Notify(NiImGui::LEVEL_WARNING, Tr("Gamebryo signale ") + std::to_string(uiProblems) + Tr(" problème(s) : détail dans le log (menu Affichage)"));
	if (m_kMissing != m_kView.GetMissingTextures())
	{
		m_kMissing = m_kView.GetMissingTextures();
		for (const std::string& kName : m_kMissing)
			Messages::Log(NiImGui::LEVEL_WARNING, Tr("Texture introuvable : ") + kName);
		if (!m_kMissing.empty())
			Messages::Notify(NiImGui::LEVEL_WARNING, std::to_string(m_kMissing.size()) + Tr(" texture(s) introuvable(s) : voir l'onglet Fichier"));
	}
}

void CEditor::DrawImport()
{
	if (m_bOpenImport)
		ImGui::OpenPopup(Tr("Importer un modèle"));
	m_bOpenImport = false;
	ImGui::SetNextWindowSize(ImVec2(ImGui::GetFontSize() * 44.0f, 0.0f));
	ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
	if (!ImGui::BeginPopupModal(Tr("Importer un modèle"), nullptr, ImGuiWindowFlags_NoSavedSettings))
		return;
	ImGui::TextUnformatted(m_kImport.c_str());
	ImGui::Separator();
	const bool bInside = m_kDocument.IsOpen() && !m_kDocument.GetPath().empty() && NiIsKindOf(NiNode, GetSelected());
	const auto Mode = [&](const char* pcName, EImport eImport, bool bGood)
	{
		ImGui::BeginDisabled(!bGood);
		if (ImGui::RadioButton(pcName, m_eImport == eImport))
			m_eImport = eImport;
		ImGui::EndDisabled();
	};
	Mode(Tr("Dans un nouveau .nif"), IMPORT_NEW, true);
	Mode(Tr("Dans le node choisi du fichier ouvert"), IMPORT_INSIDE, bInside);
	Mode(Tr("À la place du maillage choisi, en gardant son matériau et ses effets"), IMPORT_REPLACE, CanReplace(GetSelected()));
	if (m_eImport == IMPORT_REPLACE && CanReplace(GetSelected()))
	{
		// Read once, when it is asked for.
		std::string kError;
		if (m_kImportMeshes.empty() && !ListMeshes(m_kImport, m_kImportMeshes, kError))
		{
			ImGui::CloseCurrentPopup();
			ImGui::EndPopup();
			Messages::Show(NiImGui::LEVEL_ERROR, Tr("Import impossible"), FileName(m_kImport) + "\n\n" + kError);
			return;
		}
		const char* const pcAll = Tr("Tous réunis en un seul");
		if (ImGui::BeginCombo(Tr("Maillage à prendre"), m_kReplaceOptions.m_kMesh.empty() ? pcAll : m_kReplaceOptions.m_kMesh.c_str()))
		{
			if (ImGui::Selectable(pcAll, m_kReplaceOptions.m_kMesh.empty()))
				m_kReplaceOptions.m_kMesh.clear();
			for (const std::string& kName : m_kImportMeshes)
				if (ImGui::Selectable(kName.c_str(), kName == m_kReplaceOptions.m_kMesh))
					m_kReplaceOptions.m_kMesh = kName;
			ImGui::EndCombo();
		}
		if (NiGetModifier(NiSkinningMeshModifier, NiVerifyStaticCast(NiMesh, GetSelected())))
			ImGui::TextDisabled("%s", Tr("Ce maillage a des os : ils sont retrouvés par leur nom dans le modèle."));
		else
			ImGui::Checkbox(Tr("À la position du modèle dans sa scène"), &m_kReplaceOptions.m_bScene);
	}
	if (m_eImport == IMPORT_NEW)
	{
		ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x - ImGui::GetFontSize() * 7.0f);
		ImGui::InputText("##nif", &m_kImportTo);
		ImGui::SameLine();
		if (ImGui::Button(Tr("Choisir...")))
		{
			const std::string kTo = AskFile(m_hWnd, true, m_kImportTo, "Modèle NIF|*.nif", "nif");
			if (!kTo.empty())
				m_kImportTo = kTo;
		}
		ImGui::Checkbox(Tr("Avec les animations (.kf et .kfm)"), &m_kImportOptions.m_bAnimations);
		std::error_code kCode;
		if (std::filesystem::exists(m_kImportTo, kCode))
			ImGui::TextColored(NiImGui::LevelColor(NiImGui::LEVEL_WARNING), Tr("Ce fichier existe : une copie en sera gardée."));
	}
	ImGui::SetNextItemWidth(ImGui::GetFontSize() * 8.0f);
	ImGui::InputFloat(Tr("Échelle"), &m_kImportOptions.m_fScale, 0.0f, 0.0f, "%.4g");
	if (m_eImport != IMPORT_REPLACE)
		ImGui::TextDisabled(Tr("Les textures sont écrites en .dds. Les effets s'ajoutent ensuite dans la vue Matériau."));
	const bool bGood = m_kImportOptions.m_fScale > 0.0f && (m_eImport == IMPORT_NEW ? !m_kImportTo.empty() : m_eImport == IMPORT_INSIDE ? bInside : CanReplace(GetSelected()));
	ImGui::BeginDisabled(!bGood);
	const bool bImport = ImGui::Button(Tr("Importer"));
	ImGui::EndDisabled();
	ImGui::SameLine();
	if (ImGui::Button(Tr("Annuler")) || bImport)
		ImGui::CloseCurrentPopup();
	ImGui::EndPopup();
	if (!bImport)
		return;
	if (m_eImport != IMPORT_NEW)
		Import();
	else
		AskThen([this] { Import(); });
}

// A .kfm opens its model; a .nif has the animations of the .kfm of its name, and a .kf shows itself on the model of its name.
bool CEditor::Open(const std::string& kPath)
{
	namespace fs = std::filesystem;
	std::string kError;
	std::string kExtension = fs::path(kPath).extension().string();
	for (char& c : kExtension)
		c = (char)tolower(c);
	if (IsModel(kPath))
	{
		ShowImport(kPath);
		return true;
	}
	const std::string kStem = fs::path(kPath).stem().string();
	const fs::path kFolder = fs::path(kPath).parent_path();
	if (kExtension == ".kfm")
	{
		CAnimations kAnimations;
		if (!kAnimations.Open(kPath, kError))
		{
			Messages::Show(NiImGui::LEVEL_ERROR, Tr("Ouverture impossible"), FileName(kPath) + "\n\n" + kError);
			return false;
		}
		const std::string kModel = KfmPath(kPath, kAnimations.GetKfm().m_kModel);
		if (!fs::is_regular_file(kModel))
		{
			Messages::Show(NiImGui::LEVEL_ERROR, Tr("Modèle introuvable"), Tr("Ce .kfm demande :\n") + kModel);
			m_kDocument.New();
			m_kView.Sync(m_kDocument, true);
		}
		else if (!OpenFile(kModel))
			return false;
		m_kAnimations = std::move(kAnimations);
		ShowFront("###Animations");
		return true;
	}
	if (!OpenFile(kPath))
		return false;
	m_kAnimations.Reset();
	ShowFront("###Matériau");
	if (kExtension == ".kf")
	{
		ShowFront("###Animations");
		for (const fs::path& kTry : {kFolder / (kStem + ".nif"), kFolder.parent_path() / "model" / (kStem + ".nif"), kFolder.parent_path() / (kStem + ".nif")})
			if (fs::is_regular_file(kTry) && m_kView.SetModel(kTry.string()))
				break;
	}
	else
		for (const fs::path& kTry : {kFolder / (kStem + ".kfm"), kFolder.parent_path() / (kStem + ".kfm")})
			if (fs::is_regular_file(kTry) && m_kAnimations.Open(kTry.string(), kError))
				break;
	return true;
}

bool CEditor::OpenFile(const std::string& kPath)
{
	std::string kError;
	if (!m_kDocument.Open(kPath, kError))
	{
		Messages::Show(NiImGui::LEVEL_ERROR, Tr("Ouverture impossible"), FileName(kPath) + "\n\n" + kError);
		return false;
	}
	Select(m_kDocument.GetBlocks().empty() ? -1 : 0);
	m_kView.Sync(m_kDocument, true);
	Messages::Log(NiImGui::LEVEL_INFO, Tr("Ouvert : ") + kPath);
	m_kMissing.clear();
	if (m_kDocument.GetHeader().m_uiVersion == NiStream::GetVersion(20, 3, 2, 3))
		Messages::Notify(NiImGui::LEVEL_WARNING, Tr("Format X-Legend 20.3.2.3 : ses données propres à X-Legend ne seraient pas gardées à l'enregistrement."));
	return true;
}

std::string CEditor::Rescue() const
{
	if (!m_kDocument.IsOpen() || !m_kDocument.IsDirty())
		return {};
	const std::string kPath = (m_kDocument.GetPath().empty() ? (std::filesystem::temp_directory_path() / Tr("Nouveau")).string() :
		m_kDocument.GetPath()) + ".recupere.nif";
	std::ofstream kFile(kPath, std::ios::binary);
	return kFile.write(m_kDocument.GetBytes()->data(), m_kDocument.GetBytes()->size()) ? kPath : "";
}

void CEditor::AskThen(std::function<void()> pfnNext)
{
	if (!m_kDocument.IsDirty() && !m_kAnimations.IsDirty())
	{
		pfnNext();
		return;
	}
	Messages::Show(NiImGui::LEVEL_WARNING, Tr("Changements non enregistrés"), Tr("Enregistrer les changements avant de continuer ?"),
		{Tr("Enregistrer"), Tr("Ne pas enregistrer"), Tr("Annuler")}, [this, pfnNext](int iButton)
	{
		if (iButton == 0)
			Save(false, pfnNext);
		else if (iButton == 1)
			pfnNext();
	});
}

void CEditor::AskOpen()
{
	const std::string kPath = AskFile(m_hWnd, false, {}, FILE_TYPES, "nif");
	if (!kPath.empty())
		OpenRecent(kPath);
}

void CEditor::OpenRecent(const std::string& kPath)
{
	if (!std::filesystem::is_regular_file(kPath))
	{
		Messages::Show(NiImGui::LEVEL_ERROR, Tr("Ouverture impossible"), Tr("Fichier introuvable : ") + kPath);
		m_kSettings.RemoveRecent(kPath);
	}
	else if (Open(kPath) && !IsModel(kPath))
		m_kSettings.AddRecent(kPath);
}

void CEditor::DrawRecent()
{
	std::string kChosen;
	for (const std::string& kPath : m_kSettings.GetRecent())
	{
		if (ImGui::MenuItem((FileName(kPath) + "##" + kPath).c_str()))
			kChosen = kPath;
		ImGui::SetItemTooltip("%s", kPath.c_str());
	}
	if (!kChosen.empty())
		AskThen([this, kChosen] { OpenRecent(kChosen); });
}

void CEditor::Save(bool bAsk, std::function<void()> pfnNext)
{
	if (!m_kDocument.IsOpen())
		return;
	if (m_kAnimations.IsDirty() && !SaveAnimations())
		return;
	if (!bAsk && !m_kDocument.IsDirty())
	{
		if (pfnNext)
			pfnNext();
		return;
	}
	std::string kPath = m_kDocument.GetPath();
	if (bAsk || kPath.empty())
		kPath = AskFile(m_hWnd, true, kPath, "Modèles et animations|*.nif;*.kf", "nif");
	if (kPath.empty())
		return;
	SaveTo(kPath, pfnNext);
}

bool CEditor::SaveAnimations()
{
	std::string kError, kBackup;
	if (!m_kAnimations.Save(kError, kBackup))
	{
		Messages::Show(NiImGui::LEVEL_ERROR, Tr("Enregistrement impossible"), FileName(m_kAnimations.GetPath()) + "\n\n" + kError);
		return false;
	}
	Messages::Notify(NiImGui::LEVEL_SUCCESS, FileName(m_kAnimations.GetPath()) + Tr(" enregistré\nCopie : ") + FileName(kBackup));
	return true;
}

void CEditor::SaveTo(const std::string& kPath, const std::function<void()>& pfnNext)
{
	std::string kError, kBackup;
	if (!m_kDocument.Save(kPath, kError, kBackup))
	{
		Messages::Show(NiImGui::LEVEL_ERROR, Tr("Enregistrement impossible"), FileName(kPath) + "\n\n" + kError);
		return;
	}
	Messages::Notify(NiImGui::LEVEL_SUCCESS, FileName(kPath) + Tr(" enregistré") + (kBackup.empty() ? "" : Tr("\nCopie : ") + FileName(kBackup)));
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
		Messages::Show(NiImGui::LEVEL_ERROR, Tr("Changement refusé"), kLabel + "\n\n" + (kError.empty() ? Tr("Gamebryo a refusé ce changement.") : kError));
		return false;
	}
	m_iSelected = m_kDocument.FindBlock(pkSelected);
	return true;
}

void CEditor::Undo(bool bRedo)
{
	if (m_kAnimations.IsFocused() && m_kAnimations.IsOpen())
	{
		m_kAnimations.Undo(bRedo);
		return;
	}
	const char* pcLabel = bRedo ? m_kDocument.RedoLabel() : m_kDocument.UndoLabel();
	if (!pcLabel)
		return;
	Messages::Notify(NiImGui::LEVEL_INFO, (bRedo ? Tr("Rétabli : ") : Tr("Annulé : ")) + std::string(pcLabel));
	bRedo ? m_kDocument.Redo() : m_kDocument.Undo();
	if (m_iSelected >= (int)m_kDocument.GetBlocks().size())
		m_iSelected = -1;
	m_bShowAdd = false;
}

bool CEditor::Copy()
{
	SNifCopy kCopy;
	std::string kError;
	if (!CopyBlock(m_kDocument, m_iSelected, kCopy, kError) || !PutInClipboard(m_hWnd, kCopy))
	{
		Messages::Notify(NiImGui::LEVEL_WARNING, kError.empty() ? Tr("Le presse-papiers est occupé par un autre programme") : kError);
		return false;
	}
	Messages::Notify(NiImGui::LEVEL_INFO, m_kDocument.GetBlocks()[m_iSelected].m_kType + Tr(" copié"));
	return true;
}

void CEditor::Paste()
{
	SNifCopy kCopy;
	std::string kError;
	if (!m_kDocument.IsOpen() || !GetFromClipboard(m_hWnd, kCopy))
		return;
	const int iNew = PasteBlock(m_kDocument, m_iSelected, kCopy, Tr("Coller"), kError);
	if (iNew < 0)
	{
		Messages::Show(NiImGui::LEVEL_ERROR, Tr("Impossible de coller"), kError);
		return;
	}
	Select(iNew);
	Messages::Notify(NiImGui::LEVEL_SUCCESS, m_kDocument.GetBlocks()[iNew].m_kType + Tr(" collé"));
}

void CEditor::Move(int iBlock, int iTarget)
{
	std::string kError;
	const std::string kName = m_kDocument.GetBlocks()[iBlock].m_kType;
	NiObject* pkBlock = m_kDocument.GetBlocks()[iBlock].m_pkObject;
	if (!MoveBlock(m_kDocument, iBlock, iTarget, Tr("Changer de parent"), kError))
	{
		Messages::Show(NiImGui::LEVEL_ERROR, Tr("Changement refusé"), kError);
		return;
	}
	Select(m_kDocument.FindBlock(pkBlock));
	Messages::Notify(NiImGui::LEVEL_SUCCESS, kName + Tr(" déplacé"));
}

// Beside the chosen one, without the clipboard.
void CEditor::Duplicate()
{
	SNifCopy kCopy;
	std::string kError;
	if (!GetSelected())
		return;
	const int iParent = m_kDocument.GetBlocks()[m_iSelected].m_iParent;
	const ESlot eSlot = NifRules::FindSlot(iParent < 0 ? nullptr : m_kDocument.GetBlocks()[iParent].m_pkObject, GetSelected());
	if (eSlot == SLOT_PROPERTY || eSlot == SLOT_COLLISION)
		kError = Tr("Un objet n'en a qu'un de ce type : copie-le, puis colle-le sur un autre objet.");
	const int iNew = !kError.empty() || !CopyBlock(m_kDocument, m_iSelected, kCopy, kError) ? -1 : PasteBlock(m_kDocument, iParent, kCopy, Tr("Dupliquer"), kError);
	if (iNew < 0)
	{
		Messages::Notify(NiImGui::LEVEL_WARNING, kError);
		return;
	}
	Select(iNew);
	Messages::Notify(NiImGui::LEVEL_SUCCESS, m_kDocument.GetBlocks()[iNew].m_kType + Tr(" dupliqué"));
}

void CEditor::RemoveSelected()
{
	NiObject* pkBlock = GetSelected();
	if (!pkBlock)
		return;
	const SNifBlock kBlock = m_kDocument.GetBlocks()[m_iSelected];
	NiObject* pkParent = kBlock.m_iParent < 0 ? nullptr : m_kDocument.GetBlocks()[kBlock.m_iParent].m_pkObject;
	const size_t uiBefore = m_kDocument.GetBlocks().size();
	if (!Change(Tr("Retirer ") + kBlock.m_kType, [=, this](std::string& kError) { return NifRules::Remove(m_kDocument, pkParent, pkBlock, kError); }))
		return;
	Select(m_kDocument.FindBlock(pkParent));
	const size_t uiRemoved = uiBefore - (std::min)(uiBefore, m_kDocument.GetBlocks().size());
	Messages::Notify(NiImGui::LEVEL_INFO, uiRemoved ? kBlock.m_kType + Tr(" retiré (") + std::to_string(uiRemoved) + Tr(" bloc(s) en moins)") :
		kBlock.m_kType + Tr(" retiré ici ; un autre bloc s'en sert encore"));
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
		kTitle = (m_kDocument.IsDirty() || m_kAnimations.IsDirty() ? "* " : "") + (m_kDocument.GetPath().empty() ? Tr("Nouveau") : FileName(m_kDocument.GetPath())) + " - " + kTitle;
	if (kTitle != m_kTitle)
		SetWindowTextA(m_hWnd, kTitle.c_str());
	m_kTitle = kTitle;
}

void CEditor::DrawMenu()
{
	if (!ImGui::BeginMainMenuBar())
		return;
	if (ImGui::BeginMenu(Tr("Fichier")))
	{
		if (ImGui::MenuItem(Tr("Nouveau"), "Ctrl+N"))
			AskThen([this] { m_kDocument.New(); m_kAnimations.Reset(); Select(0); m_kView.Sync(m_kDocument, true); });
		if (ImGui::MenuItem(Tr("Ouvrir..."), "Ctrl+O"))
			AskThen([this] { AskOpen(); });
		if (ImGui::BeginMenu(Tr("Fichiers récents"), !m_kSettings.GetRecent().empty()))
		{
			DrawRecent();
			ImGui::EndMenu();
		}
		if (ImGui::MenuItem(Tr("Importer un modèle 3D...")))
		{
			const std::string kPath = AskFile(m_hWnd, false, {}, MODEL_TYPES, "gltf");
			if (!kPath.empty())
				ShowImport(kPath);
		}
		ImGui::Separator();
		if (ImGui::MenuItem(Tr("Enregistrer"), "Ctrl+S", false, m_kDocument.IsDirty() || m_kAnimations.IsDirty()))
			Save(false);
		if (ImGui::MenuItem(Tr("Enregistrer sous..."), Tr("Ctrl+Maj+S"), false, m_kDocument.IsOpen()))
			Save(true);
		ImGui::Separator();
		if (ImGui::MenuItem(Tr("Quitter"), "Alt+F4"))
			Quit();
		ImGui::EndMenu();
	}
	if (ImGui::BeginMenu(Tr("Édition")))
	{
		const std::string kUndo = Tr("Annuler l'action") + (m_kDocument.UndoLabel() ? " : " + std::string(m_kDocument.UndoLabel()) : "");
		const std::string kRedo = Tr("Rétablir") + (m_kDocument.RedoLabel() ? " : " + std::string(m_kDocument.RedoLabel()) : "");
		if (ImGui::MenuItem((kUndo + "###annuler").c_str(), "Ctrl+Z", false, m_kDocument.UndoLabel() != nullptr))
			Undo(false);
		if (ImGui::MenuItem((kRedo + "###retablir").c_str(), "Ctrl+Y", false, m_kDocument.RedoLabel() != nullptr))
			Undo(true);
		ImGui::Separator();
		if (ImGui::MenuItem(Tr("Couper"), "Ctrl+X", false, GetSelected() != nullptr) && Copy())
			RemoveSelected();
		if (ImGui::MenuItem(Tr("Copier"), "Ctrl+C", false, GetSelected() != nullptr))
			Copy();
		if (ImGui::MenuItem(Tr("Coller"), "Ctrl+V", false, m_kDocument.IsOpen() && IsInClipboard()))
			Paste();
		if (ImGui::MenuItem(Tr("Dupliquer"), "Ctrl+D", false, GetSelected() != nullptr))
			Duplicate();
		ImGui::Separator();
		if (ImGui::BeginMenu(Tr("Ajouter au bloc choisi"), GetSelected() != nullptr))
		{
			for (int i = 0; i < SLOT_COUNT; ++i)
				if (NifRules::HasSlot(GetSelected(), (ESlot)i) && ImGui::MenuItem((SlotName((ESlot)i) + std::string("...")).c_str()))
					ShowAdd((ESlot)i);
			ImGui::EndMenu();
		}
		if (ImGui::MenuItem(Tr("Remplacer le maillage par un modèle..."), nullptr, false, CanReplace(GetSelected())))
			AskReplace();
		if (ImGui::MenuItem(Tr("Retirer le bloc choisi"), Tr("Suppr"), false, GetSelected() != nullptr))
			RemoveSelected();
		ImGui::EndMenu();
	}
	if (ImGui::BeginMenu(Tr("Affichage")))
	{
		if (ImGui::MenuItem(Tr("Centrer sur le bloc choisi"), "F", false, GetSelected() != nullptr))
			m_kView.Focus(m_iSelected);
		if (ImGui::MenuItem(Tr("Centrer sur le modèle"), Tr("Origine"), false, m_kDocument.IsOpen()))
			m_kView.Focus(-1);
		ImGui::Separator();
		if (ImGui::BeginMenu(Tr("Langue")))
		{
			// Each one in its own language, to be found by who does not read the other.
			for (const auto& [eLanguage, pcName] : {std::pair{LANGUAGE_FRENCH, "Français"}, std::pair{LANGUAGE_ENGLISH, "English"}})
				if (ImGui::MenuItem(pcName, nullptr, Language() == eLanguage))
					m_iLanguage = eLanguage;
			ImGui::EndMenu();
		}
		if (ImGui::MenuItem(Tr("Ouvrir le dossier des logs")))
			ShellExecuteA(m_hWnd, "open", Messages::GetFolder().c_str(), nullptr, nullptr, SW_SHOWNORMAL);
		if (ImGui::MenuItem(Tr("Replacer les fenêtres")))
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
	if (kBlock.m_iParent >= 0 && ImGui::BeginDragDropSource())
	{
		ImGui::SetDragDropPayload("bloc", &uiBlock, sizeof(uiBlock));
		ImGui::Text("%u  %s  %s", uiBlock, kBlock.m_kType.c_str(), kBlock.m_kName.c_str());
		ImGui::EndDragDropSource();
	}
	else
		Preview::DrawTooltip(kBlock.m_pkObject);
	if (ImGui::BeginDragDropTarget())
	{
		if (const ImGuiPayload* pkDropped = ImGui::AcceptDragDropPayload("bloc"))
		{
			m_iMoved = (int)*(const unsigned int*)pkDropped->Data;
			m_iMovedTo = (int)uiBlock;
		}
		ImGui::EndDragDropTarget();
	}
	if (ImGui::IsItemHovered() && ImGui::IsMouseReleased(ImGuiMouseButton_Left) && ImGui::IsItemDeactivated() && !ImGui::IsItemToggledOpen())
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
			if (NifRules::HasSlot(kBlock.m_pkObject, (ESlot)i) && ImGui::MenuItem((Tr("Ajouter : ") + std::string(SlotName((ESlot)i))).c_str()))
				ShowAdd((ESlot)i);
		ImGui::Separator();
		if (ImGui::MenuItem(Tr("Centrer la vue"), "F"))
			m_kView.Focus(m_iSelected);
		if (CanReplace(kBlock.m_pkObject) && ImGui::MenuItem(Tr("Remplacer le maillage par un modèle...")))
			AskReplace();
		// What changes the blocks waits for the end of the popup.
		const bool bCut = ImGui::MenuItem(Tr("Couper"), "Ctrl+X");
		if (ImGui::MenuItem(Tr("Copier"), "Ctrl+C"))
			Copy();
		const bool bPaste = ImGui::MenuItem(Tr("Coller"), "Ctrl+V", false, IsInClipboard());
		const bool bDuplicate = ImGui::MenuItem(Tr("Dupliquer"), "Ctrl+D");
		const bool bRemove = ImGui::MenuItem(Tr("Retirer"), Tr("Suppr"));
		ImGui::EndPopup();
		if (bRemove || bCut || bPaste || bDuplicate)
		{
			// The blocks have changed: the rest of the tree waits for the next frame.
			if (bOpen)
				ImGui::TreePop();
			ImGui::PopID();
			if (bPaste)
				Paste();
			else if (bDuplicate)
				Duplicate();
			else if (bRemove || Copy())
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
	if (ImGui::Begin(Title("Blocs").c_str()))
	{
		ImGui::SetNextItemWidth(-FLT_MIN);
		ImGui::InputTextWithHint("##filtre", Tr("Chercher un type, un nom ou un numéro"), &m_kFilter);
		ImGui::BeginChild("arbre");
		const unsigned int uiRevision = m_kDocument.GetRevision();
		if (!m_kDocument.IsOpen())
		{
			ImGui::TextWrapped(Tr("Ouvre un fichier .nif, .kf ou .kfm, ou dépose-le dans la fenêtre."));
			if (!m_kSettings.GetRecent().empty())
			{
				ImGui::SeparatorText(Tr("Fichiers récents"));
				DrawRecent();
			}
		}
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
		// Once the tree is drawn, for its blocks change.
		if (m_iMoved >= 0 && uiRevision == m_kDocument.GetRevision())
			Move(m_iMoved, m_iMovedTo);
		m_iMoved = -1;
	}
	ImGui::End();
}

void CEditor::DrawPanel()
{
	std::optional<SPropertyChange> kChange;
	if (ImGui::Begin(Title("Propriétés").c_str()))
	{
		if (NiObject* pkObject = GetSelected())
		{
			const SNifBlock& kBlock = m_kDocument.GetBlocks()[m_iSelected];
			ImGui::TextColored(TypeColor(pkObject), "%s", kBlock.m_kType.c_str());
			ImGui::SameLine();
			ImGui::TextDisabled(Tr("bloc %d, %u octets"), m_iSelected, kBlock.m_uiSize);
			bool bAny = false;
			for (int i = 0; i < SLOT_COUNT; ++i)
				bAny |= NifRules::HasSlot(pkObject, (ESlot)i);
			if (bAny && ImGui::Button(Tr("Ajouter un bloc...")))
				ImGui::OpenPopup("ajouter");
			if (ImGui::BeginPopup("ajouter"))
			{
				for (int i = 0; i < SLOT_COUNT; ++i)
					if (NifRules::HasSlot(pkObject, (ESlot)i) && ImGui::MenuItem(SlotName((ESlot)i)))
						ShowAdd((ESlot)i);
				ImGui::EndPopup();
			}
			kChange = DrawProperties(pkObject);
			if (!kBlock.m_kLinks.empty() && ImGui::CollapsingHeader(Tr("Liens")))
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
			ImGui::TextDisabled(Tr("Aucun bloc choisi."));
	}
	ImGui::End();
	if (kChange)
		Change(kChange->m_kLabel, [&](std::string&) { kChange->m_pfnApply(); return true; }, kChange->m_kMerge);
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
	if (ImGui::Begin(Tr("Ajouter un bloc"), &m_bShowAdd, ImGuiWindowFlags_NoDocking) && pkParent)
	{
		ImGui::Text(Tr("%s pour le bloc %d, %s"), SlotName(m_eAddSlot), m_iSelected, pkParent->GetRTTI()->GetName());
		ImGui::SetNextItemWidth(-FLT_MIN);
		ImGui::InputTextWithHint("##filtre", Tr("Chercher un type"), &m_kAddFilter);
		if (ImGui::BeginTable("types", 2, ImGuiTableFlags_ScrollY | ImGuiTableFlags_RowBg | ImGuiTableFlags_Resizable,
			ImVec2(0, -ImGui::GetFrameHeightWithSpacing() * 1.3f)))
		{
			ImGui::TableSetupColumn("Type", ImGuiTableColumnFlags_WidthStretch, 0.4f);
			ImGui::TableSetupColumn(Tr("Compatibilité"), ImGuiTableColumnFlags_WidthStretch, 0.6f);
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
				ImGui::TextWrapped("%s", kChoice.m_eVerdict == VERDICT_GOOD ? Tr("Compatible") : kChoice.m_kReason.c_str());
				ImGui::PopStyleColor();
			}
			ImGui::EndTable();
		}
		ImGui::BeginDisabled(m_kAddClass.empty());
		bAdd |= ImGui::Button(Tr("Ajouter"));
		ImGui::EndDisabled();
		ImGui::SameLine();
		if (ImGui::Button(Tr("Fermer")))
			m_bShowAdd = false;
	}
	ImGui::End();
	if (!bAdd || !pkParent)
		return;
	NiObject* pkNew = nullptr;
	const std::string kClass = m_kAddClass;
	if (Change(Tr("Ajouter ") + kClass, [&](std::string& kError)
	{
		pkNew = NifRules::Add(pkParent, m_eAddSlot, kClass, kError);
		return pkNew != nullptr;
	}))
	{
		Messages::Notify(NiImGui::LEVEL_SUCCESS, kClass + Tr(" ajouté"));
		Select(m_kDocument.FindBlock(pkNew));
	}
	m_bShowAdd = false;
}

// What is used all the time: the file, the side the model is seen from, what is drawn, and the time.
void CEditor::DrawToolbar()
{
	if (ImGui::BeginViewportSideBar("##outils", ImGui::GetMainViewport(), ImGuiDir_Up, ImGui::GetFrameHeight() * 1.35f,
		ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoScrollbar))
	{
		// pcIcon: its letter in the font of the icons, nullptr for a word.
		const auto Button = [this](const char* pcName, const char* pcIcon, const char* pcHelp = "")
		{
			bool bClicked;
			if (m_pkIcons && pcIcon)
			{
				ImGui::PushFont(m_pkIcons, ImGui::GetStyle().FontSizeBase);
				bClicked = ImGui::Button((std::string(pcIcon) + "###" + pcName).c_str(), ImVec2(ImGui::GetFrameHeight() * 1.25f, 0.0f));
				ImGui::PopFont();
			}
			else
				bClicked = ImGui::Button(pcName);
			if (ImGui::BeginItemTooltip())
			{
				ImGui::TextUnformatted(pcName);
				if (*pcHelp)
					ImGui::TextDisabled("%s", pcHelp);
				ImGui::EndTooltip();
			}
			return bClicked;
		};
		const auto Toggle = [&](const char* pcName, const char* pcIcon, bool& bOn, const char* pcHelp)
		{
			const bool bWas = bOn;
			if (!bWas)
				ImGui::PushStyleColor(ImGuiCol_Button, ImGui::GetStyleColorVec4(ImGuiCol_FrameBg));
			const bool bClicked = Button(pcName, pcIcon, pcHelp);
			if (!bWas)
				ImGui::PopStyleColor();
			ImGui::SameLine(0.0f, 3.0f);
			bOn ^= bClicked;
			return bClicked;
		};
		const auto Space = []
		{
			ImGui::SameLine(0.0f, ImGui::GetFontSize());
		};
		if (Button(Tr("Ouvrir"), "\uE8E5", "Ctrl+O"))
			AskThen([this] { AskOpen(); });
		ImGui::SameLine(0.0f, 3.0f);
		ImGui::BeginDisabled(!m_kDocument.IsDirty() && !m_kAnimations.IsDirty());
		if (Button(Tr("Enregistrer"), "\uE74E", "Ctrl+S"))
			Save(false);
		ImGui::EndDisabled();
		ImGui::SameLine(0.0f, 3.0f);
		ImGui::BeginDisabled(!m_kDocument.UndoLabel());
		if (Button(Tr("Annuler l'action"), "\uE7A7", "Ctrl+Z"))
			Undo(false);
		ImGui::EndDisabled();
		ImGui::SameLine(0.0f, 3.0f);
		ImGui::BeginDisabled(!m_kDocument.RedoLabel());
		if (Button(Tr("Rétablir"), "\uE7A6", "Ctrl+Y"))
			Undo(true);
		ImGui::EndDisabled();
		Space();
		static const char* const s_apcViews[] = {"Libre", "Dessus", "Face", "Côté"};
		static const char* const s_apcHelps[] = {"En perspective, à tourner avec la souris", "Vu de dessus, sans perspective", "Vu de face, sans perspective",
			"Vu de côté, sans perspective"};
		for (int i = 0; i < 4; ++i)
		{
			bool bOn = m_kView.GetView() == i;
			if (Toggle(Tr(s_apcViews[i]), nullptr, bOn, Tr(s_apcHelps[i])))
				m_kView.SetView((CNifView::EView)i);
		}
		Space();
		const std::pair<const char*, const char*> akModes[] = {{Tr("Déplacer"), Tr("Déplace l'objet choisi avec la souris (T). Ctrl : par pas")},
			{Tr("Tourner"), Tr("Tourne l'objet choisi avec la souris (R). Ctrl : par 15 degrés")}, {Tr("Échelle"), Tr("Agrandit l'objet choisi avec la souris (E). Ctrl : par pas")}};
		const char* const apcModes[] = {"\uE7C2", "\uE7AD", "\uE740"};
		for (int i = 0; i < 3; ++i)
		{
			const CGizmo::EMode eMode = (CGizmo::EMode)(i + 1);
			bool bOn = m_kGizmo.m_eMode == eMode;
			if (Toggle(akModes[i].first, apcModes[i], bOn, akModes[i].second))
				m_kGizmo.m_eMode = bOn ? eMode : CGizmo::GIZMO_NONE;
		}
		Toggle("Local", nullptr, m_kGizmo.m_bLocal, Tr("Selon les axes de l'objet, au lieu de ceux de la scène"));
		Space();
		Toggle(Tr("Grille"), "\uE809", m_kView.m_bGrid, Tr("La grille au sol"));
		Toggle("Nodes", "\uF003", m_kView.m_bBones, Tr("Les nodes et les os, en traits"));
		Toggle("Collisions", "\uEA18", m_kView.m_bCollisions, Tr("Les formes de toutes les collisions"));
		bool bAgain = Toggle(Tr("Fil de fer"), "\uE80A", m_kView.m_bWireframe, Tr("Les triangles"));
		bAgain |= Toggle(Tr("Cachés"), "\uED1A", m_kView.m_bHidden, Tr("Dessine aussi les objets cachés"));
		bAgain |= Toggle(Tr("Lumière"), "\uE706", m_kView.m_bLight, Tr("La lumière de l'éditeur ; sans elle, les couleurs telles quelles"));
		if (bAgain)
			m_kView.Reload();
		ImGui::ColorEdit3("##fond", &m_kView.m_kBackground.x, ImGuiColorEditFlags_NoInputs);
		ImGui::SetItemTooltip(Tr("La couleur du fond"));
		ImGui::SameLine(0.0f, 3.0f);
		if (Button(Tr("Capture"), "\uE722", Tr("Enregistre la vue 3D en image")))
		{
			const std::string kPath = AskFile(m_hWnd, true, std::filesystem::path(m_kDocument.GetPath()).stem().string() + ".png", "Image|*.png", "png");
			if (!kPath.empty())
			{
				Capture(kPath);
				m_bCaptureView = true;
			}
		}
		Space();
		if (Button(m_kView.m_bPlaying ? "Pause" : Tr("Lecture"), m_kView.m_bPlaying ? "\uE769" : "\uE768"))
		{
			m_kView.m_bPlaying = !m_kView.m_bPlaying;
			if (m_kView.m_bPlaying && !m_kView.m_bLoop && m_kView.m_fTime >= m_kView.GetEndTime())
				m_kView.m_fTime = 0.0f;
		}
		ImGui::SameLine(0.0f, 3.0f);
		Toggle(Tr("Boucle"), "\uE8EE", m_kView.m_bLoop, Tr("Recommence à la fin"));
		ImGui::SetNextItemWidth((std::max)(ImGui::GetFontSize() * 6.0f, ImGui::GetContentRegionAvail().x));
		ImGui::SliderFloat("##temps", &m_kView.m_fTime, 0.0f, (std::max)(1.0f, (std::max)(m_kView.GetEndTime(), m_kView.m_fTime)), "%.2f s");
	}
	ImGui::End();
}

// The header of the file on the disk, and the blocks as they are now.
void CEditor::DrawFile()
{
	if (ImGui::Begin(Title("Fichier").c_str()) && m_kDocument.IsOpen())
	{
		if (!m_kView.GetError().empty())
			ImGui::TextColored(NiImGui::LevelColor(NiImGui::LEVEL_ERROR), "%s", m_kView.GetError().c_str());
		if (!m_kView.GetMissingTextures().empty() && ImGui::CollapsingHeader(Tr("Textures introuvables"), ImGuiTreeNodeFlags_DefaultOpen))
			for (const std::string& kName : m_kView.GetMissingTextures())
				ImGui::BulletText("%s", kName.c_str());
		const SNifHeader& kHeader = m_kDocument.GetHeader();
		if (ImGui::CollapsingHeader(Tr("En-tête"), ImGuiTreeNodeFlags_DefaultOpen) &&
			ImGui::BeginTable("entete", 2, ImGuiTableFlags_RowBg | ImGuiTableFlags_Resizable | ImGuiTableFlags_BordersInnerV))
		{
			const auto Row = [](const char* pcName, const std::string& kValue)
			{
				ImGui::TableNextRow();
				ImGui::TableNextColumn();
				ImGui::TextUnformatted(pcName);
				ImGui::TableNextColumn();
				ImGui::TextUnformatted(kValue.c_str());
			};
			if (kHeader.m_uiVersion)
			{
				Row(Tr("Texte"), kHeader.m_kText);
				Row("Version", kHeader.VersionText());
				Row(Tr("Ordre des octets"), kHeader.m_bLittleEndian ? Tr("Petit boutiste (PC)") : Tr("Gros boutiste (console)"));
				Row(Tr("Version utilisateur"), std::to_string(kHeader.m_uiUserVersion));
				Row(Tr("Blocs dans le fichier"), std::to_string(kHeader.m_uiBlocks));
			}
			else
				Row(Tr("Texte"), Tr("Pas encore enregistré"));
			Row(Tr("Blocs maintenant"), std::to_string(m_kDocument.GetBlocks().size()));
			Row(Tr("Taille maintenant"), std::to_string(m_kDocument.GetBytes()->size()) + Tr(" octets"));
			ImGui::EndTable();
		}
		if (ImGui::CollapsingHeader(Tr("Types de blocs")) &&
			ImGui::BeginTable("types", 3, ImGuiTableFlags_RowBg | ImGuiTableFlags_Resizable | ImGuiTableFlags_BordersInnerV))
		{
			std::map<std::string, std::pair<int, unsigned int>> kTypes;
			for (const SNifBlock& kBlock : m_kDocument.GetBlocks())
			{
				++kTypes[kBlock.m_kType].first;
				kTypes[kBlock.m_kType].second += kBlock.m_uiSize;
			}
			ImGui::TableSetupColumn("Type");
			ImGui::TableSetupColumn(Tr("Nombre"));
			ImGui::TableSetupColumn(Tr("Octets"));
			ImGui::TableHeadersRow();
			for (const auto& [kType, kCount] : kTypes)
			{
				ImGui::TableNextRow();
				ImGui::TableNextColumn();
				// A click shows them in the tree.
				if (ImGui::Selectable(kType.c_str(), m_kFilter == kType, ImGuiSelectableFlags_SpanAllColumns))
					m_kFilter = m_kFilter == kType ? "" : kType;
				ImGui::TableNextColumn();
				ImGui::Text("%d", kCount.first);
				ImGui::TableNextColumn();
				ImGui::Text("%u", kCount.second);
			}
			ImGui::EndTable();
		}
		if (!kHeader.m_kStrings.empty() && ImGui::CollapsingHeader(Tr("Textes du fichier")))
			for (size_t ui = 0; ui < kHeader.m_kStrings.size(); ++ui)
				ImGui::Text("%zu   %s", ui, kHeader.m_kStrings[ui].c_str());
	}
	ImGui::End();
}

void CEditor::DrawStatus()
{
	if (ImGui::BeginViewportSideBar("##etat", ImGui::GetMainViewport(), ImGuiDir_Down, ImGui::GetFrameHeight(),
		ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_MenuBar) && ImGui::BeginMenuBar())
	{
		if (m_kDocument.IsOpen())
			ImGui::Text(Tr("%s   |   version %s   |   %zu blocs   |   %.1f Ko   |   %.0f images/s"),
				m_kDocument.GetPath().empty() ? Tr("Nouveau fichier") : m_kDocument.GetPath().c_str(),
				m_kDocument.GetHeader().m_uiVersion ? m_kDocument.GetHeader().VersionText().c_str() : "-", m_kDocument.GetBlocks().size(),
				m_kDocument.GetBytes()->size() / 1024.0, ImGui::GetIO().Framerate);
		ImGui::EndMenuBar();
	}
	ImGui::End();
}

void CEditor::DrawGizmo()
{
	NiAVObject* pkObject = NiDynamicCast(NiAVObject, GetSelected());
	// A skin is where its bones are.
	NiMesh* pkMesh = NiDynamicCast(NiMesh, pkObject);
	const bool bSkin = pkMesh && NiGetModifier(NiSkinningMeshModifier, pkMesh);
	NiAVObject* pkView = pkObject && !bSkin && m_kView.IsOf(m_kDocument) ? NiDynamicCast(NiAVObject, m_kView.GetObject(m_iSelected)) : nullptr;
	m_kView.m_bAxes = !pkView || m_kGizmo.m_eMode == CGizmo::GIZMO_NONE;
	m_kView.DrawOverlay(ImGui::GetBackgroundDrawList(), m_iSelected);
	DrawCollisionLines(ImGui::GetBackgroundDrawList(), m_kDocument, m_kView, m_kView.m_bCollisions, m_iSelected);
	const std::optional<SGizmoChange> kChange = m_kGizmo.Draw(ImGui::GetBackgroundDrawList(), m_kView, pkView);
	if (!kChange)
		return;
	const char* const apcNames[] = {"", Tr("Déplacer"), Tr("Tourner"), Tr("Échelle")};
	if (Change(apcNames[m_kGizmo.m_eMode], [&](std::string&) { kChange->Apply(pkObject); return true; }))
		for (NiTimeController* pk = pkObject->GetControllers(); pk; pk = pk->GetNext())
			if (NiIsKindOf(NiTransformController, pk) || NiIsKindOf(NiMultiTargetTransformController, pk))
			{
				Messages::Notify(NiImGui::LEVEL_WARNING, Tr("Cet objet est animé : son animation peut remplacer ce changement"));
				break;
			}
}

void CEditor::HandleView(const ImVec4& kArea)
{
	const ImGuiIO& kIO = ImGui::GetIO();
	if (kIO.WantCaptureMouse || kIO.MousePos.x < kArea.x || kArea.z <= kIO.MousePos.x || kIO.MousePos.y < kArea.y || kArea.w <= kIO.MousePos.y)
		return;
	if (kIO.MouseWheel != 0.0f)
		m_kView.Zoom(kIO.MouseWheel);
	if (m_kGizmo.HasMouse())
		return;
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
		AskThen([this] { m_kDocument.New(); m_kAnimations.Reset(); Select(0); m_kView.Sync(m_kDocument, true); });
	else if (bCtrl && (ImGui::IsKeyPressed(ImGuiKey_Y) || (bShift && ImGui::IsKeyPressed(ImGuiKey_Z))))
		Undo(true);
	else if (bCtrl && ImGui::IsKeyPressed(ImGuiKey_Z))
		Undo(false);
	else if (!bCtrl && ImGui::IsKeyPressed(ImGuiKey_Delete, false) && !m_kAnimations.IsFocused() && !m_kMaterials.IsFocused())
		RemoveSelected();
	else if (bCtrl && ImGui::IsKeyPressed(ImGuiKey_C, false))
		Copy();
	else if (bCtrl && ImGui::IsKeyPressed(ImGuiKey_X, false))
	{
		if (Copy())
			RemoveSelected();
	}
	else if (bCtrl && ImGui::IsKeyPressed(ImGuiKey_V, false))
		Paste();
	else if (bCtrl && ImGui::IsKeyPressed(ImGuiKey_D, false))
		Duplicate();
	else if (!bCtrl && ImGui::IsKeyPressed(ImGuiKey_T, false))
		m_kGizmo.m_eMode = m_kGizmo.m_eMode == CGizmo::GIZMO_MOVE ? CGizmo::GIZMO_NONE : CGizmo::GIZMO_MOVE;
	else if (!bCtrl && ImGui::IsKeyPressed(ImGuiKey_R, false))
		m_kGizmo.m_eMode = m_kGizmo.m_eMode == CGizmo::GIZMO_TURN ? CGizmo::GIZMO_NONE : CGizmo::GIZMO_TURN;
	else if (!bCtrl && ImGui::IsKeyPressed(ImGuiKey_E, false))
		m_kGizmo.m_eMode = m_kGizmo.m_eMode == CGizmo::GIZMO_SCALE ? CGizmo::GIZMO_NONE : CGizmo::GIZMO_SCALE;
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
	DrawToolbar();
	DrawStatus();

	const ImGuiID uiDock = ImGui::DockSpaceOverViewport(0, nullptr, ImGuiDockNodeFlags_PassthruCentralNode);
	if (m_bNewLayout)
	{
		m_bNewLayout = false;
		ImGui::DockBuilderRemoveNodeChildNodes(uiDock);
		ImGuiID uiCenter = uiDock;
		const ImGuiID uiLeft = ImGui::DockBuilderSplitNode(uiCenter, ImGuiDir_Left, 0.24f, nullptr, &uiCenter);
		const ImGuiID uiRight = ImGui::DockBuilderSplitNode(uiCenter, ImGuiDir_Right, 0.34f, nullptr, &uiCenter);
		const ImGuiID uiDown = ImGui::DockBuilderSplitNode(uiCenter, ImGuiDir_Down, 0.40f, nullptr, &uiCenter);
		ImGui::DockBuilderDockWindow("###Blocs", uiLeft);
		ImGui::DockBuilderDockWindow("###Dossier", uiLeft);
		ImGui::DockBuilderDockWindow("###Recherche", uiLeft);
		ImGui::DockBuilderDockWindow("###Propriétés", uiRight);
		ImGui::DockBuilderDockWindow("###Matériau", uiDown);
		ImGui::DockBuilderDockWindow("###Animations", uiDown);
		ImGui::DockBuilderDockWindow("###Fichier", uiDown);
		ImGui::DockBuilderFinish(uiDock);
		m_iFramesToFront = 3;
	}
	ImVec4 kArea(0, 0, ImGui::GetIO().DisplaySize.x, ImGui::GetIO().DisplaySize.y);
	if (const ImGuiDockNode* pkCenter = ImGui::DockBuilderGetCentralNode(uiDock))
		kArea = ImVec4(pkCenter->Pos.x, pkCenter->Pos.y, pkCenter->Pos.x + pkCenter->Size.x, pkCenter->Pos.y + pkCenter->Size.y);

	m_kView.Draw(kArea);
	DrawGizmo();
	DrawTree();
	std::string kFile = m_kFolder.Draw(m_hWnd, m_kSettings, m_kDocument.GetPath());
	if (const std::string kFound = m_kSearch.Draw(m_hWnd, m_kSettings, m_kDocument, m_iSelected); !kFound.empty())
		kFile = kFound;
	for (const std::string& kWritten : m_kSearch.TakeWritten())
	{
		std::error_code kCode;
		if (!m_kDocument.IsDirty() && !m_kDocument.GetPath().empty() && std::filesystem::equivalent(kWritten, m_kDocument.GetPath(), kCode))
			OpenFile(m_kDocument.GetPath());
	}
	if (!kFile.empty())
		AskThen([this, kFile]
		{
			Open(kFile);
			m_iFramesToFront = 0;		// the keyboard stays in the list
		});
	DrawPanel();
	m_kAnimations.Draw(m_hWnd, m_kDocument, m_kView);
	int iSelected = m_iSelected;
	const std::optional<SMaterialChange> kMaterial = m_kMaterials.Draw(m_hWnd, m_kDocument, iSelected);
	if (iSelected != m_iSelected)
		Select(iSelected);
	if (kMaterial && Change(kMaterial->m_kLabel, [&](std::string& kError) { return kMaterial->m_pfnApply(m_kDocument, kError); }, kMaterial->m_kMerge) && !GetSelected())
		Select(m_kMaterials.GetObject(m_kDocument));		// the property that was chosen is gone
	DrawFile();
	DrawAdd();
	DrawImport();
	TellProblems();
	if (m_iFramesToFront > 0 && --m_iFramesToFront == 0)
		ImGui::SetWindowFocus(m_pcFront);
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
			const ImVec4& kArea = m_kView.GetArea();
			const RECT kView = {(LONG)kArea.x, (LONG)kArea.y, (LONG)kArea.z, (LONG)kArea.w};
			const bool bSaved = SUCCEEDED(D3DXSaveSurfaceToFileA(m_kCapture.c_str(), D3DXIFF_PNG, pkSurface, nullptr, m_bCaptureView ? &kView : nullptr));
			if (m_bCaptureView)
				Messages::Notify(bSaved ? NiImGui::LEVEL_SUCCESS : NiImGui::LEVEL_ERROR, bSaved ? FileName(m_kCapture) + Tr(" enregistrée") : Tr("L'image n'a pas pu être écrite"));
			pkSurface->Release();
		}
		m_kCapture.clear();
		m_bCaptureView = false;
	}
	pkRenderer->DisplayFrame();
	// Between two images, for the texts of one to be all in the same language.
	if (m_iLanguage >= 0 && m_iLanguage != Language())
	{
		SetLanguage((ELanguage)m_iLanguage);
		m_kSettings.Save();
	}
	m_iLanguage = -1;
}
