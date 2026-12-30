#include "Folder.h"
#include "Dialogs.h"
#include "Lang.h"
#include <algorithm>
#include <filesystem>
#include <imgui.h>
#include <imgui_internal.h>
#include <imgui_stdlib.h>

namespace
{
	namespace fs = std::filesystem;

	bool Less(const std::string& kA, const std::string& kB)
	{
		return _stricmp(kA.c_str(), kB.c_str()) < 0;
	}

	bool Contains(const std::string& kText, const std::string& kPart)
	{
		return std::search(kText.begin(), kText.end(), kPart.begin(), kPart.end(),
			[](char a, char b) { return tolower((unsigned char)a) == tolower((unsigned char)b); }) != kText.end();
	}
}

void CFolder::Read(const std::string& kFolder)
{
	m_kRead = kFolder;
	m_kFolders.clear();
	m_kFiles.clear();
	m_kError.clear();
	std::error_code kCode;
	fs::directory_iterator it(kFolder, kCode);
	for (; !kCode && it != fs::directory_iterator(); it.increment(kCode))
	{
		// The names that the functions of Gamebryo cannot open are left out.
		std::string kName, kExtension;
		try
		{
			kName = it->path().filename().string();
			kExtension = it->path().extension().string();
		}
		catch (const std::exception&)
		{
			continue;
		}
		std::error_code kType;
		if (it->is_directory(kType))
			m_kFolders.push_back(kName);
		else if (!_stricmp(kExtension.c_str(), ".nif") || !_stricmp(kExtension.c_str(), ".kf") || !_stricmp(kExtension.c_str(), ".kfm"))
			m_kFiles.push_back(kName);
	}
	if (kCode)
		m_kError = Tr("Ce dossier ne peut pas être lu.");
	std::sort(m_kFolders.begin(), m_kFolders.end(), Less);
	std::sort(m_kFiles.begin(), m_kFiles.end(), Less);
}

std::string CFolder::Draw(HWND hWnd, CSettings& kSettings, const std::string& kOpen)
{
	std::string kResult, kGo;
	// In the layouts from before this window, it goes with the tree.
	if (const ImGuiWindow* pkTree = ImGui::FindWindowByName("###Blocs"); pkTree && pkTree->DockId)
		ImGui::SetNextWindowDockID(pkTree->DockId, ImGuiCond_FirstUseEver);
	if (!ImGui::Begin(Title("Dossier").c_str(), nullptr, ImGuiWindowFlags_NoFocusOnAppearing))
	{
		ImGui::End();
		return {};
	}
	if (kSettings.m_kFolder.empty() && !kOpen.empty())
		kSettings.m_kFolder = fs::path(kOpen).parent_path().string();
	if (ImGui::Button(Tr("Choisir...")))
		kGo = AskFolder(hWnd, kSettings.m_kFolder);
	ImGui::SameLine();
	ImGui::BeginDisabled(kOpen.empty());
	if (ImGui::Button(Tr("Celui du fichier")))
		kGo = fs::path(kOpen).parent_path().string();
	ImGui::EndDisabled();
	ImGui::SameLine();
	if (ImGui::Button(Tr("Relire")))
		m_kRead.clear();
	if (!kSettings.m_kFolder.empty())
	{
		if (m_kRead != kSettings.m_kFolder)
			Read(kSettings.m_kFolder);
		ImGui::TextDisabled("%s", m_kRead.c_str());
		ImGui::SetItemTooltip("%s", m_kRead.c_str());
		ImGui::SetNextItemWidth(-FLT_MIN);
		ImGui::InputTextWithHint("##filtre", Tr("Chercher un fichier"), &m_kFilter);
		if (!m_kError.empty())
			ImGui::TextWrapped("%s", m_kError.c_str());
		// The folders, then the files: only the lines that are seen are drawn.
		std::vector<std::pair<const std::string*, bool>> kShown;
		static const std::string s_kUp = "..";
		if (fs::path(m_kRead).has_relative_path())
			kShown.push_back({&s_kUp, true});
		for (const std::string& k : m_kFolders)
			if (Contains(k, m_kFilter))
				kShown.push_back({&k, true});
		const size_t uiFolders = kShown.size();
		for (const std::string& k : m_kFiles)
			if (Contains(k, m_kFilter))
				kShown.push_back({&k, false});
		ImGui::TextDisabled(Tr("%zu fichier(s)"), kShown.size() - uiFolders);
		ImGui::BeginChild("liste");
		ImGuiListClipper kClipper;
		kClipper.Begin((int)kShown.size());
		while (kClipper.Step())
			for (int i = kClipper.DisplayStart; i < kClipper.DisplayEnd; ++i)
			{
				const auto [pkName, bFolder] = kShown[i];
				ImGui::PushID(bFolder);
				if (bFolder)
				{
					ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.55f, 0.75f, 1.0f, 1.0f));
					if (ImGui::Selectable((*pkName + "/").c_str()))
						kGo = pkName == &s_kUp ? fs::path(m_kRead).parent_path().string() : (fs::path(m_kRead) / *pkName).string();
					ImGui::PopStyleColor();
				}
				// The arrows of the keyboard open the next one too.
				else if (ImGui::Selectable(pkName->c_str(), *pkName == m_kChosen, ImGuiSelectableFlags_SelectOnNav) && *pkName != m_kChosen)
				{
					m_kChosen = *pkName;
					kResult = (fs::path(m_kRead) / *pkName).string();
				}
				ImGui::PopID();
			}
		ImGui::EndChild();
	}
	else
		ImGui::TextWrapped("%s", Tr("Choisis un dossier pour voir ses modèles et ses animations."));
	ImGui::End();
	if (!kGo.empty())
	{
		kSettings.m_kFolder = kGo;
		kSettings.Save();
		m_kChosen.clear();
		m_kFilter.clear();
	}
	return kResult;
}
