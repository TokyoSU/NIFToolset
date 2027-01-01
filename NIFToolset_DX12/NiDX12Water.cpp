// A finer water, only with NiDX12Style::m_fWater: its surfaces are drawn as they are, then again over themselves with what
// they reflect of the picture, small waves, the light of the sun and some foam where they touch something.
#include "NiDX12Device.h"
#include <DirectXMath.h>
#include <algorithm>
#include <cmath>
#include <cstring>

const char* const NIDX12_WATER_PS = R"(
cbuffer Water : register(b2) { float4 rel[4]; float4 fwd[4]; float4 eye; float4 port; float4 fog; float4 fog_color; float4 light;
	float4 set; uint4 tex; };
Texture2D<float4> g_t2[] : register(t0, space1);
// From the eye, and w: the depth along the camera.
float4 PlaceOf(float2 at, float z)
{
	float2 n = (at - port.xy) / port.zw * float2(2, -2) + float2(-1, 1);
	float4 w = n.x * rel[0] + n.y * rel[1] + z * rel[2] + rel[3];
	return float4(w.xyz, 1.0f) / w.w;
}
int2 Inside(float2 at) { return clamp(int2(at), int2(port.xy), int2(port.xy + port.zw) - 1); }
float Depth(float2 at) { return g_t2[tex.x].Load(int3(Inside(at), 0)).r; }
float3 Picture(float2 at) { return g_t2[tex.y].Load(int3(Inside(at), 0)).rgb; }
float3 OnScreen(float4 v)
{
	float4 c = v.x * fwd[0] + v.y * fwd[1] + v.z * fwd[2] + v.w * fwd[3];
	return float3((c.xy / c.w * float2(0.5f, -0.5f) + 0.5f) * port.zw + port.xy, c.w);
}
float Hash(float2 p) { p = frac(p * float2(0.1031f, 0.1030f)); p += dot(p, p.yx + 33.33f); return frac((p.x + p.y) * p.x * 43.7f); }
float Noise(float2 p)
{
	float2 c = floor(p), f = frac(p);
	f = f * f * (3.0f - 2.0f * f);
	return lerp(lerp(Hash(c), Hash(c + float2(1, 0)), f.x), lerp(Hash(c + float2(0, 1)), Hash(c + float2(1, 1)), f.x), f.y);
}
float4 main(float4 p : SV_Position) : SV_Target
{
	float2 at = floor(p.xy);
	float4 here = PlaceOf(at, p.z), ground = PlaceOf(at, Depth(at));
	float away = length(here.xyz), fade = saturate((fog.y - away) / (fog.y - fog.x));
	if (here.z >= 0.0f || fade <= 0.0f)   // seen from under, or in the fog
		discard;
	float3 to = here.xyz / away;
	float2 world = here.xy + eye.xy;
	float time = set.x;

	// Small waves: five directions, those that are smaller than a point of the picture left out.
	static const float4 wave[5] = { float4(0.8f, 0.6f, 1.1f, 1.0f), float4(-0.5f, 0.86f, 1.7f, 1.3f), float4(0.96f, -0.28f, 2.9f, 1.9f),
		float4(-0.7f, -0.71f, 4.3f, 2.4f), float4(0.2f, 0.98f, 6.1f, 3.1f) };
	float2 slope = 0.0f;
	float bend = Noise(world * 0.35f + time * 0.1f) * 6.0f;
	for (int i = 0; i < 5; ++i)
		slope += wave[i].xy * cos(dot(wave[i].xy, world) * wave[i].z + time * wave[i].w + bend * (i + 1) * 0.5f) *
			saturate(1.5f - wave[i].z * here.w * 0.012f);
	float3 side = normalize(float3(slope * 0.032f, 1.0f));

	// What is reflected: along the way, the first thing of the picture that is met, else the sky.
	float3 way = reflect(to, side);
	way.z = max(way.z, 0.02f);
	way = normalize(way);
	float3 s = OnScreen(float4(way, 0.0f));
	float3 seen = fog_color.rgb;
	if (s.z > 0.0f)
	{
		// Above the picture: the mean of its edge, else each point of it would be a long line on the water.
		float wide = saturate((port.y - s.y) / port.w * 8.0f) * port.z * 0.012f;
		seen = 0.0f;
		[loop] for (int t = -5; t <= 5; ++t)
			seen += Picture(s.xy + float2(t * wide, 0.0f)) / 11.0f;
	}
	float far = 0.5f, before = 0.0f;
	[loop] for (int j = 0; j < 18; ++j)
	{
		float3 q = OnScreen(float4(here.xyz + way * far, 1.0f));
		if (q.z <= 0.1f || any(q.xy < port.xy) || any(q.xy >= port.xy + port.zw))
			break;
		float z = Depth(q.xy), w = PlaceOf(q.xy, z).w;
		if (z < 1.0f && w < q.z && w > q.z - max((far - before) * 1.5f, 0.5f))
		{
			float a = before, b = far;
			[loop] for (int k = 0; k < 4; ++k)
			{
				float m = 0.5f * (a + b);
				q = OnScreen(float4(here.xyz + way * m, 1.0f));
				if (PlaceOf(q.xy, Depth(q.xy)).w < q.z)
					b = m;
				else
					a = m;
			}
			q = OnScreen(float4(here.xyz + way * b, 1.0f));
			if (PlaceOf(q.xy, Depth(q.xy)).z > here.z + 0.05f)
			{
				float2 border = min(q.xy - port.xy, port.xy + port.zw - q.xy) / port.zw;
				seen = lerp(seen, Picture(q.xy), saturate(min(border.x, border.y) * 12.0f));
			}
			break;
		}
		before = far;
		far *= 1.38f;
	}
	float glance = 1.0f - saturate(dot(-to, side));
	float mirror = (0.04f + 0.66f * pow(glance, 4.0f)) * set.y;
	float3 under = Picture(at);
	seen *= 0.6f + 0.4f * under / max(max(under.r, max(under.g, under.b)), 0.01f);   // some of the color of the water stays

	// The foam: where the water is thin, in two soft lines that come and go.
	float thin = here.z - ground.z;
	float noise = Noise(world * 2.3f + float2(time * 0.25f, -time * 0.2f)) * 0.6f + Noise(world * 5.1f - time * 0.3f) * 0.4f;
	float edge = 1.0f - smoothstep(0.02f, 0.10f + 0.10f * noise, thin);
	float line2 = smoothstep(0.75f, 0.95f, sin(thin * 14.0f - time * 1.1f + noise * 3.0f)) * saturate(1.0f - thin * 2.2f);
	float foam = saturate(edge * 0.55f + line2 * 0.35f * smoothstep(0.35f, 0.6f, noise)) * saturate(1.5f - here.w * 0.02f) * set.y;

	// The sun: small lights that blink.
	float3 middle = normalize(-light.xyz - to);
	float3 rough = normalize(float3(slope * 0.05f + (Noise(world * 7.0f + time * 0.9f) - 0.5f) * 0.10f, 1.0f));
	float glint = smoothstep(0.55f, 0.9f, pow(saturate(dot(rough, middle)), 180.0f)) * 0.6f * set.y;

	float3 color = seen * mirror * (1.0f - foam) + saturate(under * 1.5f + 0.12f) * foam + glint * float3(1.0f, 0.97f, 0.88f) *
		max(under.r, max(under.g, under.b));
	return float4(color, 1.0f - (1.0f - mirror) * (1.0f - foam)) * fade;
}
)";

namespace
{
struct WaterConstants
{
	float m_aafRelative[4][4]; float m_aafForward[4][4]; float m_afEye[4]; float m_afPort[4]; float m_afFog[4]; float m_afFogColor[4];
	float m_afLight[4]; float m_afSet[4]; uint32_t m_auiTextures[4];
};
}

bool NiDX12Device::BeginKind(NiDX12Kind eKind, float fSeconds)
{
	using namespace DirectX;
	std::lock_guard<std::recursive_mutex> kLock(m_kMutex);
	const float afStyle[NIDX12_KINDS] = { 0.0f, m_kStyle.m_fWind, m_kStyle.m_fHair, m_kStyle.m_fFace };
	if (afStyle[eKind] <= 0.0f)
		return false;
	m_eKind = eKind;
	m_uiDirty |= DIRTY_PIPELINE;
	if (eKind != NIDX12_KIND_PLANT)
		return true;
	const XMMATRIX k = XMLoadFloat4x4(reinterpret_cast<const XMFLOAT4X4*>(&m_akTransform[D3DTS_VIEW])) *
		XMLoadFloat4x4(reinterpret_cast<const XMFLOAT4X4*>(&m_akTransform[D3DTS_PROJECTION]));
	XMStoreFloat4x4(reinterpret_cast<XMFLOAT4X4*>(m_kMisc.m_aafWind), XMMatrixInverse(nullptr, k));
	XMStoreFloat4(reinterpret_cast<XMFLOAT4*>(m_kMisc.m_aafWind[4]), k.r[0]);
	XMStoreFloat4(reinterpret_cast<XMFLOAT4*>(m_kMisc.m_aafWind[5]), k.r[1]);
	m_kMisc.m_aafWind[6][0] = std::fmod(fSeconds, 3600.0f);
	m_kMisc.m_aafWind[6][1] = m_kStyle.m_fWind;
	m_uiDirty |= DIRTY_MISC;
	return true;
}

void NiDX12Device::EndKind()
{
	std::lock_guard<std::recursive_mutex> kLock(m_kMutex);
	m_eKind = NIDX12_KIND_NONE;
	m_uiDirty |= DIRTY_PIPELINE;
}

bool NiDX12Device::BeginWater()
{
	std::lock_guard<std::recursive_mutex> kLock(m_kMutex);
	Open();
	m_kWaterDraws.clear();
	m_bWater = m_kStyle.m_fWater > 0.0f;
	return m_bWater;
}

bool NiDX12Device::EndWater(const float afDirection[3], float fSeconds, float fFogStart, float fFogEnd)
{
	using namespace DirectX;
	std::lock_guard<std::recursive_mutex> kLock(m_kMutex);
	const bool bWater = m_bWater && !m_kWaterDraws.empty();
	m_bWater = false;
	if (!bWater || !m_apkRT[0] || m_apkRT[0]->m_uiLevel || !HasStencil(m_pkDS))
		return false;
	NiDX12Image &kTarget = *m_apkRT[0]->m_pkImage, &kDepth = *m_pkDS->m_pkImage;
	ID3D12Resource* pk;
	uint64_t uiAt;
	D3D12_GPU_VIRTUAL_ADDRESS uiConstants;
	WaterConstants k = {};
	uint8_t* puc = UploadMemory(sizeof(k), 256, pk, uiAt, uiConstants);
	NiDX12Image* pkPicture = puc ? CopyPicture(kTarget) : nullptr;
	if (!pkPicture)
		return false;

	const XMMATRIX kView = XMLoadFloat4x4(reinterpret_cast<const XMFLOAT4X4*>(&m_akTransform[D3DTS_VIEW]));
	const XMMATRIX kProjection = XMLoadFloat4x4(reinterpret_cast<const XMFLOAT4X4*>(&m_akTransform[D3DTS_PROJECTION]));
	XMFLOAT4X4 kCamera;
	XMStoreFloat4x4(&kCamera, XMMatrixInverse(nullptr, kView));
	XMMATRIX kTurn = kView;
	kTurn.r[3] = XMVectorSet(0.0f, 0.0f, 0.0f, 1.0f);
	XMStoreFloat4x4(reinterpret_cast<XMFLOAT4X4*>(k.m_aafForward), kTurn * kProjection);
	XMStoreFloat4x4(reinterpret_cast<XMFLOAT4X4*>(k.m_aafRelative), XMMatrixInverse(nullptr, kTurn * kProjection));
	memcpy(k.m_afEye, kCamera.m[3], 12);
	k.m_afPort[0] = float(m_kViewport.X);
	k.m_afPort[1] = float(m_kViewport.Y);
	k.m_afPort[2] = float(m_kViewport.Width);
	k.m_afPort[3] = float(m_kViewport.Height);
	k.m_afFog[0] = fFogStart;
	k.m_afFog[1] = std::max(fFogEnd, fFogStart + 0.01f);
	const DWORD c = m_auiRS[D3DRS_FOGCOLOR];
	for (UINT i = 0; i < 3; ++i)
		k.m_afFogColor[i] = float((c >> (16 - 8 * i)) & 255) / 255.0f;
	XMStoreFloat4(reinterpret_cast<XMFLOAT4*>(k.m_afLight), XMVector3Normalize(XMVectorSet(afDirection[0], afDirection[1],
		afDirection[2], 0.0f)));
	k.m_afSet[0] = std::fmod(fSeconds, 3600.0f);
	k.m_afSet[1] = m_kStyle.m_fWater;
	k.m_auiTextures[0] = kDepth.View(false);
	k.m_auiTextures[1] = pkPicture->View(false);
	memcpy(puc, &k, sizeof(k));

	const D3D12_CPU_DESCRIPTOR_HANDLE hDepth = ReadDepth(kDepth), hTarget = kTarget.Target(m_apkRT[0]->m_uiFace, 0, false);
	m_pkList->OMSetRenderTargets(1, &hTarget, FALSE, &hDepth);
	ApplyViewport();
	Replay(m_kWaterDraws, uiConstants);
	m_kWaterDraws.clear();
	m_pkPipeline = nullptr;
	m_eTopology = D3D_PRIMITIVE_TOPOLOGY_UNDEFINED;
	m_uiDirty = DIRTY_ALL;
	return true;
}
