#include "NiImGuiRenderer.h"

namespace NiImGui
{
namespace
{
	bool OnReset(bool bBeforeReset, void*)
	{
		if (bBeforeReset)
			OnBeforeReset();
		else
			OnAfterReset();
		return true;
	}

	bool OnLost(void*)
	{
		OnBeforeReset();
		return true;
	}
}

bool Create(NiDX9Renderer* pkRenderer, HWND hWnd, const std::string& kLayoutFile, float fFontSize)
{
	if (!pkRenderer)
		return false;
	SDesc kDesc;
	kDesc.m_hWnd = hWnd;
	kDesc.m_pkDevice = pkRenderer->GetD3DDevice();
	kDesc.m_kLayoutFile = kLayoutFile;
	kDesc.m_fFontSize = fFontSize;
	if (!Create(kDesc))
		return false;
	pkRenderer->AddResetNotificationFunc(OnReset, nullptr);
	pkRenderer->AddLostDeviceNotificationFunc(OnLost, nullptr);
	return true;
}

void Shutdown(NiDX9Renderer* pkRenderer)
{
	if (pkRenderer)
	{
		pkRenderer->RemoveResetNotificationFunc(OnReset);
		pkRenderer->RemoveLostDeviceNotificationFunc(OnLost);
	}
	Shutdown();
}
}
