// The notifications and the message boxes of NiImGui.
#include "NiImGuiMessages.h"

#include <algorithm>
#include <deque>
#include <imgui_internal.h>

namespace NiImGui
{
namespace
{
	struct SNotice
	{
		ELevel m_eLevel;
		std::string m_kText;
		double m_dStart;		// below 0 until it is first drawn
		int m_iCount;
	};

	struct SMessage
	{
		ELevel m_eLevel;
		std::string m_kTitle;
		std::string m_kText;
		std::vector<std::string> m_kButtons;
		std::function<void(int)> m_pfnAnswer;
	};

	const double FADE = 0.4;
	const size_t MAX_NOTICES = 6;

	std::deque<SNotice> g_kNotices;
	std::deque<SMessage> g_kMessages;

	const char* LevelIcon(ELevel eLevel)
	{
		switch (eLevel)
		{
		case LEVEL_SUCCESS: return "\xe2\x9c\x94";
		case LEVEL_WARNING: return "\xe2\x9a\xa0";
		case LEVEL_ERROR: return "\xe2\x9c\x96";
		default: return "\xe2\x84\xb9";
		}
	}

	double Duration(const SNotice& kNotice)
	{
		return kNotice.m_eLevel == LEVEL_ERROR ? 10.0 : kNotice.m_eLevel == LEVEL_WARNING ? 7.0 : 4.0;
	}

	void DrawNotices()
	{
		const double dNow = ImGui::GetTime();
		const ImGuiViewport* pkViewport = ImGui::GetMainViewport();
		const float fUnit = ImGui::GetFontSize();
		float fBottom = pkViewport->WorkPos.y + pkViewport->WorkSize.y - fUnit * 2.0f;
		for (size_t ui = g_kNotices.size(); ui-- > 0;)
		{
			SNotice& kNotice = g_kNotices[ui];
			if (kNotice.m_dStart < 0.0)
				kNotice.m_dStart = dNow;
			const double dAge = dNow - kNotice.m_dStart, dLeft = Duration(kNotice) - dAge;
			if (dLeft <= 0.0)
			{
				g_kNotices.erase(g_kNotices.begin() + ptrdiff_t(ui));
				continue;
			}
			const float fAlpha = float(std::clamp(std::min(dAge, dLeft) / FADE, 0.05, 1.0));
			ImGui::SetNextWindowPos(ImVec2(pkViewport->WorkPos.x + pkViewport->WorkSize.x - fUnit, fBottom), ImGuiCond_Always, ImVec2(1.0f, 1.0f));
			ImGui::SetNextWindowViewport(pkViewport->ID);
			ImGui::PushStyleVar(ImGuiStyleVar_Alpha, fAlpha);
			ImGui::PushStyleColor(ImGuiCol_Border, LevelColor(kNotice.m_eLevel));
			char acName[32];
			sprintf_s(acName, "##NiImGuiNotice%u", unsigned(ui));
			ImGui::Begin(acName, nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoDocking
				| ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_AlwaysAutoResize);
			ImGui::BringWindowToDisplayFront(ImGui::GetCurrentWindow());
			ImGui::TextColored(LevelColor(kNotice.m_eLevel), "%s", LevelIcon(kNotice.m_eLevel));
			ImGui::SameLine();
			ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + fUnit * 24.0f);
			ImGui::TextUnformatted(kNotice.m_kText.c_str());
			ImGui::PopTextWrapPos();
			if (kNotice.m_iCount > 1)
			{
				ImGui::SameLine();
				ImGui::TextDisabled("x%d", kNotice.m_iCount);
			}
			if (ImGui::IsWindowHovered())
			{
				kNotice.m_dStart = std::max(kNotice.m_dStart, dNow - FADE);		// it waits under the mouse
				if (ImGui::IsMouseClicked(ImGuiMouseButton_Left))
					kNotice.m_dStart = dNow - Duration(kNotice);
			}
			fBottom -= ImGui::GetWindowHeight() + fUnit * 0.5f;
			ImGui::End();
			ImGui::PopStyleColor();
			ImGui::PopStyleVar();
		}
	}

	void DrawMessage()
	{
		if (g_kMessages.empty())
			return;
		const SMessage& kMessage = g_kMessages.front();
		const std::string kName = kMessage.m_kTitle + "###NiImGuiMessage";
		if (!ImGui::IsPopupOpen("###NiImGuiMessage"))
			ImGui::OpenPopup("###NiImGuiMessage");
		const float fUnit = ImGui::GetFontSize();
		ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
		int iAnswer = -1;
		if (ImGui::BeginPopupModal(kName.c_str(), nullptr, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings))
		{
			ImGui::TextColored(LevelColor(kMessage.m_eLevel), "%s", LevelIcon(kMessage.m_eLevel));
			ImGui::SameLine();
			ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + fUnit * 32.0f);
			ImGui::TextUnformatted(kMessage.m_kText.c_str());
			ImGui::PopTextWrapPos();
			ImGui::Dummy(ImVec2(fUnit * 18.0f, fUnit * 0.5f));
			for (size_t ui = 0; ui < kMessage.m_kButtons.size(); ui++)
			{
				if (ui)
					ImGui::SameLine();
				ImGui::PushID(int(ui));
				const float fWidth = std::max(fUnit * 6.0f, ImGui::CalcTextSize(kMessage.m_kButtons[ui].c_str()).x + fUnit * 1.5f);
				if (ImGui::Button(kMessage.m_kButtons[ui].c_str(), ImVec2(fWidth, 0.0f)))
					iAnswer = int(ui);
				if (ui == 0)
					ImGui::SetItemDefaultFocus();
				ImGui::PopID();
			}
			if (ImGui::IsKeyPressed(ImGuiKey_Escape, false))
				iAnswer = int(kMessage.m_kButtons.size()) - 1;
			if (iAnswer >= 0)
				ImGui::CloseCurrentPopup();
			ImGui::EndPopup();
		}
		if (iAnswer >= 0)
		{
			const std::function<void(int)> pfnAnswer = kMessage.m_pfnAnswer;
			g_kMessages.pop_front();
			if (pfnAnswer)
				pfnAnswer(iAnswer);		// it may show another one
		}
	}
}

ImVec4 LevelColor(ELevel eLevel)
{
	switch (eLevel)
	{
	case LEVEL_SUCCESS: return ImVec4(0.35f, 0.80f, 0.45f, 1.0f);
	case LEVEL_WARNING: return ImVec4(0.95f, 0.70f, 0.25f, 1.0f);
	case LEVEL_ERROR: return ImVec4(0.95f, 0.35f, 0.35f, 1.0f);
	default: return ImVec4(0.40f, 0.65f, 0.95f, 1.0f);
	}
}

void Notify(ELevel eLevel, const std::string& kText)
{
	// The same one again: counted, not repeated.
	if (!g_kNotices.empty() && g_kNotices.back().m_eLevel == eLevel && g_kNotices.back().m_kText == kText)
	{
		SNotice& kLast = g_kNotices.back();
		kLast.m_iCount++;
		if (kLast.m_dStart >= 0.0)
			kLast.m_dStart = ImGui::GetTime() - FADE;
		return;
	}
	g_kNotices.push_back({eLevel, kText, -1.0, 1});
	if (g_kNotices.size() > MAX_NOTICES)
		g_kNotices.pop_front();
}

void ShowMessage(ELevel eLevel, const std::string& kTitle, const std::string& kText, std::vector<std::string> kButtons,
	std::function<void(int)> pfnAnswer)
{
	if (kButtons.empty())
		kButtons.push_back("OK");
	g_kMessages.push_back({eLevel, kTitle, kText, std::move(kButtons), std::move(pfnAnswer)});
}

bool IsMessageShown()
{
	return !g_kMessages.empty();
}

void DrawMessages()
{
	DrawMessage();
	DrawNotices();
}

void ClearMessages()
{
	g_kNotices.clear();
	g_kMessages.clear();
}
}
