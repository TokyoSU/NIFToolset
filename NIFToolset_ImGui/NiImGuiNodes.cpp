#include "NiImGuiNodes.h"
#include <algorithm>
#include <cfloat>
#include <climits>
#include <imgui-node-editor/imgui_node_editor.h>
#include <imgui_internal.h>

namespace ed = ax::NodeEditor;

namespace NiImGui
{
namespace
{
	constexpr float NODE_ROUNDING = 7.0f;
	constexpr int PINS = 128;		// the numbers of a node: itself, its two arrows, its lines, and the last for the links
	constexpr size_t MOST_LINES = PINS - 4;

	bool IsArray(const std::string& kType)
	{
		return kType.starts_with("[]");
	}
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
	if (IsArray(kType))
		return ColorOf(kType.substr(2));
	for (const SNodeType& kKnown : m_kTypes)
		if (kKnown.m_kType == kType)
			return kKnown.m_uiColor;
	return kType.empty() ? IM_COL32(235, 235, 235, 255) : IM_COL32(160, 165, 175, 255);
}

std::string CNodeGraph::NameOf(const std::string& kType) const
{
	if (IsArray(kType))
		return "Array : " + NameOf(kType.substr(2));
	for (const SNodeType& kKnown : m_kTypes)
		if (kKnown.m_kType == kType)
			return kKnown.m_kName;
	return kType;
}

int CNodeGraph::Number(const std::string& kKey)
{
	return m_kNumbers.try_emplace(kKey, int(m_kNumbers.size()) + 1).first->second;
}

// An arrow for what comes next, a point with its tip for a value, a grid for an array; full when it is linked.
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
	else if (IsArray(kType))
	{
		const float fStep = fSize * 0.27f, fHalf = fSize * 0.09f;
		for (int i = 0; i < 9; i++)
		{
			const ImVec2 kDot(kMiddle.x + float(i % 3 - 1) * fStep, kMiddle.y + float(i / 3 - 1) * fStep);
			if (bFull || i != 4)
				pkDraw->AddRectFilled(ImVec2(kDot.x - fHalf, kDot.y - fHalf), ImVec2(kDot.x + fHalf, kDot.y + fHalf), uiColor);
		}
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
	if (!kNode.m_bImageLeft)
		kWidths.m_fAll = std::max(kWidths.m_fAll, kNode.m_fImage);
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
	const float fShift = kNode.m_bImageLeft && kNode.m_fImage > 0.0f ? kNode.m_fImage + fGap * 2.0f : 0.0f;
	const float fStart = ImGui::GetCursorPosX(), fLeft = fStart + fShift;
	ImGui::TextUnformatted(kNode.m_kTitle.c_str());
	const ImVec2 kHeadMin = ImGui::GetItemRectMin(), kHeadMax = ImGui::GetItemRectMax();
	ImGui::Dummy(ImVec2(kWidths.m_fAll + fShift, fGap));
	if (kNode.m_bFlow)
	{
		Point(iId + 1, false, "");
		ImGui::SameLine(0.0f, 0.0f);
		ImGui::SetCursorPosX(fLeft + kWidths.m_fAll - fPoint);
		Point(iId + 2, true, "");
	}
	if (kNode.m_bFaded)
		ImGui::PushStyleVar(ImGuiStyleVar_Alpha, 0.5f);
	// Its place is kept whatever is drawn in it.
	const auto Image = [&]()
	{
		const ImVec2 kAt = ImGui::GetCursorScreenPos();
		if (kNode.m_pfnImage)
		{
			ImGui::PushID(iId);
			kNode.m_pfnImage(kNode.m_fImage);
			ImGui::PopID();
			ImGui::SetCursorScreenPos(kAt);
		}
		ImGui::Dummy(ImVec2(kNode.m_fImage, kNode.m_fImage));
	};
	if (fShift > 0.0f)
	{
		Image();
		ImGui::SameLine(0.0f, fGap * 2.0f);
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
			if (kLine.m_bEntry)
			{
				const ImVec2 kAt = ImGui::GetCursorScreenPos();
				ed::BeginPin(iPin, ed::PinKind::Input);
				ed::PinPivotRect(ImVec2(kAt.x + fPoint * 0.15f, kAt.y + fPoint * 0.5f), ImVec2(kAt.x + fPoint * 0.15f, kAt.y + fPoint * 0.5f));
				DrawPoint(kLine.m_kType, kLinked.contains(iPin));
			}
			else if (kLine.m_bPoint)
				Point(iPin, false, kLine.m_kType);
			else
				ImGui::Dummy(ImVec2(fPoint, fPoint));
			ImGui::SameLine(0.0f, fGap);
			ImGui::TextUnformatted(pcName);
			if (kLine.m_bEntry)
				ed::EndPin();
			if (!kLine.m_kValue.empty())
			{
				ImGui::SameLine(0.0f, fGap * 2.0f);
				Value(kLine, int(ui));
			}
		}
		ImGui::EndGroup();
	}
	if (kNode.m_fImage > 0.0f && !kNode.m_bImageLeft)
		Image();
	if (kNode.m_bFaded)
		ImGui::PopStyleVar();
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

// In columns. The arrows between two rows of a group need room to go back to the left.
void CNodeGraph::Place()
{
	const float fGapX = 48.0f, fGapY = 14.0f, fGapRow = 34.0f;
	const auto Id = [&](const SNode* pkNode) { return ed::NodeId(Number(pkNode->m_kKey) * PINS); };
	const auto Size = [&](const SNode* pkNode) { return ed::GetNodeSize(Id(pkNode)); };
	std::map<int, std::vector<std::vector<const SNode*>>> kColumns;		// the rows of each column
	std::map<std::string, size_t> kCounts;
	for (const SNode& kNode : m_kNodes)
		if (!kNode.m_bFaded)
			kCounts[kNode.m_kGroup]++;
	const auto Side = [&](const std::string& kGroup) { return std::max<size_t>(2, (kCounts[kGroup] + 9) / 10); };
	for (const SNode& kNode : m_kNodes)
	{
		if (kNode.m_bFaded)
			continue;
		std::vector<std::vector<const SNode*>>& kRows = kColumns[kNode.m_iColumn];
		if (!kNode.m_kGroup.empty() && kCounts[kNode.m_kGroup] > 4 && !kRows.empty() && kRows.back().size() < Side(kNode.m_kGroup) && kRows.back()[0]->m_kGroup == kNode.m_kGroup)
			kRows.back().push_back(&kNode);
		else
			kRows.push_back({&kNode});
	}
	// The line of the steps goes through the columns that have none: what is there is under it too.
	int iFirstStep = INT_MAX, iLastStep = INT_MIN;
	float fUnder = 0.0f;
	for (const auto& [iColumn, kRows] : kColumns)
		if (m_eLayout == NODES_STEPS && kRows[0][0]->m_bFlow)
		{
			iFirstStep = std::min(iFirstStep, iColumn);
			iLastStep = std::max(iLastStep, iColumn);
			fUnder = std::max(fUnder, Size(kRows[0][0]).y * 0.5f + fGapRow);
		}
	float fX = 0.0f, fBottom = 0.0f;
	std::map<int, float> kLefts;
	for (const auto& [iColumn, kRows] : kColumns)
	{
		float fHeight = 0.0f;
		std::vector<float> kWidths;		// of the nodes side by side
		std::vector<float> kHeights;
		const bool bSteps = m_eLayout == NODES_STEPS && kRows[0][0]->m_bFlow;
		for (size_t ui = 0; ui < kRows.size(); ui++)
		{
			const SNode& kNode = *kRows[ui][0];
			const SNode* const pkNext = ui + 1 < kRows.size() ? kRows[ui + 1][0] : nullptr;
			float fRow = 0.0f;
			kWidths.resize(std::max(kWidths.size(), kRows[ui].size()));
			for (size_t i = 0; i < kRows[ui].size(); i++)
			{
				fRow = std::max(fRow, Size(kRows[ui][i]).y);
				kWidths[i] = std::max(kWidths[i], Size(kRows[ui][i]).x);
			}
			const bool bRoom = pkNext && ((kNode.m_bFlow && !kNode.m_kGroup.empty() && !pkNext->m_kGroup.empty()) || (bSteps && kNode.m_bFlow != pkNext->m_bFlow));
			kHeights.push_back(fRow + (!pkNext ? 0.0f : bRoom ? fGapRow : fGapY));
			if (!bSteps || kNode.m_bFlow)
				fHeight += kHeights.back();
		}
		float fY = m_eLayout == NODES_TOP ? 0.0f : !bSteps && iColumn > iFirstStep && iColumn < iLastStep ? fUnder : -fHeight * 0.5f;
		for (size_t ui = 0; ui < kRows.size(); ui++)
		{
			float fLeft = fX;
			for (size_t i = 0; i < kRows[ui].size(); i++)
			{
				ed::SetNodePosition(Id(kRows[ui][i]), ImVec2(fLeft, fY));
				fLeft += kWidths[i] + fGapX;
			}
			fY += kHeights[ui];
		}
		fBottom = std::max(fBottom, fY);
		kLefts[iColumn] = fX;
		for (const float fWidth : kWidths)
			fX += fWidth + fGapX;
	}
	float fFaded = -FLT_MAX;
	for (const SNode& kNode : m_kNodes)
		if (kNode.m_bFaded)
		{
			const auto it = kLefts.lower_bound(kNode.m_iColumn);
			fFaded = std::max(fFaded, it == kLefts.end() ? fX : it->second);
			ed::SetNodePosition(Id(&kNode), ImVec2(fFaded, fBottom + fGapX));
			fFaded += Size(&kNode).x + fGapX;
		}
}

// The links the user takes away. They stay drawn until the program gives the nodes again.
void CNodeGraph::CutLinks(SNodeEvents& kEvents)
{
	if (ed::BeginDelete())
	{
		ed::LinkId iLink;
		while (ed::QueryDeletedLink(&iLink))
		{
			ed::RejectDeletedItem();
			if (const auto it = m_kDrawn.find(int(iLink.Get())); it != m_kDrawn.end())
				kEvents.m_kUnlinked = it->second;
		}
		ed::NodeId iNode;
		while (ed::QueryDeletedNode(&iNode))
			ed::RejectDeletedItem();		// m_kRemoved
	}
	ed::EndDelete();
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
				Refuse(Say("Relie deux nodes différents"));
			else if (kFrom->m_bOutput == kTo->m_bOutput)
				Refuse(Say("Relie une sortie à une entrée"));
			else if (kFromType != kToType)
				Refuse(NameOf(kFromType) + Say(" et ") + NameOf(kToType) + Say(" ne vont pas ensemble"));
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
		const SNodeLink* m_pkLink;
	};
	std::vector<SEnds> kEnds;
	std::set<int> kLinked;
	for (const SNodeLink& kLink : m_kLinks)
	{
		std::string kFromType, kToType;
		const int iFrom = PinOf(kLink.m_kFrom, kLink.m_kFromTag, true, kFromType), iTo = PinOf(kLink.m_kTo, kLink.m_kToTag, false, kToType);
		if (!iFrom || !iTo)
			continue;
		kEnds.push_back({iFrom, iTo, kFromType, &kLink});
		kLinked.insert({iFrom, iTo});
	}
	ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(8.0f, ImGui::GetFontSize() * 0.42f));
	for (const SNode& kNode : m_kNodes)
		DrawNode(kNode, kLinked, kEvents);
	ImGui::PopStyleVar();
	m_kDrawn.clear();
	for (const SEnds& kEnd : kEnds)
	{
		const int iLink = Number(std::to_string(kEnd.m_iFrom) + ">" + std::to_string(kEnd.m_iTo)) * PINS + PINS - 1;
		ed::Link(iLink, kEnd.m_iFrom, kEnd.m_iTo, ImGui::ColorConvertU32ToFloat4(ColorOf(kEnd.m_kType)), kEnd.m_kType.empty() ? 3.0f : 2.0f);
		m_kDrawn[iLink] = *kEnd.m_pkLink;
	}

	DragLinks(pfnCheck, kEvents);
	CutLinks(kEvents);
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
	if (ImGui::IsWindowFocused(ImGuiFocusedFlags_ChildWindows) && !ImGui::GetIO().WantTextInput && ImGui::IsKeyPressed(ImGuiKey_Delete, false))
	{
		// The shortcuts of the editor are off, for they would take the keys of the program: its links are taken away here.
		ed::LinkId iLink;
		if (!m_kSelected.empty())
			kEvents.m_kRemoved = m_kSelected;
		else if (ed::GetSelectedLinks(&iLink, 1) > 0)
			if (const auto it = m_kDrawn.find(int(iLink.Get())); it != m_kDrawn.end())
				kEvents.m_kUnlinked = it->second;
	}

	ed::Suspend();
	ed::PinId iPin;
	ed::NodeId iNode;
	std::string kType;
	if (ed::ShowPinContextMenu(&iPin))
		kEvents.m_kContext = PointOf(int(iPin.Get()), kType);
	else if (ed::ShowNodeContextMenu(&iNode))
	{
		for (const SNode& kNode : m_kNodes)
			if (ed::NodeId(Number(kNode.m_kKey) * PINS) == iNode)
				kEvents.m_kContext = SNodePoint{kNode.m_kKey, "", false};
	}
	else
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
