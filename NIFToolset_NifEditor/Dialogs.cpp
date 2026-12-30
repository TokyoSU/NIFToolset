#include "Dialogs.h"
#include "Lang.h"
#include <commdlg.h>

std::string AskFile(HWND hWnd, bool bSave, const std::string& kCurrent, const char* pcTypes, const char* pcExtension)
{
	char acPath[MAX_PATH] = {};
	if (kCurrent.size() < MAX_PATH)
		strcpy_s(acPath, kCurrent.c_str());
	std::string kTypes = std::string(Tr(pcTypes)) + "||";
	for (char& c : kTypes)
		if (c == '|')
			c = 0;
	OPENFILENAMEA kAsk = {sizeof(kAsk)};
	kAsk.hwndOwner = hWnd;
	kAsk.lpstrFilter = kTypes.c_str();
	kAsk.lpstrFile = acPath;
	kAsk.nMaxFile = MAX_PATH;
	kAsk.lpstrDefExt = pcExtension;
	kAsk.Flags = OFN_NOCHANGEDIR | OFN_HIDEREADONLY | (bSave ? OFN_OVERWRITEPROMPT : OFN_FILEMUSTEXIST);
	return (bSave ? GetSaveFileNameA(&kAsk) : GetOpenFileNameA(&kAsk)) ? acPath : "";
}
