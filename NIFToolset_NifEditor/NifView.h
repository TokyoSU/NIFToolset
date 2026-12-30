#pragma once
// The 3D view: its own copy of the scene, read from the bytes of the document with the streams and the textures of the
// renderer. The blocks have the same order in both, so an index is enough to go from one to the other.
#include "NifDocument.h"
#include <NiCamera.h>
#include <NiDX9Renderer.h>
#include <NiMesh.h>
#include <NiMeshCullingProcess.h>
#include <NiNode.h>
#include <NiVisibleArray.h>
#include <imgui.h>

class CNifView
{
public:
	bool Create(HWND hWnd, unsigned int uiWidth, unsigned int uiHeight, std::string& kError);
	void Shutdown();
	NiDX9Renderer* GetRenderer() const { return m_spRenderer; }

	// Reads the scene again when the document has changed. bNewFile: the camera goes to the model and the time to 0.
	void Sync(const CNifDocument& kDocument, bool bNewFile);
	void Reload() { m_bStale = true; }	// after an option that changes the copy
	void Resize(unsigned int uiWidth, unsigned int uiHeight);
	void Advance(float fSeconds);
	// In the frame of the renderer. The part of the window left to the scene, in pixels.
	void Draw(const ImVec4& kArea);
	// Over the scene and under the windows.
	void DrawOverlay(ImDrawList* pkList, int iSelected);

	enum EView
	{
		VIEW_FREE,		// in perspective, turned with the mouse
		VIEW_TOP,		// the others without perspective, as on a plan
		VIEW_FRONT,
		VIEW_SIDE,
	};
	void SetView(EView eView);
	EView GetView() const { return m_eView; }
	const ImVec4& GetArea() const { return m_kArea; }
	void Orbit(float fX, float fY);
	void Pan(float fX, float fY);
	void Zoom(float fSteps);
	// Plays a sequence of a .kf on the model, from its start and until Stop.
	void Play(const CBytes& kKf, int iSequence);
	void Stop();
	bool IsPlaying() const { return m_kAnimation != nullptr; }
	// The model under the animations of a .kf, which has none.
	bool SetModel(const std::string& kPath);
	const std::string& GetModel() const { return m_kModelPath; }
	// Between the scene and the window.
	bool Project(const NiPoint3& kPoint, ImVec2& kScreen) const;
	bool GetRay(const ImVec2& kScreen, NiPoint3& kFrom, NiPoint3& kDirection) const;
	float UnitsByPixel(const NiPoint3& kPoint) const;		// 0 behind the camera
	bool IsOf(const CNifDocument& kDocument) const;			// up to date
	void Focus(int iBlock);				// -1: the whole model
	// The block of the mesh under the mouse, -1 when there is none.
	int Pick(float fX, float fY);

	// The copy of a block of the document, nullptr when it has none.
	NiObject* GetObject(int iBlock) const { return iBlock >= 0 && iBlock < (int)m_kObjects.size() ? (NiObject*)m_kObjects[iBlock] : nullptr; }
	const std::vector<std::string>& GetMissingTextures() const { return m_kMissing; }
	const std::string& GetError() const { return m_kError; }
	float GetEndTime() const { return m_fEndTime; }

	std::vector<std::string> m_kTextureFolders;	// looked in after the folders around the file
	bool m_bPlaying = true;
	bool m_bLoop = true;				// otherwise the time stops at the end
	bool m_bLight = true;				// otherwise the same light from everywhere
	bool m_bWireframe = false;
	bool m_bGrid = true;
	bool m_bBones = false;
	bool m_bCollisions = false;
	bool m_bAxes = true;				// of the chosen object
	bool m_bHidden = false;				// draws the hidden objects too
	float m_fTime = 0.0f;
	ImVec4 m_kBackground = ImVec4(0.16f, 0.17f, 0.20f, 1.0f);

private:
	void ReadScene(const CNifDocument& kDocument);
	void FindTextures(const std::string& kPath);
	void Prepare(NiAVObject* pkObject);
	void StartSequence(NiAVObject* pkRoot);
	void PlaceCamera();
	void DrawGrid();
	NiAVObject* GetViewObject(int iBlock) const;
	NiBound GetBound(NiAVObject* pkObject) const;
	void Line(ImDrawList* pkList, const NiPoint3& kFrom, const NiPoint3& kTo, ImU32 uiColor, float fWidth = 1.0f) const;

	NiDX9RendererPtr m_spRenderer;
	NiCameraPtr m_spCamera;
	NiNodePtr m_spScene;				// the light of the editor, then the roots of the file
	CBytes m_kAnimation;
	int m_iSequence = 0;
	CBytes m_kModel;
	std::string m_kModelPath;
	NiMeshPtr m_spGrid;
	ImVec4 m_kGridBackground = ImVec4(0, 0, 0, 0);
	std::vector<NiObjectPtr> m_kObjects;	// by block
	std::vector<std::string> m_kMissing;
	std::string m_kError;
	NiVisibleArray m_kVisible;
	NiCullingProcess* m_pkCuller = nullptr;
	bool m_bStale = false;
	int m_iFramesToFocus = 0;
	unsigned int m_uiRevision = 0;
	unsigned int m_uiWidth = 0;
	unsigned int m_uiHeight = 0;
	ImVec4 m_kArea = ImVec4(0, 0, 1, 1);
	NiPoint3 m_kCenter = NiPoint3::ZERO;
	float m_fDistance = 10.0f;
	EView m_eView = VIEW_FREE;
	float m_fHeading = 0.7f;
	float m_fPitch = 0.35f;
	float m_fEndTime = 0.0f;
};
