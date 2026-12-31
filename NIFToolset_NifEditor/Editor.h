#pragma once
#include "Animations.h"
#include "Folder.h"
#include "Gizmo.h"
#include "Materials.h"
#include "Model.h"
#include "NifDocument.h"
#include "NifProperties.h"
#include "NifRules.h"
#include "NifView.h"
#include "Search.h"
#include "Settings.h"
#include <functional>
#include <string>

// The windows of the editor.
class CEditor
{
public:
	void LoadSettings(const std::string& kFile) { m_kSettings.Load(kFile); }
	bool Create(HWND hWnd, unsigned int uiWidth, unsigned int uiHeight, std::string& kError);
	void Shutdown();
	void Frame(float fSeconds);
	void Resize(unsigned int uiWidth, unsigned int uiHeight) { m_kView.Resize(uiWidth, uiHeight); }

	bool Open(const std::string& kPath);
	// The same for a file chosen by the user, kept in the list of the last ones.
	void OpenRecent(const std::string& kPath);
	// After a crash: the changes not saved, in a file beside the first. Empty when there is nothing to keep.
	std::string Rescue() const;
	// Asks first when there are changes to lose, then calls pfnNext.
	void AskThen(std::function<void()> pfnNext);
	bool WantsQuit() const { return m_bQuit; }
	void Quit() { AskThen([this] { m_bQuit = true; }); }
	void Select(int iBlock);
	// The next frame goes to a .png file too.
	void Capture(const std::string& kPath) { m_kCapture = kPath; }
	void ShowAdd(ESlot eSlot);
	void ShowImport(const std::string& kPath);
	void ShowFront(const char* pcWindow) { m_pcFront = pcWindow; m_iFramesToFront = 3; }

private:
	void DrawMenu();
	void DrawTree();
	void DrawBlock(unsigned int uiBlock);
	void DrawPanel();
	void DrawAdd();
	void DrawStatus();
	void DrawToolbar();
	void DrawGizmo();
	void DrawFile();
	void TellProblems();
	void HandleView(const ImVec4& kArea);
	void HandleKeys();

	void DrawImport();
	void Import();
	bool ImportReplace();
	void AskReplace();
	bool OpenFile(const std::string& kPath);
	bool SaveAnimations();
	void AskOpen();
	void DrawRecent();
	void Save(bool bAsk, std::function<void()> pfnNext = nullptr);
	void SaveTo(const std::string& kPath, const std::function<void()>& pfnNext);
	bool Change(const std::string& kLabel, const std::function<bool(std::string&)>& pfnChange, const std::string& kMerge = {});
	void Undo(bool bRedo);
	void RemoveSelected();
	bool Copy();
	void Paste();
	void Duplicate();
	void Move(int iBlock, int iTarget);
	NiObject* GetSelected() const;
	void SetTitle();

	HWND m_hWnd = nullptr;
	CNifDocument m_kDocument;
	CNifView m_kView;
	CAnimations m_kAnimations;
	CMaterials m_kMaterials;
	CGizmo m_kGizmo;
	ImFont* m_pkIcons = nullptr;		// those of Windows; without them the toolbar has words
	int m_iSelected = -1;
	bool m_bScrollToSelected = false;
	std::string m_kFilter;
	int m_iMoved = -1, m_iMovedTo = -1;	// dropped on another one in the tree
	std::string m_kTitle;
	std::string m_kViewError;			// what was already said about the 3D view
	std::vector<std::string> m_kMissing;
	CSettings m_kSettings;
	CFolder m_kFolder;
	CSearch m_kSearch;
	int m_iLanguage = -1;				// the one just chosen
	std::string m_kCapture;
	bool m_bCaptureView = false;		// the 3D view only
	bool m_bQuit = false;
	bool m_bNewLayout = false;
	int m_iFramesToFront = 0;			// before this window comes in front
	const char* m_pcFront = "###Matériau";

	std::string m_kImport;				// the model to import, while its window is shown
	std::string m_kImportTo;
	enum EImport
	{
		IMPORT_NEW,			// to a new .nif
		IMPORT_INSIDE,		// under the chosen node
		IMPORT_REPLACE,		// in the place of the chosen mesh
	};
	EImport m_eImport = IMPORT_NEW;
	std::vector<std::string> m_kImportMeshes;
	SReplaceOptions m_kReplaceOptions;
	bool m_bOpenImport = false;
	SImportOptions m_kImportOptions;
	bool m_bShowAdd = false;
	ESlot m_eAddSlot = SLOT_PROPERTY;
	std::string m_kAddFilter;
	std::string m_kAddClass;
	std::vector<SChoice> m_kChoices;
};
