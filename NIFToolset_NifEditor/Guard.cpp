#include "Guard.h"
#include <windows.h>
#include <dbghelp.h>

namespace
{
		// The names of the functions that led to a crash.
		int DescribeCrash(EXCEPTION_POINTERS* pkInfo, std::string* pkResult)
		{
			const HANDLE hProcess = GetCurrentProcess();
			static const bool s_bSymbols = SymInitialize(hProcess, nullptr, TRUE);
			CONTEXT kContext = *pkInfo->ContextRecord;
			STACKFRAME64 kFrame = {};
			kFrame.AddrPC.Mode = kFrame.AddrFrame.Mode = kFrame.AddrStack.Mode = AddrModeFlat;
#ifdef _WIN64
			const DWORD uiMachine = IMAGE_FILE_MACHINE_AMD64;
			kFrame.AddrPC.Offset = kContext.Rip;
			kFrame.AddrFrame.Offset = kContext.Rbp;
			kFrame.AddrStack.Offset = kContext.Rsp;
#else
			const DWORD uiMachine = IMAGE_FILE_MACHINE_I386;
			kFrame.AddrPC.Offset = kContext.Eip;
			kFrame.AddrFrame.Offset = kContext.Ebp;
			kFrame.AddrStack.Offset = kContext.Esp;
#endif
			*pkResult = "CRASH";
			for (int i = 0; s_bSymbols && i < 12 && StackWalk64(uiMachine, hProcess, GetCurrentThread(), &kFrame, &kContext, nullptr,
				SymFunctionTableAccess64, SymGetModuleBase64, nullptr); ++i)
			{
				char acBuffer[sizeof(SYMBOL_INFO) + 256] = {};
				SYMBOL_INFO* pkSymbol = (SYMBOL_INFO*)acBuffer;
				pkSymbol->SizeOfStruct = sizeof(SYMBOL_INFO);
				pkSymbol->MaxNameLen = 255;
				DWORD64 ulOffset = 0;
				if (SymFromAddr(hProcess, kFrame.AddrPC.Offset, &ulOffset, pkSymbol))
					*pkResult += std::string(" < ") + pkSymbol->Name;
			}
			return EXCEPTION_EXECUTE_HANDLER;
		}

	void Call(const std::function<void()>* pkWork)
	{
		(*pkWork)();
	}
}

bool Guard(const std::function<void()>& pfnWork, std::string& kError)
{
	const std::function<void()>* pkWork = &pfnWork;
	std::string* pkError = &kError;
	__try
	{
		Call(pkWork);
		return true;
	}
	__except (DescribeCrash(GetExceptionInformation(), pkError))
	{
		return false;
	}
}
