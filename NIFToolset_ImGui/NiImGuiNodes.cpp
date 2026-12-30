#include "NiImGuiNodes.h"
#include <algorithm>
#include <imgui-node-editor/imgui_node_editor.h>
#include <imgui_internal.h>

namespace ed = ax::NodeEditor;

namespace NiImGui
{
namespace
{
	constexpr float NODE_ROUNDING = 7.0f;
	constexpr int PINS = 64;		// the numbers of a node: itself, its two arrows, its lines, and the last for the links
	constexpr size_t MOST_LINES = PINS - 4;
}

void CNodeGraph::Shutdown()
{
	if (m_pkEditor)
		ed::DestroyEditor(m_pkEditor);
	m_pkEditor = nullptr;
}

void CNodeGraph::Set(std::vector<SNode> kNodes, std::vector<SNodeLink> kLinks, bool bOther)
{
	m_kNodes = std::move(kNodes);
	m_kLinks = std::move(kLinks);
	std::string kShape;
	for (const SNode& kNode : m_kNodes)
		kShape += kNode.m_kKey + "|";
	if (bOther || kShape != m_kShape)
		m_iFramesToPlace = 2;		// a node has its size once drawn
	m_bShow = m_bShow || bOther;
	m_kShape = std::move(kShape);
	if (bOther)
		m_kSelected.clear();
}

void CNodeGraph::Arrange()
{
	m_iFramesToPlace = 2;
	m_bShow = true;
}

ImU32 CNodeGraph::ColorOf(const std::string& kType) const
{
	for (const SNodeType& kKnown : m_kTypes)
		if (kKnown.m_kType == kType)
			return kKnown.m_uiColor;
	return kType.empty() ? IM_COL32(235, 235, 235, 255) : IM_COL32(160, 165, 175, 255);
}

const std::string& CNodeGraph::NameOf(const std::string& kType) const
{
	for (const SNodeType& kKnown : m_kTypes)
		if (kKnown.m_kType == kType)
			return kKnown.m_kName;
	return kType;
}

int CNodeGraph::Number(const std::string& kKey)
{
	return m_kNumbers.try_emplace(kKey, int(m_kNumbers.size()) + 1).first->second;
}

// An arrow for what comes next, a point with its tip for a value; full when it is linked.
void CNodeGraph::DrawPoint(const std::string& kType, bool bFull) const
{
	const float fSize = ImGui::GetTextLineHeight(), fRadius = fSize * 0.27f;
	const ImVec2 kAt = ImGui::GetCursorScreenPos();
	const ImVec2 kMiddle(kAt.x + fSize * 0.42f, kAt.y + fSize * 0.52f);
	const ImU32 uiColor = ColorOf(kType), uiInside = IM_COL32(20, 21, 25, 255);
	ImDrawList* pkDraw = ImGui::GetWindowDrawList();
	if (kType.empty())
	{
		const float f = fSize * 0.30f;
		const ImVec2 akArrow[5] = {{kMiddle.x - f, kMiddle.y - f}, {kMiddle.x + f * 0.2f, kMiddle.y - f}, {kMiddle.x + f * 1.2f, kMiddle.y},
			{kMiddle.x + f * 0.2f, kMiddle.y + f}, {kMiddle.x - f, kMiddle.y + f}};
		pkDraw->AddConvexPolyFilled(akArrow, 5, bFull ? uiColor : uiInside);
		pkDraw->AddPolyline(akArrow, 5, uiColor, ImDrawFlags_Closed, fSize * 0.08f);
	}
	else
	{
		pkDraw->AddCircleFilled(kMiddle, fRadius, bFull ? uiColor : uiInside);
		pkDraw->AddCircle(kMiddle, fRadius, uiColor, 0, fSize * 0.11f);
		const float fTip = kMiddle.x + fRadius * 1.35f;
		pkDraw->AddTriangleFilled(ImVec2(fTip, kMiddle.y - fRadius * 0.6f), ImVec2(fTip + fRadius * 0.7f, kMiddle.y),
			ImVec2(fTip, kMiddle.y + fRadius * 0.6f), uiColor);
	}
	ImGui::Dummy(ImVec2(fSize, fSize));
}

void CNodeGraph::DrawLegend() const
{
	for (const SNodeType& kType : m_kTypes)
	{
		DrawPoint(kType.m_kType, true);
		ImGui::SameLine();
		ImGui::TextUnformatted(kType.m_kName.c_str());
	}
}

// The number of a point, by the name of its line; 0 when there is none.
int CNodeGraph::PinOf(const std::string& kKey, const std::string& kTag, bool bOutput, std::string& kType)
{
	for (const SNode& kNode : m_kNodes)
	{
		if (kNode.m_kKey != kKey)
			continue;
		const int iId = Number(kKey) * PINS;
		if (kTag.empty())
		{
			kType.clear();
			return kNode.m_bFlow ? iId + (bOutput ? 2 : 1) : 0;
		}
		for (size_t ui = 0; ui < kNode.m_kLines.size() && ui < MOST_LINES; ui++)
		{
			const SNodeLine& kLine = kNode.m_kLines[ui];
			if (kLine.m_bPoint && kLine.m_kTag == kTag && kLine.m_bOutput == bOutput)
			{
				kType = kLine.m_kType;
				return iId + 3 + int(ui);
			}
		}
	}
	return 0;
}

std::optional<SNodePoint> CNodeGraph::PointOf(int iPin, std::string& kType) const
{
	for (const SNode& kNode : m_kNodes)
	{
		const auto it = m_kNumbers.find(kNode.m_kKey);
		if (it == m_kNumbers.end() || it->second != iPin / PINS)
			continue;
		const int iPlace = iPin % PINS;
		if (iPlace == 1 || iPlace == 2)
		{
			kType.clear();
			return SNodePoint{kNode.m_kKey, "", iPlace == 2};
		}
		if (iPlace >= 3 && size_t(iPlace - 3) < kNode.m_kLines.size())
		{
			const SNodeLine& kLine = kNode.m_kLines[size_t(iPlace - 3)];
			kType = kLine.m_kType;
			return SNodePoint{kNode.m_kKey, kLine.m_kTag, kLine.m_bOutput};
		}
	}
	return {};
}

// The sizes of a node: its lines that come in at the left, those that go out at the right.
CNodeGraph::SWidths CNodeGraph::Measure(const SNode& kNode) const
{
	const float fPoint = ImGui::GetTextLineHeight(), fGap = ImGui::GetFontSize() * 0.3f;
	SWidths kWidths;
	for (const SNodeLine& kLine : kNode.m_kLines)
	{
		float fWidth = fPoint + fGap + ImGui::CalcTextSize(kLine.m_kName.c_str()).x;
		if (!kLine.m_bOutput && !kLine.m_kValue.empty())
			fWidth += fGap * 4.0f + ImGui::CalcTextSize(kLine.m_kValue.c_str()).x;
		float& fSide = kLine.m_bOutput ? kWidths.m_fRight : kWidths.m_fLeft;
		fSide = std::max(fSide, fWidth);
	}
	const float fBetween = kWidths.m_fLeft > 0.0f && kWidths.m_fRight > 0.0f ? fPoint * 1.2f : 0.0f;
	kWidths.m_fAll = std::max(kWidths.m_fLeft + fBetween + kWidths.m_fRight, ImGui::CalcTextSize(kNode.m_kTitle.c_str()).x + fPoint);
	return kWidths;
}

void CNodeGraph::DrawNode(const SNode& kNode, const std::set<int>& kLinked, SNodeEvents& kEvents)
{
	const int iId = Number(kNode.m_kKey) * PINS;
	const float fPoint = ImGui::GetTextLineHeight(), fGap = ImGui::GetFontSize() * 0.3f;
	const SWidths kWidths = Measure(kNode);
	const auto Point = [&](int iPin, bool bOutput, const std::string& kType)
	{
		ed::BeginPin(iPin, bOutput ? ed::PinKind::Output : ed::PinKind::Input);
		ed::PinPivotAlignment(ImVec2(bOutput ? 0.85f : 0.15f, 0.5f));
		DrawPoint(kType, kLinked.contains(iPin));
		ed::EndPin();
	};
	const auto Value = [&](const SNodeLine& kLine, int iLine)
	{
		const ImVec2 kAt = ImGui::GetCursorScreenPos(), kSize = ImGui::CalcTextSize(kLine.m_kValue.c_str());
		const ImVec2 kEnd(kAt.x + kSize.x + fGap * 2.0f, kAt.y + kSize.y);
		bool bHovered = false;
		if (kLine.m_bEditable)
		{
			ImGui::PushID(iId + iLine);
			if (ImGui::InvisibleButton("box", ImVec2(kEnd.x - kAt.x, kSize.y)))
				kEvents.m_kClicked = SNodePoint{kNode.m_kKey, kLine.m_kTag, false};
			bHovered = ImGui::IsItemHovered();
			ImGui::PopID();
		}
		else
			ImGui::Dummy(ImVec2(kEnd.x - kAt.x, kSize.y));
		ImDrawList* pkDraw = ImGui::GetWindowDrawList();
		pkDraw->AddRectFilled(kAt, kEnd, bHovered ? IM_COL32(45, 48, 54, 255) : IM_COL32(8, 8, 9, 255), 2.0f);
		pkDraw->AddRect(kAt, kEnd, kLine.m_bMissing ? IM_COL32(235, 140, 50, 255) : IM_COL32(170, 172, 178, bHovered ? 255 : 170), 2.0f);
		pkDraw->AddText(ImVec2(kAt.x + fGap, kAt.y), kLine.m_bMissing ? IM_COL32(245, 170, 90, 255) : IM_COL32(225, 228, 235, 255),
			kLine.m_kValue.c_str());
	};

	ed::BeginNode(iId);
	const float fLeft = ImGui::GetCursorPosX();
	ImGui::TextUnformatted(kNode.m_kTitle.c_str());
	const ImVec2 kHeadMin = ImGui::GetItemRectMin(), kHeadMax = ImGui::GetItemRectMax();
	ImGui::Dummy(ImVec2(kWidths.m_fAll, fGap));
	if (kNode.m_bFlow)
	{
		Point(iId + 1, false, "");
		ImGui::SameLine(0.0f, 0.0f);
		ImGui::SetCursorPosX(fLeft + kWidths.m_fAll - fPoint);
		Point(iId + 2, true, "");
	}
	for (int iSide = 0; iSide < 2; iSide++)
	{
		const bool bOutput = iSide == 1;
		if (bOutput)
			ImGui::SameLine(0.0f, 0.0f);
		ImGui::BeginGroup();
		for (size_t ui = 0; ui < kNode.m_kLines.size() && ui < MOST_LINES; ui++)
		{
			const SNodeLine& kLine = kNode.m_kLines[ui];
			if (kLine.m_bOutput != bOutput)
				continue;
			const int iPin = iId + 3 + int(ui);
			const char* const pcName = kLine.m_kName.c_str();
			if (bOutput)
			{
				ImGui::SetCursorPosX(fLeft + kWidths.m_fAll - fPoint - fGap - ImGui::CalcTextSize(pcName).x);
				ImGui::TextUnformatted(pcName);
				ImGui::SameLine(0.0f, fGap);
				Point(iPin, true, kLine.m_kType);
				continue;
			}
			if (kLine.m_bPoint)
				Point(iPin, false, kLine.m_kType);
			else
				ImGui::Dummy(ImVec2(fPoint, fPoint));
			ImGui::SameLine(0.0f, fGap);
			ImGui::TextUnformatted(pcName);
			if (!kLine.m_kValue.empty())
			{
				ImGui::SameLine(0.0f, fGap * 2.0f);
				Value(kLine, int(ui));
			}
		}
		ImGui::EndGroup();
	}
	ed::EndNode();
	const ImVec2 kMin = ImGui::GetItemRectMin(), kMax = ImGui::GetItemRectMax();
	if (!ImGui::IsItemVisible())
		return;
	// The title: its color, darker towards the right.
	ImDrawList* pkBack = ed::GetNodeBackgroundDrawList(iId);
	const ImVec2 kTitleMin(kMin.x + 1.0f, kMin.y + 1.0f), kTitleMax(kMax.x - 1.0f, kHeadMax.y + (kHeadMin.y - kMin.y) * 0.7f);
	const int iFirst = pkBack->VtxBuffer.Size;
	pkBack->AddRectFilled(kTitleMin, kTitleMax, kNode.m_uiColor, NODE_ROUNDING, ImDrawFlags_RoundCornersTop);
	const ImVec4 kColor = ImGui::ColorConvertU32ToFloat4(kNode.m_uiColor);
	ImGui::ShadeVertsLinearColorGradientKeepAlpha(pkBack, iFirst, pkBack->VtxBuffer.Size, kTitleMin, ImVec2(kTitleMax.x, kTitleMin.y),
		kNode.m_uiColor, ImGui::ColorConvertFloat4ToU32(ImVec4(kColor.x * 0.25f, kColor.y * 0.25f, kColor.z * 0.25f, 1.0f)));
	pkBack->AddLine(ImVec2(kTitleMin.x + NODE_ROUNDING, kTitleMin.y + 1.0f), ImVec2(kTitleMax.x - NODE_ROUNDING, kTitleMin.y + 1.0f),
		IM_COL32(255, 255, 255, 60));
}

// In columns, each one centered.
void CNodeGraph::Place()
{
	std::map<int, std::vector<const SNode*>> kColumns;
	for (const SNode& kNode : m_kNodes)
		kColumns[kNode.m_iColumn].push_back(&kNode);
	const float fGapX = 48.0f, fGapY = 14.0f;
	float fX = 0.0f;
	for (const auto& [iColumn, kNodes] : kColumns)
	{
		float fHeight = -fGapY, fWidth = 0.0f;
		for (const SNode* pkNode : kNodes)
		{
			const ImVec2 kSize = ed::GetNodeSize(Number(pkNode->m_kKey) * PINS);
			fHeight += kSize.y + fGapY;
			fWidth = std::max(fWidth, kSize.x);
		}
		float fY = -fHeight * 0.5f;
		for (const SNode* pkNode : kNodes)
		{
			ed::SetNodePosition(Number(pkNode->m_kKey) * PINS, ImVec2(fX, fY));
			fY += ed::GetNodeSize(Number(pkNode->m_kKey) * PINS).y + fGapY;
		}
		fX += fWidth + fGapX;
	}
}

void CNodeGraph::DragLinks(const std::function<std::string(const SNodePoint&, const SNodePoint&)>& pfnCheck, SNodeEvents& kEvents)
{
	if (ed::BeginCreate(ImVec4(1.0f, 1.0f, 1.0f, 1.0f), 2.5f))
	{
		const auto Refuse = [](const std::string& kWhy)
		{
			ed::RejectNewItem(ImVec4(0.95f, 0.3f, 0.3f, 1.0f), 2.5f);
			ed::Suspend();
			ImGui::SetTooltip("%s", kWhy.c_str());
			ed::Resume();
		};
		ed::PinId iFrom, iTo;
		if (ed::QueryNewLink(&iFrom, &iTo) && iFrom && iTo && iFrom != iTo)
		{
			std::string kFromType, kToType;
			std::optional<SNodePoint> kFrom = PointOf(int(iFrom.Get()), kFromType), kTo = PointOf(int(iTo.Get()), kToType);
			if (kFrom && kTo && !kFrom->m_bOutput)
			{
				std::swap(kFrom, kTo);
				std::swap(kFromType, kToType);
			}
			if (!kFrom || !kTo || kFrom->m_kNode == kTo->m_kNode)
				Refuse("Relie deux nodes différents");
			else if (kFrom->m_bOutput == kTo->m_bOutput)
				Refuse("Relie une sortie à une entrée");
			else if (kFromType != kToType)
				Refuse(NameOf(kFromType) + " et " + NameOf(kToType) + " ne vont pas ensemble");
			else if (const std::string kWhy = pfnCheck ? pfnCheck(*kFrom, *kTo) : std::string(); !kWhy.empty())
				Refuse(kWhy);
			else if (ed::AcceptNewItem(ImGui::ColorConvertU32ToFloat4(ColorOf(kFromType)), 3.0f))
				kEvents.m_kLinked = {*kFrom, *kTo};
		}
		ed::PinId iAlone;
		if (ed::QueryNewNode(&iAlone) && iAlone)
		{
			std::string kType;
			const std::optional<SNodePoint> kPoint = PointOf(int(iAlone.Get()), kType);
			if (!kPoint)
				ed::RejectNewItem();
			else if (ed::AcceptNewItem(ImGui::ColorConvertU32ToFloat4(ColorOf(kType)), 3.0f))
				kEvents.m_kDropped = kPoint;
		}
	}
	ed::EndCreate();
}

SNodeEvents CNodeGraph::Draw(const std::function<std::string(const SNodePoint&, const SNodePoint&)>& pfnCheck,
	const std::function<void(const SNodeEvents&)>& pfnPopups)
{
	SNodeEvents kEvents;
	const ImVec2 kSize = ImGui::GetContentRegionAvail();
	if (kSize.x < 40.0f || kSize.y < 40.0f)
		return kEvents;
	if (!m_pkEditor)
	{
		ed::Config kConfig;
		kConfig.SettingsFile = nullptr;
		m_pkEditor = ed::CreateEditor(&kConfig);
		m_iFramesToPlace = 2;
		m_bShow = true;
	}
	// Seen whole again when the window has another size.
	if (kSize.x != m_kSize.x || kSize.y != m_kSize.y)
	{
		m_kSize = kSize;
		m_bShow = true;
	}
	// imgui-node-editor 0.9.3 takes an empty first command of the window for its own and forgets to place its clip rectangle:
	// the canvas would stay empty. This makes the command not empty.
	const ImVec2 kCorner = ImGui::GetCursorScreenPos();
	ImGui::GetWindowDrawList()->AddRectFilled(kCorner, ImVec2(kCorner.x + kSize.x, kCorner.y + kSize.y), IM_COL32(37, 37, 37, 255));

	ed::SetCurrentEditor(m_pkEditor);
	ed::PushStyleVar(ed::StyleVar_NodePadding, ImVec4(10, 6, 10, 8));
	ed::PushStyleVar(ed::StyleVar_NodeRounding, NODE_ROUNDING);
	ed::PushStyleVar(ed::StyleVar_NodeBorderWidth, 1.0f);
	ed::PushStyleColor(ed::StyleColor_Bg, ImVec4(0.145f, 0.145f, 0.145f, 1.0f));
	ed::PushStyleColor(ed::StyleColor_Grid, ImVec4(0.0f, 0.0f, 0.0f, 0.35f));
	ed::PushStyleColor(ed::StyleColor_NodeBg, ImVec4(0.055f, 0.060f, 0.058f, 0.94f));
	ed::PushStyleColor(ed::StyleColor_NodeBorder, ImVec4(0.0f, 0.0f, 0.0f, 1.0f));
	ed::PushStyleColor(ed::StyleColor_SelNodeBorder, ImVec4(0.95f, 0.65f, 0.10f, 1.0f));		// orange, as in Unreal
	ed::EnableShortcuts(false);
	ed::Begin("nodes");

	struct SEnds
	{
		int m_iFrom, m_iTo;
		std::string m_kType;
	};
	std::vector<SEnds> kEnds;
	std::set<int> kLinked;
	for (const SNodeLink& kLink : m_kLinks)
	{
		std::string kFromType, kToType;
		const int iFrom = PinOf(kLink.m_kFrom, kLink.m_kFromTag, true, kFromType), iTo = PinOf(kLink.m_kTo, kLink.m_kToTag, false, kToType);
		if (!iFrom || !iTo)
			continue;
		kEnds.push_back({iFrom, iTo, kFromType});
		kLinked.insert({iFrom, iTo});
	}
	ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(8.0f, ImGui::GetFontSize() * 0.42f));
	for (const SNode& kNode : m_kNodes)
		DrawNode(kNode, kLinked, kEvents);
	ImGui::PopStyleVar();
	for (const SEnds& kEnd : kEnds)
		ed::Link(Number(std::to_string(kEnd.m_iFrom) + ">" + std::to_string(kEnd.m_iTo)) * PINS + PINS - 1, kEnd.m_iFrom, kEnd.m_iTo,
			ImGui::ColorConvertU32ToFloat4(ColorOf(kEnd.m_kType)), kEnd.m_kType.empty() ? 3.0f : 2.0f);

	DragLinks(pfnCheck, kEvents);
	if (m_iFramesToPlace > 0)
	{
		if (--m_iFramesToPlace == 0)
			Place();
	}
	else if (m_bShow)
	{
		ed::NavigateToContent(0.0f);
		m_bShow = false;
	}

	ed::NodeId iChosen;
	const bool bChosen = ed::GetSelectedNodes(&iChosen, 1) > 0;
	const ed::NodeId iOpened = ed::GetDoubleClickedNode();
	m_kSelected.clear();
	for (const SNode& kNode : m_kNodes)
	{
		const ed::NodeId iNode = Number(kNode.m_kKey) * PINS;
		if (bChosen && iNode == iChosen)
			m_kSelected = kNode.m_kKey;
		if (iOpened && iNode == iOpened)
			kEvents.m_kOpened = kNode.m_kKey;
	}
	if (!m_kSelected.empty() && ImGui::IsWindowFocused(ImGuiFocusedFlags_ChildWindows) && !ImGui::GetIO().WantTextInput &&
		ImGui::IsKeyPressed(ImGuiKey_Delete, false))
		kEvents.m_kRemoved = m_kSelected;

	ed::Suspend();
	kEvents.m_bMenu = ed::ShowBackgroundContextMenu();
	if (pfnPopups)
	{
		ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(10.0f, 8.0f));
		pfnPopups(kEvents);
		ImGui::PopStyleVar();
	}
	ed::Resume();
	ed::End();
	ed::PopStyleColor(5);
	ed::PopStyleVar(3);
	ed::SetCurrentEditor(nullptr);
	return kEvents;
}
}
