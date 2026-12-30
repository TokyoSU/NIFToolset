#include "Settings.h"
#include "Lang.h"
#include "Messages.h"
#include <algorithm>
#include <fstream>
#include <windows.h>

namespace
{
	const size_t MAX_RECENT = 12;
}

void CSettings::Load(const std::string& kFile)
{
	m_kFile = kFile;
	SetLanguage(PRIMARYLANGID(GetUserDefaultUILanguage()) == LANG_FRENCH ? LANGUAGE_FRENCH : LANGUAGE_ENGLISH);
	std::ifstream kFrom(kFile);
	for (std::string kLine; std::getline(kFrom, kLine);)
	{
		const size_t uiEqual = kLine.find('=');
		if (uiEqual == std::string::npos)
			continue;
		const std::string kName = kLine.substr(0, uiEqual), kValue = kLine.substr(uiEqual + 1);
		if (kName == "Langue")
			SetLanguage(kValue == "en" ? LANGUAGE_ENGLISH : LANGUAGE_FRENCH);
		else if (kName == "Dossier")
			m_kFolder = kValue;
		else if (kName == "Recent" && !kValue.empty() && m_kRecent.size() < MAX_RECENT)
			m_kRecent.push_back(kValue);
	}
}

void CSettings::Save() const
{
	std::ofstream kTo(m_kFile, std::ios::trunc);
	kTo << "Langue=" << (Language() == LANGUAGE_ENGLISH ? "en" : "fr") << "\n";
	kTo << "Dossier=" << m_kFolder << "\n";
	for (const std::string& kPath : m_kRecent)
		kTo << "Recent=" << kPath << "\n";
	kTo.close();
	if (!kTo)
		Messages::Notify(NiImGui::LEVEL_WARNING, Tr("Les réglages n'ont pas pu être gardés"));
}

void CSettings::AddRecent(const std::string& kPath)
{
	// kPath may be one of the list.
	const std::string kNew = kPath;
	if (!m_kRecent.empty() && m_kRecent[0] == kNew)
		return;
	std::erase_if(m_kRecent, [&](const std::string& k) { return !_stricmp(k.c_str(), kNew.c_str()); });
	m_kRecent.insert(m_kRecent.begin(), kNew);
	if (m_kRecent.size() > MAX_RECENT)
		m_kRecent.resize(MAX_RECENT);
	Save();
}

void CSettings::RemoveRecent(const std::string& kPath)
{
	const std::string kOld = kPath;
	std::erase(m_kRecent, kOld);
	Save();
}
