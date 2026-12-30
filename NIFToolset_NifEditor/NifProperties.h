#pragma once
#include "NifDocument.h"
#include <functional>
#include <optional>
#include <string>

// What the user has just changed in the panel, to be done by CNifDocument::Change.
struct SPropertyChange
{
	std::string m_kLabel;
	std::string m_kMerge;
	std::function<void()> m_pfnApply;
};

// The widgets of an object, in the current ImGui window.
std::optional<SPropertyChange> DrawProperties(NiObject* pkObject);
