#include "Gizmo.h"
#include "NifView.h"
#include <algorithm>
#include <cmath>
#include <functional>

namespace
{
	const float AXIS_PIXELS = 90.0f, NEAR_PIXELS = 7.0f;
	const int RING_POINTS = 64;
	const ImU32 COLORS[] = {IM_COL32(240, 80, 80, 255), IM_COL32(100, 220, 100, 255), IM_COL32(90, 140, 255, 255)};
	const ImU32 HOVERED = IM_COL32(255, 220, 90, 255);

	float DistanceTo(const ImVec2& kFrom, const ImVec2& kTo, const ImVec2& kPoint)
	{
		const float fX = kTo.x - kFrom.x, fY = kTo.y - kFrom.y, fLength = fX * fX + fY * fY;
		const float f = fLength > 0.0f ? std::clamp(((kPoint.x - kFrom.x) * fX + (kPoint.y - kFrom.y) * fY) / fLength, 0.0f, 1.0f) : 0.0f;
		return std::hypot(kFrom.x + fX * f - kPoint.x, kFrom.y + fY * f - kPoint.y);
	}

	// The turn that goes from the first axis to the second one around the third.
	NiMatrix3 Around(const NiPoint3& k, float fAngle)
	{
		const float c = std::cos(fAngle), s = std::sin(fAngle), t = 1.0f - c;
		NiMatrix3 kOut;
		kOut.SetRow(0, t * k.x * k.x + c, t * k.x * k.y - s * k.z, t * k.x * k.z + s * k.y);
		kOut.SetRow(1, t * k.x * k.y + s * k.z, t * k.y * k.y + c, t * k.y * k.z - s * k.x);
		kOut.SetRow(2, t * k.x * k.z - s * k.y, t * k.y * k.z + s * k.x, t * k.z * k.z + c);
		return kOut;
	}

	bool OnPlane(const NiPoint3& kFrom, const NiPoint3& kDirection, const NiPoint3& kOrigin, const NiPoint3& kNormal, NiPoint3& kHit)
	{
		const float fAcross = kDirection.Dot(kNormal);
		if (std::fabs(fAcross) < 1.0e-4f)
			return false;
		kHit = kFrom + kDirection * ((kOrigin - kFrom).Dot(kNormal) / fAcross);
		return true;
	}

	// Where the ray passes the nearest to the axis, along it.
	bool OnAxis(const NiPoint3& kFrom, const NiPoint3& kDirection, const NiPoint3& kOrigin, const NiPoint3& kAxis, float& fAt)
	{
		const float fBoth = kAxis.Dot(kDirection), fAcross = 1.0f - fBoth * fBoth;
		if (fAcross < 1.0e-4f)
			return false;
		const NiPoint3 k = kFrom - kOrigin;
		fAt = (k.Dot(kAxis) - fBoth * k.Dot(kDirection)) / fAcross;
		return true;
	}

	float Stepped(float f, float fStep)
	{
		return ImGui::GetIO().KeyCtrl ? std::round(f / fStep) * fStep : f;
	}
}

void SGizmoChange::Apply(NiAVObject* pkObject) const
{
	pkObject->SetTranslate(pkObject->GetTranslate() + m_kMove);
	pkObject->SetRotate(m_kTurn * pkObject->GetRotate());
	pkObject->SetScale(pkObject->GetScale() * m_fScale);
}

void CGizmo::Compute(const CNifView& kView)
{
	const ImVec2 kMouse = ImGui::GetIO().MousePos;
	NiPoint3 kFrom, kDirection;
	if (!kView.GetRay(kMouse, kFrom, kDirection))
		return;
	// A round number of about 20 pixels.
	const float fStep = std::pow(10.0f, std::round(std::log10(m_fUnits * 20.0f)));
	NiPoint3 kMove = NiPoint3::ZERO;
	if (m_iHeld == HANDLE_SCALE)
		m_kChange.m_fScale = (std::max)(0.01f, Stepped(std::exp((kMouse.x - m_kMouse.x) / 150.0f), 0.1f));
	else if (m_eMode == GIZMO_TURN)
	{
		const NiPoint3& kAxis = m_akAxes[m_iHeld];
		float fAngle = m_fTurned;
		NiPoint3 kHit;
		if (m_bTangent)
			fAngle = (kMouse.x - m_kMouse.x) * m_kTangent.x + (kMouse.y - m_kMouse.y) * m_kTangent.y;
		else if (OnPlane(kFrom, kDirection, m_kOrigin, kAxis, kHit))
		{
			kHit -= m_kOrigin;
			fAngle = std::atan2(kHit.Dot(m_akAxes[(m_iHeld + 2) % 3]), kHit.Dot(m_akAxes[(m_iHeld + 1) % 3])) - m_fStart;
			// More than a turn is possible.
			fAngle += std::round((m_fTurned - fAngle) / NI_TWO_PI) * NI_TWO_PI;
		}
		m_fTurned = fAngle;
		m_kChange.m_kTurn = Around(m_kParent.Transpose() * kAxis, Stepped(fAngle, NI_PI / 12.0f));
	}
	else if (m_iHeld < HANDLE_PLANE)
	{
		float fAt = 0.0f;
		if (!OnAxis(kFrom, kDirection, m_kOrigin, m_akAxes[m_iHeld], fAt))
			return;
		kMove = m_akAxes[m_iHeld] * Stepped(fAt - m_fStart, fStep);
	}
	else
	{
		const int iAcross = m_iHeld - HANDLE_PLANE;
		NiPoint3 kHit;
		if (!OnPlane(kFrom, kDirection, m_kOrigin, m_akAxes[iAcross], kHit))
			return;
		for (int i = 1; i < 3; ++i)
			kMove += m_akAxes[(iAcross + i) % 3] * Stepped((kHit - m_kStart).Dot(m_akAxes[(iAcross + i) % 3]), fStep);
	}
	m_kChange.m_kMove = m_kParent.Transpose() * kMove / m_fParent;
}

std::optional<SGizmoChange> CGizmo::Draw(ImDrawList* pkList, const CNifView& kView, NiAVObject* pkObject)
{
	m_bMouse = false;
	if (m_iHeld != HANDLE_NONE && pkObject != m_pkHeld)
		m_iHeld = HANDLE_NONE;		// the scene was read again
	if (m_eMode == GIZMO_NONE || !pkObject)
		return {};
	const ImGuiIO& kIO = ImGui::GetIO();
	const ImVec4& kArea = kView.GetArea();
	const NiPoint3 kOrigin = pkObject->GetWorldTranslate();
	const float fUnits = kView.UnitsByPixel(kOrigin), fSize = fUnits * AXIS_PIXELS;
	ImVec2 kCenter;
	if (fUnits <= 0.0f || !kView.Project(kOrigin, kCenter))
		return {};
	NiPoint3 akAxes[3] = {NiPoint3::UNIT_X, NiPoint3::UNIT_Y, NiPoint3::UNIT_Z};
	if (m_bLocal)
		for (int i = 0; i < 3; ++i)
			pkObject->GetWorldRotate().GetCol(i, akAxes[i]);
	// While it turns, the handles stay as they were.
	if (m_iHeld != HANDLE_NONE)
		std::copy(m_akAxes, m_akAxes + 3, akAxes);

	pkList->PushClipRect(ImVec2(kArea.x, kArea.y), ImVec2(kArea.z, kArea.w));
	const bool bFree = !kIO.WantCaptureMouse && kIO.MousePos.x >= kArea.x && kIO.MousePos.x < kArea.z && kIO.MousePos.y >= kArea.y && kIO.MousePos.y < kArea.w;
	int iHovered = HANDLE_NONE;
	float fNear = NEAR_PIXELS;
	NiPoint3 kGrabbed;		// on a ring, from its center
	const auto ColorOf = [&](int iHandle)
	{
		return (m_iHeld == HANDLE_NONE ? iHovered : m_iHeld) == iHandle ? HOVERED : COLORS[iHandle % 3];
	};
	const auto Try = [&](int iHandle, float fDistance)
	{
		if (!bFree || fDistance >= fNear)
			return false;
		fNear = fDistance;
		iHovered = iHandle;
		return true;
	};

	if (m_eMode == GIZMO_SCALE)
	{
		const float fBox = 9.0f;
		if (bFree && std::fabs(kIO.MousePos.x - kCenter.x) < fBox + 4.0f && std::fabs(kIO.MousePos.y - kCenter.y) < fBox + 4.0f)
			iHovered = HANDLE_SCALE;
		if (bFree && std::fabs(std::hypot(kIO.MousePos.x - kCenter.x, kIO.MousePos.y - kCenter.y) - AXIS_PIXELS * 0.6f) < NEAR_PIXELS)
			iHovered = HANDLE_SCALE;
		const ImU32 uiColor = iHovered == HANDLE_SCALE || m_iHeld == HANDLE_SCALE ? HOVERED : IM_COL32(225, 225, 230, 255);
		pkList->AddRectFilled(ImVec2(kCenter.x - fBox, kCenter.y - fBox), ImVec2(kCenter.x + fBox, kCenter.y + fBox), uiColor, 2.0f);
		pkList->AddCircle(kCenter, AXIS_PIXELS * 0.6f, uiColor, 0, 3.0f);
	}
	else if (m_eMode == GIZMO_TURN)
	{
		NiPoint3 kFrom, kLook;
		kView.GetRay(kCenter, kFrom, kLook);
		// Only the half in front, except for a ring seen from its axis.
		const auto Ring = [&](int iAxis, const std::function<void(const ImVec2&, const ImVec2&, const NiPoint3&)>& pfnPart)
		{
			for (int i = 0; i < RING_POINTS; ++i)
			{
				NiPoint3 ak[2];
				ImVec2 ak2[2];
				bool bSeen = true;
				for (int j = 0; j < 2; ++j)
				{
					const float f = (i + j) * NI_TWO_PI / RING_POINTS;
					ak[j] = (akAxes[(iAxis + 1) % 3] * std::cos(f) + akAxes[(iAxis + 2) % 3] * std::sin(f)) * fSize;
					bSeen &= ak[j].Dot(kLook) < fSize * 0.05f && kView.Project(kOrigin + ak[j], ak2[j]);
				}
				if (bSeen)
					pfnPart(ak2[0], ak2[1], (ak[0] + ak[1]) * 0.5f);
			}
		};
		for (int iAxis = 0; iAxis < 3; ++iAxis)
			Ring(iAxis, [&](const ImVec2& kA, const ImVec2& kB, const NiPoint3& kAt)
			{
				if (Try(iAxis, DistanceTo(kA, kB, kIO.MousePos)))
					kGrabbed = kAt;
			});
		for (int iAxis = 0; iAxis < 3; ++iAxis)
			Ring(iAxis, [&](const ImVec2& kA, const ImVec2& kB, const NiPoint3&) { pkList->AddLine(kA, kB, ColorOf(iAxis), 3.0f); });
	}
	else
	{
		ImVec2 akEnds[3], akSquares[3][4];
		bool abEnds[3], abSquares[3];
		for (int i = 0; i < 3; ++i)
		{
			abEnds[i] = kView.Project(kOrigin + akAxes[i] * fSize, akEnds[i]);
			abSquares[i] = true;
			const NiPoint3 kU = akAxes[(i + 1) % 3] * fSize, kV = akAxes[(i + 2) % 3] * fSize;
			const float aaf[4][2] = {{0.25f, 0.25f}, {0.5f, 0.25f}, {0.5f, 0.5f}, {0.25f, 0.5f}};
			for (int j = 0; j < 4; ++j)
				abSquares[i] &= kView.Project(kOrigin + kU * aaf[j][0] + kV * aaf[j][1], akSquares[i][j]);
			// Seen from the side, it is only a line that hides the axes.
			const ImVec2* k = akSquares[i];
			const float fSurface = std::fabs((k[2].x - k[0].x) * (k[3].y - k[1].y) - (k[3].x - k[1].x) * (k[2].y - k[0].y)) * 0.5f;
			abSquares[i] &= fSurface > 60.0f;
			if (abEnds[i])
				Try(i, DistanceTo(kCenter, akEnds[i], kIO.MousePos));
		}
		for (int i = 0; i < 3; ++i)
			if (abSquares[i])
			{
				int iSide = 0;
				for (int j = 0; j < 4; ++j)
				{
					const ImVec2 &kA = akSquares[i][j], &kB = akSquares[i][(j + 1) % 4];
					iSide += (kB.x - kA.x) * (kIO.MousePos.y - kA.y) - (kB.y - kA.y) * (kIO.MousePos.x - kA.x) > 0.0f ? 1 : -1;
				}
				if (std::abs(iSide) == 4)
					Try(HANDLE_PLANE + i, 3.0f);
			}
		for (int i = 0; i < 3; ++i)
		{
			if (abSquares[i])
				pkList->AddConvexPolyFilled(akSquares[i], 4, (ColorOf(HANDLE_PLANE + i) & ~IM_COL32_A_MASK) | IM_COL32(0, 0, 0, 130));
			if (!abEnds[i])
				continue;
			const ImVec2& kEnd = akEnds[i];
			const float fLength = std::hypot(kEnd.x - kCenter.x, kEnd.y - kCenter.y);
			pkList->AddLine(kCenter, kEnd, ColorOf(i), 3.0f);
			if (fLength > 10.0f)
			{
				const ImVec2 k((kEnd.x - kCenter.x) / fLength, (kEnd.y - kCenter.y) / fLength);
				pkList->AddTriangleFilled(ImVec2(kEnd.x + k.x * 14.0f, kEnd.y + k.y * 14.0f), ImVec2(kEnd.x - k.y * 6.0f, kEnd.y + k.x * 6.0f),
					ImVec2(kEnd.x + k.y * 6.0f, kEnd.y - k.x * 6.0f), ColorOf(i));
			}
		}
	}
	pkList->PopClipRect();

	if (m_iHeld == HANDLE_NONE)
	{
		m_bMouse = iHovered != HANDLE_NONE;
		if (!m_bMouse || !ImGui::IsMouseClicked(ImGuiMouseButton_Left))
			return {};
		m_iHeld = iHovered;
		m_pkHeld = pkObject;
		m_kChange = SGizmoChange();
		m_kOldMove = pkObject->GetTranslate();
		m_kOldTurn = pkObject->GetRotate();
		m_fOldScale = pkObject->GetScale();
		m_kOrigin = kOrigin;
		std::copy(akAxes, akAxes + 3, m_akAxes);
		const NiNode* pkParent = pkObject->GetParent();
		m_kParent = pkParent ? pkParent->GetWorldRotate() : NiMatrix3::IDENTITY;
		m_fParent = pkParent && pkParent->GetWorldScale() > 0.0f ? pkParent->GetWorldScale() : 1.0f;
		m_fUnits = fUnits;
		m_kMouse = kIO.MousePos;
		m_fTurned = 0.0f;
		NiPoint3 kFrom, kDirection, kHit;
		kView.GetRay(m_kMouse, kFrom, kDirection);
		if (m_eMode == GIZMO_TURN)
		{
			const NiPoint3& kAxis = m_akAxes[m_iHeld];
			m_bTangent = std::fabs(kDirection.Dot(kAxis)) < 0.3f || !OnPlane(kFrom, kDirection, kOrigin, kAxis, kHit);
			if (m_bTangent)
			{
				ImVec2 kA, kB;
				const float fTurn = 0.05f;
				const NiPoint3 kNext = Around(kAxis, fTurn) * kGrabbed;
				m_kTangent = ImVec2(0.0f, 0.0f);
				if (kView.Project(kOrigin + kGrabbed, kA) && kView.Project(kOrigin + kNext, kB))
				{
					const ImVec2 k(kB.x - kA.x, kB.y - kA.y);
					const float fSquare = (std::max)(1.0f, k.x * k.x + k.y * k.y);
					m_kTangent = ImVec2(k.x / fSquare * fTurn, k.y / fSquare * fTurn);
				}
			}
			else
				m_fStart = std::atan2((kHit - kOrigin).Dot(m_akAxes[(m_iHeld + 2) % 3]), (kHit - kOrigin).Dot(m_akAxes[(m_iHeld + 1) % 3]));
		}
		else if (m_iHeld < HANDLE_PLANE)
			OnAxis(kFrom, kDirection, kOrigin, m_akAxes[m_iHeld], m_fStart);
		else if (m_iHeld < HANDLE_SCALE)
			OnPlane(kFrom, kDirection, kOrigin, m_akAxes[m_iHeld - HANDLE_PLANE], m_kStart);
		return {};
	}

	m_bMouse = true;
	const bool bCancel = ImGui::IsKeyPressed(ImGuiKey_Escape, false) || ImGui::IsMouseClicked(ImGuiMouseButton_Right);
	if (kIO.MouseDown[0] && !bCancel)
		Compute(kView);
	pkObject->SetTranslate(m_kOldMove);
	pkObject->SetRotate(m_kOldTurn);
	pkObject->SetScale(m_fOldScale);
	if (bCancel)
	{
		m_iHeld = HANDLE_NONE;
		return {};
	}
	m_kChange.Apply(pkObject);
	if (kIO.MouseDown[0])
		return {};
	m_iHeld = HANDLE_NONE;
	if (kIO.MouseDragMaxDistanceSqr[0] < 4.0f)
	{
		// Only a click.
		pkObject->SetTranslate(m_kOldMove);
		pkObject->SetRotate(m_kOldTurn);
		pkObject->SetScale(m_fOldScale);
		return {};
	}
	return m_kChange;
}
