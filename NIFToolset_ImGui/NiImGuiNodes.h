#pragma once
// Nodes with the look of the Blueprints, over imgui-node-editor: a colored title, the values that come in at the left, those
// that go out at the right, points colored by what they carry and boxes to click. It draws and says what the user did; the
// program owns the data, builds the nodes from it and changes it.
#include <functional>
#include <imgui.h>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace ax::NodeEditor
{
	struct EditorContext;
}

namespace NiImGui
{
	// What a point carries. Two points go together when they have the same type. The empty type is the arrow of what comes next;
	// "[]" before a type is an array of it, with its color and a grid for its point.
	struct SNodeType
	{
		std::string m_kType;
		std::string m_kName;		// for the user
		ImU32 m_uiColor = IM_COL32(160, 165, 175, 255);
	};

	struct SNodeLine
	{
		std::string m_kName;
		std::string m_kValue;		// in a box, for a line at the left; empty: no box
		std::string m_kTag;			// its name for the links and the events, one of each in a node and side
		std::string m_kType;
		bool m_bPoint = true;		// false: a text, or a value that cannot be linked
		bool m_bOutput = false;
		bool m_bEditable = false;	// its box can be clicked
		bool m_bMissing = false;	// its box is orange
		bool m_bEntry = false;		// its name is part of its point, to be clicked with it: the entry of an array
	};

	struct SNode
	{
		std::string m_kKey;			// one of each; a node keeps its place while its key stays
		std::string m_kTitle;
		ImU32 m_uiColor = IM_COL32(90, 95, 105, 255);
		int m_iColumn = 0;
		bool m_bFlow = false;		// the two arrows under the title, with an empty tag
		std::vector<SNodeLine> m_kLines;	// 124 at most
		bool m_bFaded = false;		// out of use: placed in a row under the others
		std::string m_kGroup;		// the nodes of a group are side by side when there are more than 4 of them
		float m_fImage = 0.0f;		// the side of a square under the lines, 0 for none
		bool m_bImageLeft = false;	// it is at the left of the lines instead
		std::function<void(float)> m_pfnImage;	// draws in it, the cursor is at its corner
	};

	struct SNodeLink
	{
		std::string m_kFrom, m_kFromTag, m_kTo, m_kToTag;
	};

	enum ENodeLayout
	{
		NODES_CENTERED,		// each column
		NODES_TOP,
		NODES_STEPS,		// the nodes with arrows on one line, the others of their column under them
	};

	struct SNodePoint
	{
		std::string m_kNode, m_kTag;
		bool m_bOutput = false;
	};

	struct SNodeEvents
	{
		std::optional<SNodePoint> m_kClicked;	// a box
		std::optional<SNodePoint> m_kDropped;	// a link let go in the empty
		std::optional<std::pair<SNodePoint, SNodePoint>> m_kLinked;		// from an output to an input
		std::string m_kOpened;					// a node, by a double click
		std::string m_kRemoved;					// a node, by the key Delete
		bool m_bMenu = false;					// a right click in the empty
		std::optional<SNodePoint> m_kContext;	// a right click on a point, or on a node: with an empty tag
		std::optional<SNodeLink> m_kUnlinked;	// a link, by Alt and a click, or by the key Delete
	};

	class CNodeGraph
	{
	public:
		CNodeGraph() = default;
		CNodeGraph(const CNodeGraph&) = delete;
		CNodeGraph& operator=(const CNodeGraph&) = delete;
		// Before the end of ImGui.
		~CNodeGraph() { Shutdown(); }
		void Shutdown();

		void SetTypes(std::vector<SNodeType> kTypes) { m_kTypes = std::move(kTypes); }
		// The nodes to draw from now on. bOther: they are about something else, and are all placed and shown again; otherwise the
		// nodes moved by hand stay where they are, unless there are others than before.
		void Set(std::vector<SNode> kNodes, std::vector<SNodeLink> kLinks, bool bOther);
		void Arrange();
		void SetLayout(ENodeLayout eLayout) { m_eLayout = eLayout; }
		// For what this class says to the user itself, in French.
		void SetTranslate(std::function<std::string(const std::string&)> pfnTranslate) { m_pfnTranslate = std::move(pfnTranslate); }

		// Fills what is left of the current window. pfnCheck: why two points of the same type do not go together, empty when they
		// do. pfnPopups: the place to open and draw popups, for the canvas has its own coordinates.
		SNodeEvents Draw(const std::function<std::string(const SNodePoint&, const SNodePoint&)>& pfnCheck = nullptr,
			const std::function<void(const SNodeEvents&)>& pfnPopups = nullptr);
		// The colors and their names, in the current window or tooltip.
		void DrawLegend() const;
		const std::string& GetSelected() const { return m_kSelected; }

	private:
		struct SWidths
		{
			float m_fLeft = 0.0f, m_fRight = 0.0f, m_fAll = 0.0f;
		};
		ImU32 ColorOf(const std::string& kType) const;
		std::string NameOf(const std::string& kType) const;
		void DrawPoint(const std::string& kType, bool bFull) const;
		int Number(const std::string& kKey);
		int PinOf(const std::string& kKey, const std::string& kTag, bool bOutput, std::string& kType);
		std::optional<SNodePoint> PointOf(int iPin, std::string& kType) const;
		SWidths Measure(const SNode& kNode) const;
		void DrawNode(const SNode& kNode, const std::set<int>& kLinked, SNodeEvents& kEvents);
		void DragLinks(const std::function<std::string(const SNodePoint&, const SNodePoint&)>& pfnCheck, SNodeEvents& kEvents);
		void CutLinks(SNodeEvents& kEvents);
		std::string Say(const char* pcText) const { return m_pfnTranslate ? m_pfnTranslate(pcText) : pcText; }
		void Place();

		ax::NodeEditor::EditorContext* m_pkEditor = nullptr;
		std::vector<SNodeType> m_kTypes;
		std::vector<SNode> m_kNodes;
		std::vector<SNodeLink> m_kLinks;
		std::map<std::string, int> m_kNumbers;
		std::string m_kSelected, m_kShape;
		std::map<int, SNodeLink> m_kDrawn;		// the links by their numbers
		std::function<std::string(const std::string&)> m_pfnTranslate;
		ENodeLayout m_eLayout = NODES_CENTERED;
		int m_iFramesToPlace = 0;
		bool m_bShow = false;
		ImVec2 m_kSize;
	};
}
