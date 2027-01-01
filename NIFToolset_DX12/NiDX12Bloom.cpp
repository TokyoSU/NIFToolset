// A soft glow around what is bright in the picture, only with NiDX12Style::m_fBloom: what is above a brightness, made
// smaller again and again, then larger again, each size added to the one above, and the whole added to the picture.
#include "NiDX12Device.h"
#include <algorithm>
#include <cstring>

namespace
{
const char* const COMMON = R"(
cbuffer Bloom : register(b2) { uint4 tex; float4 set; };   // the texture read and its size; what each pass needs
Texture2D<float4> g_t2[] : register(t0, space1);
float3 Read(int2 at) { return g_t2[tex.x].Load(int3(clamp(at, 0, int2(tex.yz) - 1), 0)).rgb; }
// From a picture of half the size, without steps.
float3 Larger(float2 p)
{
	float2 at = p * 0.5f - 0.5f, f = frac(at);
	int2 c = int2(floor(at));
	return lerp(lerp(Read(c), Read(c + int2(1, 0)), f.x), lerp(Read(c + int2(0, 1)), Read(c + int2(1, 1)), f.x), f.y);
}
)";
// To half the size, and the first time only what is bright: set.x nothing, set.y all.
const char* const DOWN = R"(
float4 main(float4 p : SV_Position) : SV_Target
{
	static const float part[4] = { 0.125f, 0.375f, 0.375f, 0.125f };
	int2 at = int2(p.xy) * 2 - 1;
	float3 sum = 0.0f;
	[loop] for (int y = 0; y < 4; ++y)
		[loop] for (int x = 0; x < 4; ++x)
		{
			float3 c = Read(at + int2(x, y));
#ifdef FIRST
			c *= smoothstep(set.x, set.y, max(c.r, max(c.g, c.b)) * 0.5f + dot(c, float3(0.15f, 0.295f, 0.055f)));
#endif
			sum += part[x] * part[y] * c;
		}
	return float4(sum, 1.0f);
}
)";
const char* const UP = R"(
float4 main(float4 p : SV_Position) : SV_Target { return float4(Larger(p.xy) * set.x, 1.0f); }
)";
}

bool NiDX12Device::DrawBloom()
{
	std::lock_guard<std::recursive_mutex> kLock(m_kMutex);
	if (m_kStyle.m_fBloom <= 0.0f || !m_apkRT[0] || m_apkRT[0]->m_uiLevel || !m_apkRT[0]->m_pkImage->m_pkResource)
		return false;
	NiDX12Image& kPicture = *m_apkRT[0]->m_pkImage;
	// A view on a part of the picture (a portrait in a window) has none.
	if (m_kViewport.X || m_kViewport.Y || m_kViewport.Width != kPicture.m_uiWidth || m_kViewport.Height != kPicture.m_uiHeight)
		return false;
	Open();
	UINT uiWidth = kPicture.m_uiWidth, uiHeight = kPicture.m_uiHeight;
	for (NiDX12Image*& pk : m_apkBloom)
	{
		uiWidth = std::max(uiWidth / 2, 1u);
		uiHeight = std::max(uiHeight / 2, 1u);
		if (!NewPassImage(pk, uiWidth, uiHeight, D3DFMT_A16B16G16R16F))
			return false;
	}
	m_pkList->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
	auto Draw = [&](Pass ePass, NiDX12Image& kFrom, NiDX12Image& kTo, UINT uiFace, float fX, float fY)
	{
		static const std::string s_kFirst = std::string("#define FIRST\n") + COMMON + DOWN, s_kDown = std::string(COMMON) + DOWN,
			s_kUp = std::string(COMMON) + UP;
		ID3D12PipelineState* pkPipeline = PassPipeline(ePass, kTo.m_pkFormat->m_eTarget, false,
			ePass == PASS_BLOOM_FIRST ? s_kFirst.c_str() : (ePass == PASS_BLOOM_DOWN ? s_kDown.c_str() : s_kUp.c_str()));
		struct { uint32_t m_auiTexture[4]; float m_afSet[4]; } k = { { kFrom.View(false), kFrom.m_uiWidth, kFrom.m_uiHeight, 0 },
			{ fX, fY, 0.0f, 0.0f } };
		ID3D12Resource* pk;
		uint64_t uiAt;
		D3D12_GPU_VIRTUAL_ADDRESS uiConstants;
		uint8_t* puc = UploadMemory(sizeof(k), 256, pk, uiAt, uiConstants);
		if (!pkPipeline || !puc)
			return false;
		memcpy(puc, &k, sizeof(k));
		kFrom.Barrier(D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
		kTo.Barrier(D3D12_RESOURCE_STATE_RENDER_TARGET);
		const D3D12_CPU_DESCRIPTOR_HANDLE hTo = kTo.Target(uiFace, 0, false);
		const D3D12_VIEWPORT v = { 0.0f, 0.0f, float(kTo.m_uiWidth), float(kTo.m_uiHeight), 0.0f, 1.0f };
		const D3D12_RECT r = { 0, 0, LONG(kTo.m_uiWidth), LONG(kTo.m_uiHeight) };
		m_pkList->OMSetRenderTargets(1, &hTo, FALSE, nullptr);
		m_pkList->RSSetViewports(1, &v);
		m_pkList->RSSetScissorRects(1, &r);
		m_pkList->SetPipelineState(pkPipeline);
		m_pkList->SetGraphicsRootConstantBufferView(2, uiConstants);
		m_pkList->DrawInstanced(3, 1, 0, 0);
		++m_kStats.m_uiDraws;
		return true;
	};
	bool bOk = Draw(PASS_BLOOM_FIRST, kPicture, *m_apkBloom[0], 0, m_kStyle.m_fBloomFrom, m_kStyle.m_fBloomTo);
	for (UINT i = 1; bOk && i < BLOOMS; ++i)
		bOk = Draw(PASS_BLOOM_DOWN, *m_apkBloom[i - 1], *m_apkBloom[i], 0, 0.0f, 0.0f);
	for (UINT i = BLOOMS - 1; bOk && i > 0; --i)
		bOk = Draw(PASS_BLOOM_UP, *m_apkBloom[i], *m_apkBloom[i - 1], 0, 1.0f, 0.0f);
	if (bOk)
		Draw(PASS_BLOOM_ON, *m_apkBloom[0], kPicture, m_apkRT[0]->m_uiFace, m_kStyle.m_fBloom * 2.0f / float(BLOOMS), 0.0f);
	m_pkPipeline = nullptr;
	m_eTopology = D3D_PRIMITIVE_TOPOLOGY_UNDEFINED;
	m_uiDirty = DIRTY_ALL;
	return bOk;
}
