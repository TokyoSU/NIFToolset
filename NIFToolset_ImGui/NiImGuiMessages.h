#pragma once
#include <functional>
#include <imgui.h>
#include <string>
#include <vector>

namespace NiImGui
{
	enum ELevel
	{
		LEVEL_INFO,
		LEVEL_SUCCESS,
		LEVEL_WARNING,
		LEVEL_ERROR,
	};
	ImVec4 LevelColor(ELevel eLevel);

	// A message in the corner of the window: a few seconds, longer for the errors, or until it is clicked.
	void Notify(ELevel eLevel, const std::string& kText);

	// A message box over all the windows. pfnAnswer gets the index of the button (Escape: the last one). They are shown one
	// after the other when there are several.
	void ShowMessage(ELevel eLevel, const std::string& kTitle, const std::string& kText,
		std::vector<std::string> kButtons = {"OK"}, std::function<void(int)> pfnAnswer = nullptr);
	bool IsMessageShown();

	// Called by EndFrame and Shutdown.
	void DrawMessages();
	void ClearMessages();
}
