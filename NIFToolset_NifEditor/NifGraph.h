#pragma once
// The blocks around the selected one as nodes: who holds it on the left, what it holds on the right. A wire can be drawn
// from a slot to another block, or to the void to add a new block there.
#include "NifDocument.h"
#include "NifRules.h"
#include <imgui.h>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace ax::NodeEditor
{
	struct EditorContext;
}

struct SGraphAction
{
	enum EKind
	{
		SELECT,		// m_pkBlock
		ADD,		// a new block in m_eSlot of m_pkParent
		LINK,		// m_pkBlock goes in m_eSlot of m_pkParent
		REMOVE,		// m_pkBlock leaves m_pkParent
	} m_eKind;
	NiObject* m_pkParent = nullptr;
	NiObject* m_pkBlock = nullptr;
	ESlot m_eSlot = SLOT_NONE;
};

class CNifGraph
{
public:
	~CNifGraph();
	// In the current ImGui window. What the user asks for, to be done once all is drawn.
	std::optional<SGraphAction> Draw(const CNifDocument& kDocument, int iSelected);
	// The wire chosen by the user, to be cut. Nothing when it is a block that is chosen.
	std::optional<SGraphAction> TakeSelectedLink(const CNifDocument& kDocument);
	// Another file: nothing is kept from the last one.
	void Reset();

private:
	struct SNode
	{
		int m_iBlock;
		int m_iColumn;				// 0: the block in the middle
		float m_fRow = 0.0f;
		int m_iHidden = 0;			// what it holds and is not shown
	};
	struct SEdge
	{
		int m_iFrom;
		int m_iTo;
		ESlot m_eSlot;
	};

	void Build(const CNifDocument& kDocument);
	float Place(const CNifDocument& kDocument, int iBlock, int iColumn, float fRow);
	void DrawNode(const CNifDocument& kDocument, const SNode& kNode);
	std::optional<SGraphAction> HandleLinks(const CNifDocument& kDocument);

	ax::NodeEditor::EditorContext* m_pkContext = nullptr;
	std::vector<SNode> m_kNodes;
	std::map<int, size_t> m_kShown;		// block -> its place in m_kNodes
	std::vector<SEdge> m_kEdges;
	NiObject* m_pkCenter = nullptr;
	NiObject* m_pkSelected = nullptr;
	unsigned int m_uiRevision = 0;
	bool m_bPlace = false;
	bool m_bDeep = false;				// room for what the blocks on the right hold
	int m_iSelectedEdge = -1;
	int m_iFramesToFit = 0;
	ImVec2 m_kSize = ImVec2(0, 0);
};
