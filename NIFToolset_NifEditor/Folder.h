#pragma once
// The files of a folder that the editor opens, to go from one to the next.
#include "Settings.h"
#include <string>
#include <vector>
#include <windows.h>

class CFolder
{
public:
	// Its window, beside the tree. The file to open, empty when nothing was chosen. kOpen: the one open now.
	std::string Draw(HWND hWnd, CSettings& kSettings, const std::string& kOpen);

private:
	void Read(const std::string& kFolder);

	std::string m_kRead;					// the folder of the lists
	std::vector<std::string> m_kFolders;	// names
	std::vector<std::string> m_kFiles;
	std::string m_kFilter;
	std::string m_kChosen;
	std::string m_kError;
};
