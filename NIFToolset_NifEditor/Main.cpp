// The NIF editor.
//   NifEditor [file.nif] [--screen <n>] [--capture <file.png>] [--select <block>] [--script <file>]
// --screen opens the window on the screen n, from 1, without taking the focus; --capture saves a picture and leaves;
// --script plays the commands of CScript, then leaves.
//   NifEditor --check <folder> <report> <part> <parts>
//   NifEditor --test <file.nif> <report>
#include "Lang.h"
#include "Editor.h"
#include "Guard.h"
#include "MaterialCopy.h"
#include "Messages.h"
#include "SelfTest.h"
#include <NiAnimationSDM.h>
#include <NiAudio.h>
#include <NiAudioSDM.h>
#include <NiCollisionSDM.h>
#include <NiOpenALAudioListener.h>
#include <NiOpenALAudioSystem.h>
#include <NiDevImageConverter.h>
#include <NiDX9RendererSDM.h>
#include <NiImGui.h>
#include <NiMaterial.h>
#include <NiMeshSDM.h>
#include <NiParticleSDM.h>
#include <NiPortalSDM.h>
#include <efd/DefaultInitializeMemoryManager.h>
#include <filesystem>
#include <fstream>
#include <shellapi.h>
#include <windows.h>

EE_USE_DEFAULT_ALLOCATOR;

namespace
{
	CEditor g_kEditor;
	bool g_bReady = false;

	LRESULT CALLBACK WindowProc(HWND hWnd, UINT uiMessage, WPARAM wParam, LPARAM lParam)
	{
		if (g_bReady && NiImGui::HandleMessage(hWnd, uiMessage, wParam, lParam))
			return 0;
		switch (uiMessage)
		{
		case WM_SIZE:
			if (g_bReady && wParam != SIZE_MINIMIZED)
				g_kEditor.Resize(LOWORD(lParam), HIWORD(lParam));
			return 0;
		case WM_DROPFILES:
		{
			char acPath[MAX_PATH] = {};
			DragQueryFileA((HDROP)wParam, 0, acPath, MAX_PATH);
			DragFinish((HDROP)wParam);
			const std::string kPath = acPath;
			if (g_bReady && !kPath.empty())
				g_kEditor.AskThen([kPath] { g_kEditor.OpenRecent(kPath); });
			return 0;
		}
		case WM_CLOSE:
			if (g_bReady)
				g_kEditor.Quit();
			return 0;
		case WM_SYSCOMMAND:
			if ((wParam & 0xfff0) == SC_KEYMENU)	// Alt alone would freeze the loop
				return 0;
			break;
		}
		return DefWindowProcA(hWnd, uiMessage, wParam, lParam);
	}

	RECT ScreenArea(int iScreen)
	{
		struct SFind { int m_iLeft; RECT m_kArea; } kFind = {iScreen, {}};
		EnumDisplayMonitors(nullptr, nullptr, [](HMONITOR hMonitor, HDC, LPRECT, LPARAM lParam) -> BOOL
		{
			SFind* pkFind = (SFind*)lParam;
			if (--pkFind->m_iLeft)
				return TRUE;
			MONITORINFO kInfo = {sizeof(kInfo)};
			GetMonitorInfoA(hMonitor, &kInfo);
			pkFind->m_kArea = kInfo.rcWork;
			return FALSE;
		}, (LPARAM)&kFind);
		return kFind.m_kArea;
	}

	// Without ImGui: before it starts, or after a crash. The texts are in UTF-8.
	void ShowBox(HWND hWnd, const char* pcText)
	{
		std::wstring kWide(MultiByteToWideChar(CP_UTF8, 0, pcText, -1, nullptr, 0), 0);
		MultiByteToWideChar(CP_UTF8, 0, pcText, -1, kWide.data(), (int)kWide.size());
		MessageBoxW(hWnd, kWide.c_str(), L"NIF Editor", MB_ICONERROR);
	}

	int RunEditor(HINSTANCE hInstance)
	{
		std::string kFile, kCapture, kScript;
		int iScreen = 0, iSelect = -1;
		for (int i = 1; i < __argc; ++i)
		{
			const std::string kArgument = __argv[i];
			const bool bMore = i + 1 < __argc;
			if (kArgument == "--screen" && bMore)
				iScreen = atoi(__argv[++i]);
			else if (kArgument == "--capture" && bMore)
				kCapture = __argv[++i];
			else if (kArgument == "--script" && bMore)
				kScript = __argv[++i];
			else if (kArgument == "--select" && bMore)
				iSelect = atoi(__argv[++i]);
			else
				kFile = kArgument;
		}

		SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
		char acExe[MAX_PATH] = {};
		GetModuleFileNameA(nullptr, acExe, MAX_PATH);
		const std::string kShaders = (std::filesystem::path(acExe).parent_path() / "Shaders").string();
		std::error_code kCode;
		std::filesystem::create_directories(kShaders, kCode);
		NiMaterial::SetDefaultWorkingDirectory(kShaders.c_str());
		NiImageConverter::SetImageConverter(NiNew NiDevImageConverter);
		NifRules::Init();			// tries every class: what Gamebryo says about it means nothing
		const std::string kSettings = (std::filesystem::path(acExe).parent_path() / (kScript.empty() ? "NifEditor.ini" : "NifEditor-test.ini")).string();
		g_kEditor.LoadSettings(kSettings);
		MaterialShelf::SetFolder((std::filesystem::path(acExe).parent_path() / (kScript.empty() ? "Materiaux" : "Materiaux-test")).string());
		Messages::Start((std::filesystem::path(acExe).parent_path() / "log").string());

		WNDCLASSEXA kClass = {sizeof(kClass)};
		kClass.lpfnWndProc = WindowProc;
		kClass.hInstance = hInstance;
		kClass.hCursor = LoadCursor(nullptr, IDC_ARROW);
		kClass.hIcon = LoadIcon(nullptr, IDI_APPLICATION);
		kClass.lpszClassName = "NifEditor";
		RegisterClassExA(&kClass);
		RECT kArea = {};
		if (iScreen > 0)
			kArea = ScreenArea(iScreen);
		if (kArea.right <= kArea.left)
			SystemParametersInfoA(SPI_GETWORKAREA, 0, &kArea, 0);
		const int iWidth = (kArea.right - kArea.left) * 4 / 5, iHeight = (kArea.bottom - kArea.top) * 4 / 5;
		HWND hWnd = CreateWindowExA(0, "NifEditor", "NIF Editor", WS_OVERLAPPEDWINDOW, kArea.left + iWidth / 8, kArea.top + iHeight / 8,
			iWidth, iHeight, nullptr, nullptr, hInstance, nullptr);
		RECT kClient = {};
		GetClientRect(hWnd, &kClient);
		std::string kError;
		if (!g_kEditor.Create(hWnd, kClient.right, kClient.bottom, kError))
		{
			Messages::Log(NiImGui::LEVEL_ERROR, Tr("Démarrage impossible : ") + kError);
			if (kCapture.empty())
				ShowBox(hWnd, kError.c_str());
			return 1;
		}
		g_bReady = true;
		DragAcceptFiles(hWnd, TRUE);
		ShowWindow(hWnd, iScreen > 0 ? SW_SHOWNOACTIVATE : SW_SHOW);
		if (!kFile.empty() && g_kEditor.Open(std::filesystem::absolute(kFile).string()) && iSelect >= 0)
			g_kEditor.Select(iSelect);

		LARGE_INTEGER kFrequency, kLast;
		QueryPerformanceFrequency(&kFrequency);
		QueryPerformanceCounter(&kLast);
		int iFrame = 0;
		std::unique_ptr<CScript> spScript = kScript.empty() ? nullptr : std::make_unique<CScript>(kScript);
		while (!g_kEditor.WantsQuit())
		{
			MSG kMessage;
			while (PeekMessageA(&kMessage, nullptr, 0, 0, PM_REMOVE))
			{
				TranslateMessage(&kMessage);
				DispatchMessageA(&kMessage);
			}
			if (IsIconic(hWnd))
			{
				Sleep(50);
				continue;
			}
			LARGE_INTEGER kNow;
			QueryPerformanceCounter(&kNow);
			const float fSeconds = (std::min)(0.25f, float(kNow.QuadPart - kLast.QuadPart) / float(kFrequency.QuadPart));
			kLast = kNow;
			++iFrame;
			if (!kCapture.empty() && iFrame == 20)
				g_kEditor.Capture(kCapture);
			if (spScript && iFrame > 10 && !spScript->Step(g_kEditor))
				break;
			std::string kCrash;
			if (!Guard([&] { g_kEditor.Frame(fSeconds); }, kCrash))
			{
				g_bReady = false;
				const std::string kRescued = g_kEditor.Rescue();
				Messages::Log(NiImGui::LEVEL_ERROR, Tr("Plantage : ") + kCrash + (kRescued.empty() ? "" : Tr("\nChangements gardés dans : ") + kRescued));
				if (!spScript)
					ShowBox(hWnd, (Tr("L'éditeur doit se fermer.\n\n") + (kRescued.empty() ? "" : Tr("Tes changements sont dans :\n") + kRescued + "\n\n") +
						kCrash).c_str());
				TerminateProcess(GetCurrentProcess(), 2);	// the state of the engine is not known any more
			}
			if (!kCapture.empty() && iFrame == 20)
				break;
		}
		g_bReady = false;
		g_kEditor.Shutdown();
		Messages::Stop();
		DestroyWindow(hWnd);
		return 0;
	}
}

int WINAPI WinMain(HINSTANCE hInstance, HINSTANCE, LPSTR, int)
{
	NiInit();
	NiMeshSDM::Init();
	NiAnimationSDM::Init();
	NiParticleSDM::Init();
	NiPortalSDM::Init();
	NiCollisionSDM::Init();
	NiAudioSDM::Init();
	NiOpenALAudioSystem::Create();		// without Startup: the sounds are read and written, not played
	// Gamebryo has a single listener, that the document and the 3D view would take from each other.
	NiStream::UnregisterLoader("NiAudioListener");
	NiStream::RegisterLoader("NiAudioListener", [](const char**, unsigned int) -> NiObject* { return NiNew NiOpenALAudioListener; });
	int iResult = 0;
	if (__argc == 6 && !strcmp(__argv[1], "--check"))
		iResult = CheckFolder(__argv[2], __argv[3], atoi(__argv[4]), atoi(__argv[5]));
	else if (__argc == 4 && !strcmp(__argv[1], "--test"))
	{
		NifRules::Init();
		iResult = TestEdits(__argv[2], __argv[3]);
	}
	else if (__argc == 5 && !strcmp(__argv[1], "--import"))
		iResult = TestImport(__argv[2], __argv[3], __argv[4]);
	else if (__argc == 7 && !strcmp(__argv[1], "--replace"))
		iResult = TestReplace(__argv[2], __argv[3], __argv[4], __argv[5], __argv[6]);
	else
		iResult = RunEditor(hInstance);
	NiShutdown();
	return iResult;
}
