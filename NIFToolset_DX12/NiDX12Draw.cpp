// From the state of Direct3D 9 to the commands of a draw.
#include "NiDX12Device.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace
{
float AsFloat(DWORD ui) { float f; memcpy(&f, &ui, 4); return f; }

D3D12_BLEND BlendOf(DWORD ui, bool bAlpha)
{
	switch (ui)
	{
	case D3DBLEND_ZERO: return D3D12_BLEND_ZERO;
	case D3DBLEND_ONE: return D3D12_BLEND_ONE;
	case D3DBLEND_SRCCOLOR: return bAlpha ? D3D12_BLEND_SRC_ALPHA : D3D12_BLEND_SRC_COLOR;
	case D3DBLEND_INVSRCCOLOR: return bAlpha ? D3D12_BLEND_INV_SRC_ALPHA : D3D12_BLEND_INV_SRC_COLOR;
	case D3DBLEND_SRCALPHA: case D3DBLEND_BOTHSRCALPHA: return D3D12_BLEND_SRC_ALPHA;
	case D3DBLEND_INVSRCALPHA: case D3DBLEND_BOTHINVSRCALPHA: return D3D12_BLEND_INV_SRC_ALPHA;
	case D3DBLEND_DESTALPHA: return D3D12_BLEND_DEST_ALPHA;
	case D3DBLEND_INVDESTALPHA: return D3D12_BLEND_INV_DEST_ALPHA;
	case D3DBLEND_DESTCOLOR: return bAlpha ? D3D12_BLEND_DEST_ALPHA : D3D12_BLEND_DEST_COLOR;
	case D3DBLEND_INVDESTCOLOR: return bAlpha ? D3D12_BLEND_INV_DEST_ALPHA : D3D12_BLEND_INV_DEST_COLOR;
	case D3DBLEND_SRCALPHASAT: return bAlpha ? D3D12_BLEND_ONE : D3D12_BLEND_SRC_ALPHA_SAT;
	case D3DBLEND_BLENDFACTOR: return D3D12_BLEND_BLEND_FACTOR;
	case D3DBLEND_INVBLENDFACTOR: return D3D12_BLEND_INV_BLEND_FACTOR;
	default: return D3D12_BLEND_ONE;
	}
}

// D3DBLENDOP, D3DCMPFUNC and D3DSTENCILOP have the same numbers in both.
D3D12_BLEND_OP BlendOpOf(DWORD ui) { return ui >= 1 && ui <= 5 ? D3D12_BLEND_OP(ui) : D3D12_BLEND_OP_ADD; }
D3D12_COMPARISON_FUNC CompareOf(DWORD ui) { return ui >= 1 && ui <= 8 ? D3D12_COMPARISON_FUNC(ui) : D3D12_COMPARISON_FUNC_ALWAYS; }
D3D12_STENCIL_OP StencilOf(DWORD ui) { return ui >= 1 && ui <= 8 ? D3D12_STENCIL_OP(ui) : D3D12_STENCIL_OP_KEEP; }

struct VertexFormat
{
	DXGI_FORMAT m_eFormat;
	uint8_t m_ucScale;  // 1: times 255, 2: times 32767
};

VertexFormat VertexFormatOf(BYTE eType)
{
	switch (eType)
	{
	case D3DDECLTYPE_FLOAT1: return { DXGI_FORMAT_R32_FLOAT, 0 };
	case D3DDECLTYPE_FLOAT2: return { DXGI_FORMAT_R32G32_FLOAT, 0 };
	case D3DDECLTYPE_FLOAT3: return { DXGI_FORMAT_R32G32B32_FLOAT, 0 };
	case D3DDECLTYPE_FLOAT4: return { DXGI_FORMAT_R32G32B32A32_FLOAT, 0 };
	case D3DDECLTYPE_D3DCOLOR: return { DXGI_FORMAT_B8G8R8A8_UNORM, 0 };
	case D3DDECLTYPE_UBYTE4: return { DXGI_FORMAT_R8G8B8A8_UNORM, 1 };
	case D3DDECLTYPE_SHORT2: return { DXGI_FORMAT_R16G16_SNORM, 2 };
	case D3DDECLTYPE_SHORT4: return { DXGI_FORMAT_R16G16B16A16_SNORM, 2 };
	case D3DDECLTYPE_UBYTE4N: return { DXGI_FORMAT_R8G8B8A8_UNORM, 0 };
	case D3DDECLTYPE_SHORT2N: return { DXGI_FORMAT_R16G16_SNORM, 0 };
	case D3DDECLTYPE_SHORT4N: return { DXGI_FORMAT_R16G16B16A16_SNORM, 0 };
	case D3DDECLTYPE_USHORT2N: return { DXGI_FORMAT_R16G16_UNORM, 0 };
	case D3DDECLTYPE_USHORT4N: return { DXGI_FORMAT_R16G16B16A16_UNORM, 0 };
	case D3DDECLTYPE_FLOAT16_2: return { DXGI_FORMAT_R16G16_FLOAT, 0 };
	case D3DDECLTYPE_FLOAT16_4: return { DXGI_FORMAT_R16G16B16A16_FLOAT, 0 };
	default: return { DXGI_FORMAT_UNKNOWN, 0 };
	}
}

constexpr UINT ZERO_SLOT = 16;

const char* const BLIT_VS = R"(
cbuffer B : register(b0) { uint4 a; float4 r; };
struct L { float4 pos : SV_Position; float2 uv : UV; };
L main(uint i : SV_VertexID)
{
	const float2 t = float2((i << 1) & 2, i & 2);
	L o;
	o.pos = float4(t * float2(2, -2) + float2(-1, 1), 0, 1);
	o.uv = lerp(r.xy, r.zw, t);
	return o;
}
)";
const char* const BLIT_PS = R"(
cbuffer B : register(b0) { uint4 a; float4 r; };
Texture2D<float4> g_t2[] : register(t0, space1);
SamplerState g_s[] : register(s0, space1);
struct L { float4 pos : SV_Position; float2 uv : UV; };
float4 main(L i) : SV_Target { return g_t2[a.x].SampleLevel(g_s[a.y], i.uv, float(a.z)); }
)";
}

// ----------------------------------------------------------------------------------------------- targets and states

void NiDX12Device::BindTargets()
{
	const bool bSRGB = m_auiRS[D3DRS_SRGBWRITEENABLE] != 0;
	D3D12_CPU_DESCRIPTOR_HANDLE ak[4] = {};
	UINT n = 0;
	for (UINT i = 0; i < 4 && m_apkRT[i]; ++i)
	{
		NiDX12Image& k = *m_apkRT[i]->m_pkImage;
		if (!k.Create())
			break;
		k.Barrier(D3D12_RESOURCE_STATE_RENDER_TARGET);
		k.m_uiLastUse = m_uiFrame;
		ak[n++] = k.Target(m_apkRT[i]->m_uiFace, m_apkRT[i]->m_uiLevel, bSRGB);
	}
	D3D12_CPU_DESCRIPTOR_HANDLE kDepth = {};
	const bool bDepth = m_pkDS && m_pkDS->m_pkImage->Create();
	if (bDepth)
	{
		m_pkDS->m_pkImage->Barrier(D3D12_RESOURCE_STATE_DEPTH_WRITE);
		m_pkDS->m_pkImage->m_uiLastUse = m_uiFrame;
		kDepth = m_pkDS->m_pkImage->Depth();
	}
	m_pkList->OMSetRenderTargets(n, ak, FALSE, bDepth ? &kDepth : nullptr);
	m_uiDirty &= ~DIRTY_TARGETS;
}

void NiDX12Device::ApplyViewport()
{
	const D3D12_VIEWPORT k = { float(m_kViewport.X), float(m_kViewport.Y), float(m_kViewport.Width),
		float(m_kViewport.Height), m_kViewport.MinZ, m_kViewport.MaxZ };
	m_pkList->RSSetViewports(1, &k);
	D3D12_RECT r = { LONG(m_kViewport.X), LONG(m_kViewport.Y), LONG(m_kViewport.X + m_kViewport.Width),
		LONG(m_kViewport.Y + m_kViewport.Height) };
	if (m_auiRS[D3DRS_SCISSORTESTENABLE])
	{
		r.left = std::max(r.left, m_kScissor.left);
		r.top = std::max(r.top, m_kScissor.top);
		r.right = std::max(r.left, std::min(r.right, m_kScissor.right));
		r.bottom = std::max(r.top, std::min(r.bottom, m_kScissor.bottom));
	}
	m_pkList->RSSetScissorRects(1, &r);
	const DWORD c = m_auiRS[D3DRS_BLENDFACTOR];
	const float af[4] = { ((c >> 16) & 255) / 255.0f, ((c >> 8) & 255) / 255.0f, (c & 255) / 255.0f, (c >> 24) / 255.0f };
	m_pkList->OMSetBlendFactor(af);
	m_uiStencilRef = m_auiRS[D3DRS_STENCILREF];
	m_pkList->OMSetStencilRef(m_uiStencilRef);
	m_uiDirty = (m_uiDirty & ~DIRTY_VIEWPORT) | DIRTY_ROOT;
}

bool NiDX12Device::SelectPipeline(uint32_t uiTopologyType)
{
	ID3D12PipelineState* pk = FindPipeline(uiTopologyType);
	if (pk && pk != m_pkPipeline)
	{
		m_pkPipeline = pk;
		m_pkList->SetPipelineState(pk);
		++m_kStats.m_uiPipelineChanges;
	}
	return pk != nullptr;
}

ID3D12PipelineState* NiDX12Device::FindPipeline(uint32_t uiTopologyType)
{
	const DWORD* r = m_auiRS;
	uint32_t auiKey[24] = {};
	uint32_t n = 0;
	auiKey[n++] = m_pkVS->m_uiId;
	auiKey[n++] = m_pkPS->m_uiId;
	auiKey[n++] = m_pkDeclaration->m_uiId;
	uint32_t uiInstanced = 0, uiPixel = 0;
	for (UINT i = 0; i < 16; ++i)
		if (m_auiFreq[i] & D3DSTREAMSOURCE_INSTANCEDATA)
			uiInstanced |= 1u << i;
	if (r[D3DRS_ALPHATESTENABLE] && r[D3DRS_ALPHAFUNC] != D3DCMP_ALWAYS)
		uiPixel |= r[D3DRS_ALPHAFUNC] & NIDX12_PS_ALPHA_MASK;
	if (r[D3DRS_SHADEMODE] == D3DSHADE_FLAT)
		uiPixel |= NIDX12_PS_FLAT;
	if (r[D3DRS_FOGENABLE] && m_pkPS->m_kInfo.m_uiMajor < 3)
	{
		switch (r[D3DRS_FOGTABLEMODE])
		{
		case D3DFOG_LINEAR: uiPixel |= NIDX12_PS_FOG_LINEAR; break;
		case D3DFOG_EXP: uiPixel |= NIDX12_PS_FOG_EXP; break;
		case D3DFOG_EXP2: uiPixel |= NIDX12_PS_FOG_EXP2; break;
		default: uiPixel |= NIDX12_PS_FOG_VERTEX; break;
		}
	}
	const bool bToon = (m_kStyle.m_fShadow > 0.0f || m_kStyle.m_fRim > 0.0f || m_kStyle.m_fHair > 0.0f) && m_pkVS->m_kInfo.m_bToon;
	if (m_bShadow)
		uiPixel = (uiPixel & NIDX12_PS_ALPHA_MASK) | (m_pkVS->m_kInfo.m_bToon ? NIDX12_PS_SHADOW : NIDX12_PS_SCENERY);
	else if (m_bOutline)
		uiPixel |= NIDX12_PS_OUTLINE;
	else if (bToon)
		uiPixel |= NIDX12_PS_TOON | (m_eKind == NIDX12_KIND_HAIR ? NIDX12_PS_HAIR : 0) | (m_eKind == NIDX12_KIND_FACE ? NIDX12_PS_FACE : 0);
	else if (m_eKind == NIDX12_KIND_PLANT && (uiPixel & NIDX12_PS_ALPHA_MASK))
		uiPixel |= NIDX12_PS_WIND;
	// The outline is the inside of the larger object.
	if (m_bWaterPass)
		uiPixel = NIDX12_PS_WATER;
	const DWORD uiCull = !m_bOutline ? r[D3DRS_CULLMODE] : (r[D3DRS_CULLMODE] == D3DCULL_CW ? D3DCULL_CCW : D3DCULL_CW);
	auiKey[n++] = uiInstanced | (uiTopologyType << 16) | (r[D3DRS_CLIPPLANEENABLE] & 0x3F) << 20;
	auiKey[n++] = uiPixel;
	const bool bBlend = r[D3DRS_ALPHABLENDENABLE] != 0, bSeparate = r[D3DRS_SEPARATEALPHABLENDENABLE] != 0;
	if (bBlend)
	{
		auiKey[n] = 1 | r[D3DRS_SRCBLEND] << 1 | r[D3DRS_DESTBLEND] << 6 | r[D3DRS_BLENDOP] << 11;
		if (bSeparate)
			auiKey[n] |= 1u << 15 | r[D3DRS_SRCBLENDALPHA] << 16 | r[D3DRS_DESTBLENDALPHA] << 21 | r[D3DRS_BLENDOPALPHA] << 26;
	}
	++n;
	DXGI_FORMAT aeTargets[4] = {};
	uint32_t uiMasks = 0;
	const bool bSRGB = r[D3DRS_SRGBWRITEENABLE] != 0;
	const DWORD auiMask[4] = { r[D3DRS_COLORWRITEENABLE], r[D3DRS_COLORWRITEENABLE1], r[D3DRS_COLORWRITEENABLE2],
		r[D3DRS_COLORWRITEENABLE3] };
	UINT uiTargets = 0;
	for (; uiTargets < 4 && m_apkRT[uiTargets]; ++uiTargets)
	{
		const NiDX12Format& f = *m_apkRT[uiTargets]->m_pkImage->m_pkFormat;
		aeTargets[uiTargets] = bSRGB ? f.m_eTargetSRGB : f.m_eTarget;
		uiMasks |= (auiMask[uiTargets] & (f.m_bNoAlpha && f.m_ucBytes == 4 ? 7 : 15)) << (uiTargets * 4);
		auiKey[n] |= uint32_t(aeTargets[uiTargets]) << (uiTargets * 8);
	}
	++n;
	const DXGI_FORMAT eDepth = m_pkDS ? m_pkDS->m_pkImage->m_pkFormat->m_eDepth : DXGI_FORMAT_UNKNOWN;
	auiKey[n++] = uiMasks | uint32_t(eDepth) << 16;
	const bool bDepth = r[D3DRS_ZENABLE] != 0 && m_pkDS, bStencil = r[D3DRS_STENCILENABLE] != 0 && m_pkDS;
	if (bDepth)
		auiKey[n] = 1 | (r[D3DRS_ZWRITEENABLE] ? 2 : 0) | r[D3DRS_ZFUNC] << 2;
	if (bStencil)
	{
		auiKey[n] |= 1u << 8 | r[D3DRS_STENCILFAIL] << 9 | r[D3DRS_STENCILZFAIL] << 13 | r[D3DRS_STENCILPASS] << 17 |
			r[D3DRS_STENCILFUNC] << 21 | (r[D3DRS_TWOSIDEDSTENCILMODE] ? 1u << 25 : 0);
		auiKey[n + 1] = (r[D3DRS_STENCILMASK] & 255) | (r[D3DRS_STENCILWRITEMASK] & 255) << 8;
		if (r[D3DRS_TWOSIDEDSTENCILMODE])
			auiKey[n + 1] |= r[D3DRS_CCW_STENCILFAIL] << 16 | r[D3DRS_CCW_STENCILZFAIL] << 20 | r[D3DRS_CCW_STENCILPASS] << 24 |
				r[D3DRS_CCW_STENCILFUNC] << 28;
	}
	// While the shadows are prepared, the stencil tells the characters, that get none, from the rest.
	const bool bMark = m_bShadows && !m_bShadow && bDepth && !r[D3DRS_STENCILENABLE] && r[D3DRS_ZWRITEENABLE] &&
		eDepth == DXGI_FORMAT_D24_UNORM_S8_UINT;
	if (bMark)
		auiKey[n] |= 1u << 27;
	n += 2;
	auiKey[n++] = uiCull | r[D3DRS_FILLMODE] << 4;
	auiKey[n++] = r[D3DRS_DEPTHBIAS];
	auiKey[n++] = r[D3DRS_SLOPESCALEDEPTHBIAS];

	const uint64_t uiHash = NiDX12Hash(auiKey, n * 4);
	auto it = m_kPipelines.find(uiHash);
	if (it != m_kPipelines.end())
		return it->second;

	// A new one.
	ID3D12PipelineState*& pkPipeline = m_kPipelines[uiHash];
	pkPipeline = nullptr;
	const NiDX12ShaderInfo &kVS = m_pkVS->m_kInfo, &kPS = m_pkPS->m_kInfo;
	if (!kVS.m_kError.empty() || !kPS.m_kError.empty())
		return nullptr;
	NiDX12VertexVariant kVariant;
	kVariant.m_uiClipPlanes = r[D3DRS_CLIPPLANEENABLE] & 0x3F;
	kVariant.m_uiWind = (uiPixel & NIDX12_PS_WIND) != 0;
	kVariant.m_uiToon = m_bShadow ? (kVS.m_bToon ? 3 : 0) : (m_bOutline ? 2 : bToon);
	D3D12_INPUT_ELEMENT_DESC akInput[16] = {};
	const UINT uiInputs = UINT(std::min<size_t>(kVS.m_kInputs.size(), 16));
	for (UINT i = 0; i < uiInputs; ++i)
	{
		const NiDX12ShaderInput& kIn = kVS.m_kInputs[i];
		const D3DVERTEXELEMENT9* pk = m_pkDeclaration->Find(kIn.m_ucUsage, kIn.m_ucIndex);
		D3D12_INPUT_ELEMENT_DESC& e = akInput[i];
		e.SemanticName = "IN";
		e.SemanticIndex = i;
		e.InputSlotClass = D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA;
		const VertexFormat f = pk ? VertexFormatOf(pk->Type) : VertexFormat{ DXGI_FORMAT_UNKNOWN, 0 };
		if (f.m_eFormat == DXGI_FORMAT_UNKNOWN)
		{
			if (pk)
				NiDX12Log("vertex type %u", pk->Type);
			e.Format = DXGI_FORMAT_R32G32B32A32_FLOAT;
			e.InputSlot = ZERO_SLOT;
			continue;
		}
		e.Format = f.m_eFormat;
		e.InputSlot = pk->Stream;
		e.AlignedByteOffset = pk->Offset;
		if (uiInstanced & (1u << pk->Stream))
		{
			e.InputSlotClass = D3D12_INPUT_CLASSIFICATION_PER_INSTANCE_DATA;
			e.InstanceDataStepRate = m_auiFreq[pk->Stream] & 0x3FFFFFFF;
		}
		if (f.m_ucScale == 1)
			kVariant.m_uiScale255 |= 1u << i;
		else if (f.m_ucScale == 2)
			kVariant.m_uiScale32767 |= 1u << i;
	}
	auto Code = [this](auto* pkShader, uint64_t uiVariant, auto fnSource, const char* pcProfile) -> const NiDX12Code*
	{
		NiDX12Code& k = pkShader->m_kVariants[uiVariant];
		if (k.m_kBytes.empty())
		{
			bool bNew = false;
			std::string kError;
			const std::string kSource = fnSource();
			if (!NiDX12Compile(kSource, pcProfile, k.m_kBytes, bNew, kError))
			{
				NiDX12Log("shader %u: %s\n%s", pkShader->m_uiId, kError.c_str(), kSource.c_str() + strlen(NIDX12_HLSL_COMMON));
				k.m_kBytes.assign(1, 0);
			}
			m_kStats.m_uiShaders += bNew;
		}
		return k.m_kBytes.size() > 1 ? &k : nullptr;
	};
	const NiDX12Code* pkV = Code(m_pkVS, NiDX12Hash(&kVariant, sizeof(kVariant)),
		[&] { return NiDX12VertexHLSL(kVS, kVariant); }, "vs_5_1");
	const NiDX12Code* pkP = Code(m_pkPS, uiPixel, [&] { return m_bWaterPass ? std::string(NIDX12_WATER_PS) : NiDX12PixelHLSL(kPS, uiPixel); }, "ps_5_1");
	if (!pkV || !pkP)
		return nullptr;

	D3D12_GRAPHICS_PIPELINE_STATE_DESC k = {};
	k.pRootSignature = m_pkRoot;
	k.VS = { pkV->m_kBytes.data(), pkV->m_kBytes.size() };
	k.PS = { pkP->m_kBytes.data(), pkP->m_kBytes.size() };
	k.InputLayout = { akInput, uiInputs };
	k.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE(uiTopologyType);
	k.SampleMask = UINT_MAX;
	k.SampleDesc.Count = 1;
	k.NumRenderTargets = uiTargets;
	k.DSVFormat = eDepth;
	k.BlendState.IndependentBlendEnable = TRUE;
	for (UINT i = 0; i < uiTargets; ++i)
	{
		k.RTVFormats[i] = aeTargets[i];
		D3D12_RENDER_TARGET_BLEND_DESC& b = k.BlendState.RenderTarget[i];
		b.RenderTargetWriteMask = UINT8((uiMasks >> (i * 4)) & 15);
		b.BlendEnable = bBlend;
		DWORD uiSrc = r[D3DRS_SRCBLEND], uiDst = r[D3DRS_DESTBLEND];
		if (uiSrc == D3DBLEND_BOTHSRCALPHA)
			uiDst = D3DBLEND_INVSRCALPHA;
		else if (uiSrc == D3DBLEND_BOTHINVSRCALPHA)
			uiDst = D3DBLEND_SRCALPHA;
		b.SrcBlend = BlendOf(uiSrc, false);
		b.DestBlend = BlendOf(uiDst, false);
		b.BlendOp = BlendOpOf(r[D3DRS_BLENDOP]);
		b.SrcBlendAlpha = BlendOf(bSeparate ? r[D3DRS_SRCBLENDALPHA] : uiSrc, true);
		b.DestBlendAlpha = BlendOf(bSeparate ? r[D3DRS_DESTBLENDALPHA] : uiDst, true);
		b.BlendOpAlpha = bSeparate ? BlendOpOf(r[D3DRS_BLENDOPALPHA]) : b.BlendOp;
	}
	D3D12_RASTERIZER_DESC& a = k.RasterizerState;
	a.FillMode = r[D3DRS_FILLMODE] == D3DFILL_WIREFRAME ? D3D12_FILL_MODE_WIREFRAME : D3D12_FILL_MODE_SOLID;
	a.CullMode = uiCull == D3DCULL_CW ? D3D12_CULL_MODE_FRONT :
		(uiCull == D3DCULL_CCW ? D3D12_CULL_MODE_BACK : D3D12_CULL_MODE_NONE);
	a.DepthClipEnable = TRUE;
	const float fBias = AsFloat(r[D3DRS_DEPTHBIAS]);
	a.DepthBias = INT(std::lround(fBias * (eDepth == DXGI_FORMAT_D16_UNORM ? 65536.0f : 16777216.0f)));
	a.SlopeScaledDepthBias = AsFloat(r[D3DRS_SLOPESCALEDEPTHBIAS]);
	D3D12_DEPTH_STENCIL_DESC& d = k.DepthStencilState;
	d.DepthEnable = bDepth;
	d.DepthWriteMask = bDepth && r[D3DRS_ZWRITEENABLE] ? D3D12_DEPTH_WRITE_MASK_ALL : D3D12_DEPTH_WRITE_MASK_ZERO;
	d.DepthFunc = CompareOf(r[D3DRS_ZFUNC]);
	d.StencilEnable = bStencil;
	d.StencilReadMask = UINT8(r[D3DRS_STENCILMASK]);
	d.StencilWriteMask = UINT8(r[D3DRS_STENCILWRITEMASK]);
	d.FrontFace = { StencilOf(r[D3DRS_STENCILFAIL]), StencilOf(r[D3DRS_STENCILZFAIL]), StencilOf(r[D3DRS_STENCILPASS]),
		CompareOf(r[D3DRS_STENCILFUNC]) };
	d.BackFace = d.FrontFace;
	if (r[D3DRS_TWOSIDEDSTENCILMODE])
		d.BackFace = { StencilOf(r[D3DRS_CCW_STENCILFAIL]), StencilOf(r[D3DRS_CCW_STENCILZFAIL]),
			StencilOf(r[D3DRS_CCW_STENCILPASS]), CompareOf(r[D3DRS_CCW_STENCILFUNC]) };
	if (bMark)
	{
		d.StencilEnable = TRUE;
		d.StencilWriteMask = 0x80;
		d.FrontFace = { D3D12_STENCIL_OP_KEEP, D3D12_STENCIL_OP_KEEP, D3D12_STENCIL_OP_REPLACE, D3D12_COMPARISON_FUNC_ALWAYS };
		d.BackFace = d.FrontFace;
	}
	if (m_bShadow)
	{
		if (!(uiPixel & NIDX12_PS_ALPHA_MASK))
			k.PS = {};
		k.NumRenderTargets = 0;
		for (DXGI_FORMAT& e : k.RTVFormats)
			e = DXGI_FORMAT_UNKNOWN;
		k.BlendState = {};
		k.DSVFormat = DXGI_FORMAT_D32_FLOAT;
		a = {};
		a.FillMode = D3D12_FILL_MODE_SOLID;
		a.CullMode = D3D12_CULL_MODE_NONE;
		a.DepthClipEnable = TRUE;
		a.SlopeScaledDepthBias = 1.0f;
		d = {};
		d.DepthEnable = TRUE;
		d.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ALL;
		d.DepthFunc = D3D12_COMPARISON_FUNC_LESS_EQUAL;
	}
	if (m_bWaterPass)
	{
		k.NumRenderTargets = 1;
		D3D12_RENDER_TARGET_BLEND_DESC& b = k.BlendState.RenderTarget[0];
		b.BlendEnable = TRUE;
		b.SrcBlend = D3D12_BLEND_ONE;
		b.DestBlend = D3D12_BLEND_INV_SRC_ALPHA;
		b.SrcBlendAlpha = D3D12_BLEND_ZERO;
		b.DestBlendAlpha = D3D12_BLEND_ONE;
		b.BlendOp = b.BlendOpAlpha = D3D12_BLEND_OP_ADD;
		b.RenderTargetWriteMask = 7;
		d.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ZERO;
		d.StencilEnable = FALSE;
	}
	const HRESULT hr = m_pkD3D12->CreateGraphicsPipelineState(&k, IID_PPV_ARGS(&pkPipeline));
	if (FAILED(hr))
	{
		NiDX12Log("pipeline of the shaders %u %u: %08lx", m_pkVS->m_uiId, m_pkPS->m_uiId, hr);
		pkPipeline = nullptr;
		return nullptr;
	}
	++m_kStats.m_uiPipelines;
	return pkPipeline;
}

void NiDX12Device::BindVertices()
{
	D3D12_VERTEX_BUFFER_VIEW ak[ZERO_SLOT + 1] = {};
	for (UINT i = 0; i < 16; ++i)
	{
		NiDX12VertexBuffer* pk = m_apkStreams[i];
		if (!pk || m_auiOffset[i] >= pk->m_kBuffer.m_uiLength)
			continue;
		const D3D12_GPU_VIRTUAL_ADDRESS ui = pk->m_kBuffer.Use();
		if (ui)
			ak[i] = { ui + m_auiOffset[i], pk->m_kBuffer.m_uiLength - m_auiOffset[i], m_auiStride[i] };
	}
	ak[ZERO_SLOT] = { m_kZeroVertex.m_uiAddress, 256, 0 };
	m_pkList->IASetVertexBuffers(0, ZERO_SLOT + 1, ak);
	static_assert(sizeof(ak) == sizeof(m_akVertexViews));
	memcpy(m_akVertexViews, ak, sizeof(ak));
	if (m_pkIndices)
	{
		const D3D12_GPU_VIRTUAL_ADDRESS ui = m_pkIndices->m_kBuffer.Use();
		const D3D12_INDEX_BUFFER_VIEW k = { ui, ui ? m_pkIndices->m_kBuffer.m_uiLength : 0,
			m_pkIndices->m_eFormat == D3DFMT_INDEX32 ? DXGI_FORMAT_R32_UINT : DXGI_FORMAT_R16_UINT };
		m_pkList->IASetIndexBuffer(&k);
		m_kIndexView = k;
	}
	m_uiDirty &= ~DIRTY_VERTICES;
}

// ----------------------------------------------------------------------------------------- textures and constants

uint32_t NiDX12Device::SamplerIndex(uint32_t i)
{
	if (!(m_uiSamplerDirty & (1u << i)))
		return m_aucSampler[i];
	m_uiSamplerDirty &= ~(1u << i);
	const DWORD* s = m_auiSamp[i];
	auto Address = [](DWORD ui) { return ui >= 1 && ui <= 5 ? D3D12_TEXTURE_ADDRESS_MODE(ui) : D3D12_TEXTURE_ADDRESS_MODE_WRAP; };
	D3D12_SAMPLER_DESC k = {};
	const bool bAniso = s[D3DSAMP_MINFILTER] == D3DTEXF_ANISOTROPIC || s[D3DSAMP_MAGFILTER] == D3DTEXF_ANISOTROPIC;
	const bool bMin = s[D3DSAMP_MINFILTER] >= D3DTEXF_LINEAR, bMag = s[D3DSAMP_MAGFILTER] >= D3DTEXF_LINEAR;
	const bool bMip = s[D3DSAMP_MIPFILTER] >= D3DTEXF_LINEAR;
	k.Filter = bAniso ? D3D12_FILTER_ANISOTROPIC : D3D12_ENCODE_BASIC_FILTER(UINT(bMin), UINT(bMag), UINT(bMip),
		D3D12_FILTER_REDUCTION_TYPE_STANDARD);
	k.AddressU = Address(s[D3DSAMP_ADDRESSU]);
	k.AddressV = Address(s[D3DSAMP_ADDRESSV]);
	k.AddressW = Address(s[D3DSAMP_ADDRESSW]);
	k.MipLODBias = std::max(-16.0f, std::min(15.99f, AsFloat(s[D3DSAMP_MIPMAPLODBIAS])));
	k.MaxAnisotropy = bAniso ? std::max<UINT>(1, std::min<UINT>(16, s[D3DSAMP_MAXANISOTROPY])) : 1;
	k.ComparisonFunc = D3D12_COMPARISON_FUNC_NEVER;
	const DWORD c = s[D3DSAMP_BORDERCOLOR];
	k.BorderColor[0] = ((c >> 16) & 255) / 255.0f;
	k.BorderColor[1] = ((c >> 8) & 255) / 255.0f;
	k.BorderColor[2] = (c & 255) / 255.0f;
	k.BorderColor[3] = (c >> 24) / 255.0f;
	k.MinLOD = float(s[D3DSAMP_MAXMIPLEVEL]);
	k.MaxLOD = s[D3DSAMP_MIPFILTER] == D3DTEXF_NONE ? k.MinLOD : D3D12_FLOAT32_MAX;
	const uint64_t uiHash = NiDX12Hash(&k, sizeof(k));
	auto it = m_kSamplerIndex.find(uiHash);
	if (it == m_kSamplerIndex.end())
	{
		const uint32_t ui = uint32_t(m_kSamplerIndex.size());
		if (ui >= 256)  // 8 bits in the numbers of a draw
		{
			NiDX12Log("no more samplers");
			return m_aucSampler[i];
		}
		D3D12_CPU_DESCRIPTOR_HANDLE h = m_pkSamplers->GetCPUDescriptorHandleForHeapStart();
		h.ptr += SIZE_T(ui) * m_uiSamplerStep;
		m_pkD3D12->CreateSampler(&k, h);
		it = m_kSamplerIndex.emplace(uiHash, ui).first;
	}
	m_aucSampler[i] = uint8_t(it->second);
	return it->second;
}

NiDX12Image* NiDX12Device::DefaultImage(uint32_t uiType)
{
	return uiType == 3 ? &m_pkDefaultCube->m_kImage : &m_pkDefault2D->m_kImage;
}

void NiDX12Device::BindTextures()
{
	const NiDX12ShaderInfo& kPS = m_pkPS->m_kInfo;
	uint32_t auiTex[8], auiSmp[4];
	memcpy(auiTex, m_auiRoot, sizeof(auiTex));
	memcpy(auiSmp, m_auiRoot + 8, sizeof(auiSmp));
	for (uint32_t i = 0; i < 16; ++i)
	{
		if (!(kPS.m_uiSamplers & (1u << i)))
			continue;
		NiDX12Texture* pkTexture = m_apkTextures[i];
		const uint32_t uiType = kPS.m_aucSamplerType[i];
		const bool bCube = pkTexture && pkTexture->m_kImage.m_uiFaces == 6;
		NiDX12Image* pk = pkTexture && bCube == (uiType == 3) ? &pkTexture->m_kImage : DefaultImage(uiType);
		pk->Upload();
		if (!pk->m_pkResource)
			pk = DefaultImage(uiType);
		constexpr D3D12_RESOURCE_STATES READ = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE |
			D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;
		if (pk->m_eState != READ)
			pk->Barrier(READ);
		pk->m_uiLastUse = m_uiFrame;
		const uint32_t uiView = pk->View(m_auiSamp[i][D3DSAMP_SRGBTEXTURE] != 0);
		uint32_t& t = auiTex[i >> 1];
		t = (i & 1) ? (t & 0xFFFF) | uiView << 16 : (t & 0xFFFF0000) | uiView;
		uint32_t& s = auiSmp[i >> 2];
		const uint32_t uiShift = (i & 3) * 8;
		s = (s & ~(255u << uiShift)) | SamplerIndex(i) << uiShift;
	}
	if (memcmp(auiTex, m_auiRoot, sizeof(auiTex)) || memcmp(auiSmp, m_auiRoot + 8, sizeof(auiSmp)))
	{
		memcpy(m_auiRoot, auiTex, sizeof(auiTex));
		memcpy(m_auiRoot + 8, auiSmp, sizeof(auiSmp));
		m_uiDirty |= DIRTY_ROOT;
	}
	m_uiDirty &= ~DIRTY_TEXTURES;
}

void NiDX12Device::BindConstants()
{
	ID3D12Resource* pk;
	uint64_t uiAt;
	D3D12_GPU_VIRTUAL_ADDRESS uiAddress;
	if (m_uiDirty & DIRTY_VSF)
	{
		m_uiVSConstants = std::max(m_pkVS->m_kInfo.m_uiConstants, 1u);
		if (uint8_t* puc = UploadMemory(m_uiVSConstants * 16, 256, pk, uiAt, uiAddress))
		{
			memcpy(puc, m_aafVS, size_t(m_uiVSConstants) * 16);
			m_pkList->SetGraphicsRootConstantBufferView(1, m_auiConstants[0] = uiAddress);
		}
	}
	if (m_uiDirty & DIRTY_PSF)
	{
		m_uiPSConstants = std::max(m_pkPS->m_kInfo.m_uiConstants, 1u);
		if (uint8_t* puc = UploadMemory(m_uiPSConstants * 16, 256, pk, uiAt, uiAddress))
		{
			memcpy(puc, m_aafPS, size_t(m_uiPSConstants) * 16);
			m_pkList->SetGraphicsRootConstantBufferView(2, m_auiConstants[1] = uiAddress);
		}
	}
	if (m_uiDirty & DIRTY_MISC)
	{
		const DWORD c = m_auiRS[D3DRS_FOGCOLOR];
		m_kMisc.m_afFogColor[0] = ((c >> 16) & 255) / 255.0f;
		m_kMisc.m_afFogColor[1] = ((c >> 8) & 255) / 255.0f;
		m_kMisc.m_afFogColor[2] = (c & 255) / 255.0f;
		m_kMisc.m_afFog[0] = AsFloat(m_auiRS[D3DRS_FOGSTART]);
		m_kMisc.m_afFog[1] = AsFloat(m_auiRS[D3DRS_FOGEND]);
		m_kMisc.m_afFog[2] = AsFloat(m_auiRS[D3DRS_FOGDENSITY]);
		m_kMisc.m_afToon[0] = m_kStyle.m_fShadow;
		m_kMisc.m_afToon[1] = m_kStyle.m_fShadowFrom;
		m_kMisc.m_afToon[2] = m_kStyle.m_fShadowTo;
	m_kMisc.m_afToon[3] = m_kStyle.m_fHair;
	m_kMisc.m_afToonColor[3] = m_kStyle.m_fFace;
		memcpy(m_kMisc.m_afToonColor, m_kStyle.m_afShadowColor, 12);
		memcpy(m_kMisc.m_afRim, m_kStyle.m_afRimColor, 12);
		m_kMisc.m_afRim[3] = m_kStyle.m_fRim;
		const D3DMATRIX &w = m_akTransform[D3DTS_VIEW], &p = m_akTransform[D3DTS_PROJECTION];
		for (int i = 0; i < 3; ++i)
		{
			m_kMisc.m_afOutX[i] = w.m[i][0] * p.m[0][0] + w.m[i][1] * p.m[1][0] + w.m[i][2] * p.m[2][0];
			m_kMisc.m_afOutY[i] = w.m[i][0] * p.m[0][1] + w.m[i][1] * p.m[1][1] + w.m[i][2] * p.m[2][1];
		}
		m_kMisc.m_afOutX[3] = p.m[2][2];
		m_kMisc.m_afOutY[3] = p.m[3][2];
		m_kMisc.m_afOut[0] = m_kStyle.m_fOutline;
		m_kMisc.m_afOut[1] = m_kStyle.m_fOutlineNear;
		m_kMisc.m_afOut[2] = 0.04f;
		memcpy(m_kMisc.m_afOutColor, m_kStyle.m_afOutlineColor, 12);
		// The inverse of the view, a rotation then a move.
		const D3DMATRIX& v = m_akTransform[D3DTS_VIEW];
		for (int i = 0; i < 3; ++i)
			m_kMisc.m_afEye[i] = -(v.m[3][0] * v.m[i][0] + v.m[3][1] * v.m[i][1] + v.m[3][2] * v.m[i][2]);
		if (uint8_t* puc = UploadMemory(sizeof(m_kMisc), 256, pk, uiAt, uiAddress))
		{
			memcpy(puc, &m_kMisc, sizeof(m_kMisc));
			m_pkList->SetGraphicsRootConstantBufferView(3, m_auiConstants[2] = uiAddress);
		}
	}
	if (m_uiDirty & DIRTY_ROOT)
	{
		const float af[3] = { float(m_auiRS[D3DRS_ALPHAREF] & 255) / 255.0f, 1.0f / float(m_kViewport.Width),
			-1.0f / float(m_kViewport.Height) };
		memcpy(m_auiRoot + 12, af, 12);
		m_pkList->SetGraphicsRoot32BitConstants(0, 16, m_auiRoot, 0);
	}
	m_uiDirty &= ~(DIRTY_VSF | DIRTY_PSF | DIRTY_MISC | DIRTY_ROOT);
}

// ------------------------------------------------------------------------------------------------------- the draws

bool NiDX12Device::Fixed(bool bVertex)
{
	static bool s_abSaid[2] = {};
	const int i = bVertex ? 1 : 0;
	if (!s_abSaid[i])
		NiDX12Log("not done: draw without a %s shader, FVF %08lx, declaration %p", bVertex ? "vertex" : "pixel", m_uiFVF,
			static_cast<void*>(m_pkDeclaration));
	s_abSaid[i] = true;
	return false;
}

bool NiDX12Device::Prepare(D3D12_PRIMITIVE_TOPOLOGY eTopology)
{
	Open();
	if (!m_pkDeclaration || !m_kViewport.Width || !m_kViewport.Height)
		return false;
	if (!m_pkVS)
		return Fixed(true);
	if (!m_pkPS)
		return Fixed(false);
	if (m_uiDirty & DIRTY_TARGETS)
		BindTargets();
	if (m_uiDirty & DIRTY_VIEWPORT)
		ApplyViewport();
	const uint32_t uiType = eTopology == D3D_PRIMITIVE_TOPOLOGY_POINTLIST ? D3D12_PRIMITIVE_TOPOLOGY_TYPE_POINT :
		(eTopology <= D3D_PRIMITIVE_TOPOLOGY_LINESTRIP ? D3D12_PRIMITIVE_TOPOLOGY_TYPE_LINE :
		D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE);
	if ((m_uiDirty & DIRTY_PIPELINE) || uiType != m_uiTopologyType)
	{
		if (!SelectPipeline(uiType))
			return false;
		m_uiTopologyType = uiType;
		m_uiDirty &= ~DIRTY_PIPELINE;
	}
	if (m_bShadows)
		MarkObject();
	const uint32_t uiEpoch = m_uiEpoch;
	if (uiEpoch != m_uiSeenEpoch)
	{
		m_uiSeenEpoch = uiEpoch;
		m_uiDirty |= DIRTY_VERTICES | DIRTY_TEXTURES;
	}
	if (m_uiDirty & DIRTY_VERTICES)
		BindVertices();
	if (m_uiDirty & DIRTY_TEXTURES)
		BindTextures();
	if (m_uiDirty & (DIRTY_VSF | DIRTY_PSF | DIRTY_MISC | DIRTY_ROOT))
		BindConstants();
	if (eTopology != m_eTopology)
	{
		m_eTopology = eTopology;
		m_pkList->IASetPrimitiveTopology(eTopology);
	}
	++m_kStats.m_uiDraws;
	return true;
}

namespace
{
bool TopologyOf(D3DPRIMITIVETYPE e, UINT uiPrimitives, D3D12_PRIMITIVE_TOPOLOGY& eTopology, UINT& uiVertices)
{
	switch (e)
	{
	case D3DPT_POINTLIST: eTopology = D3D_PRIMITIVE_TOPOLOGY_POINTLIST; uiVertices = uiPrimitives; return true;
	case D3DPT_LINELIST: eTopology = D3D_PRIMITIVE_TOPOLOGY_LINELIST; uiVertices = uiPrimitives * 2; return true;
	case D3DPT_LINESTRIP: eTopology = D3D_PRIMITIVE_TOPOLOGY_LINESTRIP; uiVertices = uiPrimitives + 1; return true;
	case D3DPT_TRIANGLELIST: eTopology = D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST; uiVertices = uiPrimitives * 3; return true;
	case D3DPT_TRIANGLESTRIP: eTopology = D3D_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP; uiVertices = uiPrimitives + 2; return true;
	default: return false;
	}
}

// A fan as a list of triangles.
void FanIndices(uint32_t* puiTo, const void* pvFrom, bool b32, UINT uiStart, UINT uiPrimitives)
{
	auto At = [&](UINT i) -> uint32_t
	{
		if (!pvFrom)
			return uiStart + i;
		return b32 ? static_cast<const uint32_t*>(pvFrom)[uiStart + i] : static_cast<const uint16_t*>(pvFrom)[uiStart + i];
	};
	for (UINT i = 0; i < uiPrimitives; ++i)
	{
		*puiTo++ = At(i + 1);
		*puiTo++ = At(i + 2);
		*puiTo++ = At(0);
	}
}
}

// After the drawing of an object: whether it has to be drawn again as its outline, with the pipeline of it.
bool NiDX12Device::SelectOutline()
{
	if (m_kStyle.m_fOutline <= 0.0f || !Casts() || m_akTransform[D3DTS_PROJECTION].m[2][3] == 0.0f)
		return false;
	m_bOutline = true;
	const bool bOk = SelectPipeline(m_uiTopologyType);
	m_bOutline = false;
	m_uiDirty |= DIRTY_PIPELINE;
	m_kStats.m_uiDraws += bOk;
	return bOk;
}

HRESULT NiDX12Device::DrawPrimitive(D3DPRIMITIVETYPE eType, UINT uiStart, UINT uiPrimitives)
{
	if (!uiPrimitives)
		return D3D_OK;
	std::lock_guard<std::recursive_mutex> kLock(m_kMutex);
	D3D12_PRIMITIVE_TOPOLOGY eTopology;
	UINT uiVertices;
	if (eType == D3DPT_TRIANGLEFAN)
	{
		if (!Prepare(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST))
			return D3D_OK;
		ID3D12Resource* pk;
		uint64_t uiAt;
		D3D12_INDEX_BUFFER_VIEW k = { 0, uiPrimitives * 12, DXGI_FORMAT_R32_UINT };
		uint8_t* puc = UploadMemory(k.SizeInBytes, 4, pk, uiAt, k.BufferLocation);
		if (!puc)
			return D3D_OK;
		FanIndices(reinterpret_cast<uint32_t*>(puc), nullptr, true, uiStart, uiPrimitives);
		m_pkList->IASetIndexBuffer(&k);
		m_pkList->DrawIndexedInstanced(uiPrimitives * 3, 1, 0, 0, 0);
		m_uiDirty |= DIRTY_VERTICES;
		return D3D_OK;
	}
	if (!m_bScenery && TopologyOf(eType, uiPrimitives, eTopology, uiVertices) && Prepare(eTopology))
		m_pkList->DrawInstanced(uiVertices, 1, uiStart, 0);
	return D3D_OK;
}

HRESULT NiDX12Device::DrawIndexedPrimitive(D3DPRIMITIVETYPE eType, INT iBase, UINT, UINT, UINT uiStart, UINT uiPrimitives)
{
	if (!uiPrimitives || !m_pkIndices)
		return m_pkIndices ? D3D_OK : D3DERR_INVALIDCALL;
	std::lock_guard<std::recursive_mutex> kLock(m_kMutex);
	const UINT uiInstances = (m_auiFreq[0] & D3DSTREAMSOURCE_INDEXEDDATA) ? m_auiFreq[0] & 0x3FFFFFFF : 1;
	D3D12_PRIMITIVE_TOPOLOGY eTopology;
	UINT uiVertices;
	if (eType == D3DPT_TRIANGLEFAN)
	{
		if (!Prepare(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST))
			return D3D_OK;
		ID3D12Resource* pk;
		uint64_t uiAt;
		D3D12_INDEX_BUFFER_VIEW k = { 0, uiPrimitives * 12, DXGI_FORMAT_R32_UINT };
		uint8_t* puc = UploadMemory(k.SizeInBytes, 4, pk, uiAt, k.BufferLocation);
		if (!puc)
			return D3D_OK;
		FanIndices(reinterpret_cast<uint32_t*>(puc), m_pkIndices->m_kBuffer.Read(), m_pkIndices->m_eFormat == D3DFMT_INDEX32,
			uiStart, uiPrimitives);
		m_pkList->IASetIndexBuffer(&k);
		m_pkList->DrawIndexedInstanced(uiPrimitives * 3, uiInstances, 0, iBase, 0);
		m_uiDirty |= DIRTY_VERTICES;
		return D3D_OK;
	}
	if (TopologyOf(eType, uiPrimitives, eTopology, uiVertices) && Prepare(eTopology))
	{
		if (m_bScenery)
		{
			// The characters are in the other map.
			if (!m_pkVS->m_kInfo.m_bToon && m_uiTopologyType == D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE &&
				!m_auiRS[D3DRS_ALPHABLENDENABLE] && m_auiRS[D3DRS_ZENABLE] && m_auiRS[D3DRS_ZWRITEENABLE])
				KeepDraw(m_kSceneryDraws, m_bShadow, uiVertices, uiInstances, uiStart, iBase);
			return D3D_OK;
		}
		m_pkList->DrawIndexedInstanced(uiVertices, uiInstances, uiStart, iBase, 0);
		if (m_bShadows && m_kStyle.m_fCast > 0.0f && Casts())
			KeepDraw(m_kShadowDraws, m_bShadow, uiVertices, uiInstances, uiStart, iBase);
		if (m_bWater && m_uiTopologyType == D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE)
			KeepDraw(m_kWaterDraws, m_bWaterPass, uiVertices, uiInstances, uiStart, iBase);
		// Until the shadows are drawn the outlines wait, to be drawn by pipeline.
		if (m_bShadows && m_kStyle.m_fOutline > 0.0f && Casts() && m_akTransform[D3DTS_PROJECTION].m[2][3] != 0.0f &&
			!m_auiRS[D3DRS_STENCILENABLE])
			KeepDraw(m_kOutlineDraws, m_bOutline, uiVertices, uiInstances, uiStart, iBase);
		else if (SelectOutline())
			m_pkList->DrawIndexedInstanced(uiVertices, uiInstances, uiStart, iBase, 0);
	}
	return D3D_OK;
}

HRESULT NiDX12Device::DrawPrimitiveUP(D3DPRIMITIVETYPE eType, UINT uiPrimitives, const void* pvData, UINT uiStride)
{
	D3D12_PRIMITIVE_TOPOLOGY eTopology;
	UINT uiVertices;
	if (!TopologyOf(eType, uiPrimitives, eTopology, uiVertices))
		NIDX12_TODO(D3DERR_INVALIDCALL);
	std::lock_guard<std::recursive_mutex> kLock(m_kMutex);
	if (!uiPrimitives || !Prepare(eTopology))
		return D3D_OK;
	ID3D12Resource* pk;
	uint64_t uiAt;
	D3D12_VERTEX_BUFFER_VIEW k = { 0, uiVertices * uiStride, uiStride };
	uint8_t* puc = UploadMemory(k.SizeInBytes, 16, pk, uiAt, k.BufferLocation);
	if (!puc)
		return D3D_OK;
	memcpy(puc, pvData, k.SizeInBytes);
	m_pkList->IASetVertexBuffers(0, 1, &k);
	m_pkList->DrawInstanced(uiVertices, 1, 0, 0);
	SetStreamSource(0, nullptr, 0, 0);
	m_uiDirty |= DIRTY_VERTICES;
	return D3D_OK;
}

HRESULT NiDX12Device::DrawIndexedPrimitiveUP(D3DPRIMITIVETYPE eType, UINT, UINT uiNumVertices, UINT uiPrimitives,
	const void* pvIndices, D3DFORMAT eFormat, const void* pvData, UINT uiStride)
{
	D3D12_PRIMITIVE_TOPOLOGY eTopology;
	UINT uiVertices;
	if (!TopologyOf(eType, uiPrimitives, eTopology, uiVertices))
		NIDX12_TODO(D3DERR_INVALIDCALL);
	std::lock_guard<std::recursive_mutex> kLock(m_kMutex);
	if (!uiPrimitives || !Prepare(eTopology))
		return D3D_OK;
	ID3D12Resource* pk;
	uint64_t uiAt;
	const bool b32 = eFormat == D3DFMT_INDEX32;
	D3D12_VERTEX_BUFFER_VIEW v = { 0, uiNumVertices * uiStride, uiStride };
	D3D12_INDEX_BUFFER_VIEW x = { 0, uiVertices * (b32 ? 4 : 2), b32 ? DXGI_FORMAT_R32_UINT : DXGI_FORMAT_R16_UINT };
	uint8_t* pucV = UploadMemory(v.SizeInBytes, 16, pk, uiAt, v.BufferLocation);
	uint8_t* pucX = UploadMemory(x.SizeInBytes, 4, pk, uiAt, x.BufferLocation);
	if (!pucV || !pucX)
		return D3D_OK;
	memcpy(pucV, pvData, v.SizeInBytes);
	memcpy(pucX, pvIndices, x.SizeInBytes);
	m_pkList->IASetVertexBuffers(0, 1, &v);
	m_pkList->IASetIndexBuffer(&x);
	m_pkList->DrawIndexedInstanced(uiVertices, 1, 0, 0, 0);
	SetStreamSource(0, nullptr, 0, 0);
	SetIndices(nullptr);
	m_uiDirty |= DIRTY_VERTICES;
	return D3D_OK;
}

HRESULT NiDX12Device::Clear(DWORD uiCount, const D3DRECT* pkRects, DWORD uiFlags, D3DCOLOR uiColor, float fZ, DWORD uiStencil)
{
	std::lock_guard<std::recursive_mutex> kLock(m_kMutex);
	Open();
	BindTargets();
	RECT kPort = { LONG(m_kViewport.X), LONG(m_kViewport.Y), LONG(m_kViewport.X + m_kViewport.Width),
		LONG(m_kViewport.Y + m_kViewport.Height) };
	if (m_auiRS[D3DRS_SCISSORTESTENABLE])
	{
		const RECT k = kPort;
		if (!IntersectRect(&kPort, &k, &m_kScissor))
			return D3D_OK;
	}
	std::vector<RECT> kRects;
	if (!uiCount || !pkRects)
		kRects.push_back(kPort);
	else
		for (DWORD i = 0; i < uiCount; ++i)
		{
			const RECT k = { pkRects[i].x1, pkRects[i].y1, pkRects[i].x2, pkRects[i].y2 };
			RECT r;
			if (IntersectRect(&r, &k, &kPort))
				kRects.push_back(r);
		}
	if (kRects.empty())
		return D3D_OK;
	auto Whole = [&](const NiDX12Surface& s)
	{
		return kRects.size() == 1 && kRects[0].left <= 0 && kRects[0].top <= 0 && kRects[0].right >= LONG(s.Width()) &&
			kRects[0].bottom >= LONG(s.Height());
	};
	if (uiFlags & D3DCLEAR_TARGET)
		for (UINT i = 0; i < 4 && m_apkRT[i]; ++i)
		{
			NiDX12Surface& s = *m_apkRT[i];
			const float af[4] = { ((uiColor >> 16) & 255) / 255.0f, ((uiColor >> 8) & 255) / 255.0f, (uiColor & 255) / 255.0f,
				s.m_pkImage->m_pkFormat->m_bNoAlpha ? 1.0f : (uiColor >> 24) / 255.0f };
			const bool bWhole = Whole(s);
			m_pkList->ClearRenderTargetView(s.m_pkImage->Target(s.m_uiFace, s.m_uiLevel, m_auiRS[D3DRS_SRGBWRITEENABLE] != 0),
				af, bWhole ? 0 : UINT(kRects.size()), bWhole ? nullptr : kRects.data());
		}
	if ((uiFlags & (D3DCLEAR_ZBUFFER | D3DCLEAR_STENCIL)) && m_pkDS && m_pkDS->m_pkImage->m_pkResource)
	{
		const bool bStencil = m_pkDS->m_pkImage->m_pkFormat->m_eDepth == DXGI_FORMAT_D24_UNORM_S8_UINT;
		const int iFlags = ((uiFlags & D3DCLEAR_ZBUFFER) ? D3D12_CLEAR_FLAG_DEPTH : 0) |
			((uiFlags & D3DCLEAR_STENCIL) && bStencil ? D3D12_CLEAR_FLAG_STENCIL : 0);
		const bool bWhole = Whole(*m_pkDS);
		if (iFlags)
			m_pkList->ClearDepthStencilView(m_pkDS->m_pkImage->Depth(), D3D12_CLEAR_FLAGS(iFlags), fZ, UINT8(uiStencil),
				bWhole ? 0 : UINT(kRects.size()), bWhole ? nullptr : kRects.data());
	}
	return D3D_OK;
}

ID3D12PipelineState* NiDX12Device::BlitPipeline(DXGI_FORMAT eFormat)
{
	ID3D12PipelineState*& pk = m_kBlits[eFormat];
	if (pk)
		return pk;
	bool bNew;
	std::string kError;
	if ((m_kBlitVS.empty() && !NiDX12Compile(BLIT_VS, "vs_5_1", m_kBlitVS, bNew, kError)) ||
		(m_kBlitPS.empty() && !NiDX12Compile(BLIT_PS, "ps_5_1", m_kBlitPS, bNew, kError)))
	{
		NiDX12Log("copy: %s", kError.c_str());
		return nullptr;
	}
	D3D12_GRAPHICS_PIPELINE_STATE_DESC k = {};
	k.pRootSignature = m_pkRoot;
	k.VS = { m_kBlitVS.data(), m_kBlitVS.size() };
	k.PS = { m_kBlitPS.data(), m_kBlitPS.size() };
	k.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
	k.SampleMask = UINT_MAX;
	k.SampleDesc.Count = 1;
	k.NumRenderTargets = 1;
	k.RTVFormats[0] = eFormat;
	k.BlendState.RenderTarget[0].RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
	k.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
	k.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
	const HRESULT hr = m_pkD3D12->CreateGraphicsPipelineState(&k, IID_PPV_ARGS(&pk));
	if (FAILED(hr))
		NiDX12Log("pipeline of the copy: %08lx", hr);
	return pk;
}

bool NiDX12Device::Blit(NiDX12Image& kSrc, UINT uiSrcSub, const RECT& a, NiDX12Surface& kDst, const RECT& b, bool bLinear)
{
	NiDX12Image& d = *kDst.m_pkImage;
	if (uiSrcSub >= kSrc.m_uiLevels)
		return false;
	ID3D12PipelineState* pk = BlitPipeline(d.m_pkFormat->m_eTarget);
	if (!pk)
		return false;
	// The sampler of the copy goes through those of the game.
	DWORD auiKeep[16];
	memcpy(auiKeep, m_auiSamp[15], sizeof(auiKeep));
	DWORD* s = m_auiSamp[15];
	s[D3DSAMP_ADDRESSU] = s[D3DSAMP_ADDRESSV] = s[D3DSAMP_ADDRESSW] = D3DTADDRESS_CLAMP;
	s[D3DSAMP_MINFILTER] = s[D3DSAMP_MAGFILTER] = bLinear ? D3DTEXF_LINEAR : D3DTEXF_POINT;
	s[D3DSAMP_MIPFILTER] = D3DTEXF_POINT;
	s[D3DSAMP_MIPMAPLODBIAS] = s[D3DSAMP_MAXMIPLEVEL] = 0;
	m_uiSamplerDirty |= 1u << 15;
	const uint32_t uiSampler = SamplerIndex(15);
	memcpy(s, auiKeep, sizeof(auiKeep));
	m_uiSamplerDirty |= 1u << 15;

	const D3D12_RESOURCE_STATES eSrc = kSrc.m_eState;
	kSrc.Barrier(D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE | D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
	d.Barrier(D3D12_RESOURCE_STATE_RENDER_TARGET);
	const D3D12_CPU_DESCRIPTOR_HANDLE h = d.Target(kDst.m_uiFace, kDst.m_uiLevel, false);
	m_pkList->OMSetRenderTargets(1, &h, FALSE, nullptr);
	const D3D12_VIEWPORT v = { float(b.left), float(b.top), float(b.right - b.left), float(b.bottom - b.top), 0.0f, 1.0f };
	m_pkList->RSSetViewports(1, &v);
	m_pkList->RSSetScissorRects(1, &b);
	struct { uint32_t aui[4]; float af[4]; } k = { { kSrc.View(false), uiSampler, uiSrcSub, 0 } };
	const float w = float(kSrc.LevelWidth(uiSrcSub)), t = float(kSrc.LevelHeight(uiSrcSub));
	k.af[0] = float(a.left) / w;
	k.af[1] = float(a.top) / t;
	k.af[2] = float(a.right) / w;
	k.af[3] = float(a.bottom) / t;
	m_pkList->SetPipelineState(pk);
	m_pkList->SetGraphicsRoot32BitConstants(0, 8, &k, 0);
	m_pkList->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
	m_pkList->DrawInstanced(3, 1, 0, 0);
	kSrc.Barrier(eSrc);
	m_pkPipeline = nullptr;
	m_eTopology = D3D_PRIMITIVE_TOPOLOGY_UNDEFINED;
	m_uiDirty |= DIRTY_TARGETS | DIRTY_VIEWPORT | DIRTY_PIPELINE | DIRTY_TEXTURES | DIRTY_ROOT;
	return true;
}
