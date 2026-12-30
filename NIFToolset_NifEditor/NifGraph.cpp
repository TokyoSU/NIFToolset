#include "NifGraph.h"
#include <NiImGuiMessages.h>
#include <imgui-node-editor/imgui_node_editor.h>
#include <algorithm>
#include <set>

namespace ed = ax::NodeEditor;

namespace
{
	constexpr float COLUMN = 330.0f, GAP = 18.0f, HEAD = 58.0f, PIN = 23.0f;
	constexpr int MAX_CHILDREN = 14, MAX_GRANDCHILDREN = 3, FEW_CHILDREN = 4;

	const ImVec4 SLOT_COLORS[] = {
		ImVec4(0.90f, 0.90f, 0.92f, 1.0f),	// child
		ImVec4(0.45f, 0.72f, 1.00f, 1.0f),	// property
		ImVec4(0.95f, 0.78f, 0.40f, 1.0f),	// extra data
		ImVec4(0.90f, 0.55f, 0.90f, 1.0f),	// controller
		ImVec4(1.00f, 0.92f, 0.45f, 1.0f),	// effect
		ImVec4(0.50f, 0.85f, 0.70f, 1.0f),	// modifier
		ImVec4(0.95f, 0.50f, 0.45f, 1.0f),	// collision
		ImVec4(0.55f, 0.55f, 0.60f, 1.0f),
		ImVec4(0.50f, 0.52f, 0.57f, 1.0f),	// a link that belongs to the type
	};

	// The objects are 16 bytes at least: an address leaves room for the numbers of its pins.
	uintptr_t NodeId(NiObject* pkObject) { return (uintptr_t)pkObject; }
	uintptr_t InputId(NiObject* pkObject) { return (uintptr_t)pkObject + 1; }
	uintptr_t OutputId(NiObject* pkObject, ESlot eSlot) { return (uintptr_t)pkObject + 2 + eSlot; }

	const SNifBlock* FindPin(const CNifDocument& kDocument, ed::PinId kPin, int& iPin)
	{
		for (const SNifBlock& kBlock : kDocument.GetBlocks())
		{
			const uintptr_t uiOffset = kPin.Get() - (uintptr_t)kBlock.m_pkObject;
			if (uiOffset >= 1 && uiOffset <= 2 + SLOT_NONE)
			{
				iPin = (int)uiOffset - 2;
				return &kBlock;
			}
		}
		return nullptr;
	}
}

CNifGraph::~CNifGraph()
{
	Reset();
}

void CNifGraph::Reset()
{
	if (m_pkContext)
		ed::DestroyEditor(m_pkContext);
	m_pkContext = nullptr;
	m_pkCenter = m_pkSelected = nullptr;
	m_kNodes.clear();
	m_kShown.clear();
	m_kEdges.clear();
}

// Puts a block and what it holds, from fRow down. Returns the height taken.
float CNifGraph::Place(const CNifDocument& kDocument, int iBlock, int iColumn, float fRow)
{
	const SNifBlock& kBlock = kDocument.GetBlocks()[iBlock];
	const size_t uiNode = m_kNodes.size();
	m_kNodes.push_back({iBlock, iColumn, fRow});
	m_kShown[iBlock] = uiNode;
	const int iMost = iColumn == 0 ? MAX_CHILDREN : iColumn == 1 && m_bDeep ? MAX_GRANDCHILDREN : 0;
	float fHeight = 0.0f;
	int iShown = 0;
	std::set<ESlot> kSlots;
	for (unsigned int uiLink : kBlock.m_kLinks)
	{
		if (uiLink >= kDocument.GetBlocks().size())
			continue;
		kSlots.insert(NifRules::FindSlot(kBlock.m_pkObject, kDocument.GetBlocks()[uiLink].m_pkObject));
		if (m_kShown.count((int)uiLink))
			continue;
		// A link to a node above (the target of a controller, a bone) is a wire, not something held.
		const bool bHeld = kDocument.GetBlocks()[uiLink].m_iParent == iBlock || NifRules::FindSlot(kBlock.m_pkObject,
			kDocument.GetBlocks()[uiLink].m_pkObject) != SLOT_NONE;
		if (!bHeld)
			continue;
		// The vertices say little here, and there are eight of them for a mesh.
		if (iShown >= iMost || kDocument.GetBlocks()[uiLink].m_kType == "NiDataStream")
		{
			++m_kNodes[uiNode].m_iHidden;
			continue;
		}
		++iShown;
		fHeight += Place(kDocument, (int)uiLink, iColumn + 1, fRow + fHeight) + GAP;
	}
	const float fOwn = HEAD + PIN * (float)(iColumn == 0 ? (int)SLOT_COUNT : (int)kSlots.size());
	const float fTaken = (std::max)(fHeight - GAP, fOwn);
	m_kNodes[uiNode].m_fRow = fRow + (fTaken - fOwn) * 0.5f;
	return fTaken;
}

void CNifGraph::Build(const CNifDocument& kDocument)
{
	m_kNodes.clear();
	m_kShown.clear();
	m_kEdges.clear();
	const int iCenter = kDocument.FindBlock(m_pkCenter);
	if (iCenter < 0)
		return;
	const std::vector<SNifBlock>& kBlocks = kDocument.GetBlocks();
	// Its holders first, for them not to be taken for something held.
	std::vector<int> kHolders;
	for (size_t ui = 0; ui < kBlocks.size(); ++ui)
		if ((int)ui != iCenter && ((int)ui == kBlocks[iCenter].m_iParent ||
			NifRules::FindSlot(kBlocks[ui].m_pkObject, m_pkCenter) != SLOT_NONE) && kHolders.size() < 12)
			kHolders.push_back((int)ui);
	for (int iHolder : kHolders)
		m_kShown[iHolder] = 0;
	m_bDeep = kBlocks[iCenter].m_kChildren.size() <= FEW_CHILDREN;
	const float fHeight = Place(kDocument, iCenter, 0, 0.0f);
	const float fStep = HEAD + PIN * 2 + GAP;
	float fRow = (fHeight - fStep * kHolders.size()) * 0.5f;
	for (int iHolder : kHolders)
	{
		m_kShown[iHolder] = m_kNodes.size();
		m_kNodes.push_back({iHolder, -1, fRow});
		fRow += fStep;
	}
	int iColumn = -2;
	for (int i = kBlocks[iCenter].m_iParent < 0 ? -1 : kBlocks[kBlocks[iCenter].m_iParent].m_iParent; i >= 0 && iColumn > -5; i = kBlocks[i].m_iParent)
		if (!m_kShown.count(i))
		{
			m_kShown[i] = m_kNodes.size();
			m_kNodes.push_back({i, iColumn--, (fHeight - fStep) * 0.5f});
		}
	for (const SNode& kNode : m_kNodes)
	{
		std::set<unsigned int> kDone;
		for (unsigned int uiLink : kBlocks[kNode.m_iBlock].m_kLinks)
			if (m_kShown.count((int)uiLink) && kDone.insert(uiLink).second)
				m_kEdges.push_back({kNode.m_iBlock, (int)uiLink, NifRules::FindSlot(kBlocks[kNode.m_iBlock].m_pkObject, kBlocks[uiLink].m_pkObject)});
	}
	m_bPlace = true;
}

void CNifGraph::DrawNode(const CNifDocument& kDocument, const SNode& kNode)
{
	const SNifBlock& kBlock = kDocument.GetBlocks()[kNode.m_iBlock];
	NiObject* pkObject = kBlock.m_pkObject;
	if (m_bPlace)
		ed::SetNodePosition(NodeId(pkObject), ImVec2(kNode.m_iColumn * COLUMN, kNode.m_fRow));
	const bool bCenter = pkObject == m_pkCenter;
	ed::PushStyleColor(ed::StyleColor_NodeBorder, bCenter ? ImVec4(0.95f, 0.65f, 0.25f, 1.0f) : ImVec4(0.35f, 0.37f, 0.42f, 1.0f));
	ed::BeginNode(NodeId(pkObject));
	ed::BeginPin(InputId(pkObject), ed::PinKind::Input);
	ImGui::BulletText("%s", kBlock.m_kType.c_str());
	ed::EndPin();
	const std::string kName = kBlock.m_kName.size() > 28 ? kBlock.m_kName.substr(0, 27) + "..." : kBlock.m_kName;
	ImGui::TextDisabled("%d  %s", kNode.m_iBlock, kName.c_str());
	for (int i = 0; i <= SLOT_NONE; ++i)
	{
		const ESlot eSlot = (ESlot)i;
		int iCount = 0;
		for (const SEdge& kEdge : m_kEdges)
			iCount += kEdge.m_iFrom == kNode.m_iBlock && kEdge.m_eSlot == eSlot;
		if (!iCount && !(bCenter && eSlot != SLOT_NONE && NifRules::HasSlot(pkObject, eSlot)))
			continue;
		const char* pcLabel = eSlot == SLOT_NONE ? "Liens du type" : SlotName(eSlot);
		const float fRight = 210.0f - ImGui::CalcTextSize(pcLabel).x;
		ImGui::Dummy(ImVec2((std::max)(1.0f, fRight), 1.0f));
		ImGui::SameLine();
		ed::BeginPin(OutputId(pkObject, eSlot), ed::PinKind::Output);
		ImGui::TextColored(SLOT_COLORS[eSlot], "%s", pcLabel);
		ImGui::SameLine();
		const float fSize = ImGui::GetTextLineHeight();
		const ImVec2 kPlace = ImGui::GetCursorScreenPos();
		ImGui::GetWindowDrawList()->AddCircleFilled(ImVec2(kPlace.x + fSize * 0.4f, kPlace.y + fSize * 0.5f), fSize * 0.28f,
			ImGui::GetColorU32(SLOT_COLORS[eSlot]));
		ImGui::Dummy(ImVec2(fSize * 0.8f, fSize));
		ed::EndPin();
	}
	if (kNode.m_iHidden)
		ImGui::TextDisabled("+ %d autre(s), double-clic", kNode.m_iHidden);
	ed::EndNode();
	ed::PopStyleColor();
}

std::optional<SGraphAction> CNifGraph::HandleLinks(const CNifDocument& kDocument)
{
	std::optional<SGraphAction> kAction;
	std::string kTip;
	bool bBad = false;
	if (ed::BeginCreate(ImVec4(1, 1, 1, 1), 2.0f))
	{
		ed::PinId kFrom, kTo;
		if (ed::QueryNewLink(&kFrom, &kTo) && kFrom && kTo)
		{
			int iFrom = -1, iTo = -1;
			const SNifBlock* pkFrom = FindPin(kDocument, kFrom, iFrom);
			const SNifBlock* pkTo = FindPin(kDocument, kTo, iTo);
			if (iFrom < 0)	// drawn from the input of the block
			{
				std::swap(pkFrom, pkTo);
				std::swap(iFrom, iTo);
			}
			std::string kReason;
			if (!pkFrom || !pkTo || iFrom < 0 || iTo >= 0 || iFrom >= SLOT_COUNT)
			{
				bBad = true;
				kTip = "Relie une sortie (à droite) à l'entrée d'un autre bloc (à gauche).";
				ed::RejectNewItem(ImVec4(1, 0.35f, 0.3f, 1), 2.0f);
			}
			else
			{
				const EVerdict eVerdict = NifRules::CheckLink(pkFrom->m_pkObject, (ESlot)iFrom, pkTo->m_pkObject, kReason);
				bBad = eVerdict == VERDICT_REFUSED;
				kTip = kReason.empty() ? "Relier" : kReason;
				if (bBad)
					ed::RejectNewItem(ImVec4(1, 0.35f, 0.3f, 1), 2.0f);
				else if (ed::AcceptNewItem(eVerdict == VERDICT_WARNING ? ImVec4(1, 0.75f, 0.3f, 1) : ImVec4(0.4f, 1, 0.5f, 1), 3.0f))
					kAction = SGraphAction{SGraphAction::LINK, pkFrom->m_pkObject, pkTo->m_pkObject, (ESlot)iFrom};
			}
		}
		ed::PinId kNew;
		if (ed::QueryNewNode(&kNew))
		{
			int iPin = -1;
			const SNifBlock* pkFrom = FindPin(kDocument, kNew, iPin);
			if (pkFrom && iPin >= 0 && iPin < SLOT_COUNT)
			{
				kTip = "Ajouter un nouveau bloc ici";
				if (ed::AcceptNewItem())
					kAction = SGraphAction{SGraphAction::ADD, pkFrom->m_pkObject, nullptr, (ESlot)iPin};
			}
			else
				ed::RejectNewItem();
		}
	}
	ed::EndCreate();
	if (!kTip.empty())
	{
		ed::Suspend();
		ImGui::BeginTooltip();
		ImGui::TextColored(NiImGui::LevelColor(bBad ? NiImGui::LEVEL_ERROR : NiImGui::LEVEL_SUCCESS), "%s", kTip.c_str());
		ImGui::EndTooltip();
		ed::Resume();
	}
	return kAction;
}

std::optional<SGraphAction> CNifGraph::TakeSelectedLink(const CNifDocument& kDocument)
{
	if (m_iSelectedEdge < 0 || m_iSelectedEdge >= (int)m_kEdges.size() || m_uiRevision != kDocument.GetRevision())
		return {};
	const SEdge kEdge = m_kEdges[m_iSelectedEdge];
	m_iSelectedEdge = -1;
	return SGraphAction{SGraphAction::REMOVE, kDocument.GetBlocks()[kEdge.m_iFrom].m_pkObject, kDocument.GetBlocks()[kEdge.m_iTo].m_pkObject, kEdge.m_eSlot};
}

std::optional<SGraphAction> CNifGraph::Draw(const CNifDocument& kDocument, int iSelected)
{
	std::optional<SGraphAction> kAction;
	// The canvas never recovers from a view without a size.
	const ImVec2 kSize = ImGui::GetContentRegionAvail();
	if (kSize.x < 60.0f || kSize.y < 60.0f)
		return kAction;
	if (kSize.x != m_kSize.x || kSize.y != m_kSize.y)
	{
		m_kSize = kSize;
		m_iFramesToFit = (std::max)(m_iFramesToFit, m_kNodes.empty() ? 3 : m_iFramesToFit);
	}
	if (!m_pkContext)
	{
		ed::Config kConfig;
		kConfig.SettingsFile = nullptr;
		m_pkContext = ed::CreateEditor(&kConfig);
	}
	if (iSelected < 0 || iSelected >= (int)kDocument.GetBlocks().size())
	{
		ImGui::TextDisabled("Choisis un bloc.");
		return kAction;
	}
	NiObject* pkSelected = kDocument.GetBlocks()[iSelected].m_pkObject;
	const bool bNewSelection = pkSelected != m_pkSelected;
	if (m_uiRevision != kDocument.GetRevision() || bNewSelection)
	{
		m_uiRevision = kDocument.GetRevision();
		if (kDocument.FindBlock(m_pkCenter) < 0 || bNewSelection)
		{
			m_pkCenter = pkSelected;
			m_iFramesToFit = 3;
		}
		Build(kDocument);
	}
	// imgui-node-editor 0.9.3 takes an empty first command of the window for its own and forgets to place its clip
	// rectangle: the canvas would stay empty. This makes the command not empty.
	const ImVec2 kCorner = ImGui::GetCursorScreenPos();
	ImGui::GetWindowDrawList()->AddRectFilled(kCorner, ImVec2(kCorner.x + kSize.x, kCorner.y + kSize.y), ImGui::GetColorU32(ImGuiCol_WindowBg));
	ed::SetCurrentEditor(m_pkContext);
	ed::EnableShortcuts(false);		// the keys are those of the editor
	ed::Begin("nodes");
	if (m_bPlace)
		ed::ClearSelection();	// the wires have new numbers
	for (const SNode& kNode : m_kNodes)
		DrawNode(kDocument, kNode);
	const bool bPlaced = m_bPlace;
	m_bPlace = false;
	for (size_t ui = 0; ui < m_kEdges.size(); ++ui)
		ed::Link(ui + 1, OutputId(kDocument.GetBlocks()[m_kEdges[ui].m_iFrom].m_pkObject, m_kEdges[ui].m_eSlot),
			InputId(kDocument.GetBlocks()[m_kEdges[ui].m_iTo].m_pkObject), SLOT_COLORS[m_kEdges[ui].m_eSlot],
			m_kEdges[ui].m_eSlot == SLOT_NONE ? 1.0f : 2.0f);
	kAction = HandleLinks(kDocument);
	m_iSelectedEdge = -1;
	ed::LinkId kLink;
	if (ed::GetSelectedLinks(&kLink, 1) == 1 && kLink.Get() <= m_kEdges.size())
		m_iSelectedEdge = (int)kLink.Get() - 1;
	if (bNewSelection || bPlaced)
	{
		m_pkSelected = pkSelected;
		ed::SelectNode(NodeId(pkSelected));
	}
	else if (!kAction && ed::HasSelectionChanged())
	{
		ed::NodeId kNode;
		if (ed::GetSelectedNodes(&kNode, 1) == 1)
			for (const SNifBlock& kBlock : kDocument.GetBlocks())
				if (NodeId(kBlock.m_pkObject) == kNode.Get() && kBlock.m_pkObject != pkSelected)
				{
					m_pkSelected = kBlock.m_pkObject;
					kAction = SGraphAction{SGraphAction::SELECT, nullptr, kBlock.m_pkObject};
				}
	}
	if (const ed::NodeId kOpened = ed::GetDoubleClickedNode())
		for (const SNifBlock& kBlock : kDocument.GetBlocks())
			if (NodeId(kBlock.m_pkObject) == kOpened.Get() && kBlock.m_pkObject != m_pkCenter)
			{
				m_pkCenter = kBlock.m_pkObject;
				m_iFramesToFit = 3;
				m_uiRevision = 0;	// built again at the next frame
			}
	// The nodes have their size once drawn.
	if (m_iFramesToFit > 0 && --m_iFramesToFit == 0)
		ed::NavigateToContent(0.12f);
	ed::End();
	ed::SetCurrentEditor(nullptr);
	return kAction;
}
