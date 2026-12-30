#pragma once
#include <string>
#include <windows.h>

// The window of Windows to choose a file. pcTypes: "name|*.a;*.b|name|*.*", in French. Empty when the user gives up.
std::string AskFile(HWND hWnd, bool bSave, const std::string& kCurrent, const char* pcTypes, const char* pcExtension);
// The one to choose a folder, from kCurrent.
std::string AskFolder(HWND hWnd, const std::string& kCurrent);
