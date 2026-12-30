#include "SelfTest.h"
#include "Editor.h"
#include <filesystem>
#include <fstream>
#include <set>
#include <sstream>
#include <imgui.h>

int TestEdits(const std::string& kPath, const std::string& kReport)
{
	std::ofstream kOut(kReport, std::ios::app);
	int iFailed = 0, iAdded = 0, iRefused = 0;
	auto pfnFail = [&](const std::string& kText)
	{
		++iFailed;
		kOut << kPath << "\t" << kText << std::endl;
	};
	CNifDocument kDocument;
	std::string kError, kBackup;
	if (!kDocument.Open(kPath, kError))
	{
		pfnFail("open: " + kError);
		return iFailed;
	}
	// One block of each class is enough.
	std::set<std::string> kSeen;
	for (unsigned int uiBlock = 0; uiBlock < kDocument.GetBlocks().size(); ++uiBlock)
	{
		const std::string kType = kDocument.GetBlocks()[uiBlock].m_kType;
		if (!kSeen.insert(kType).second)
			continue;
		for (int iSlot = 0; iSlot < SLOT_COUNT; ++iSlot)
			for (const SChoice& kChoice : NifRules::GetChoices(kDocument.GetBlocks()[uiBlock].m_pkObject, (ESlot)iSlot))
			{
				if (kChoice.m_eVerdict == VERDICT_REFUSED)
				{
					++iRefused;
					continue;
				}
				const std::string kCase = kChoice.m_kClass + " in " + kType + ": ";
				const CBytes kBefore = kDocument.GetBytes();
				NiObject* pkNew = nullptr;
				kError.clear();
				if (!kDocument.Change("add", [&](std::string& kWhy)
				{
					pkNew = NifRules::Add(kDocument.GetBlocks()[uiBlock].m_pkObject, (ESlot)iSlot, kChoice.m_kClass, kWhy);
					return pkNew != nullptr;
				}, kError))
				{
					pfnFail(kCase + "add " + kError);
					continue;
				}
				++iAdded;
				if (kDocument.FindBlock(pkNew) < 0)
					pfnFail(kCase + "not written");
				const int iParent = kDocument.FindBlock(pkNew) < 0 ? -1 : kDocument.GetBlocks()[kDocument.FindBlock(pkNew)].m_iParent;
				NiObject* pkParent = iParent < 0 ? nullptr : kDocument.GetBlocks()[iParent].m_pkObject;
				if (!pkParent || !kDocument.Change("remove", [&](std::string& kWhy) { return NifRules::Remove(kDocument, pkParent, pkNew, kWhy); }, kError))
					pfnFail(kCase + "remove " + kError);
				else if (kDocument.GetBytes()->size() != kBefore->size())
					pfnFail(kCase + "leaves " + std::to_string((int)kDocument.GetBytes()->size() - (int)kBefore->size()) + " bytes");
				while (kDocument.GetBytes() != kBefore && kDocument.Undo())
					;
				if (*kDocument.GetBytes() != *kBefore)
					pfnFail(kCase + "undo");
			}
	}
	// The links the rules allow between the blocks of the file, 300 at most.
	int iLinked = 0;
	const size_t uiBlocks = kDocument.GetBlocks().size();
	for (size_t uiFrom = 0; uiFrom < uiBlocks && iLinked < 300; ++uiFrom)
		for (int iSlot = 0; iSlot < SLOT_COUNT; ++iSlot)
			for (size_t uiTo = 0; uiTo < uiBlocks && iLinked < 300; ++uiTo)
			{
				std::string kWhy;
				if (NifRules::CheckLink(kDocument.GetBlocks()[uiFrom].m_pkObject, (ESlot)iSlot, kDocument.GetBlocks()[uiTo].m_pkObject, kWhy) == VERDICT_REFUSED)
					continue;
				++iLinked;
				const CBytes kBefore = kDocument.GetBytes();
				const std::string kCase = "link " + std::to_string(uiFrom) + " " + SlotName((ESlot)iSlot) + " " + std::to_string(uiTo) + ": ";
				kError.clear();
				if (!kDocument.Change("link", [&](std::string& kText)
				{
					NiObject* pkFrom = kDocument.GetBlocks()[uiFrom].m_pkObject;
					NiObject* pkTo = kDocument.GetBlocks()[uiTo].m_pkObject;
					return NifRules::Link(pkFrom, (ESlot)iSlot, pkTo, kText) && NifRules::FindSlot(pkFrom, pkTo) == (ESlot)iSlot;
				}, kError))
					pfnFail(kCase + kError);
				while (kDocument.GetBytes() != kBefore && kDocument.Undo())
					;
				if (*kDocument.GetBytes() != *kBefore)
					pfnFail(kCase + "undo");
			}
	// An unchanged file is saved as it was, and the one it replaces is kept.
	const std::string kCopy = kReport + ".copy.nif";
	std::vector<char> kOriginal, kSaved;
	ReadBytes(kPath, kOriginal);
	std::error_code kCode;
	std::filesystem::remove(kCopy, kCode);
	if (!kDocument.Save(kCopy, kError, kBackup) || !ReadBytes(kCopy, kSaved) || kSaved != kOriginal || !kBackup.empty())
		pfnFail("save " + kError);
	kDocument.New();
	if (!kDocument.Save(kCopy, kError, kBackup) || !ReadBytes(kBackup, kSaved) || kSaved != kOriginal)
		pfnFail("backup " + kError);
	std::filesystem::remove(kBackup, kCode);
	std::filesystem::remove(kCopy, kCode);
	kOut << kPath << "\tdone: " << iAdded << " added, " << iRefused << " refused, " << iLinked << " linked, " << iFailed << " failed" << std::endl;
	return iFailed;
}

bool CScript::Step(CEditor& kEditor)
{
	ImGuiIO& kIO = ImGui::GetIO();
	if (m_kCommand.empty())
	{
		std::string kLine;
		if (!std::getline(m_kFile, kLine))
			return false;
		std::istringstream kWords(kLine);
		kWords >> m_kCommand >> std::ws;
		std::getline(kWords, m_kText);
		std::istringstream kNumbers(m_kText);
		for (float& f : m_af)
			kNumbers >> f;
		m_iFrame = 0;
	}
	const int i = m_iFrame++;
	bool bDone = false;
	if (m_kCommand == "click" || m_kCommand == "right" || m_kCommand == "double")
	{
		const int iButton = m_kCommand == "right" ? 1 : 0;
		kIO.AddMousePosEvent(m_af[0], m_af[1]);
		if (i == 2 || i == 4 || (m_kCommand == "double" && (i == 6 || i == 8)))
			kIO.AddMouseButtonEvent(iButton, i == 2 || i == 6);
		bDone = i == 12;
	}
	else if (m_kCommand == "drag")
	{
		const float f = std::clamp((i - 3) / 10.0f, 0.0f, 1.0f);
		kIO.AddMousePosEvent(m_af[0] + (m_af[2] - m_af[0]) * f, m_af[1] + (m_af[3] - m_af[1]) * f);
		if (i == 2 || i == 15)
			kIO.AddMouseButtonEvent(0, i == 2);
		bDone = i == 17;
	}
	else if (m_kCommand == "wheel")
	{
		kIO.AddMouseWheelEvent(0.0f, m_af[0]);
		bDone = true;
	}
	else if (m_kCommand == "text")
	{
		kIO.AddInputCharactersUTF8(m_kText.c_str());
		bDone = true;
	}
	else if (m_kCommand == "key" || m_kCommand == "ctrl")
	{
		ImGuiKey eKey = ImGuiKey_None;
		for (int iKey = ImGuiKey_NamedKey_BEGIN; iKey < ImGuiKey_NamedKey_END; ++iKey)
			if (m_kText == ImGui::GetKeyName((ImGuiKey)iKey))
				eKey = (ImGuiKey)iKey;
		if (m_kCommand == "ctrl" && (i == 0 || i == 6))
			kIO.AddKeyEvent(ImGuiMod_Ctrl, i == 0);
		if (i == 2 || i == 4)
			kIO.AddKeyEvent(eKey, i == 2);
		bDone = i == 8;
	}
	else if (m_kCommand == "select")
	{
		kEditor.Select((int)m_af[0]);
		bDone = true;
	}
	else if (m_kCommand == "open")
	{
		kEditor.Open(m_kText);
		bDone = true;
	}
	else if (m_kCommand == "wait")
		bDone = i >= (int)m_af[0];
	else if (m_kCommand == "shot")
	{
		if (i == 2)
			kEditor.Capture(m_kText);
		bDone = i == 4;
	}
	else if (m_kCommand == "quit")
		return false;
	else
		bDone = true;
	if (bDone)
		m_kCommand.clear();
	return true;
}
