#pragma once
// The material of an object as nodes: its textures by slot, its colors, its transparency, and what animates them over time
// (moving UVs, changing images, colors and alpha). A link moves an animation or a texture to another place.
#include "NifDocument.h"
#include <NiImGuiNodes.h>
#include <functional>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>
#include <windows.h>

class CFields;
class NiAVObject;
class NiInterpolator;
class NiMaterialProperty;
class NiObjectNET;
class NiProperty;
class NiTexturingProperty;
class NiTimeController;

// To be done by CNifDocument::Change.
struct SMaterialChange
{
	std::string m_kLabel;
	std::string m_kMerge;
	std::function<bool(CNifDocument&, std::string&)> m_pfnApply;
};

class CMaterials
{
public:
	// Its window, about the object of the selected block. iSelected changes when a node is chosen.
	std::optional<SMaterialChange> Draw(HWND hWnd, const CNifDocument& kDocument, int& iSelected);
	// The object shown, or -1.
	int GetObject(const CNifDocument& kDocument) const { return kDocument.FindBlock(m_pkObject); }
	// The keys go here while the window has the focus.
	bool IsFocused() const { return m_bFocused; }
	// For --test, without a window: adds, moves and removes all that can be in the material of each object, reads each result
	// again from its bytes, then undoes. Returns the number of changes made.
	int Test(CNifDocument& kDocument, const std::function<void(const std::string&)>& pfnFail);
	// Before the end of ImGui.
	void Shutdown() { m_kGraph.Shutdown(); }

private:
	// What a line at the left can do.
	struct SInput
	{
		std::function<void(CFields&)> m_pfnEdit;	// the content of its popup
		std::string m_kAdd;							// what m_pfnAdd puts there, for the menu
		std::function<bool(CNifDocument&, std::string&)> m_pfnAdd;
		NiObjectNET* m_pkTarget = nullptr;
		int m_iMap = -1;
		int m_iMember = -1;
	};
	// What a node gives at the right, and how it goes away.
	struct SOutput
	{
		NiTimeController* m_pkController = nullptr;
		int m_iMap = -1;
		int m_iBlock = -1;
		std::string m_kRemove;
		std::function<bool(CNifDocument&, std::string&)> m_pfnRemove;
		std::string m_kKept;						// why it cannot be removed
	};
	using CPlace = std::pair<std::string, std::string>;		// a node and the tag of a line

	void FindObject(const CNifDocument& kDocument, int iSelected);
	void Build(const CNifDocument& kDocument);
	void BuildTextures(const CNifDocument& kDocument, NiTexturingProperty* pkProperty, NiImGui::SNode& kNode);
	void BuildMap(const CNifDocument& kDocument, NiTexturingProperty* pkProperty, unsigned int uiMap, const std::string& kProperty);
	void BuildMaterial(NiMaterialProperty* pkProperty, NiImGui::SNode& kNode);
	void BuildSettings(NiProperty* pkProperty, NiImGui::SNode& kNode);
	void BuildController(const CNifDocument& kDocument, NiTimeController* pkController, const std::string& kProperty);
	NiImGui::SNodeLine& AddInput(NiImGui::SNode& kNode, const char* pcTag, const char* pcName, const char* pcType, std::string kValue,
		SInput kInput);
	void Link(const std::string& kFrom, const std::string& kFromTag, const std::string& kTo, const std::string& kToTag);
	// Whether a link can be made, and makes it when bApply is set.
	std::string Connect(const NiImGui::SNodePoint& kFrom, const NiImGui::SNodePoint& kTo, bool bApply);
	// The buttons that copy the whole material.
	void DrawCopy(HWND hWnd, const CNifDocument& kDocument, std::optional<SMaterialChange>& kChange);
	void Popups(const NiImGui::SNodeEvents& kEvents, std::optional<SMaterialChange>& kChange);

	NiImGui::CNodeGraph m_kGraph;
	std::vector<NiImGui::SNode> m_kNodes;
	std::vector<NiImGui::SNodeLink> m_kLinks;
	std::map<CPlace, SInput> m_kInputs;
	std::map<std::string, SOutput> m_kOutputs;
	NiAVObject* m_pkObject = nullptr;		// only to find it in the document
	int m_iObject = -1;
	const void* m_pkLastSelected = nullptr;	// only compared
	unsigned int m_uiRevision = 0;
	int m_iLanguage = 0;					// of the nodes shown
	std::set<int> m_kShown;					// the blocks in the nodes
	std::string m_kLastNode;
	CPlace m_kPopup;
	std::string m_kShelfName;
	bool m_bFocused = false;
	// Over the 3D view, up to the menu, then back in its place.
	bool m_bLarge = false;
	bool m_bToFront = false;
	float m_afLarge[4] = {};
};
