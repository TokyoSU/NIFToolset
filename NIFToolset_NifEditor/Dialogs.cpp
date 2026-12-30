#include "Dialogs.h"
#include <commdlg.h>

std::string AskFile(HWND hWnd, bool bSave, const std::string& kCurrent, const char* pcTypes, const char* pcExtension)
{
	char acPath[MAX_PATH] = {};
	if (kCurrent.size() < MAX_PATH)
		strcpy_s(acPath, kCurrent.c_str());
	OPENFILENAMEA kAsk = {sizeof(kAsk)};
	kAsk.hwndOwner = hWnd;
	kAsk.lpstrFilter = pcTypes;
	kAsk.lpstrFile = acPath;
	kAsk.nMaxFile = MAX_PATH;
	kAsk.lpstrDefExt = pcExtension;
	kAsk.Flags = OFN_NOCHANGEDIR | OFN_HIDEREADONLY | (bSave ? OFN_OVERWRITEPROMPT : OFN_FILEMUSTEXIST);
	return (bSave ? GetSaveFileNameA(&kAsk) : GetOpenFileNameA(&kAsk)) ? acPath : "";
}
