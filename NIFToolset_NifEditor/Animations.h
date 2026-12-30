#pragma once
// The animations of the model: the sequences of a .kfm, or those of the .kf that is open. A click plays them on the model.
#include "KfmFile.h"
#include "NifDocument.h"
#include "NifView.h"
#include <deque>
#include <map>
#include <string>
#include <vector>

class CAnimations
{
public:
	void Reset();
	bool Open(const std::string& kPath, std::string& kError);
	bool Save(std::string& kError, std::string& kBackup);
	bool IsOpen() const { return !m_kPath.empty(); }
	bool IsDirty() const { return IsOpen() && !(m_kKfm == m_kSaved); }
	const std::string& GetPath() const { return m_kPath; }
	const SKfm& GetKfm() const { return m_kKfm; }

	// Its window. hWnd: for the questions on files.
	void Draw(HWND hWnd, const CNifDocument& kDocument, CNifView& kView);
	// The keys go here while the window has the focus.
	bool IsFocused() const { return m_bFocused; }
	void Undo(bool bRedo);

private:
	struct SFile
	{
		CBytes m_kBytes;
		std::vector<std::string> m_kNames;
	};
	const SFile& GetFile(const std::string& kPath);
	void Play(CNifView& kView, const SKfmSequence& kSequence);
	void DrawSequences(HWND hWnd, CNifView& kView, SKfm& kKfm);
	void DrawSequence(SKfm& kKfm);
	void DrawFileSequences(const CNifDocument& kDocument, CNifView& kView);
	void AddFile(const std::string& kPath, SKfm& kKfm);

	std::string m_kPath;
	SKfm m_kKfm;
	SKfm m_kSaved;
	std::deque<SKfm> m_kUndo;
	std::deque<SKfm> m_kRedo;
	bool m_bChanging = false;
	std::map<std::string, SFile> m_kFiles;	// the .kf already read
	int m_iSelected = -1;
	int m_iPlaying = -1;
	std::string m_kFilter;
	bool m_bFocused = false;
};
