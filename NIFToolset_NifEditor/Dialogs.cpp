#include "Dialogs.h"
#include "Lang.h"
#include <commdlg.h>
#include <filesystem>
#include <shobjidl.h>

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

std::string AskFolder(HWND hWnd, const std::string& kCurrent)
{
	const HRESULT hrCom = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
	std::string kResult;
	IFileOpenDialog* pkAsk = nullptr;
	if (SUCCEEDED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&pkAsk))))
	{
		IShellItem* pkFolder = nullptr;
		pkAsk->SetOptions(FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM | FOS_NOCHANGEDIR | FOS_PATHMUSTEXIST);
		if (!kCurrent.empty() && SUCCEEDED(SHCreateItemFromParsingName(std::filesystem::path(kCurrent).wstring().c_str(), nullptr, IID_PPV_ARGS(&pkFolder))))
		{
			pkAsk->SetFolder(pkFolder);
			pkFolder->Release();
			pkFolder = nullptr;
		}
		if (SUCCEEDED(pkAsk->Show(hWnd)) && SUCCEEDED(pkAsk->GetResult(&pkFolder)))
		{
			wchar_t* pcPath = nullptr;
			if (SUCCEEDED(pkFolder->GetDisplayName(SIGDN_FILESYSPATH, &pcPath)))
			{
				// As the other paths, in the characters of Windows.
				char acPath[MAX_PATH * 2] = {};
				if (WideCharToMultiByte(CP_ACP, 0, pcPath, -1, acPath, sizeof(acPath) - 1, nullptr, nullptr))
					kResult = acPath;
				CoTaskMemFree(pcPath);
			}
			pkFolder->Release();
		}
		pkAsk->Release();
	}
	if (SUCCEEDED(hrCom))
		CoUninitialize();
	return kResult;
}
