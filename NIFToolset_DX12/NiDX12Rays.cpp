// The rays of the sun, only with NiDX12Style::m_fRays: from each point toward the sun, how much bright sky is seen between
// the objects, at half the size, then added to the picture.
#include "NiDX12Device.h"
#include <DirectXMath.h>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <string>

namespace
{
const char* const COMMON = R"(
cbuffer Rays : register(b2) { float4 sun; float4 size; float4 color; uint4 tex; };   // the sun in points of the picture
Texture2D<float4> g_t2[] : register(t0, space1);
)";
const char* const RAYS = R"(
static const int POINTS = 40;
float4 main(float4 p : SV_Position) : SV_Target
{
	float2 at = p.xy * 2.0f, way = sun.xy - at;
	float far = length(way);
	way *= min(1.0f, size.y * 0.9f / max(far, 1.0f)) / POINTS;
	int2 cell = int2(p.xy) & 3;
	at += way * (float((cell.x * 4 + cell.y * 7 + (cell.x ^ cell.y) * 5) & 15) + 0.5f) / 16.0f;
	float sum = 0.0f, part = 1.0f, all = 0.0f;
	[loop] for (int i = 0; i < POINTS; ++i, at += way, part *= 0.97f)
	{
		all += part;
		if (any(at < 0.0f) || any(at >= size.xy))
			continue;
		if (g_t2[tex.y].Load(int3(at, 0)).r >= 1.0f)
			sum += part * smoothstep(0.35f, 0.9f, dot(g_t2[tex.x].Load(int3(at, 0)).rgb, float3(0.3f, 0.6f, 0.1f)));
	}
	return float4((sum / all * smoothstep(size.y * 2.6f, size.y * 0.6f, far)).xxx, 1.0f);
}
)";
const char* const RAYS_ON = R"(
float4 main(float4 p : SV_Position) : SV_Target
{
	// The mean of 4 x 4 points, as many as the different starts.
	float2 at = p.xy * 0.5f - 0.5f, f = frac(at);
	int2 c = int2(floor(at));
	float sum = 0.0f;
	[loop] for (int y = -2; y <= 2; ++y)
		[loop] for (int x = -2; x <= 2; ++x)
		{
			float2 part = float2(x == -2 ? 1.0f - f.x : (x == 2 ? f.x : 1.0f), y == -2 ? 1.0f - f.y : (y == 2 ? f.y : 1.0f));
			sum += part.x * part.y * g_t2[tex.x].Load(int3(clamp(c + int2(x, y), 0, int2(size.zw) - 1), 0)).r;
		}
	sum /= 16.0f;
	// The sky itself is bright already.
	float open = g_t2[tex.y].Load(int3(p.xy, 0)).r >= 1.0f ? 0.15f : 1.0f;
	return float4(color.rgb * (sum * open * color.w), 1.0f);
}
)";
}

bool NiDX12Device::DrawRays(NiDX12Image& kPicture, const float afDirection[3])
{
	using namespace DirectX;
	if (!m_pkDS || !m_pkDS->m_pkImage->m_pkResource || m_kDay.m_fRays <= 0.0f)
		return false;
	NiDX12Image& kDepth = *m_pkDS->m_pkImage;
	const XMMATRIX kView = XMLoadFloat4x4(reinterpret_cast<const XMFLOAT4X4*>(&m_akTransform[D3DTS_VIEW]));
	const XMMATRIX kProjection = XMLoadFloat4x4(reinterpret_cast<const XMFLOAT4X4*>(&m_akTransform[D3DTS_PROJECTION]));
	const float fWidth = float(kPicture.m_uiWidth), fHeight = float(kPicture.m_uiHeight);
	const float fFlat = std::sqrt(afDirection[0] * afDirection[0] + afDirection[1] * afDirection[1]);
	// Where it is on the picture. High above it, it is brought down toward the edge, to 30 degrees at the lowest: the rays
	// of a high sun would never be seen.
	XMFLOAT4 s, v;
	float fX = 0.0f, fY = 0.0f, fOut = 0.0f, fUp = -afDirection[2];
	for (int i = 0; ; ++i)
	{
		const XMVECTOR kSun = XMVector3Normalize(XMVectorSet(-afDirection[0], -afDirection[1], fUp, 0.0f));
		XMStoreFloat4(&v, XMVector4Transform(kSun, kView));
		XMStoreFloat4(&s, XMVector4Transform(kSun, kView * kProjection));
		if (s.w > 0.01f)
		{
			fX = (s.x / s.w * 0.5f + 0.5f) * fWidth;
			fY = (0.5f - s.y / s.w * 0.5f) * fHeight;
			fOut = std::max(std::max(-fX, fX - fWidth), std::max(-fY, fY - fHeight));
		}
		if (i == 24 || fUp <= 0.58f * fFlat || (s.w > 0.01f && fY > -0.3f * fHeight))
			break;
		fUp = std::max(fUp * 0.94f, 0.58f * fFlat);
	}
	// Behind the camera or too far on its side there is nothing.
	const float fFront = std::min((std::fabs(v.z) - 0.1f) / 0.3f, 1.0f);
	if (s.w <= 0.01f || fFront <= 0.0f)
		return false;
	struct { float m_afSun[4], m_afSize[4], m_afColor[4]; uint32_t m_auiTextures[4]; } k = {};
	k.m_afSun[0] = fX;
	k.m_afSun[1] = fY;
	if (fOut > fHeight * 1.6f || !NewPassImage(m_pkRays, std::max(kPicture.m_uiWidth / 2, 1u), std::max(kPicture.m_uiHeight / 2, 1u),
		D3DFMT_A16B16G16R16F))
		return false;
	k.m_afSize[0] = fWidth;
	k.m_afSize[1] = fHeight;
	k.m_afSize[2] = float(m_pkRays->m_uiWidth);
	k.m_afSize[3] = float(m_pkRays->m_uiHeight);
	memcpy(k.m_afColor, m_kDay.m_afRaysColor, 12);
	k.m_afColor[3] = m_kStyle.m_fRays * m_kDay.m_fRays * 1.1f * fFront;
	static const std::string s_kFrom = std::string(COMMON) + RAYS, s_kOn = std::string(COMMON) + RAYS_ON;
	kDepth.Barrier(D3D12_RESOURCE_STATE_DEPTH_READ | D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
	m_pkList->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
	for (int i = 0; i < 2; ++i)
	{
		NiDX12Image &kFrom = i ? *m_pkRays : kPicture, &kTo = i ? kPicture : *m_pkRays;
		ID3D12PipelineState* pkPipeline = PassPipeline(i ? PASS_RAYS_ON : PASS_RAYS, kTo.m_pkFormat->m_eTarget, false,
			(i ? s_kOn : s_kFrom).c_str());
		ID3D12Resource* pk;
		uint64_t uiAt;
		D3D12_GPU_VIRTUAL_ADDRESS uiConstants;
		uint8_t* puc = UploadMemory(sizeof(k), 256, pk, uiAt, uiConstants);
		if (!pkPipeline || !puc)
			return false;
		k.m_auiTextures[0] = kFrom.View(false);
		k.m_auiTextures[1] = kDepth.View(false);
		memcpy(puc, &k, sizeof(k));
		kFrom.Barrier(D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
		kTo.Barrier(D3D12_RESOURCE_STATE_RENDER_TARGET);
		const D3D12_CPU_DESCRIPTOR_HANDLE hTo = kTo.Target(i ? m_apkRT[0]->m_uiFace : 0, 0, false);
		const D3D12_VIEWPORT kPort = { 0.0f, 0.0f, float(kTo.m_uiWidth), float(kTo.m_uiHeight), 0.0f, 1.0f };
		const D3D12_RECT r = { 0, 0, LONG(kTo.m_uiWidth), LONG(kTo.m_uiHeight) };
		m_pkList->OMSetRenderTargets(1, &hTo, FALSE, nullptr);
		m_pkList->RSSetViewports(1, &kPort);
		m_pkList->RSSetScissorRects(1, &r);
		m_pkList->SetPipelineState(pkPipeline);
		m_pkList->SetGraphicsRootConstantBufferView(2, uiConstants);
		m_pkList->DrawInstanced(3, 1, 0, 0);
		++m_kStats.m_uiDraws;
	}
	return true;
}
