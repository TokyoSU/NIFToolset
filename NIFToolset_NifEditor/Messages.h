#pragma once
// What the user must know: shown with the notifications and the message boxes shared with the DatabaseEditor, and written
// in the log. All goes through here, so nothing is shown without a trace of it.
#include <NiImGuiMessages.h>
#include <functional>
#include <string>
#include <vector>

namespace Messages
{
	// Writes to log/NifEditor.MMDD beside the program, with what Gamebryo says too.
	void Start(const std::string& kFolder);
	void Stop();
	const std::string& GetFolder();

	// To the log only.
	void Log(NiImGui::ELevel eLevel, const std::string& kText);
	void Notify(NiImGui::ELevel eLevel, const std::string& kText);
	void Show(NiImGui::ELevel eLevel, const std::string& kTitle, const std::string& kText, std::vector<std::string> kButtons = {"OK"},
		std::function<void(int)> pfnAnswer = nullptr);
	// How many warnings and errors of Gamebryo came since the last call.
	unsigned int TakeEngineProblems();
}
