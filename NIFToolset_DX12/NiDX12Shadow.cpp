// The shadows that the characters and the monsters cast: they are drawn again from the light in a map of depths, then a
// pass on the whole picture darkens what the light does not reach. Only with NiDX12Style::m_fCast.
// The ambient occlusion, with m_fOcclusion: how much each point is closed in, from the depth of the picture, then the mean
// of 4 x 4 points darkens the picture.
#include "NiDX12Device.h"
#include "NiDX12Shader.h"
#include <DirectXMath.h>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <iterator>

namespace
{
constexpr float DEPTH = 60.0f;  // the half of what the light sees along its way
// For each quality, the points of the map on a side, and how many are read on each side of a point of the picture: the
// edges stay about as soft on the ground.
constexpr struct { UINT m_uiSize; int m_iReach; } QUALITIES[] = { { 1024, 1 }, { 2048, 2 }, { 4096, 4 } };

const char* const CAST_VS = R"(
float4 main(uint i : SV_VertexID) : SV_Position { return float4(float2((i << 1) & 2, i & 2) * float2(2, -2) + float2(-1, 1), 0, 1); }
)";
const char* const PASS_PS = R"(
cbuffer Cast : register(b2) { float4 inv[4]; float4 light[3]; float4 color; float4 eye; float4 port; float4 fog; uint4 tex;
	float4 rel[4]; float4 occ_color; float4 occ; float4 scene[3]; float4 scene_set; };
Texture2D<float4> g_t2[] : register(t0, space1);
// From the eye, and w: the depth along the camera.
float4 Place(int2 at)
{
	float z = g_t2[tex.x].Load(int3(clamp(at, int2(port.xy), int2(port.xy + port.zw) - 1), 0)).r;
	float2 n = (at - port.xy) / port.zw * float2(2, -2) + float2(-1, 1);
	float4 w = n.x * rel[0] + n.y * rel[1] + z * rel[2] + rel[3];
	return float4(w.xyz, 1.0f) / w.w;
}
)";
const char* const OCCLUSION_PS = R"(
static const int POINTS = 12;
float4 main(float4 p : SV_Position) : SV_Target
{
	int2 at = int2(p.xy);
	float4 here = Place(at);
	float away = length(here.xyz), reach = occ.x * occ.y / here.w;
	if (away >= fog.y || reach < 1.5f)
		return 0.0f;
	// The side of the object: on each axis, the neighbor that is the nearest in depth.
	float4 l = Place(at - int2(1, 0)), r = Place(at + int2(1, 0)), u = Place(at - int2(0, 1)), d = Place(at + int2(0, 1));
	float3 x = abs(r.w - here.w) < abs(here.w - l.w) ? r.xyz - here.xyz : here.xyz - l.xyz;
	float3 y = abs(d.w - here.w) < abs(here.w - u.w) ? d.xyz - here.xyz : here.xyz - u.xyz;
	float3 side = cross(x, y);
	side *= rsqrt(max(dot(side, side), 1e-20f));
	if (dot(side, here.xyz) > 0.0f)
		side = -side;
	// A large one near the camera is cut: it would be slow and seen as a halo.
	float pixels = min(reach, port.w * 0.12f), turn = float((at.x & 3) * 4 + (at.y & 3)) * 0.392699f, sum = 0.0f;
	float radius = pixels * here.w / occ.y, r2 = radius * radius, slack = 0.03f * occ.x + 0.002f * here.w;
	[loop] for (int i = 0; i < POINTS; ++i)
	{
		float s, c, far = (i + 0.5f) / POINTS;
		sincos(i * 2.399963f + turn, s, c);
		float3 v = Place(at + int2(round(float2(c, s) * max(far * pixels, 1.0f)))).xyz - here.xyz;
		float vv = dot(v, v), f = saturate(1.0f - vv / r2);
		sum += f * f * max(dot(v, side) - slack, 0.0f) / sqrt(vv + 1e-4f);
	}
	return saturate(sum * 6.0f / POINTS) * saturate((fog.y - away) / (fog.y - fog.x)) * saturate((reach - 1.5f) / 3.0f);
}
)";
const char* const OCCLUSION_ON_PS = R"(
float4 main(float4 p : SV_Position) : SV_Target
{
	int2 at = int2(p.xy), last = int2(port.xy + port.zw) - 1;
	float here = Place(at).w, sum = 0.0f, all = 1e-4f;
	[loop] for (int y = -2; y < 2; ++y)
		[loop] for (int x = -2; x < 2; ++x)
		{
			int2 to = clamp(at + int2(x, y), int2(port.xy), last);
			float part = saturate(1.2f - abs(Place(to).w - here) / (0.02f * here + 0.1f));
			sum += part * g_t2[tex.z].Load(int3(to, 0)).r;
			all += part;
		}
	return float4(lerp(float3(1, 1, 1), occ_color.rgb, occ_color.w * sum / all), 1.0f);
}
)";
const char* const CAST_PS = R"(
// How dark a point of a map is, without steps. A large mean weighs less away from its middle: a finer shape.
float Dark(uint map, float size, float3 s, float bias, int reach, bool even)
{
	float2 at = (s.xy * float2(0.5f, -0.5f) + 0.5f) * size - 0.5f;
	int2 corner = int2(floor(at));
	float2 f = frac(at);
	float dark = 0.0f, all = 0.0f;
	[loop] for (int y = -reach; y <= reach + 1; ++y)
		[loop] for (int x = -reach; x <= reach + 1; ++x)
		{
			float2 part = reach + 1.0f - abs(float2(x, y) - f);
			if (even)
				part = saturate(part);
			float depth = g_t2[map].Load(int3(clamp(corner + int2(x, y), 0, int(size) - 1), 0)).r;
			dark += depth < s.z - bias ? part.x * part.y : 0.0f;
			all += part.x * part.y;
		}
	return dark / all;
}
float4 main(float4 p : SV_Position) : SV_Target
{
	float z = g_t2[tex.x].Load(int3(p.xy, 0)).r;
	float2 n = (floor(p.xy) - port.xy) / port.zw * float2(2, -2) + float2(-1, 1);
	float4 w = n.x * inv[0] + n.y * inv[1] + z * inv[2] + inv[3];
	float3 world = w.xyz / w.w;
	// The side of the object: on each axis, the neighbor that is the nearest in depth.
	int2 px = int2(p.xy);
	float4 here = Place(px), l = Place(px - int2(1, 0)), r = Place(px + int2(1, 0)), u = Place(px - int2(0, 1)), d = Place(px + int2(0, 1));
	float3 face = cross(abs(r.w - here.w) < abs(here.w - l.w) ? r.xyz - here.xyz : here.xyz - l.xyz,
		abs(d.w - here.w) < abs(here.w - u.w) ? d.xyz - here.xyz : here.xyz - u.xyz);
	float away = length(eye.xyz - world), fade = saturate((fog.y - away) / (fog.y - fog.x));
	if (z >= 1.0f || fade <= 0.0f)
		discard;
	float dark = 0.0f;
	face *= rsqrt(max(dot(face, face), 1e-20f));
	if (dot(face, eye.xyz - world) < 0.0f)
		face = -face;
#ifdef PEOPLE
	face = 0.0f;
#else
	// The sides that do not see the light are dark in the texture already.
	float side = smoothstep(0.05f, 0.35f, -dot(face, normalize(light[2].xyz)));
	float3 s = float3(dot(float4(world, 1), light[0]), dot(float4(world, 1), light[1]), dot(float4(world, 1), light[2]));
	float edge = max(abs(s.x), abs(s.y));
	if (color.w > 0.0f && edge < 1.0f && side > 0.0f)
		dark = side * color.w * (1.0f - smoothstep(0.75f, 1.0f, edge)) * Dark(tex.y, port_size, s, fog.z, REACH, REACH < 4);
#endif
	// The scenery. The place is taken a little before the surface: it does not darken itself.
#ifndef PEOPLE
	float turned = smoothstep(0.15f, 0.45f, -dot(face, normalize(light[2].xyz)));
#else
	float turned = 1.0f;
#endif
	if (scene_set.x > 0.0f && turned > 0.0f)
	{
		float4 at = float4(world + face * 0.2f, 1);
		float3 t = float3(dot(at, scene[0]), dot(at, scene[1]), dot(at, scene[2]));
		float border = max(abs(t.x), abs(t.y));
		if (border < 1.0f)
			dark = 1.0f - (1.0f - dark) * (1.0f - turned * scene_set.x * (1.0f - smoothstep(0.8f, 1.0f, border)) * Dark(tex.w, scene_set.y, t, scene_set.z, 2, false));
	}
	return float4(lerp(float3(1, 1, 1), color.rgb, dark * fade), 1.0f);
}
)";

struct CastConstants
{
	float m_aafInverse[4][4]; float m_aafLight[3][4]; float m_afColor[4]; float m_afEye[4]; float m_afPort[4]; float m_afFog[4];
	uint32_t m_auiTextures[4];
	float m_aafRelative[4][4]; float m_afOcclusionColor[4]; float m_afOcclusion[4];
	float m_aafScenery[3][4]; float m_afScenery[4];
};

void Normalize(float* pf)
{
	const float f = 1.0f / std::sqrt(std::max(pf[0] * pf[0] + pf[1] * pf[1] + pf[2] * pf[2], 1e-20f));
	pf[0] *= f; pf[1] *= f; pf[2] *= f;
}

void Cross(const float* a, const float* b, float* c)
{
	c[0] = a[1] * b[2] - a[2] * b[1];
	c[1] = a[2] * b[0] - a[0] * b[2];
	c[2] = a[0] * b[1] - a[1] * b[0];
}

}

bool NiDX12Device::HasStencil(const NiDX12Surface* pk)
{
	return pk && pk->m_pkImage->m_pkResource && pk->m_pkImage->m_pkFormat->m_eDepth == DXGI_FORMAT_D24_UNORM_S8_UINT;
}

UINT NiDX12Device::ShadowQuality() const
{
	static_assert(std::size(QUALITIES) == SHADOW_QUALITIES);
	return std::clamp<UINT>(m_kStyle.m_uiCastQuality, 1, SHADOW_QUALITIES) - 1;
}

bool NiDX12Device::BeginShadows(const float afDirection[3], const float afCenter[3], float fRadius)
{
	std::lock_guard<std::recursive_mutex> kLock(m_kMutex);
	Open();
	m_bShadows = false;
	m_kShadowDraws.clear();
	m_kOutlineDraws.clear();
	if ((m_kStyle.m_fCast <= 0.0f && m_kStyle.m_fOcclusion <= 0.0f && !m_bSceneryOn) || fRadius <= 0.0f)
		return false;
	float l[3] = { afDirection[0], afDirection[1], afDirection[2] }, x[3], y[3];
	Normalize(l);
	const float afUp[3] = { std::fabs(l[2]) > 0.99f ? 1.0f : 0.0f, 0.0f, std::fabs(l[2]) > 0.99f ? 0.0f : 1.0f };
	Cross(afUp, l, x);
	Normalize(x);
	Cross(l, x, y);
	m_uiShadowQuality = ShadowQuality();
	// The center moves by whole points of the map: the edges of the shadows do not swim.
	const float fPoint = 2.0f * fRadius / float(QUALITIES[m_uiShadowQuality].m_uiSize);
	auto Row = [&](int i, const float* pf, float fScale, float fAdd, bool bRound)
	{
		float fAt = pf[0] * afCenter[0] + pf[1] * afCenter[1] + pf[2] * afCenter[2];
		if (bRound)
			fAt = std::floor(fAt / fPoint) * fPoint;
		for (int j = 0; j < 3; ++j)
			m_kMisc.m_aafLight[i][j] = pf[j] * fScale;
		m_kMisc.m_aafLight[i][3] = fAdd - fAt * fScale;
	};
	Row(0, x, 1.0f / fRadius, 0.0f, true);
	Row(1, y, 1.0f / fRadius, 0.0f, true);
	Row(2, l, 0.5f / DEPTH, 0.5f, false);
	BindTargets();
	if (HasStencil(m_pkDS))
		m_pkList->ClearDepthStencilView(m_pkDS->m_pkImage->Depth(), D3D12_CLEAR_FLAG_STENCIL, 1.0f, 0, 0, nullptr);
	m_bShadows = true;
	m_uiDirty |= DIRTY_MISC | DIRTY_PIPELINE | DIRTY_VIEWPORT;
	return true;
}

// An object of the style that is not blended: it has an outline and a shadow.
bool NiDX12Device::Casts() const
{
	const DWORD* r = m_auiRS;
	return m_pkVS->m_kInfo.m_bToon && m_uiTopologyType == D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE &&
		!r[D3DRS_ALPHABLENDENABLE] && r[D3DRS_ZENABLE] && r[D3DRS_ZWRITEENABLE] && r[D3DRS_COLORWRITEENABLE];
}

void NiDX12Device::MarkObject()
{
	const uint32_t ui = m_auiRS[D3DRS_STENCILENABLE] ? m_auiRS[D3DRS_STENCILREF] : (m_pkVS->m_kInfo.m_bToon ? 0x80 : 0);
	if (ui != m_uiStencilRef)
		m_pkList->OMSetStencilRef(m_uiStencilRef = ui);
}

// Kept as it was drawn, with the pipeline of another pass.
void NiDX12Device::KeepDraw(std::vector<ShadowDraw>& kDraws, bool& bPass, UINT uiVertices, UINT uiInstances, UINT uiStart, INT iBase)
{
	// The pipeline of the other pass depends only on what the one of the first drawing was made from.
	OtherPipeline& kOther = m_akOthers[&bPass == &m_bShadow ? 0 : (&bPass == &m_bOutline ? 1 : 2)];
	if (kOther.m_pkFirst != m_pkPipeline)
	{
		bPass = true;
		kOther.m_pkOther = FindPipeline(m_uiTopologyType);
		bPass = false;
		kOther.m_pkFirst = m_pkPipeline;
	}
	if (!kOther.m_pkOther)
		return;
	ShadowDraw& k = kDraws.emplace_back();
	k.m_pkPipeline = kOther.m_pkOther;
	memcpy(k.m_akVertices, m_akVertexViews, sizeof(k.m_akVertices));
	k.m_kIndices = m_kIndexView;
	memcpy(k.m_auiRoot, m_auiRoot, sizeof(k.m_auiRoot));
	memcpy(k.m_auiConstants, m_auiConstants, sizeof(k.m_auiConstants));
	k.m_eTopology = m_eTopology;
	k.m_uiVertices = uiVertices;
	k.m_uiInstances = uiInstances;
	k.m_uiStart = uiStart;
	k.m_iBase = iBase;
}

bool NiDX12Device::CreateMap(ShadowMap& kMap, UINT uiSize)
{
	if (kMap.m_pkResource && kMap.m_uiSize == uiSize)
		return true;
	if (kMap.m_pkResource)
	{
		Trash(kMap.m_pkResource);
		TrashView(kMap.m_uiView);
		TrashDepth(kMap.m_uiDepth);
		kMap.m_pkResource = nullptr;
	}
	D3D12_HEAP_PROPERTIES kHeap = {};
	kHeap.Type = D3D12_HEAP_TYPE_DEFAULT;
	D3D12_RESOURCE_DESC k = {};
	k.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
	k.Width = k.Height = uiSize;
	k.DepthOrArraySize = k.MipLevels = 1;
	k.Format = DXGI_FORMAT_R32_TYPELESS;
	k.SampleDesc.Count = 1;
	k.Flags = D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL;
	D3D12_CLEAR_VALUE kClear = {};
	kClear.Format = DXGI_FORMAT_D32_FLOAT;
	kClear.DepthStencil.Depth = 1.0f;
	const HRESULT hr = m_pkD3D12->CreateCommittedResource(&kHeap, D3D12_HEAP_FLAG_NONE, &k,
		D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, &kClear, IID_PPV_ARGS(&kMap.m_pkResource));
	if (FAILED(hr))
	{
		NiDX12Log("map of the shadows: %08lx", hr);
		(&kMap == &m_kSceneryMap ? m_kStyle.m_fScenery : m_kStyle.m_fCast) = 0.0f;
		return false;
	}
	kMap.m_uiSize = uiSize;
	kMap.m_uiView = NewView();
	D3D12_SHADER_RESOURCE_VIEW_DESC v = {};
	v.Format = DXGI_FORMAT_R32_FLOAT;
	v.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
	v.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
	v.Texture2D.MipLevels = 1;
	m_pkD3D12->CreateShaderResourceView(kMap.m_pkResource, &v, ViewHandle(kMap.m_uiView));
	kMap.m_uiDepth = NewDepth();
	D3D12_DEPTH_STENCIL_VIEW_DESC d = {};
	d.Format = DXGI_FORMAT_D32_FLOAT;
	d.ViewDimension = D3D12_DSV_DIMENSION_TEXTURE2D;
	m_pkD3D12->CreateDepthStencilView(kMap.m_pkResource, &d, DepthHandle(kMap.m_uiDepth));
	return true;
}

bool NiDX12Device::NewPassImage(NiDX12Image*& pk, UINT uiWidth, UINT uiHeight, D3DFORMAT eFormat)
{
	if (pk && (pk->m_uiWidth != uiWidth || pk->m_uiHeight != uiHeight))
	{
		delete pk;  // the card keeps it until it has drawn
		pk = nullptr;
	}
	if (!pk)
		pk = new NiDX12Image(*this, uiWidth, uiHeight, 1, 1, D3DUSAGE_RENDERTARGET, eFormat, D3DPOOL_DEFAULT);
	return pk->Create();
}

ID3D12PipelineState* NiDX12Device::PassPipeline(Pass ePass, DXGI_FORMAT eFormat, bool bStencil, const char* pcPixel)
{
	const uint32_t uiVariant = ePass <= PASS_CAST_PEOPLE ? m_uiShadowQuality : 0;
	const auto kNew = m_kPassPipelines.try_emplace(((uint32_t(eFormat) * 2 + bStencil) * PASSES + ePass) * SHADOW_QUALITIES + uiVariant,
		nullptr);
	ID3D12PipelineState*& pk = kNew.first->second;
	if (!kNew.second)
		return pk;
	std::vector<uint8_t> kVS, kPS;
	bool bNew;
	std::string kError, kSource = pcPixel ? pcPixel : PASS_PS;
	if (ePass <= PASS_CAST_PEOPLE)
		kSource = (ePass == PASS_CAST_PEOPLE ? "#define PEOPLE\n" : "") + kSource + "static const float port_size = " + std::to_string(QUALITIES[uiVariant].m_uiSize) +
			".0f;\nstatic const int REACH = " + std::to_string(QUALITIES[uiVariant].m_iReach) + ";" + CAST_PS;
	else if (!pcPixel)
		kSource += ePass == PASS_OCCLUSION ? OCCLUSION_PS : OCCLUSION_ON_PS;
	if (!NiDX12Compile(CAST_VS, "vs_5_1", kVS, bNew, kError) || !NiDX12Compile(kSource, "ps_5_1", kPS, bNew, kError))
	{
		NiDX12Log("pass %u: %s", ePass, kError.c_str());
		return nullptr;
	}
	D3D12_GRAPHICS_PIPELINE_STATE_DESC k = {};
	k.pRootSignature = m_pkRoot;
	k.VS = { kVS.data(), kVS.size() };
	k.PS = { kPS.data(), kPS.size() };
	k.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
	k.SampleMask = UINT_MAX;
	k.SampleDesc.Count = 1;
	k.NumRenderTargets = 1;
	k.RTVFormats[0] = eFormat;
	D3D12_RENDER_TARGET_BLEND_DESC& b = k.BlendState.RenderTarget[0];
	b.BlendEnable = ePass != PASS_OCCLUSION && ePass != PASS_BLOOM_FIRST && ePass != PASS_BLOOM_DOWN &&
		ePass != PASS_EDGES && ePass != PASS_RAYS;
	b.SrcBlend = b.SrcBlendAlpha = D3D12_BLEND_ZERO;
	b.DestBlend = D3D12_BLEND_SRC_COLOR;
	if (ePass == PASS_BLOOM_UP || ePass == PASS_BLOOM_ON || ePass == PASS_RAYS_ON)
	{
		b.SrcBlend = ePass == PASS_BLOOM_UP ? D3D12_BLEND_ONE : D3D12_BLEND_INV_DEST_COLOR;  // on the picture, never above white
		b.DestBlend = D3D12_BLEND_ONE;
	}
	b.DestBlendAlpha = D3D12_BLEND_ONE;
	b.BlendOp = b.BlendOpAlpha = D3D12_BLEND_OP_ADD;
	b.RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_RED | D3D12_COLOR_WRITE_ENABLE_GREEN | D3D12_COLOR_WRITE_ENABLE_BLUE;
	k.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
	k.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
	if (bStencil)
	{
		k.DSVFormat = DXGI_FORMAT_D24_UNORM_S8_UINT;
		k.DepthStencilState.StencilEnable = TRUE;
		k.DepthStencilState.StencilReadMask = 0x80;
		k.DepthStencilState.FrontFace = { D3D12_STENCIL_OP_KEEP, D3D12_STENCIL_OP_KEEP, D3D12_STENCIL_OP_KEEP,
			ePass == PASS_CAST_PEOPLE ? D3D12_COMPARISON_FUNC_EQUAL : D3D12_COMPARISON_FUNC_NOT_EQUAL };
		k.DepthStencilState.BackFace = k.DepthStencilState.FrontFace;
	}
	const HRESULT hr = m_pkD3D12->CreateGraphicsPipelineState(&k, IID_PPV_ARGS(&pk));
	if (FAILED(hr))
		NiDX12Log("pipeline of the pass %u: %08lx", ePass, hr);
	return pk;
}

void NiDX12Device::Replay(const std::vector<ShadowDraw>& kDraws, D3D12_GPU_VIRTUAL_ADDRESS uiPixelConstants)
{
	for (const ShadowDraw& d : kDraws)
	{
		m_pkList->SetPipelineState(d.m_pkPipeline);
		m_pkList->IASetPrimitiveTopology(d.m_eTopology);
		m_pkList->IASetVertexBuffers(0, VERTEX_SLOTS, d.m_akVertices);
		m_pkList->IASetIndexBuffer(&d.m_kIndices);
		m_pkList->SetGraphicsRoot32BitConstants(0, 16, d.m_auiRoot, 0);
		for (UINT i = 0; i < 3; ++i)
			m_pkList->SetGraphicsRootConstantBufferView(i + 1, i == 1 && uiPixelConstants ? uiPixelConstants : d.m_auiConstants[i]);
		m_pkList->DrawIndexedInstanced(d.m_uiVertices, d.m_uiInstances, d.m_uiStart, d.m_iBase, 0);
	}
	m_kStats.m_uiDraws += uint32_t(kDraws.size());
}

void NiDX12Device::ReplaySorted(std::vector<ShadowDraw>& kDraws)
{
	m_kSorted.clear();
	for (const ShadowDraw& d : kDraws)
		m_kSorted.push_back(&d);
	std::stable_sort(m_kSorted.begin(), m_kSorted.end(), [](const ShadowDraw* a, const ShadowDraw* b) { return a->m_pkPipeline < b->m_pkPipeline; });
	const ShadowDraw* p = nullptr;
	for (const ShadowDraw* d : m_kSorted)
	{
		if (!p || p->m_pkPipeline != d->m_pkPipeline)
		{
			m_pkList->SetPipelineState(d->m_pkPipeline);
			++m_kStats.m_uiPipelineChanges;
		}
		if (!p || p->m_eTopology != d->m_eTopology)
			m_pkList->IASetPrimitiveTopology(d->m_eTopology);
		if (!p || memcmp(p->m_akVertices, d->m_akVertices, sizeof(d->m_akVertices)))
			m_pkList->IASetVertexBuffers(0, VERTEX_SLOTS, d->m_akVertices);
		if (!p || memcmp(&p->m_kIndices, &d->m_kIndices, sizeof(d->m_kIndices)))
			m_pkList->IASetIndexBuffer(&d->m_kIndices);
		if (!p || memcmp(p->m_auiRoot, d->m_auiRoot, sizeof(d->m_auiRoot)))
			m_pkList->SetGraphicsRoot32BitConstants(0, 16, d->m_auiRoot, 0);
		for (UINT i = 0; i < 3; ++i)
			if (!p || p->m_auiConstants[i] != d->m_auiConstants[i])
				m_pkList->SetGraphicsRootConstantBufferView(i + 1, d->m_auiConstants[i]);
		m_pkList->DrawIndexedInstanced(d->m_uiVertices, d->m_uiInstances, d->m_uiStart, d->m_iBase, 0);
		p = d;
	}
	m_kStats.m_uiDraws += uint32_t(kDraws.size());
	kDraws.clear();
}

D3D12_CPU_DESCRIPTOR_HANDLE NiDX12Device::ReadDepth(NiDX12Image& kDepth)
{
	if (m_pkReadDepth != kDepth.m_pkResource)
	{
		if (m_uiReadDepth != UINT32_MAX)
			TrashDepth(m_uiReadDepth);
		m_uiReadDepth = NewDepth();
		m_pkReadDepth = kDepth.m_pkResource;
		D3D12_DEPTH_STENCIL_VIEW_DESC d = {};
		d.Format = DXGI_FORMAT_D24_UNORM_S8_UINT;
		d.ViewDimension = D3D12_DSV_DIMENSION_TEXTURE2D;
		d.Flags = D3D12_DSV_FLAG_READ_ONLY_DEPTH | D3D12_DSV_FLAG_READ_ONLY_STENCIL;
		m_pkD3D12->CreateDepthStencilView(m_pkReadDepth, &d, DepthHandle(m_uiReadDepth));
	}
	kDepth.Barrier(D3D12_RESOURCE_STATE_DEPTH_READ | D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
	return DepthHandle(m_uiReadDepth);
}

// Seen from the light.
void NiDX12Device::DrawMap(const ShadowMap& kMap, std::vector<ShadowDraw>& kDraws)
{
	D3D12_RESOURCE_BARRIER kBarrier = {};
	kBarrier.Transition = { kMap.m_pkResource, 0, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_DEPTH_WRITE };
	m_pkList->ResourceBarrier(1, &kBarrier);
	const D3D12_CPU_DESCRIPTOR_HANDLE hMap = DepthHandle(kMap.m_uiDepth);
	m_pkList->OMSetRenderTargets(0, nullptr, FALSE, &hMap);
	m_pkList->ClearDepthStencilView(hMap, D3D12_CLEAR_FLAG_DEPTH, 1.0f, 0, 0, nullptr);
	const D3D12_VIEWPORT v = { 0.0f, 0.0f, float(kMap.m_uiSize), float(kMap.m_uiSize), 0.0f, 1.0f };
	const D3D12_RECT r = { 0, 0, LONG(kMap.m_uiSize), LONG(kMap.m_uiSize) };
	m_pkList->RSSetViewports(1, &v);
	m_pkList->RSSetScissorRects(1, &r);
	ReplaySorted(kDraws);
	std::swap(kBarrier.Transition.StateBefore, kBarrier.Transition.StateAfter);
	m_pkList->ResourceBarrier(1, &kBarrier);
}

bool NiDX12Device::BeginScenery(const float afDirection[3], const float afCenter[3])
{
	std::lock_guard<std::recursive_mutex> kLock(m_kMutex);
	Open();
	m_bSceneryOn = false;
	if (m_kStyle.m_fScenery <= 0.0f)
		return false;
	float l[3] = { afDirection[0], afDirection[1], afDirection[2] }, fMoved = 0.0f, fTurned = 0.0f;
	Normalize(l);
	for (int i = 0; i < 3; ++i)
	{
		fMoved += (afCenter[i] - m_afSceneryCenter[i]) * (afCenter[i] - m_afSceneryCenter[i]);
		fTurned += (l[i] - m_afSceneryLight[i]) * (l[i] - m_afSceneryLight[i]);
	}
	m_bSceneryOn = true;
	const uint64_t uiNow = GetTickCount64();
	if (m_kSceneryMap.m_pkResource && fMoved < 100.0f && fTurned < 0.00005f && uiNow - m_uiSceneryTime < 5000)
		return false;
	memcpy(m_afSceneryCenter, afCenter, 12);
	memcpy(m_afSceneryLight, l, 12);
	m_uiSceneryTime = uiNow;
	m_kSceneryDraws.clear();
	m_bScenery = true;
	return true;
}

void NiDX12Device::EndScenery()
{
	using namespace DirectX;
	std::lock_guard<std::recursive_mutex> kLock(m_kMutex);
	if (!m_bScenery)
		return;
	m_bScenery = false;
	m_bSceneryOn = CreateMap(m_kSceneryMap, m_kStyle.m_uiCastQuality <= 1 ? 2048 : 4096);
	if (!m_bSceneryOn)
		return;
	XMFLOAT4X4 k;
	XMStoreFloat4x4(&k, XMLoadFloat4x4(reinterpret_cast<const XMFLOAT4X4*>(&m_akTransform[D3DTS_VIEW])) *
		XMLoadFloat4x4(reinterpret_cast<const XMFLOAT4X4*>(&m_akTransform[D3DTS_PROJECTION])));
	for (int i = 0; i < 3; ++i)
		for (int j = 0; j < 4; ++j)
			m_aafScenery[i][j] = k.m[j][i];
	DrawMap(m_kSceneryMap, m_kSceneryDraws);
	m_pkPipeline = nullptr;
	m_eTopology = D3D_PRIMITIVE_TOPOLOGY_UNDEFINED;
	m_uiDirty = DIRTY_ALL;
}

bool NiDX12Device::CastShadows(float fFogStart, float fFogEnd)
{
	std::lock_guard<std::recursive_mutex> kLock(m_kMutex);
	if (!m_bShadows)
		return false;
	m_bShadows = false;
	m_uiDirty |= DIRTY_PIPELINE | DIRTY_VIEWPORT;
	if (!m_apkRT[0] || !m_pkDS || !m_pkDS->m_pkImage->m_pkResource)
		return false;
	NiDX12Image &kTarget = *m_apkRT[0]->m_pkImage, &kDepth = *m_pkDS->m_pkImage;
	const bool bStencil = HasStencil(m_pkDS);
	if (!m_kOutlineDraws.empty())
	{
		BindTargets();
		ApplyViewport();
		m_pkList->OMSetStencilRef(m_uiStencilRef = 0x80);   // as MarkObject
		ReplaySorted(m_kOutlineDraws);
		m_pkPipeline = nullptr;
		m_eTopology = D3D_PRIMITIVE_TOPOLOGY_UNDEFINED;
		m_uiDirty = DIRTY_ALL;
	}
	const bool bCast = !m_kShadowDraws.empty() && CreateMap(m_kShadowMap, QUALITIES[m_uiShadowQuality].m_uiSize);
	const bool bScenery = m_bSceneryOn && m_kSceneryMap.m_pkResource;
	m_bSceneryOn = false;
	const bool bOcclusion = m_kStyle.m_fOcclusion > 0.0f &&
		NewPassImage(m_pkOcclusion, kTarget.m_uiWidth, kTarget.m_uiHeight, D3DFMT_A8R8G8B8);
	CastConstants k = {};
	ID3D12Resource* pk;
	uint64_t uiAt;
	D3D12_GPU_VIRTUAL_ADDRESS uiConstants;
	uint8_t* puc = bCast || bOcclusion || bScenery ? UploadMemory(sizeof(k), 256, pk, uiAt, uiConstants) : nullptr;
	if (!puc)
		return false;
	if (bCast)
		DrawMap(m_kShadowMap, m_kShadowDraws);

	using namespace DirectX;
	const XMMATRIX kView = XMLoadFloat4x4(reinterpret_cast<const XMFLOAT4X4*>(&m_akTransform[D3DTS_VIEW]));
	const XMMATRIX kProjection = XMLoadFloat4x4(reinterpret_cast<const XMFLOAT4X4*>(&m_akTransform[D3DTS_PROJECTION]));
	XMStoreFloat4x4(reinterpret_cast<XMFLOAT4X4*>(k.m_aafInverse), XMMatrixInverse(nullptr, kView * kProjection));
	memcpy(k.m_aafLight, m_kMisc.m_aafLight, sizeof(k.m_aafLight));
	memcpy(k.m_afColor, m_kDay.m_afShadowColor, 12);
	k.m_afColor[3] = bCast ? m_kStyle.m_fCast * m_kDay.m_fShadow : 0.0f;
	memcpy(k.m_aafScenery, m_aafScenery, sizeof(k.m_aafScenery));
	k.m_afScenery[0] = bScenery ? m_kStyle.m_fScenery * m_kDay.m_fShadow : 0.0f;
	k.m_afScenery[1] = float(m_kSceneryMap.m_uiSize);
	k.m_afScenery[2] = 0.10f * std::sqrt(m_aafScenery[2][0] * m_aafScenery[2][0] + m_aafScenery[2][1] * m_aafScenery[2][1] +
		m_aafScenery[2][2] * m_aafScenery[2][2]);  // in the units of the scene
	XMFLOAT4X4 kCamera;
	XMStoreFloat4x4(&kCamera, XMMatrixInverse(nullptr, kView));
	memcpy(k.m_afEye, kCamera.m[3], 12);
	k.m_afPort[0] = float(m_kViewport.X);
	k.m_afPort[1] = float(m_kViewport.Y);
	k.m_afPort[2] = float(m_kViewport.Width);
	k.m_afPort[3] = float(m_kViewport.Height);
	k.m_afFog[0] = fFogStart;
	k.m_afFog[1] = std::max(fFogEnd, fFogStart + 0.01f);
	k.m_afFog[2] = 0.05f * 0.5f / DEPTH;
	k.m_auiTextures[0] = kDepth.View(false);
	k.m_auiTextures[1] = m_kShadowMap.m_uiView;
	k.m_auiTextures[3] = m_kSceneryMap.m_uiView;
	k.m_auiTextures[2] = bOcclusion ? m_pkOcclusion->View(false) : 0;
	XMMATRIX kTurn = kView;
	kTurn.r[3] = XMVectorSet(0.0f, 0.0f, 0.0f, 1.0f);
	XMStoreFloat4x4(reinterpret_cast<XMFLOAT4X4*>(k.m_aafRelative), XMMatrixInverse(nullptr, kTurn * kProjection));
	memcpy(k.m_afOcclusionColor, m_kStyle.m_afOcclusionColor, 12);
	k.m_afOcclusionColor[3] = m_kStyle.m_fOcclusion;
	k.m_afOcclusion[0] = m_kStyle.m_fOcclusionRadius;
	k.m_afOcclusion[1] = 0.5f * k.m_afPort[3] * std::fabs(XMVectorGetY(kProjection.r[1]));  // points for one unit at one unit
	memcpy(puc, &k, sizeof(k));
	const D3D12_CPU_DESCRIPTOR_HANDLE hDepth = bStencil ? ReadDepth(kDepth) : D3D12_CPU_DESCRIPTOR_HANDLE{};
	if (!bStencil)
		kDepth.Barrier(D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
	const D3D12_VIEWPORT v = { k.m_afPort[0], k.m_afPort[1], k.m_afPort[2], k.m_afPort[3], 0.0f, 1.0f };
	const D3D12_RECT r = { LONG(m_kViewport.X), LONG(m_kViewport.Y), LONG(m_kViewport.X + m_kViewport.Width),
		LONG(m_kViewport.Y + m_kViewport.Height) };
	m_pkList->RSSetViewports(1, &v);
	m_pkList->RSSetScissorRects(1, &r);
	m_pkList->OMSetStencilRef(0x80);
	m_pkList->SetGraphicsRootConstantBufferView(2, uiConstants);
	m_pkList->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
	auto Draw = [&](Pass ePass, NiDX12Image& kTo, D3D12_CPU_DESCRIPTOR_HANDLE hTo, bool bClear)
	{
		ID3D12PipelineState* pkPipeline = PassPipeline(ePass, kTo.m_pkFormat->m_eTarget, bStencil);
		if (!pkPipeline)
			return;
		kTo.Barrier(D3D12_RESOURCE_STATE_RENDER_TARGET);
		if (bClear)
		{
			const float afBlack[4] = { 0.0f, 0.0f, 0.0f, 1.0f };
			m_pkList->ClearRenderTargetView(hTo, afBlack, 0, nullptr);
		}
		m_pkList->OMSetRenderTargets(1, &hTo, FALSE, bStencil ? &hDepth : nullptr);
		m_pkList->SetPipelineState(pkPipeline);
		m_pkList->DrawInstanced(3, 1, 0, 0);
		++m_kStats.m_uiDraws;
	};
	const D3D12_CPU_DESCRIPTOR_HANDLE hTarget = kTarget.Target(m_apkRT[0]->m_uiFace, m_apkRT[0]->m_uiLevel, false);
	if (bOcclusion)
	{
		Draw(PASS_OCCLUSION, *m_pkOcclusion, m_pkOcclusion->Target(0, 0, false), true);
		m_pkOcclusion->Barrier(D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
		Draw(PASS_OCCLUSION_ON, kTarget, hTarget, false);
	}
	if (bCast || bScenery)
		Draw(PASS_CAST, kTarget, hTarget, false);
	if (bScenery && bStencil)
		Draw(PASS_CAST_PEOPLE, kTarget, hTarget, false);
	m_pkPipeline = nullptr;
	m_eTopology = D3D_PRIMITIVE_TOPOLOGY_UNDEFINED;
	m_uiDirty = DIRTY_ALL;
	return true;
}
