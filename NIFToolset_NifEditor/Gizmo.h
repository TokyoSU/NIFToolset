#pragma once
// The handles over an object of the 3D view, to move, turn and scale it with the mouse.
#include <NiAVObject.h>
#include <imgui.h>
#include <optional>

class CNifView;

struct SGizmoChange
{
	NiPoint3 m_kMove = NiPoint3::ZERO;			// for its place in its parent
	NiMatrix3 m_kTurn = NiMatrix3::IDENTITY;	// before its own rotation
	float m_fScale = 1.0f;
	void Apply(NiAVObject* pkObject) const;
};

class CGizmo
{
public:
	enum EMode
	{
		GIZMO_NONE,
		GIZMO_MOVE,
		GIZMO_TURN,
		GIZMO_SCALE,		// the same on the three axes: Gamebryo has no other
	};
	EMode m_eMode = GIZMO_NONE;
	bool m_bLocal = false;		// along the axes of the object instead of those of the scene

	// pkObject: the one of the view, that follows the mouse. The change is given once, when the button is let go; Escape or
	// the other button gives it up. Ctrl goes by steps.
	std::optional<SGizmoChange> Draw(ImDrawList* pkList, const CNifView& kView, NiAVObject* pkObject);
	// The mouse is for the handles: not for the camera, nor to choose an object.
	bool HasMouse() const { return m_bMouse; }

private:
	enum { HANDLE_NONE = -1, HANDLE_PLANE = 3, HANDLE_SCALE = 6 };		// 0 to 2: an axis; 3 to 5: the plane across it
	void Compute(const CNifView& kView);

	bool m_bMouse = false;
	int m_iHeld = HANDLE_NONE;
	const void* m_pkHeld = nullptr;		// only compared
	SGizmoChange m_kChange;
	// When the button went down.
	NiPoint3 m_kOldMove;
	NiMatrix3 m_kOldTurn;
	float m_fOldScale = 1.0f;
	NiPoint3 m_kOrigin, m_akAxes[3];
	NiMatrix3 m_kParent;
	float m_fParent = 1.0f, m_fUnits = 1.0f;
	ImVec2 m_kMouse;
	float m_fStart = 0.0f;		// along the axis, or the angle
	NiPoint3 m_kStart;			// in the plane
	ImVec2 m_kTangent;			// on the screen, for a ring seen from its side: radians by pixel
	bool m_bTangent = false;
	float m_fTurned = 0.0f;
};
