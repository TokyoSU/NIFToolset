#pragma once
// The window that searches in all the files of the folder, and the one that changes those found.
#include "Batch.h"
#include "NifIndex.h"
#include "Settings.h"
#include <string>
#include <vector>
#include <windows.h>

class CSearch
{
public:
	// The path of a file to open, or an empty text. iSelected: whose settings can be given to the others.
	std::string Draw(HWND hWnd, const CSettings& kSettings, const CNifDocument& kDocument, int iSelected);
	// The files written since the last call.
	std::vector<std::string> TakeWritten() { return std::exchange(m_kWritten, {}); }

private:
	enum EKind
	{
		KIND_ALL,
		KIND_TEXTURE,
		KIND_TYPE,
		KIND_OTHER,
	};
	struct SFound
	{
		size_t m_uiFile;
		std::string m_kFirst;		// the first text that matches
		int m_iMore;
		bool m_bChecked;
	};
	void Filter();
	void DrawList(std::string& kResult, const std::string& kOpen);
	void DrawBatch(HWND hWnd, const CNifDocument& kDocument, int iSelected);
	void Launch(const CNifDocument& kDocument, int iSelected, bool bWrite);
	void Tell();

	CNifIndex m_kIndex;
	std::string m_kFolder;			// of the index
	bool m_bUnder = true;
	int m_iKind = KIND_ALL;
	std::string m_kText;
	std::string m_kFiltered;		// what the list was made for
	std::vector<SFound> m_kFound;

	bool m_bOpenBatch = false;
	SBatch m_kBatch;
	std::string m_kAddClass, m_kRemoveClass;
	bool m_bLikeSelected = false;
	std::vector<std::string> m_kProperties, m_kRemovable;
	CBatchRun m_kRun;
	std::vector<std::string> m_kWritten;
};
