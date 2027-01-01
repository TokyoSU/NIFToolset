// The steps along the edges of the objects made smooth on the finished picture, only with NiDX12Style::m_fEdges: each edge
// is followed on both sides to its ends, which gives how much of the other side a point takes (the method of FXAA).
#include "NiDX12Device.h"
#include <cstring>

namespace
{
const char* const EDGES_PS = R"(
cbuffer Edges : register(b2) { uint4 tex; float4 set; };   // the picture and its size; how much
Texture2D<float4> g_t2[] : register(t0, space1);
float3 Read(int2 at) { return g_t2[tex.x].Load(int3(clamp(at, 0, int2(tex.yz) - 1), 0)).rgb; }
float Light(int2 at) { return dot(Read(at), float3(0.299f, 0.587f, 0.114f)); }
static const int FAR = 12;
float4 main(float4 p : SV_Position) : SV_Target
{
	int2 at = int2(p.xy);
	float3 color = Read(at);
	float m = dot(color, float3(0.299f, 0.587f, 0.114f));
	float n = Light(at - int2(0, 1)), s = Light(at + int2(0, 1)), w = Light(at - int2(1, 0)), e = Light(at + int2(1, 0));
	float most = max(m, max(max(n, s), max(w, e))), range = most - min(m, min(min(n, s), min(w, e)));
	if (range < max(0.04f, most * 0.125f))
		discard;
	float nw = Light(at + int2(-1, -1)), ne = Light(at + int2(1, -1)), sw = Light(at + int2(-1, 1)), se = Light(at + int2(1, 1));
	bool flat = abs(n + s - 2 * m) * 2 + abs(ne + se - 2 * e) + abs(nw + sw - 2 * w) >=
		abs(w + e - 2 * m) * 2 + abs(nw + ne - 2 * n) + abs(sw + se - 2 * s);
	float a = flat ? n : w, b = flat ? s : e;
	bool first = abs(a - m) >= abs(b - m);
	int2 over = (flat ? int2(0, 1) : int2(1, 0)) * (first ? -1 : 1), along = flat ? int2(1, 0) : int2(0, 1);
	float middle = 0.5f * (m + (first ? a : b)), end = 0.25f * max(abs(a - m), abs(b - m));
	float2 away = FAR, last = 0.0f;
	[unroll] for (int side = 0; side < 2; ++side)
		[loop] for (int k = 1; k <= FAR; ++k)
		{
			int2 to = at + along * (side ? k : -k);
			last[side] = 0.5f * (Light(to) + Light(to + over)) - middle;
			if (abs(last[side]) >= end)
			{
				away[side] = k;
				break;
			}
		}
	bool left = away.x < away.y;
	float part = ((left ? last.x : last.y) < 0.0f) != (m < middle) ? 0.5f - min(away.x, away.y) / (away.x + away.y) : 0.0f;
	// The single points and the thin lines.
	float alone = saturate(abs((2.0f * (n + s + w + e) + nw + ne + sw + se) / 12.0f - m) / range);
	alone = alone * alone * (3.0f - 2.0f * alone);
	part = max(part, alone * alone * 0.5f);
	return float4(lerp(color, Read(at + over), part * set.x), 1.0f);
}
)";
}

// The picture is read while it is drawn: a copy.
NiDX12Image* NiDX12Device::CopyPicture(NiDX12Image& kPicture)
{
	if (!NewPassImage(m_pkPicture, kPicture.m_uiWidth, kPicture.m_uiHeight, kPicture.m_pkFormat->m_eD3D9))
		return nullptr;
	kPicture.Barrier(D3D12_RESOURCE_STATE_COPY_SOURCE);
	m_pkPicture->Barrier(D3D12_RESOURCE_STATE_COPY_DEST);
	m_pkList->CopyResource(m_pkPicture->m_pkResource, kPicture.m_pkResource);
	m_pkPicture->Barrier(D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
	kPicture.Barrier(D3D12_RESOURCE_STATE_RENDER_TARGET);
	return m_pkPicture;
}

bool NiDX12Device::DrawLast(const float afDirection[3])
{
	std::lock_guard<std::recursive_mutex> kLock(m_kMutex);
	if ((m_kStyle.m_fEdges <= 0.0f && m_kStyle.m_fBloom <= 0.0f && m_kStyle.m_fRays <= 0.0f) || !m_apkRT[0] || m_apkRT[0]->m_uiLevel ||
		!m_apkRT[0]->m_pkImage->m_pkResource)
		return false;
	NiDX12Image& kPicture = *m_apkRT[0]->m_pkImage;
	// Not for a view on a part of the picture (a portrait in a window).
	if (m_kViewport.X || m_kViewport.Y || m_kViewport.Width != kPicture.m_uiWidth || m_kViewport.Height != kPicture.m_uiHeight)
		return false;
	Open();
	const bool bEdges = m_kStyle.m_fEdges > 0.0f && DrawEdges(kPicture);
	const bool bRays = m_kStyle.m_fRays > 0.0f && DrawRays(kPicture, afDirection);
	const bool bBloom = m_kStyle.m_fBloom > 0.0f && DrawBloom(kPicture);
	m_pkPipeline = nullptr;
	m_eTopology = D3D_PRIMITIVE_TOPOLOGY_UNDEFINED;
	m_uiDirty = DIRTY_ALL;
	return bEdges || bRays || bBloom;
}

bool NiDX12Device::DrawEdges(NiDX12Image& kPicture)
{
	ID3D12PipelineState* pkPipeline = PassPipeline(PASS_EDGES, kPicture.m_pkFormat->m_eTarget, false, EDGES_PS);
	ID3D12Resource* pk;
	uint64_t uiAt;
	D3D12_GPU_VIRTUAL_ADDRESS uiConstants;
	struct { uint32_t m_auiTexture[4]; float m_afSet[4]; } k = {};
	uint8_t* puc = UploadMemory(sizeof(k), 256, pk, uiAt, uiConstants);
	NiDX12Image* pkCopy = pkPipeline && puc ? CopyPicture(kPicture) : nullptr;
	if (!pkCopy)
		return false;
	k = { { pkCopy->View(false), kPicture.m_uiWidth, kPicture.m_uiHeight, 0 }, { m_kStyle.m_fEdges, 0.0f, 0.0f, 0.0f } };
	memcpy(puc, &k, sizeof(k));
	const D3D12_CPU_DESCRIPTOR_HANDLE hTo = kPicture.Target(m_apkRT[0]->m_uiFace, 0, false);
	const D3D12_VIEWPORT v = { 0.0f, 0.0f, float(kPicture.m_uiWidth), float(kPicture.m_uiHeight), 0.0f, 1.0f };
	const D3D12_RECT r = { 0, 0, LONG(kPicture.m_uiWidth), LONG(kPicture.m_uiHeight) };
	m_pkList->OMSetRenderTargets(1, &hTo, FALSE, nullptr);
	m_pkList->RSSetViewports(1, &v);
	m_pkList->RSSetScissorRects(1, &r);
	m_pkList->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
	m_pkList->SetPipelineState(pkPipeline);
	m_pkList->SetGraphicsRootConstantBufferView(2, uiConstants);
	m_pkList->DrawInstanced(3, 1, 0, 0);
	++m_kStats.m_uiDraws;
	return true;
}
