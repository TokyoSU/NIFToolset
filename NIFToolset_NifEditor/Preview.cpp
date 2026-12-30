#include "Preview.h"
#include "NifDocument.h"
#include "NifView.h"
#include <NiDX9TextureData.h>
#include <NiSourceTexture.h>
#include <NiTexturingProperty.h>
#include <algorithm>
#include <vector>

namespace
{
	const CNifDocument* g_pkDocument = nullptr;
	const CNifView* g_pkView = nullptr;
	// ImGui draws at the end of the frame: a file opened meanwhile must not delete them.
	std::vector<NiTexturePtr> g_kUsed;
	int g_iFrame = -1;

	NiObject* InView(const NiObject* pkObject)
	{
		return g_pkView && pkObject ? g_pkView->GetObject(g_pkDocument->FindBlock(pkObject)) : nullptr;
	}

	// pkInView: a texture of the view.
	IDirect3DTexture9* Find(NiObject* pkInView, float& fWidth, float& fHeight)
	{
		NiSourceTexture* pkFound = NiDynamicCast(NiSourceTexture, pkInView);
		if (!pkFound || !g_pkView->GetRenderer() || !g_pkView->GetRenderer()->PrecacheTexture(pkFound))
			return nullptr;
		NiDX9TextureData* pkData = (NiDX9TextureData*)pkFound->GetRendererData();
		D3DBaseTexturePtr pkD3D = pkData ? pkData->GetD3DTexture() : nullptr;
		if (!pkD3D || pkD3D->GetType() != D3DRTYPE_TEXTURE || !pkData->GetWidth() || !pkData->GetHeight())
			return nullptr;
		if (g_iFrame != ImGui::GetFrameCount())
			g_kUsed.clear();
		g_iFrame = ImGui::GetFrameCount();
		g_kUsed.push_back(pkFound);
		fWidth = (float)pkData->GetWidth();
		fHeight = (float)pkData->GetHeight();
		return (IDirect3DTexture9*)pkD3D;
	}

	// Over squares, to see what is transparent.
	void Show(IDirect3DTexture9* pkTexture, float fWidth, float fHeight, float fSize)
	{
		const float fScale = fSize / (std::max)(fWidth, fHeight);
		const ImVec2 kSize(fWidth * fScale, fHeight * fScale), kFrom = ImGui::GetCursorScreenPos(), kTo(kFrom.x + kSize.x, kFrom.y + kSize.y);
		ImDrawList* pkList = ImGui::GetWindowDrawList();
		pkList->AddRectFilled(kFrom, kTo, IM_COL32(70, 70, 75, 255));
		const float fStep = fSize / 8.0f;
		for (int i = 0; i < 64; ++i)
		{
			const ImVec2 kAt(kFrom.x + (i % 8) * fStep, kFrom.y + (i / 8) * fStep);
			if ((i % 8 + i / 8) % 2 && kAt.x < kTo.x && kAt.y < kTo.y)
				pkList->AddRectFilled(kAt, ImVec2((std::min)(kAt.x + fStep, kTo.x), (std::min)(kAt.y + fStep, kTo.y)), IM_COL32(105, 105, 110, 255));
		}
		ImGui::Image((ImTextureID)(size_t)pkTexture, kSize);
	}

	void Large(IDirect3DTexture9* pkTexture, float fWidth, float fHeight)
	{
		Show(pkTexture, fWidth, fHeight, ImGui::GetFontSize() * 20.0f);
		ImGui::TextDisabled("%.0f x %.0f", fWidth, fHeight);
	}
}

void Preview::Start(const CNifDocument* pkDocument, const CNifView* pkView)
{
	g_pkDocument = pkDocument;
	g_pkView = pkView;
}

void Preview::Stop()
{
	g_kUsed.clear();
	g_pkView = nullptr;
}

void Preview::Draw(const NiObject* pkTexture, float fSize)
{
	float fWidth, fHeight;
	IDirect3DTexture9* pkImage = Find(InView(pkTexture), fWidth, fHeight);
	if (!pkImage)
		return;
	Show(pkImage, fWidth, fHeight, fSize);
	if (ImGui::BeginItemTooltip())
	{
		Large(pkImage, fWidth, fHeight);
		ImGui::EndTooltip();
	}
}

void Preview::DrawMap(const NiObject* pkProperty, unsigned int uiMap, float fSize)
{
	NiTexturingProperty* pkInView = NiDynamicCast(NiTexturingProperty, InView(pkProperty));
	NiTexturingProperty::Map* pkMap = pkInView && pkInView->GetMaps().GetSize() > uiMap ? pkInView->GetMaps().GetAt(uiMap) : nullptr;
	float fWidth, fHeight;
	if (IDirect3DTexture9* pkImage = Find(pkMap ? pkMap->GetTexture() : nullptr, fWidth, fHeight))
		Show(pkImage, fWidth, fHeight, fSize);
}

void Preview::DrawTooltip(const NiObject* pkTexture)
{
	float fWidth, fHeight;
	if (IDirect3DTexture9* pkImage = Find(InView(pkTexture), fWidth, fHeight); pkImage && ImGui::BeginItemTooltip())
	{
		Large(pkImage, fWidth, fHeight);
		ImGui::EndTooltip();
	}
}
