#include "Messages.h"
#include "Lang.h"
#include <NiLog.h>
#include <atomic>
#include <ctime>
#include <filesystem>
#include <map>
#include <mutex>
#include <spdlog/sinks/basic_file_sink.h>
#include <spdlog/spdlog.h>

namespace
{
	std::string g_kFolder;
	std::shared_ptr<spdlog::logger> g_spLog;
	std::atomic<unsigned int> g_uiProblems = 0;
	std::mutex g_kMutex;
	std::map<std::string, int> g_kSeen;		// what Gamebryo said, for it repeats itself at each image

	constexpr int MOST_TIMES = 3;

	std::string OneLine(const std::string& kText)
	{
		std::string kLine;
		for (const char c : kText)
			if (c == '\n')
				kLine += kLine.ends_with(" | ") || kLine.empty() ? "" : " | ";
			else if (c != '\r')
				kLine += c;
		while (kLine.ends_with(" | "))
			kLine.resize(kLine.size() - 3);
		return kLine;
	}

	void EngineMessage(NiLogLevel eLevel, const char* pcCategory, const char* pcMessage, const char*, unsigned int, void*)
	{
		const std::string kText = std::string(pcCategory) + " : " + OneLine(pcMessage);
		int iTimes = 0;
		{
			const std::lock_guard<std::mutex> kLock(g_kMutex);
			iTimes = ++g_kSeen[kText];
		}
		// Most of its messages come without a level.
		if (eLevel < NI_LOG_WARNING)
			eLevel = kText.find("rror") != std::string::npos ? NI_LOG_ERROR :
				kText.find("arning") != std::string::npos || kText.find("nable to") != std::string::npos ? NI_LOG_WARNING : eLevel;
		// The editor tells the missing textures itself.
		if (eLevel >= NI_LOG_WARNING && iTimes == 1 && kText.find("find texture") == std::string::npos)
			++g_uiProblems;
		if (!g_spLog || iTimes > MOST_TIMES)
			return;
		const spdlog::level::level_enum eTo = eLevel >= NI_LOG_ERROR ? spdlog::level::err : eLevel == NI_LOG_WARNING ? spdlog::level::warn : spdlog::level::info;
		g_spLog->log(eTo, "[Gamebryo] {}{}", kText, iTimes == MOST_TIMES ? Tr(" (ne sera plus répété)") : "");
	}
}

void Messages::Start(const std::string& kFolder)
{
	g_kFolder = kFolder;
	std::error_code kCode;
	std::filesystem::create_directories(kFolder, kCode);
	const time_t iNow = time(nullptr);
	tm kNow = {};
	localtime_s(&kNow, &iNow);
	char acName[64];
	sprintf_s(acName, "NifEditor.%02d%02d.log", kNow.tm_mon + 1, kNow.tm_mday);
	try
	{
		g_spLog = std::make_shared<spdlog::logger>("NifEditor", std::make_shared<spdlog::sinks::basic_file_sink_mt>((std::filesystem::path(kFolder) / acName).string()));
		g_spLog->set_pattern("%Y/%m/%d %H:%M:%S [%l] %v");
		g_spLog->flush_on(spdlog::level::trace);		// nothing is lost in a crash
	}
	catch (const spdlog::spdlog_ex&)
	{
		g_spLog = nullptr;		// a protected folder: the editor works without its log
	}
	NiSetLogCallback(EngineMessage);
}

void Messages::Stop()
{
	NiSetLogCallback(nullptr);
	g_spLog = nullptr;
}

const std::string& Messages::GetFolder()
{
	return g_kFolder;
}

void Messages::Log(NiImGui::ELevel eLevel, const std::string& kText)
{
	if (g_spLog)
		g_spLog->log(eLevel == NiImGui::LEVEL_ERROR ? spdlog::level::err : eLevel == NiImGui::LEVEL_WARNING ? spdlog::level::warn : spdlog::level::info, "{}",
			OneLine(kText));
}

void Messages::Notify(NiImGui::ELevel eLevel, const std::string& kText)
{
	Log(eLevel, kText);
	NiImGui::Notify(eLevel, kText);
}

void Messages::Show(NiImGui::ELevel eLevel, const std::string& kTitle, const std::string& kText, std::vector<std::string> kButtons, std::function<void(int)> pfnAnswer)
{
	Log(eLevel, kTitle + " : " + kText);
	// The answer matters as much as the question.
	std::function<void(int)> pfnLogged;
	if (pfnAnswer || kButtons.size() > 1)
		pfnLogged = [kTitle, kButtons, pfnAnswer](int iAnswer)
		{
			if (iAnswer >= 0 && iAnswer < (int)kButtons.size())
				Log(NiImGui::LEVEL_INFO, kTitle + " -> " + kButtons[iAnswer]);
			if (pfnAnswer)
				pfnAnswer(iAnswer);
		};
	NiImGui::ShowMessage(eLevel, kTitle, kText, std::move(kButtons), std::move(pfnLogged));
}

unsigned int Messages::TakeEngineProblems()
{
	return g_uiProblems.exchange(0);
}
