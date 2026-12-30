#pragma once
#include <string>
#include <windows.h>

// The window of Windows to choose a file. pcTypes: as for GetOpenFileName. Empty when the user gives up.
std::string AskFile(HWND hWnd, bool bSave, const std::string& kCurrent, const char* pcTypes, const char* pcExtension);
