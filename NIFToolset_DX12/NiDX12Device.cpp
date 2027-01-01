// The frames, the memory and the methods of the device. The drawing is in NiDX12Draw.cpp.
#include "NiDX12Device.h"

#include <algorithm>
#include <cstring>

#pragma comment(lib, "dxguid.lib")

namespace
{
// To know our device from the one of Direct3D 9.
const GUID IID_NiDX12Device = { 0x5b0d8a5e, 0x6c1b, 0x4d0e, { 0x9c, 0x53, 0x2b, 0x0c, 0x4d, 0x0f, 0x9a, 0x11 } };
}

// The functions of the system, looked for at run time: a program with this library still starts on a Windows without
// Direct3D 12, where it draws with Direct3D 9.
namespace
{
struct System
{
	PFN_D3D12_CREATE_DEVICE m_pfnDevice = nullptr;
	PFN_D3D12_GET_DEBUG_INTERFACE m_pfnDebug = nullptr;
	PFN_D3D12_SERIALIZE_ROOT_SIGNATURE m_pfnRoot = nullptr;
	HRESULT(WINAPI* m_pfnFactory)(UINT, REFIID, void**) = nullptr;
	System()
	{
		const HMODULE h12 = LoadLibraryExW(L"d3d12.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
		const HMODULE hDXGI = LoadLibraryExW(L"dxgi.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
		if (!h12 || !hDXGI)
			return;
		m_pfnDevice = reinterpret_cast<PFN_D3D12_CREATE_DEVICE>(GetProcAddress(h12, "D3D12CreateDevice"));
		m_pfnDebug = reinterpret_cast<PFN_D3D12_GET_DEBUG_INTERFACE>(GetProcAddress(h12, "D3D12GetDebugInterface"));
		m_pfnRoot = reinterpret_cast<PFN_D3D12_SERIALIZE_ROOT_SIGNATURE>(GetProcAddress(h12, "D3D12SerializeRootSignature"));
		m_pfnFactory = reinterpret_cast<HRESULT(WINAPI*)(UINT, REFIID, void**)>(GetProcAddress(hDXGI, "CreateDXGIFactory2"));
	}
	bool Ready() const { return m_pfnDevice && m_pfnDebug && m_pfnRoot && m_pfnFactory; }
};
const System& Sys()
{
	static const System s_kSystem;
	return s_kSystem;
}

D3D12_RESOURCE_BINDING_TIER BindingTier(ID3D12Device* pkDevice)
{
	D3D12_FEATURE_DATA_D3D12_OPTIONS k = {};
	pkDevice->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS, &k, sizeof(k));
	return k.ResourceBindingTier;
}
}

bool NiDX12Available()
{
	ID3D12Device* pk = nullptr;
	if (!Sys().Ready() || !NiDX12CompilerReady() || FAILED(Sys().m_pfnDevice(nullptr, D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&pk))))
		return false;
	const bool bTier = BindingTier(pk) >= D3D12_RESOURCE_BINDING_TIER_2;
	pk->Release();
	return bTier;
}

// ------------------------------------------------------------------------------------------- creation and frames

NiDX12Device::NiDX12Device(IDirect3D9* pkD3D, UINT uiAdapter, D3DDEVTYPE eType, HWND hFocus, DWORD uiBehavior)
	: m_pkD3D9(pkD3D), m_uiAdapter(uiAdapter), m_eType(eType), m_hFocus(hFocus), m_uiBehavior(uiBehavior)
{
	m_pkD3D9->AddRef();
	for (UINT& ui : m_auiFreq)
		ui = 1;
	const D3DMATRIX kIdentity = { { { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1 } } };
	for (D3DMATRIX& k : m_akTransform)
		k = kIdentity;
	auto F = [](float f) { DWORD ui; memcpy(&ui, &f, 4); return ui; };
	DWORD* p = m_auiRS;
	p[D3DRS_ZENABLE] = D3DZB_TRUE; p[D3DRS_FILLMODE] = D3DFILL_SOLID; p[D3DRS_SHADEMODE] = D3DSHADE_GOURAUD;
	p[D3DRS_ZWRITEENABLE] = TRUE; p[D3DRS_LASTPIXEL] = TRUE; p[D3DRS_SRCBLEND] = D3DBLEND_ONE;
	p[D3DRS_DESTBLEND] = D3DBLEND_ZERO; p[D3DRS_CULLMODE] = D3DCULL_CCW; p[D3DRS_ZFUNC] = D3DCMP_LESSEQUAL;
	p[D3DRS_ALPHAFUNC] = D3DCMP_ALWAYS; p[D3DRS_FOGEND] = F(1.0f); p[D3DRS_FOGDENSITY] = F(1.0f);
	p[D3DRS_STENCILFAIL] = p[D3DRS_STENCILZFAIL] = p[D3DRS_STENCILPASS] = D3DSTENCILOP_KEEP;
	p[D3DRS_STENCILFUNC] = D3DCMP_ALWAYS; p[D3DRS_STENCILMASK] = p[D3DRS_STENCILWRITEMASK] = 0xFFFFFFFF;
	p[D3DRS_TEXTUREFACTOR] = 0xFFFFFFFF; p[D3DRS_CLIPPING] = TRUE; p[D3DRS_LIGHTING] = TRUE; p[D3DRS_COLORVERTEX] = TRUE;
	p[D3DRS_LOCALVIEWER] = TRUE; p[D3DRS_DIFFUSEMATERIALSOURCE] = D3DMCS_COLOR1;
	p[D3DRS_SPECULARMATERIALSOURCE] = D3DMCS_COLOR2; p[D3DRS_POINTSIZE] = p[D3DRS_POINTSIZE_MIN] = F(1.0f);
	p[D3DRS_POINTSCALE_A] = F(1.0f); p[D3DRS_MULTISAMPLEANTIALIAS] = TRUE; p[D3DRS_MULTISAMPLEMASK] = 0xFFFFFFFF;
	p[D3DRS_POINTSIZE_MAX] = F(64.0f); p[D3DRS_COLORWRITEENABLE] = 0xF; p[D3DRS_BLENDOP] = D3DBLENDOP_ADD;
	p[D3DRS_CCW_STENCILFAIL] = p[D3DRS_CCW_STENCILZFAIL] = p[D3DRS_CCW_STENCILPASS] = D3DSTENCILOP_KEEP;
	p[D3DRS_CCW_STENCILFUNC] = D3DCMP_ALWAYS;
	p[D3DRS_COLORWRITEENABLE1] = p[D3DRS_COLORWRITEENABLE2] = p[D3DRS_COLORWRITEENABLE3] = 0xF;
	p[D3DRS_BLENDFACTOR] = 0xFFFFFFFF; p[D3DRS_SRCBLENDALPHA] = D3DBLEND_ONE; p[D3DRS_DESTBLENDALPHA] = D3DBLEND_ZERO;
	p[D3DRS_BLENDOPALPHA] = D3DBLENDOP_ADD;
	for (int i = 0; i < 20; ++i)
	{
		DWORD* s = m_auiSamp[i];
		s[D3DSAMP_ADDRESSU] = s[D3DSAMP_ADDRESSV] = s[D3DSAMP_ADDRESSW] = D3DTADDRESS_WRAP;
		s[D3DSAMP_MAGFILTER] = s[D3DSAMP_MINFILTER] = D3DTEXF_POINT;
		s[D3DSAMP_MAXANISOTROPY] = 1;
	}
	for (int i = 0; i < 8; ++i)
	{
		DWORD* s = m_auiTSS[i];
		s[D3DTSS_COLOROP] = i ? D3DTOP_DISABLE : D3DTOP_MODULATE;
		s[D3DTSS_ALPHAOP] = i ? D3DTOP_DISABLE : D3DTOP_SELECTARG1;
		s[D3DTSS_COLORARG1] = s[D3DTSS_ALPHAARG1] = D3DTA_TEXTURE;
		s[D3DTSS_COLORARG2] = s[D3DTSS_ALPHAARG2] = D3DTA_CURRENT;
		s[D3DTSS_COLORARG0] = s[D3DTSS_ALPHAARG0] = D3DTA_CURRENT;
		s[D3DTSS_RESULTARG] = D3DTA_CURRENT;
		s[D3DTSS_TEXCOORDINDEX] = DWORD(i);
	}
}

bool NiDX12Device::Initialize(D3DPRESENT_PARAMETERS& kParams)
{
	if (!Sys().Ready() || !NiDX12CompilerReady())
		return false;
	// NIDX12_DEBUG=1: the checks of Direct3D 12, with their messages in the log.
	const bool bDebug = GetEnvironmentVariableW(L"NIDX12_DEBUG", nullptr, 0) != 0;
	if (bDebug)
	{
		ID3D12Debug* pk = nullptr;
		if (SUCCEEDED(Sys().m_pfnDebug(IID_PPV_ARGS(&pk))))
		{
			pk->EnableDebugLayer();
			pk->Release();
		}
	}
	if (FAILED(Sys().m_pfnFactory(0, IID_PPV_ARGS(&m_pkFactory))))
		return false;
	// The same card as the adapter of Direct3D 9.
	const HMONITOR hMonitor = m_pkD3D9->GetAdapterMonitor(m_uiAdapter);
	IDXGIAdapter1 *pkAdapter = nullptr, *pkBest = nullptr;
	for (UINT i = 0; m_pkFactory->EnumAdapters1(i, &pkAdapter) == S_OK; ++i)
	{
		IDXGIOutput* pkOutput = nullptr;
		bool bThis = false;
		for (UINT o = 0; pkAdapter->EnumOutputs(o, &pkOutput) == S_OK; ++o)
		{
			DXGI_OUTPUT_DESC kOutput;
			bThis |= SUCCEEDED(pkOutput->GetDesc(&kOutput)) && kOutput.Monitor == hMonitor;
			pkOutput->Release();
		}
		if (bThis && !pkBest)
			pkBest = pkAdapter;
		else
			pkAdapter->Release();
	}
	HRESULT hr = Sys().m_pfnDevice(pkBest, D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&m_pkD3D12));
	NiDX12Release(pkBest);
	if (FAILED(hr))
	{
		NiDX12Log("D3D12CreateDevice: %08lx", hr);
		return false;
	}
	if (bDebug)
	{
		m_pkD3D12->QueryInterface(IID_PPV_ARGS(&m_pkMessages));
		NiDX12Log("checks: %s", m_pkMessages ? "yes" : "no");
	}
	const D3D12_RESOURCE_BINDING_TIER eTier = BindingTier(m_pkD3D12);
	if (eTier < D3D12_RESOURCE_BINDING_TIER_2)
	{
		NiDX12Log("resource binding tier %d, 2 is needed", int(eTier));
		return false;
	}
	BOOL bTearing = FALSE;
	m_bTearing = SUCCEEDED(m_pkFactory->CheckFeatureSupport(DXGI_FEATURE_PRESENT_ALLOW_TEARING, &bTearing, sizeof(bTearing)))
		&& bTearing;

	D3D12_COMMAND_QUEUE_DESC kQueue = {};
	if (FAILED(m_pkD3D12->CreateCommandQueue(&kQueue, IID_PPV_ARGS(&m_pkQueue))) ||
		FAILED(m_pkD3D12->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&m_pkFence))) ||
		FAILED(m_pkD3D12->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&m_pkIdle))))
		return false;
	m_hEvent = CreateEventW(nullptr, FALSE, FALSE, nullptr);
	for (NiDX12Frame& k : m_akFrames)
		if (FAILED(m_pkD3D12->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&k.m_pkMain))) ||
			FAILED(m_pkD3D12->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&k.m_pkFirst))))
			return false;
	if (FAILED(m_pkD3D12->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, m_akFrames[0].m_pkMain, nullptr,
			IID_PPV_ARGS(&m_pkList))) ||
		FAILED(m_pkD3D12->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, m_akFrames[0].m_pkFirst, nullptr,
			IID_PPV_ARGS(&m_pkFirst))))
		return false;
	m_pkList->Close();
	m_pkFirst->Close();

	auto Heap = [this](D3D12_DESCRIPTOR_HEAP_TYPE eType, UINT uiCount, bool bShader, ID3D12DescriptorHeap*& pk)
	{
		D3D12_DESCRIPTOR_HEAP_DESC k = {};
		k.Type = eType;
		k.NumDescriptors = uiCount;
		k.Flags = bShader ? D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE : D3D12_DESCRIPTOR_HEAP_FLAG_NONE;
		return SUCCEEDED(m_pkD3D12->CreateDescriptorHeap(&k, IID_PPV_ARGS(&pk)));
	};
	if (!Heap(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, VIEWS, true, m_pkViews) ||
		!Heap(D3D12_DESCRIPTOR_HEAP_TYPE_SAMPLER, SAMPLERS, true, m_pkSamplers) ||
		!Heap(D3D12_DESCRIPTOR_HEAP_TYPE_RTV, TARGETS, false, m_pkTargets) ||
		!Heap(D3D12_DESCRIPTOR_HEAP_TYPE_DSV, DEPTHS, false, m_pkDepths))
		return false;
	m_uiViewBase = m_pkViews->GetCPUDescriptorHandleForHeapStart().ptr;
	m_uiTargetBase = m_pkTargets->GetCPUDescriptorHandleForHeapStart().ptr;
	m_uiDepthBase = m_pkDepths->GetCPUDescriptorHandleForHeapStart().ptr;
	m_uiViewStep = m_pkD3D12->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
	m_uiSamplerStep = m_pkD3D12->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_SAMPLER);
	m_uiTargetStep = m_pkD3D12->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
	m_uiDepthStep = m_pkD3D12->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_DSV);

	// 0: the numbers of a draw; 1-3: constants; 4: all the textures; 5: all the samplers.
	D3D12_DESCRIPTOR_RANGE akViews[3] = {}, kSamplers = {};
	for (UINT i = 0; i < 3; ++i)
	{
		akViews[i].RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
		akViews[i].NumDescriptors = UINT_MAX;
		akViews[i].RegisterSpace = i + 1;
	}
	kSamplers.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SAMPLER;
	kSamplers.NumDescriptors = SAMPLERS;
	kSamplers.RegisterSpace = 1;
	D3D12_ROOT_PARAMETER akParams[6] = {};
	akParams[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
	akParams[0].Constants.Num32BitValues = 16;
	for (UINT i = 1; i < 4; ++i)
	{
		akParams[i].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
		akParams[i].Descriptor.ShaderRegister = i;
	}
	akParams[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_VERTEX;
	akParams[2].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
	akParams[4].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
	akParams[4].DescriptorTable = { 3, akViews };
	akParams[5].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
	akParams[5].DescriptorTable = { 1, &kSamplers };
	D3D12_ROOT_SIGNATURE_DESC kRoot = {};
	kRoot.NumParameters = 6;
	kRoot.pParameters = akParams;
	kRoot.Flags = D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT;
	ID3DBlob *pkBlob = nullptr, *pkError = nullptr;
	hr = Sys().m_pfnRoot(&kRoot, D3D_ROOT_SIGNATURE_VERSION_1, &pkBlob, &pkError);
	if (SUCCEEDED(hr))
		hr = m_pkD3D12->CreateRootSignature(0, pkBlob->GetBufferPointer(), pkBlob->GetBufferSize(), IID_PPV_ARGS(&m_pkRoot));
	if (FAILED(hr))
		NiDX12Log("root signature: %08lx %s", hr, pkError ? static_cast<const char*>(pkError->GetBufferPointer()) : "");
	NiDX12Release(pkBlob);
	NiDX12Release(pkError);
	if (FAILED(hr))
		return false;

	D3D12_QUERY_HEAP_DESC kTimes = {};
	kTimes.Type = D3D12_QUERY_HEAP_TYPE_TIMESTAMP;
	kTimes.Count = FRAMES * 2;
	D3D12_HEAP_PROPERTIES kHeap = {};
	kHeap.Type = D3D12_HEAP_TYPE_READBACK;
	D3D12_RESOURCE_DESC kDesc = {};
	kDesc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
	kDesc.Width = FRAMES * 16;
	kDesc.Height = kDesc.DepthOrArraySize = kDesc.MipLevels = 1;
	kDesc.SampleDesc.Count = 1;
	kDesc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
	if (FAILED(m_pkD3D12->CreateQueryHeap(&kTimes, IID_PPV_ARGS(&m_pkTimes))) ||
		FAILED(m_pkD3D12->CreateCommittedResource(&kHeap, D3D12_HEAP_FLAG_NONE, &kDesc, D3D12_RESOURCE_STATE_COPY_DEST,
			nullptr, IID_PPV_ARGS(&m_pkTimesRead))))
		return false;
	m_pkQueue->GetTimestampFrequency(&m_uiTimeFrequency);

	m_kUploadRegions.Initialize(m_pkD3D12, D3D12_HEAP_TYPE_UPLOAD);
	m_kCardRegions.Initialize(m_pkD3D12, D3D12_HEAP_TYPE_DEFAULT);
	if (!m_kUploadRegions.Allocate(256, m_kZeroVertex))
		return false;
	memset(m_kZeroVertex.m_pucData, 0, 256);

	if (!kParams.hDeviceWindow)
		kParams.hDeviceWindow = m_hFocus;
	m_pkSwapChain = new NiDX12SwapChain(this, kParams);
	m_pkSwapChain->AddPrivate();
	if (!m_pkSwapChain->Create())
		return false;
	kParams = m_pkSwapChain->m_kParams;

	auto Fill = [](NiDX12Image& kImage)
	{
		for (UINT f = 0; f < kImage.m_uiFaces; ++f)
		{
			D3DLOCKED_RECT k;
			kImage.Lock(f, 0, &k, nullptr, 0);
			*static_cast<DWORD*>(k.pBits) = 0xFF000000;
			kImage.Unlock(f, 0);
		}
	};
	m_pkDefault2D = new NiDX12TextureOf<IDirect3DTexture9>(this, 1, 1, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED);
	m_pkDefault2D->AddPrivate();
	Fill(m_pkDefault2D->m_kImage);
	m_pkDefaultCube = new NiDX12TextureOf<IDirect3DCubeTexture9>(this, 1, 1, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED);
	m_pkDefaultCube->AddPrivate();
	Fill(m_pkDefaultCube->m_kImage);

	SetRenderTarget(0, m_pkSwapChain->m_pkBack);
	if (kParams.EnableAutoDepthStencil)
	{
		IDirect3DSurface9* pkDepth = nullptr;
		if (FAILED(CreateDepthStencilSurface(kParams.BackBufferWidth, kParams.BackBufferHeight, kParams.AutoDepthStencilFormat,
			D3DMULTISAMPLE_NONE, 0, FALSE, &pkDepth, nullptr)))
			return false;
		SetDepthStencilSurface(pkDepth);
		pkDepth->Release();
	}
	NiDX12Log("device: %ux%u, tearing %d, binding tier %d", kParams.BackBufferWidth, kParams.BackBufferHeight, m_bTearing,
		int(eTier));
	return true;
}

NiDX12Device::~NiDX12Device()
{
	// The end of the program follows: the card is waited for, the system takes back the rest.
	if (m_pkQueue && m_pkFence && m_pkIdle)
	{
		Submit();
		WaitIdle();
	}
	m_pkD3D9->Release();
}

void NiDX12Device::Open()
{
	if (m_bOpen)
		return;
	m_bOpen = true;
	m_bFirstUsed = false;
	NiDX12Frame& k = m_akFrames[m_uiFrame % FRAMES];
	k.m_pkMain->Reset();
	k.m_pkFirst->Reset();
	m_pkList->Reset(k.m_pkMain, nullptr);
	m_pkFirst->Reset(k.m_pkFirst, nullptr);
	ID3D12DescriptorHeap* apk[2] = { m_pkViews, m_pkSamplers };
	m_pkList->SetDescriptorHeaps(2, apk);
	m_pkList->SetGraphicsRootSignature(m_pkRoot);
	m_pkList->SetGraphicsRootDescriptorTable(4, m_pkViews->GetGPUDescriptorHandleForHeapStart());
	m_pkList->SetGraphicsRootDescriptorTable(5, m_pkSamplers->GetGPUDescriptorHandleForHeapStart());
	m_pkFirst->EndQuery(m_pkTimes, D3D12_QUERY_TYPE_TIMESTAMP, UINT(m_uiFrame % FRAMES) * 2);
	m_uiDirty = DIRTY_ALL;
	m_bShadows = false;
	m_kShadowDraws.clear();
	m_pkPipeline = nullptr;
	m_eTopology = D3D_PRIMITIVE_TOPOLOGY_UNDEFINED;
}

void NiDX12Device::Submit()
{
	std::lock_guard<std::recursive_mutex> kLock(m_kMutex);
	SendPending();
	if (!m_bOpen)
		return;
	const UINT uiSlot = UINT(m_uiFrame % FRAMES);
	NiDX12Frame& k = m_akFrames[uiSlot];
	m_pkList->EndQuery(m_pkTimes, D3D12_QUERY_TYPE_TIMESTAMP, uiSlot * 2 + 1);
	m_pkList->ResolveQueryData(m_pkTimes, D3D12_QUERY_TYPE_TIMESTAMP, uiSlot * 2, 2, m_pkTimesRead, uiSlot * 16);
	if (!m_kFirstBarriers.empty())
		m_pkFirst->ResourceBarrier(UINT(m_kFirstBarriers.size()), m_kFirstBarriers.data());
	m_kFirstBarriers.clear();
	const HRESULT hrFirst = m_pkFirst->Close();
	const HRESULT hr = m_pkList->Close();
	if (FAILED(hr) || FAILED(hrFirst))
		NiDX12Log("frame %llu: Close %08lx %08lx", m_uiFrame, hrFirst, hr);
	// Two calls: the buffers written by the first list are ready for the second one without a barrier.
	ID3D12CommandList* pk = m_pkFirst;
	m_pkQueue->ExecuteCommandLists(1, &pk);
	pk = m_pkList;
	m_pkQueue->ExecuteCommandLists(1, &pk);
	m_pkQueue->Signal(m_pkFence, m_uiFrame);
	k.m_uiFence = m_uiFrame;
	k.m_bTimed = true;
	if (m_kUpload.m_pkBuffer)
		k.m_kUploads.push_back(m_kUpload);
	m_kUpload = NiDX12Upload();
	m_bOpen = false;
	m_kLastStats.m_uiDraws = m_kStats.m_uiDraws;
	m_kLastStats.m_uiPipelineChanges = m_kStats.m_uiPipelineChanges;
	m_kLastStats.m_uiPipelines = m_kStats.m_uiPipelines;
	m_kLastStats.m_uiShaders = m_kStats.m_uiShaders;
	m_kLastStats.m_uiUploadBytes = m_kStats.m_uiUploadBytes;
	m_kStats.m_uiDraws = m_kStats.m_uiPipelineChanges = 0;
	m_kStats.m_uiUploadBytes = 0;

	if (m_pkMessages)
		LogMessages();
	++m_uiFrame;
	// The place of the next frame is taken back from the card.
	NiDX12Frame& n = m_akFrames[m_uiFrame % FRAMES];
	if (n.m_uiFence > m_pkFence->GetCompletedValue())
	{
		m_pkFence->SetEventOnCompletion(n.m_uiFence, m_hEvent);
		WaitForSingleObject(m_hEvent, 5000);
	}
	if (n.m_bTimed)
	{
		const UINT uiNext = UINT(m_uiFrame % FRAMES);
		const D3D12_RANGE kRange = { uiNext * 16, uiNext * 16 + 16 };
		uint8_t* puc = nullptr;
		if (SUCCEEDED(m_pkTimesRead->Map(0, &kRange, reinterpret_cast<void**>(&puc))) && puc)
		{
			uint64_t aui[2];
			memcpy(aui, puc + kRange.Begin, 16);
			if (aui[1] > aui[0])
				m_kLastStats.m_dGpuMs = double(aui[1] - aui[0]) * 1000.0 / double(m_uiTimeFrequency);
			const D3D12_RANGE kNone = { 0, 0 };
			m_pkTimesRead->Unmap(0, &kNone);
		}
	}
	for (NiDX12Upload& u : n.m_kUploads)
	{
		if (u.m_uiSize == UPLOAD_PAGE && m_kFreeUploads.size() < FREE_PAGES)
			m_kFreeUploads.push_back(u);
		else
			u.m_pkBuffer->Release();
	}
	n.m_kUploads.clear();
	for (ID3D12Resource* pkOld : n.m_kGarbage)
		pkOld->Release();
	n.m_kGarbage.clear();
	for (const auto& r : n.m_kRegions)
		(r.second ? m_kCardRegions : m_kUploadRegions).Free(r.first);
	n.m_kRegions.clear();
	m_kFreeViews.insert(m_kFreeViews.end(), n.m_kViews.begin(), n.m_kViews.end());
	n.m_kViews.clear();
	m_kFreeTargets.insert(m_kFreeTargets.end(), n.m_kTargetViews.begin(), n.m_kTargetViews.end());
	n.m_kTargetViews.clear();
	m_kFreeDepths.insert(m_kFreeDepths.end(), n.m_kDepthViews.begin(), n.m_kDepthViews.end());
	n.m_kDepthViews.clear();
}

void NiDX12Device::LogMessages()
{
	static std::unordered_map<int, int> s_kSaid;
	const UINT64 uiCount = m_pkMessages->GetNumStoredMessages();
	for (UINT64 i = 0; i < uiCount; ++i)
	{
		SIZE_T uiSize = 0;
		m_pkMessages->GetMessage(i, nullptr, &uiSize);
		std::vector<uint8_t> k(uiSize);
		D3D12_MESSAGE* pk = reinterpret_cast<D3D12_MESSAGE*>(k.data());
		if (SUCCEEDED(m_pkMessages->GetMessage(i, pk, &uiSize)) && pk->Severity <= D3D12_MESSAGE_SEVERITY_WARNING &&
			++s_kSaid[int(pk->ID)] <= 3)
			NiDX12Log("frame %llu, check %d: %s", m_uiFrame, int(pk->ID), pk->pDescription);
	}
	m_pkMessages->ClearStoredMessages();
}

void NiDX12Device::AddPending(NiDX12Image* pkImage, size_t uiBytes)
{
	if (!pkImage->m_bPending)
	{
		pkImage->m_bPending = true;
		m_kPending.push_back(pkImage);
	}
	m_uiPending += uiBytes;
	// A map is loaded without a frame between its textures.
	if (m_uiPending >= PENDING)
		Submit();
}

void NiDX12Device::ForgetPending(NiDX12Image* pkImage)
{
	std::lock_guard<std::recursive_mutex> kLock(m_kMutex);
	m_kPending.erase(std::remove(m_kPending.begin(), m_kPending.end(), pkImage), m_kPending.end());
}

void NiDX12Device::SendPending()
{
	std::vector<NiDX12Image*> k;
	k.swap(m_kPending);
	m_uiPending = 0;
	for (NiDX12Image* pk : k)
	{
		pk->m_bPending = false;
		if (pk->Locked())
		{
			pk->m_bPending = true;
			m_kPending.push_back(pk);
		}
		else
			pk->Upload();
	}
}

// Its own signal: the pictures of the window are still read after the one of the frame.
void NiDX12Device::WaitIdle()
{
	if (SUCCEEDED(m_pkQueue->Signal(m_pkIdle, ++m_uiIdle)) && m_pkIdle->GetCompletedValue() < m_uiIdle)
	{
		m_pkIdle->SetEventOnCompletion(m_uiIdle, m_hEvent);
		WaitForSingleObject(m_hEvent, 5000);
	}
}

// What is thrown away during a frame is given back when the card has finished that frame.
void NiDX12Device::Trash(ID3D12Resource* pk)
{
	if (!pk)
		return;
	std::lock_guard<std::recursive_mutex> kLock(m_kMutex);
	m_akFrames[m_uiFrame % FRAMES].m_kGarbage.push_back(pk);
}

void NiDX12Device::Trash(const NiDX12Region& kRegion, bool bCard)
{
	std::lock_guard<std::recursive_mutex> kLock(m_kMutex);
	m_akFrames[m_uiFrame % FRAMES].m_kRegions.emplace_back(kRegion, bCard);
}

namespace
{
uint32_t NewIndex(std::vector<uint32_t>& kFree, uint32_t& uiCount, uint32_t uiMax, const char* pcWhat)
{
	if (!kFree.empty())
	{
		const uint32_t ui = kFree.back();
		kFree.pop_back();
		return ui;
	}
	if (uiCount < uiMax)
		return uiCount++;
	NiDX12Log("no more %s", pcWhat);
	return uiMax - 1;
}
}

uint32_t NiDX12Device::NewView()
{
	std::lock_guard<std::recursive_mutex> kLock(m_kMutex);
	return NewIndex(m_kFreeViews, m_uiViewCount, 65536, "views");  // 16 bits in the numbers of a draw
}

uint32_t NiDX12Device::NewTarget()
{
	std::lock_guard<std::recursive_mutex> kLock(m_kMutex);
	return NewIndex(m_kFreeTargets, m_uiTargetCount, TARGETS, "targets");
}

uint32_t NiDX12Device::NewDepth()
{
	std::lock_guard<std::recursive_mutex> kLock(m_kMutex);
	return NewIndex(m_kFreeDepths, m_uiDepthCount, DEPTHS, "depths");
}

void NiDX12Device::TrashView(uint32_t ui)
{
	std::lock_guard<std::recursive_mutex> kLock(m_kMutex);
	m_akFrames[m_uiFrame % FRAMES].m_kViews.push_back(ui);
}

void NiDX12Device::TrashTarget(uint32_t ui)
{
	std::lock_guard<std::recursive_mutex> kLock(m_kMutex);
	m_akFrames[m_uiFrame % FRAMES].m_kTargetViews.push_back(ui);
}

void NiDX12Device::TrashDepth(uint32_t ui)
{
	std::lock_guard<std::recursive_mutex> kLock(m_kMutex);
	m_akFrames[m_uiFrame % FRAMES].m_kDepthViews.push_back(ui);
}

uint8_t* NiDX12Device::UploadMemory(uint32_t uiSize, uint32_t uiAlign, ID3D12Resource*& pkBuffer, uint64_t& uiOffset,
	D3D12_GPU_VIRTUAL_ADDRESS& uiAddress)
{
	Open();
	m_kStats.m_uiUploadBytes += uiSize;
	uint32_t uiAt = (m_uiUploadAt + uiAlign - 1) & ~(uiAlign - 1);
	if (!m_kUpload.m_pkBuffer || uiAt + uiSize > m_kUpload.m_uiSize)
	{
		NiDX12Upload k;
		if (uiSize <= UPLOAD_PAGE && !m_kFreeUploads.empty())
		{
			k = m_kFreeUploads.back();
			m_kFreeUploads.pop_back();
		}
		else
		{
			k.m_uiSize = std::max<uint32_t>(uiSize, UPLOAD_PAGE);
			D3D12_HEAP_PROPERTIES kHeap = {};
			kHeap.Type = D3D12_HEAP_TYPE_UPLOAD;
			D3D12_RESOURCE_DESC kDesc = {};
			kDesc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
			kDesc.Width = k.m_uiSize;
			kDesc.Height = kDesc.DepthOrArraySize = kDesc.MipLevels = 1;
			kDesc.SampleDesc.Count = 1;
			kDesc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
			const HRESULT hr = m_pkD3D12->CreateCommittedResource(&kHeap, D3D12_HEAP_FLAG_NONE, &kDesc,
				D3D12_RESOURCE_STATE_GENERIC_READ, nullptr, IID_PPV_ARGS(&k.m_pkBuffer));
			if (FAILED(hr))
			{
				NiDX12Log("upload of %u bytes: %08lx", uiSize, hr);
				return nullptr;
			}
			k.m_pkBuffer->Map(0, nullptr, reinterpret_cast<void**>(&k.m_pucData));
			k.m_uiAddress = k.m_pkBuffer->GetGPUVirtualAddress();
		}
		if (uiSize > UPLOAD_PAGE / 2 && m_kUpload.m_pkBuffer)
		{
			// Alone in its page: the current one goes on.
			m_akFrames[m_uiFrame % FRAMES].m_kUploads.push_back(k);
			pkBuffer = k.m_pkBuffer;
			uiOffset = 0;
			uiAddress = k.m_uiAddress;
			return k.m_pucData;
		}
		if (m_kUpload.m_pkBuffer)
			m_akFrames[m_uiFrame % FRAMES].m_kUploads.push_back(m_kUpload);
		m_kUpload = k;
		uiAt = 0;
	}
	m_uiUploadAt = uiAt + uiSize;
	pkBuffer = m_kUpload.m_pkBuffer;
	uiOffset = uiAt;
	uiAddress = m_kUpload.m_uiAddress + uiAt;
	return m_kUpload.m_pucData + uiAt;
}

// ------------------------------------------------------------------------------------------------ the methods

namespace
{
NiDX12Texture* Ours(IDirect3DBaseTexture9* pk)
{
	if (!pk)
		return nullptr;
	if (pk->GetType() == D3DRTYPE_CUBETEXTURE)
		return static_cast<NiDX12TextureOf<IDirect3DCubeTexture9>*>(static_cast<IDirect3DCubeTexture9*>(pk));
	return static_cast<NiDX12TextureOf<IDirect3DTexture9>*>(static_cast<IDirect3DTexture9*>(pk));
}

template <class T, class I> bool Bind(T*& pkOld, I* pkNew)
{
	T* pk = static_cast<T*>(pkNew);
	if (pk == pkOld)
		return false;
	if (pk)
		pk->AddPrivate();
	if (pkOld)
		pkOld->ReleasePrivate();
	pkOld = pk;
	return true;
}

template <class T, class I> HRESULT Give(T* pk, I** ppk)
{
	*ppk = pk;
	if (pk)
		pk->AddRef();
	return D3D_OK;
}

UINT LevelCount(UINT uiWidth, UINT uiHeight)
{
	UINT n = 1;
	for (UINT ui = std::max(uiWidth, uiHeight); ui > 1; ui >>= 1)
		++n;
	return n;
}
}

HRESULT NiDX12Device::QueryInterface(REFIID riid, void** ppv)
{
	if (riid == IID_NiDX12Device)
	{
		*ppv = this;
		AddRef();
		return S_OK;
	}
	if (riid == IID_IDirect3DDevice9 || riid == IID_IUnknown)
	{
		*ppv = static_cast<IDirect3DDevice9*>(this);
		AddRef();
		return S_OK;
	}
	*ppv = nullptr;
	return E_NOINTERFACE;
}

ULONG NiDX12Device::AddRef() { return ULONG(++m_iRef); }

ULONG NiDX12Device::Release()
{
	const LONG i = --m_iRef;
	if (i == 0)
		delete this;
	return ULONG(i);
}

HRESULT NiDX12Device::TestCooperativeLevel() { return m_bRemoved ? D3DERR_DEVICELOST : D3D_OK; }
UINT NiDX12Device::GetAvailableTextureMem() { return 2048u << 20; }
HRESULT NiDX12Device::EvictManagedResources() { return D3D_OK; }
HRESULT NiDX12Device::GetDirect3D(IDirect3D9** ppk) { return Give(m_pkD3D9, ppk); }
HRESULT NiDX12Device::GetDeviceCaps(D3DCAPS9* pkCaps) { return m_pkD3D9->GetDeviceCaps(m_uiAdapter, m_eType, pkCaps); }
HRESULT NiDX12Device::GetDisplayMode(UINT, D3DDISPLAYMODE* pk) { return m_pkD3D9->GetAdapterDisplayMode(m_uiAdapter, pk); }

HRESULT NiDX12Device::GetCreationParameters(D3DDEVICE_CREATION_PARAMETERS* pk)
{
	*pk = { m_uiAdapter, m_eType, m_hFocus, m_uiBehavior };
	return D3D_OK;
}

HRESULT NiDX12Device::SetCursorProperties(UINT, UINT, IDirect3DSurface9*) { NIDX12_TODO(D3DERR_INVALIDCALL); }
void NiDX12Device::SetCursorPosition(int, int, DWORD) {}
BOOL NiDX12Device::ShowCursor(BOOL) { return FALSE; }

HRESULT NiDX12Device::CreateAdditionalSwapChain(D3DPRESENT_PARAMETERS* pkParams, IDirect3DSwapChain9** ppk)
{
	std::lock_guard<std::recursive_mutex> kLock(m_kMutex);
	*ppk = nullptr;
	NiDX12SwapChain* pk = new NiDX12SwapChain(this, *pkParams);
	pk->AddPrivate();
	if (!pk->Create())
	{
		pk->ReleasePrivate();
		return D3DERR_INVALIDCALL;
	}
	*pkParams = pk->m_kParams;
	Give(pk, ppk);
	pk->ReleasePrivate();
	return D3D_OK;
}

HRESULT NiDX12Device::GetSwapChain(UINT ui, IDirect3DSwapChain9** ppk)
{
	return ui ? D3DERR_INVALIDCALL : Give(m_pkSwapChain, ppk);
}

UINT NiDX12Device::GetNumberOfSwapChains() { return 1; }

HRESULT NiDX12Device::Reset(D3DPRESENT_PARAMETERS* pkParams)
{
	std::lock_guard<std::recursive_mutex> kLock(m_kMutex);
	for (DWORD i = 0; i < 4; ++i)
		if (Bind(m_apkRT[i], static_cast<IDirect3DSurface9*>(nullptr)))
			m_uiDirty |= DIRTY_TARGETS;
	Bind(m_pkDS, static_cast<IDirect3DSurface9*>(nullptr));
	if (!m_pkSwapChain->Reset(*pkParams))
		return D3DERR_DEVICELOST;
	*pkParams = m_pkSwapChain->m_kParams;
	SetRenderTarget(0, m_pkSwapChain->m_pkBack);
	if (pkParams->EnableAutoDepthStencil)
	{
		IDirect3DSurface9* pkDepth = nullptr;
		if (SUCCEEDED(CreateDepthStencilSurface(pkParams->BackBufferWidth, pkParams->BackBufferHeight,
			pkParams->AutoDepthStencilFormat, D3DMULTISAMPLE_NONE, 0, FALSE, &pkDepth, nullptr)))
		{
			SetDepthStencilSurface(pkDepth);
			pkDepth->Release();
		}
	}
	m_uiDirty = DIRTY_ALL;
	return D3D_OK;
}

HRESULT NiDX12Device::Present(const RECT* a, const RECT* b, HWND h, const RGNDATA* r)
{
	const HRESULT hr = m_pkSwapChain->Present(a, b, h, r, 0);
	m_bRemoved |= FAILED(hr);
	return hr;
}

HRESULT NiDX12Device::GetBackBuffer(UINT, UINT, D3DBACKBUFFER_TYPE, IDirect3DSurface9** ppk)
{
	return Give(m_pkSwapChain->m_pkBack, ppk);
}

HRESULT NiDX12Device::GetRasterStatus(UINT, D3DRASTER_STATUS*) { return D3DERR_INVALIDCALL; }
HRESULT NiDX12Device::SetDialogBoxMode(BOOL) { return D3D_OK; }
void NiDX12Device::SetGammaRamp(UINT, DWORD, const D3DGAMMARAMP*) {}
void NiDX12Device::GetGammaRamp(UINT, D3DGAMMARAMP*) {}

HRESULT NiDX12Device::CreateTexture(UINT w, UINT h, UINT uiLevels, DWORD uiUsage, D3DFORMAT eFormat, D3DPOOL ePool,
	IDirect3DTexture9** ppk, HANDLE*)
{
	*ppk = nullptr;
	const NiDX12Format* pk = NiDX12FindFormat(eFormat);
	if (!pk || (pk->m_eResource == DXGI_FORMAT_UNKNOWN && ePool != D3DPOOL_SYSTEMMEM && ePool != D3DPOOL_SCRATCH) || !w || !h)
	{
		NiDX12Log("CreateTexture: format %u", unsigned(eFormat));
		return D3DERR_INVALIDCALL;
	}
	if (!uiLevels)
		uiLevels = LevelCount(w, h);
	auto* pkTexture = new NiDX12TextureOf<IDirect3DTexture9>(this, w, h, uiLevels, uiUsage, eFormat, ePool);
	return Give(pkTexture, ppk);
}

HRESULT NiDX12Device::CreateVolumeTexture(UINT, UINT, UINT, UINT, DWORD, D3DFORMAT, D3DPOOL, IDirect3DVolumeTexture9** ppk,
	HANDLE*)
{
	*ppk = nullptr;
	NIDX12_TODO(D3DERR_INVALIDCALL);
}

HRESULT NiDX12Device::CreateCubeTexture(UINT w, UINT uiLevels, DWORD uiUsage, D3DFORMAT eFormat, D3DPOOL ePool,
	IDirect3DCubeTexture9** ppk, HANDLE*)
{
	*ppk = nullptr;
	const NiDX12Format* pk = NiDX12FindFormat(eFormat);
	if (!pk || pk->m_eResource == DXGI_FORMAT_UNKNOWN || !w)
	{
		NiDX12Log("CreateCubeTexture: format %u", unsigned(eFormat));
		return D3DERR_INVALIDCALL;
	}
	if (!uiLevels)
		uiLevels = LevelCount(w, w);
	return Give(new NiDX12TextureOf<IDirect3DCubeTexture9>(this, w, w, uiLevels, uiUsage, eFormat, ePool), ppk);
}

HRESULT NiDX12Device::CreateVertexBuffer(UINT uiLength, DWORD uiUsage, DWORD uiFVF, D3DPOOL ePool,
	IDirect3DVertexBuffer9** ppk, HANDLE*)
{
	return uiLength ? Give(new NiDX12VertexBuffer(this, uiLength, uiUsage, uiFVF, ePool), ppk) : D3DERR_INVALIDCALL;
}

HRESULT NiDX12Device::CreateIndexBuffer(UINT uiLength, DWORD uiUsage, D3DFORMAT eFormat, D3DPOOL ePool,
	IDirect3DIndexBuffer9** ppk, HANDLE*)
{
	return uiLength ? Give(new NiDX12IndexBuffer(this, uiLength, uiUsage, eFormat, ePool), ppk) : D3DERR_INVALIDCALL;
}

HRESULT NiDX12Device::CreateRenderTarget(UINT w, UINT h, D3DFORMAT eFormat, D3DMULTISAMPLE_TYPE, DWORD, BOOL,
	IDirect3DSurface9** ppk, HANDLE*)
{
	*ppk = nullptr;
	const NiDX12Format* pk = NiDX12FindFormat(eFormat);
	if (!pk || pk->m_eTarget == DXGI_FORMAT_UNKNOWN)
		return D3DERR_INVALIDCALL;
	NiDX12Image* pkImage = new NiDX12Image(*this, w, h, 1, 1, D3DUSAGE_RENDERTARGET, eFormat, D3DPOOL_DEFAULT);
	return Give(new NiDX12Surface(this, pkImage, 0, 0, nullptr), ppk);
}

HRESULT NiDX12Device::CreateDepthStencilSurface(UINT w, UINT h, D3DFORMAT eFormat, D3DMULTISAMPLE_TYPE eSamples, DWORD, BOOL,
	IDirect3DSurface9** ppk, HANDLE*)
{
	*ppk = nullptr;
	const NiDX12Format* pk = NiDX12FindFormat(eFormat);
	if (!pk || pk->m_eDepth == DXGI_FORMAT_UNKNOWN)
	{
		NiDX12Log("CreateDepthStencilSurface: format %u", unsigned(eFormat));
		return D3DERR_INVALIDCALL;
	}
	if (eSamples != D3DMULTISAMPLE_NONE)
	{
		static bool s_bSaid = false;
		if (!s_bSaid)
			NiDX12Log("not done: multisampling");
		s_bSaid = true;
	}
	NiDX12Image* pkImage = new NiDX12Image(*this, w, h, 1, 1, D3DUSAGE_DEPTHSTENCIL, eFormat, D3DPOOL_DEFAULT);
	return Give(new NiDX12Surface(this, pkImage, 0, 0, nullptr), ppk);
}

HRESULT NiDX12Device::UpdateSurface(IDirect3DSurface9* pkFrom, const RECT* pkRect, IDirect3DSurface9* pkTo, const POINT* pkAt)
{
	NiDX12Surface *s = static_cast<NiDX12Surface*>(pkFrom), *d = static_cast<NiDX12Surface*>(pkTo);
	if (s->m_pkImage->m_pkFormat != d->m_pkImage->m_pkFormat)
		return D3DERR_INVALIDCALL;
	const RECT kAll = { 0, 0, LONG(s->Width()), LONG(s->Height()) };
	const RECT r = pkRect ? *pkRect : kAll;
	RECT t = { pkAt ? pkAt->x : 0, pkAt ? pkAt->y : 0, 0, 0 };
	t.right = std::min(LONG(d->Width()), t.left + r.right - r.left);
	t.bottom = std::min(LONG(d->Height()), t.top + r.bottom - r.top);
	D3DLOCKED_RECT a, b;
	if (FAILED(s->LockRect(&a, &r, D3DLOCK_READONLY)))
		return D3DERR_INVALIDCALL;
	d->LockRect(&b, &t, 0);
	const NiDX12Format& f = *s->m_pkImage->m_pkFormat;
	const size_t uiBytes = size_t((t.right - t.left + f.m_ucBlock - 1) / f.m_ucBlock) * f.m_ucBytes;
	for (LONG y = 0; y < (t.bottom - t.top + f.m_ucBlock - 1) / f.m_ucBlock; ++y)
		memcpy(static_cast<uint8_t*>(b.pBits) + y * b.Pitch, static_cast<const uint8_t*>(a.pBits) + y * a.Pitch, uiBytes);
	d->UnlockRect();
	s->UnlockRect();
	return D3D_OK;
}

HRESULT NiDX12Device::UpdateTexture(IDirect3DBaseTexture9* pkFrom, IDirect3DBaseTexture9* pkTo)
{
	NiDX12Texture *s = Ours(pkFrom), *d = Ours(pkTo);
	if (!s || !d || s->m_kImage.m_uiFaces != d->m_kImage.m_uiFaces)
		return D3DERR_INVALIDCALL;
	for (UINT f = 0; f < d->m_kImage.m_uiFaces; ++f)
		for (UINT l = 0; l < std::min(s->m_kImage.m_uiLevels, d->m_kImage.m_uiLevels); ++l)
			UpdateSurface(s->m_kSurfaces[s->m_kImage.Sub(f, l)].get(), nullptr, d->m_kSurfaces[d->m_kImage.Sub(f, l)].get(),
				nullptr);
	return D3D_OK;
}

HRESULT NiDX12Device::GetRenderTargetData(IDirect3DSurface9* pkFrom, IDirect3DSurface9* pkTo)
{
	return UpdateSurface(pkFrom, nullptr, pkTo, nullptr);
}

HRESULT NiDX12Device::GetFrontBufferData(UINT, IDirect3DSurface9*) { NIDX12_TODO(D3DERR_INVALIDCALL); }

HRESULT NiDX12Device::StretchRect(IDirect3DSurface9* pkFrom, const RECT* pkFromRect, IDirect3DSurface9* pkTo,
	const RECT* pkToRect, D3DTEXTUREFILTERTYPE eFilter)
{
	std::lock_guard<std::recursive_mutex> kLock(m_kMutex);
	NiDX12Surface *s = static_cast<NiDX12Surface*>(pkFrom), *d = static_cast<NiDX12Surface*>(pkTo);
	const RECT a = pkFromRect ? *pkFromRect : RECT{ 0, 0, LONG(s->Width()), LONG(s->Height()) };
	const RECT b = pkToRect ? *pkToRect : RECT{ 0, 0, LONG(d->Width()), LONG(d->Height()) };
	NiDX12Image &kSrc = *s->m_pkImage, &kDst = *d->m_pkImage;
	Open();
	kSrc.Upload();
	if (!kDst.Create())
		return D3DERR_INVALIDCALL;
	const bool bSame = a.right - a.left == b.right - b.left && a.bottom - a.top == b.bottom - b.top;
	if (bSame && kSrc.m_pkFormat->m_eResource == kDst.m_pkFormat->m_eResource &&
		(!kDst.m_pkFormat->m_bNoAlpha || kSrc.m_pkFormat->m_bNoAlpha))
	{
		const D3D12_RESOURCE_STATES eSrc = kSrc.m_eState, eDst = kDst.m_eState;
		kSrc.Barrier(D3D12_RESOURCE_STATE_COPY_SOURCE);
		kDst.Barrier(D3D12_RESOURCE_STATE_COPY_DEST);
		D3D12_TEXTURE_COPY_LOCATION kTo = {}, kFrom = {};
		kTo.pResource = kDst.m_pkResource;
		kTo.SubresourceIndex = kDst.Sub(d->m_uiFace, d->m_uiLevel);
		kFrom.pResource = kSrc.m_pkResource;
		kFrom.SubresourceIndex = kSrc.Sub(s->m_uiFace, s->m_uiLevel);
		const D3D12_BOX kBox = { UINT(a.left), UINT(a.top), 0, UINT(a.right), UINT(a.bottom), 1 };
		m_pkList->CopyTextureRegion(&kTo, UINT(b.left), UINT(b.top), 0, &kFrom, kSrc.IsDepth() ? nullptr : &kBox);
		kSrc.Barrier(eSrc);
		kDst.Barrier(eDst);
		return D3D_OK;
	}
	if (kSrc.IsDepth() || kDst.m_pkFormat->m_eTarget == DXGI_FORMAT_UNKNOWN || !kDst.IsTarget())
		NIDX12_TODO(D3DERR_INVALIDCALL);
	return Blit(kSrc, kSrc.Sub(s->m_uiFace, s->m_uiLevel), a, *d, b, eFilter == D3DTEXF_LINEAR) ? D3D_OK : D3DERR_INVALIDCALL;
}

HRESULT NiDX12Device::ColorFill(IDirect3DSurface9* pk, const RECT* pkRect, D3DCOLOR uiColor)
{
	std::lock_guard<std::recursive_mutex> kLock(m_kMutex);
	NiDX12Surface* s = static_cast<NiDX12Surface*>(pk);
	NiDX12Image& k = *s->m_pkImage;
	if (!k.IsTarget() || !k.Create())
		NIDX12_TODO(D3DERR_INVALIDCALL);
	const float af[4] = { ((uiColor >> 16) & 255) / 255.0f, ((uiColor >> 8) & 255) / 255.0f, (uiColor & 255) / 255.0f,
		k.m_pkFormat->m_bNoAlpha ? 1.0f : (uiColor >> 24) / 255.0f };
	Open();
	k.Barrier(D3D12_RESOURCE_STATE_RENDER_TARGET);
	m_pkList->ClearRenderTargetView(k.Target(s->m_uiFace, s->m_uiLevel, false), af, pkRect ? 1 : 0, pkRect);
	return D3D_OK;
}

HRESULT NiDX12Device::CreateOffscreenPlainSurface(UINT w, UINT h, D3DFORMAT eFormat, D3DPOOL ePool, IDirect3DSurface9** ppk,
	HANDLE*)
{
	*ppk = nullptr;
	if (!NiDX12FindFormat(eFormat))
	{
		NiDX12Log("CreateOffscreenPlainSurface: format %u", unsigned(eFormat));
		return D3DERR_INVALIDCALL;
	}
	NiDX12Image* pkImage = new NiDX12Image(*this, w, h, 1, 1, 0, eFormat, ePool);
	return Give(new NiDX12Surface(this, pkImage, 0, 0, nullptr), ppk);
}

HRESULT NiDX12Device::SetRenderTarget(DWORD i, IDirect3DSurface9* pk)
{
	if (i >= 4)
		return D3DERR_INVALIDCALL;
	if (i == 0 && !pk)
		return D3DERR_INVALIDCALL;
	if (Bind(m_apkRT[i], pk))
		m_uiDirty |= DIRTY_TARGETS | DIRTY_PIPELINE;
	if (i == 0)
	{
		m_kViewport = { 0, 0, m_apkRT[0]->Width(), m_apkRT[0]->Height(), 0.0f, 1.0f };
		m_kScissor = { 0, 0, LONG(m_kViewport.Width), LONG(m_kViewport.Height) };
		m_uiDirty |= DIRTY_VIEWPORT;
	}
	return D3D_OK;
}

HRESULT NiDX12Device::GetRenderTarget(DWORD i, IDirect3DSurface9** ppk)
{
	*ppk = nullptr;
	if (i >= 4 || !m_apkRT[i])
		return i < 4 ? D3DERR_NOTFOUND : D3DERR_INVALIDCALL;
	return Give(m_apkRT[i], ppk);
}

HRESULT NiDX12Device::SetDepthStencilSurface(IDirect3DSurface9* pk)
{
	if (Bind(m_pkDS, pk))
		m_uiDirty |= DIRTY_TARGETS | DIRTY_PIPELINE;
	return D3D_OK;
}

HRESULT NiDX12Device::GetDepthStencilSurface(IDirect3DSurface9** ppk)
{
	*ppk = nullptr;
	return m_pkDS ? Give(m_pkDS, ppk) : D3DERR_NOTFOUND;
}

HRESULT NiDX12Device::BeginScene()
{
	if (m_bInScene)
		return D3DERR_INVALIDCALL;
	m_bInScene = true;
	return D3D_OK;
}

HRESULT NiDX12Device::EndScene()
{
	if (!m_bInScene)
		return D3DERR_INVALIDCALL;
	m_bInScene = false;
	return D3D_OK;
}

namespace
{
int TransformSlot(D3DTRANSFORMSTATETYPE e) { return unsigned(e) < 512 ? int(e) : -1; }
}

HRESULT NiDX12Device::SetTransform(D3DTRANSFORMSTATETYPE e, const D3DMATRIX* pk)
{
	const int i = TransformSlot(e);
	if (i >= 0)
		m_akTransform[i] = *pk;
	if (e == D3DTS_VIEW || e == D3DTS_PROJECTION)
		m_uiDirty |= DIRTY_MISC;  // the camera of the style
	return D3D_OK;
}

HRESULT NiDX12Device::GetTransform(D3DTRANSFORMSTATETYPE e, D3DMATRIX* pk)
{
	const int i = TransformSlot(e);
	if (i < 0)
		return D3DERR_INVALIDCALL;
	*pk = m_akTransform[i];
	return D3D_OK;
}

HRESULT NiDX12Device::MultiplyTransform(D3DTRANSFORMSTATETYPE, const D3DMATRIX*) { NIDX12_TODO(D3DERR_INVALIDCALL); }

HRESULT NiDX12Device::SetViewport(const D3DVIEWPORT9* pk)
{
	if (memcmp(&m_kViewport, pk, sizeof(*pk)))
	{
		m_kViewport = *pk;
		m_uiDirty |= DIRTY_VIEWPORT;
	}
	return D3D_OK;
}

HRESULT NiDX12Device::GetViewport(D3DVIEWPORT9* pk) { *pk = m_kViewport; return D3D_OK; }
HRESULT NiDX12Device::SetMaterial(const D3DMATERIAL9* pk) { m_kMaterial = *pk; return D3D_OK; }
HRESULT NiDX12Device::GetMaterial(D3DMATERIAL9* pk) { *pk = m_kMaterial; return D3D_OK; }
HRESULT NiDX12Device::SetLight(DWORD i, const D3DLIGHT9* pk) { m_kLights[i].m_kLight = *pk; return D3D_OK; }
HRESULT NiDX12Device::GetLight(DWORD i, D3DLIGHT9* pk) { *pk = m_kLights[i].m_kLight; return D3D_OK; }
HRESULT NiDX12Device::LightEnable(DWORD i, BOOL b) { m_kLights[i].m_bOn = b; return D3D_OK; }
HRESULT NiDX12Device::GetLightEnable(DWORD i, BOOL* pb) { *pb = m_kLights[i].m_bOn; return D3D_OK; }

HRESULT NiDX12Device::SetClipPlane(DWORD i, const float* pf)
{
	if (i >= 6)
		return D3DERR_INVALIDCALL;
	memcpy(m_kMisc.m_aafClip[i], pf, 16);
	m_uiDirty |= DIRTY_MISC;
	return D3D_OK;
}

HRESULT NiDX12Device::GetClipPlane(DWORD i, float* pf)
{
	if (i >= 6)
		return D3DERR_INVALIDCALL;
	memcpy(pf, m_kMisc.m_aafClip[i], 16);
	return D3D_OK;
}

HRESULT NiDX12Device::SetRenderState(D3DRENDERSTATETYPE e, DWORD ui)
{
	if (unsigned(e) >= 256 || m_auiRS[e] == ui)
		return D3D_OK;
	m_auiRS[e] = ui;
	switch (e)
	{
	case D3DRS_ALPHAREF:
		m_uiDirty |= DIRTY_ROOT;
		break;
	case D3DRS_FOGCOLOR: case D3DRS_FOGSTART: case D3DRS_FOGEND: case D3DRS_FOGDENSITY:
		m_uiDirty |= DIRTY_MISC;
		break;
	case D3DRS_SCISSORTESTENABLE:
		m_uiDirty |= DIRTY_VIEWPORT;
		break;
	case D3DRS_STENCILREF: case D3DRS_BLENDFACTOR:
		m_uiDirty |= DIRTY_VIEWPORT;
		break;
	case D3DRS_SRGBWRITEENABLE:
		m_uiDirty |= DIRTY_TARGETS | DIRTY_PIPELINE;
		break;
	default:
		m_uiDirty |= DIRTY_PIPELINE;
		break;
	}
	return D3D_OK;
}

HRESULT NiDX12Device::GetRenderState(D3DRENDERSTATETYPE e, DWORD* pui)
{
	*pui = unsigned(e) < 256 ? m_auiRS[e] : 0;
	return D3D_OK;
}

HRESULT NiDX12Device::CreateStateBlock(D3DSTATEBLOCKTYPE, IDirect3DStateBlock9** ppk)
{
	*ppk = nullptr;
	NIDX12_TODO(D3DERR_INVALIDCALL);
}

HRESULT NiDX12Device::BeginStateBlock() { NIDX12_TODO(D3DERR_INVALIDCALL); }
HRESULT NiDX12Device::EndStateBlock(IDirect3DStateBlock9**) { NIDX12_TODO(D3DERR_INVALIDCALL); }
HRESULT NiDX12Device::SetClipStatus(const D3DCLIPSTATUS9*) { return D3D_OK; }
HRESULT NiDX12Device::GetClipStatus(D3DCLIPSTATUS9*) { return D3DERR_INVALIDCALL; }

namespace
{
// 0 to 15 for the pixels, 16 to 19 for the vertices.
int SamplerSlot(DWORD i)
{
	if (i < 16)
		return int(i);
	return i >= D3DVERTEXTEXTURESAMPLER0 && i <= D3DVERTEXTEXTURESAMPLER3 ? int(16 + i - D3DVERTEXTEXTURESAMPLER0) : -1;
}
}

HRESULT NiDX12Device::GetTexture(DWORD ui, IDirect3DBaseTexture9** ppk)
{
	const int i = SamplerSlot(ui);
	*ppk = nullptr;
	if (i < 0)
		return D3DERR_INVALIDCALL;
	return m_apkTextures[i] ? Give(m_apkTextures[i]->Base(), ppk) : D3D_OK;
}

HRESULT NiDX12Device::SetTexture(DWORD ui, IDirect3DBaseTexture9* pk)
{
	const int i = SamplerSlot(ui);
	if (i < 0)
		return D3DERR_INVALIDCALL;
	NiDX12Texture* pkNew = Ours(pk);
	NiDX12Texture* pkOld = m_apkTextures[i];
	if (pkNew == pkOld)
		return D3D_OK;
	if (pkNew)
		pkNew->AddPrivateRef();
	m_apkTextures[i] = pkNew;
	if (pkOld)
		pkOld->ReleasePrivateRef();
	m_uiDirty |= DIRTY_TEXTURES;
	return D3D_OK;
}

HRESULT NiDX12Device::GetTextureStageState(DWORD s, D3DTEXTURESTAGESTATETYPE e, DWORD* pui)
{
	if (s >= 8 || unsigned(e) >= 40)
		return D3DERR_INVALIDCALL;
	*pui = m_auiTSS[s][e];
	return D3D_OK;
}

HRESULT NiDX12Device::SetTextureStageState(DWORD s, D3DTEXTURESTAGESTATETYPE e, DWORD ui)
{
	if (s < 8 && unsigned(e) < 40 && m_auiTSS[s][e] != ui)
	{
		m_auiTSS[s][e] = ui;
		if (!m_pkPS || !m_pkVS)
			m_uiDirty |= DIRTY_PIPELINE;
	}
	return D3D_OK;
}

HRESULT NiDX12Device::GetSamplerState(DWORD s, D3DSAMPLERSTATETYPE e, DWORD* pui)
{
	const int i = SamplerSlot(s);
	if (i < 0 || unsigned(e) >= 16)
		return D3DERR_INVALIDCALL;
	*pui = m_auiSamp[i][e];
	return D3D_OK;
}

HRESULT NiDX12Device::SetSamplerState(DWORD s, D3DSAMPLERSTATETYPE e, DWORD ui)
{
	const int i = SamplerSlot(s);
	if (i >= 0 && unsigned(e) < 16 && m_auiSamp[i][e] != ui)
	{
		m_auiSamp[i][e] = ui;
		m_uiSamplerDirty |= 1u << i;
		m_uiDirty |= DIRTY_TEXTURES;
	}
	return D3D_OK;
}

HRESULT NiDX12Device::ValidateDevice(DWORD* pui) { *pui = 1; return D3D_OK; }
HRESULT NiDX12Device::SetPaletteEntries(UINT, const PALETTEENTRY*) { NIDX12_TODO(D3DERR_INVALIDCALL); }
HRESULT NiDX12Device::GetPaletteEntries(UINT, PALETTEENTRY*) { return D3DERR_INVALIDCALL; }
HRESULT NiDX12Device::SetCurrentTexturePalette(UINT) { NIDX12_TODO(D3DERR_INVALIDCALL); }
HRESULT NiDX12Device::GetCurrentTexturePalette(UINT*) { return D3DERR_INVALIDCALL; }

HRESULT NiDX12Device::SetScissorRect(const RECT* pk)
{
	m_kScissor = *pk;
	m_uiDirty |= DIRTY_VIEWPORT;
	return D3D_OK;
}

HRESULT NiDX12Device::GetScissorRect(RECT* pk) { *pk = m_kScissor; return D3D_OK; }
HRESULT NiDX12Device::SetSoftwareVertexProcessing(BOOL) { return D3D_OK; }
BOOL NiDX12Device::GetSoftwareVertexProcessing() { return FALSE; }
HRESULT NiDX12Device::SetNPatchMode(float) { return D3D_OK; }
float NiDX12Device::GetNPatchMode() { return 0.0f; }

HRESULT NiDX12Device::ProcessVertices(UINT, UINT, UINT, IDirect3DVertexBuffer9*, IDirect3DVertexDeclaration9*, DWORD)
{
	NIDX12_TODO(D3DERR_INVALIDCALL);
}

HRESULT NiDX12Device::CreateVertexDeclaration(const D3DVERTEXELEMENT9* pk, IDirect3DVertexDeclaration9** ppk)
{
	return Give(new NiDX12Declaration(this, pk), ppk);
}

HRESULT NiDX12Device::SetVertexDeclaration(IDirect3DVertexDeclaration9* pk)
{
	m_uiFVF = 0;
	if (Bind(m_pkDeclaration, pk))
		m_uiDirty |= DIRTY_PIPELINE | DIRTY_VERTICES;
	return D3D_OK;
}

HRESULT NiDX12Device::GetVertexDeclaration(IDirect3DVertexDeclaration9** ppk) { return Give(m_pkDeclaration, ppk); }

HRESULT NiDX12Device::SetFVF(DWORD uiFVF)
{
	if (!uiFVF)
		return D3D_OK;
	NiDX12Declaration*& pk = m_kFVF[uiFVF];
	if (!pk)
	{
		std::vector<D3DVERTEXELEMENT9> k;
		WORD uiAt = 0;
		auto Add = [&](BYTE eType, BYTE eUsage, BYTE uiIndex, WORD uiSize)
		{
			k.push_back({ 0, uiAt, eType, D3DDECLMETHOD_DEFAULT, eUsage, uiIndex });
			uiAt = WORD(uiAt + uiSize);
		};
		const DWORD uiPosition = uiFVF & D3DFVF_POSITION_MASK;
		if (uiPosition == D3DFVF_XYZRHW)
			Add(D3DDECLTYPE_FLOAT4, D3DDECLUSAGE_POSITIONT, 0, 16);
		else if (uiPosition)
		{
			Add(D3DDECLTYPE_FLOAT3, D3DDECLUSAGE_POSITION, 0, 12);
			if (uiPosition >= D3DFVF_XYZB1 && uiPosition <= D3DFVF_XYZB5)
			{
				DWORD uiWeights = (uiPosition - D3DFVF_XYZB1) / 2 + 1;
				const bool bIndices = (uiFVF & (D3DFVF_LASTBETA_UBYTE4 | D3DFVF_LASTBETA_D3DCOLOR)) != 0;
				if (bIndices)
					--uiWeights;
				if (uiWeights)
					Add(BYTE(D3DDECLTYPE_FLOAT1 + uiWeights - 1), D3DDECLUSAGE_BLENDWEIGHT, 0, WORD(uiWeights * 4));
				if (bIndices)
					Add((uiFVF & D3DFVF_LASTBETA_UBYTE4) ? D3DDECLTYPE_UBYTE4 : D3DDECLTYPE_D3DCOLOR,
						D3DDECLUSAGE_BLENDINDICES, 0, 4);
			}
		}
		if (uiFVF & D3DFVF_NORMAL)
			Add(D3DDECLTYPE_FLOAT3, D3DDECLUSAGE_NORMAL, 0, 12);
		if (uiFVF & D3DFVF_PSIZE)
			Add(D3DDECLTYPE_FLOAT1, D3DDECLUSAGE_PSIZE, 0, 4);
		if (uiFVF & D3DFVF_DIFFUSE)
			Add(D3DDECLTYPE_D3DCOLOR, D3DDECLUSAGE_COLOR, 0, 4);
		if (uiFVF & D3DFVF_SPECULAR)
			Add(D3DDECLTYPE_D3DCOLOR, D3DDECLUSAGE_COLOR, 1, 4);
		for (DWORD i = 0; i < ((uiFVF & D3DFVF_TEXCOUNT_MASK) >> D3DFVF_TEXCOUNT_SHIFT); ++i)
		{
			static const BYTE s_auc[4] = { D3DDECLTYPE_FLOAT2, D3DDECLTYPE_FLOAT3, D3DDECLTYPE_FLOAT4, D3DDECLTYPE_FLOAT1 };
			static const WORD s_aus[4] = { 8, 12, 16, 4 };
			const DWORD f = (uiFVF >> (16 + i * 2)) & 3;
			Add(s_auc[f], D3DDECLUSAGE_TEXCOORD, BYTE(i), s_aus[f]);
		}
		k.push_back(D3DDECL_END());
		pk = new NiDX12Declaration(this, k.data());
		pk->AddPrivate();
	}
	SetVertexDeclaration(pk);
	m_uiFVF = uiFVF;
	return D3D_OK;
}

HRESULT NiDX12Device::GetFVF(DWORD* pui) { *pui = m_uiFVF; return D3D_OK; }

HRESULT NiDX12Device::CreateVertexShader(const DWORD* pui, IDirect3DVertexShader9** ppk)
{
	return Give(new NiDX12VertexShader(this, pui), ppk);
}

HRESULT NiDX12Device::SetVertexShader(IDirect3DVertexShader9* pk)
{
	if (Bind(m_pkVS, pk))
		m_uiDirty |= DIRTY_PIPELINE | DIRTY_VERTICES | (m_pkVS && m_pkVS->m_kInfo.m_uiConstants > m_uiVSConstants ? DIRTY_VSF : 0);
	return D3D_OK;
}

HRESULT NiDX12Device::GetVertexShader(IDirect3DVertexShader9** ppk) { return Give(m_pkVS, ppk); }

HRESULT NiDX12Device::CreatePixelShader(const DWORD* pui, IDirect3DPixelShader9** ppk)
{
	return Give(new NiDX12PixelShader(this, pui), ppk);
}

HRESULT NiDX12Device::SetPixelShader(IDirect3DPixelShader9* pk)
{
	if (Bind(m_pkPS, pk))
		m_uiDirty |= DIRTY_PIPELINE | DIRTY_TEXTURES |
			(m_pkPS && m_pkPS->m_kInfo.m_uiConstants > m_uiPSConstants ? DIRTY_PSF : 0);
	return D3D_OK;
}

HRESULT NiDX12Device::GetPixelShader(IDirect3DPixelShader9** ppk) { return Give(m_pkPS, ppk); }

namespace
{
template <class T> bool Store(T* pkTo, UINT uiMax, UINT uiAt, const void* pvFrom, UINT uiCount, bool& bValid)
{
	bValid = uiAt + uiCount <= uiMax;
	if (!bValid || !memcmp(pkTo + uiAt, pvFrom, sizeof(T) * uiCount))
		return false;
	memcpy(pkTo + uiAt, pvFrom, sizeof(T) * uiCount);
	return true;
}

template <class T> HRESULT Load(const T* pkFrom, UINT uiMax, UINT uiAt, void* pvTo, UINT uiCount)
{
	if (uiAt + uiCount > uiMax)
		return D3DERR_INVALIDCALL;
	memcpy(pvTo, pkFrom + uiAt, sizeof(T) * uiCount);
	return D3D_OK;
}
}

#define NIDX12_CONSTANTS(name, type, array, max, dirty) \
	HRESULT NiDX12Device::Set##name(UINT i, const type* p, UINT n) \
	{ \
		bool bValid; \
		if (Store(array, max, i, p, n, bValid)) \
			m_uiDirty |= dirty; \
		return bValid ? D3D_OK : D3DERR_INVALIDCALL; \
	} \
	HRESULT NiDX12Device::Get##name(UINT i, type* p, UINT n) { return Load(array, max, i, p, n); }

NIDX12_CONSTANTS(VertexShaderConstantF, float, m_aafVS, 256, DIRTY_VSF)
NIDX12_CONSTANTS(PixelShaderConstantF, float, m_aafPS, 224, DIRTY_PSF)
NIDX12_CONSTANTS(VertexShaderConstantI, int, m_kMisc.m_aaiVS, 16, DIRTY_MISC)
NIDX12_CONSTANTS(PixelShaderConstantI, int, m_kMisc.m_aaiPS, 16, DIRTY_MISC)

namespace
{
HRESULT StoreBools(uint32_t& uiBits, UINT i, const BOOL* p, UINT n)
{
	if (i + n > 16)
		return D3DERR_INVALIDCALL;
	for (UINT k = 0; k < n; ++k)
		uiBits = p[k] ? uiBits | (1u << (i + k)) : uiBits & ~(1u << (i + k));
	return D3D_OK;
}

HRESULT LoadBools(uint32_t uiBits, UINT i, BOOL* p, UINT n)
{
	for (UINT k = 0; k < n; ++k)
		p[k] = (uiBits >> (i + k)) & 1;
	return D3D_OK;
}
}

HRESULT NiDX12Device::SetVertexShaderConstantB(UINT i, const BOOL* p, UINT n)
{
	m_uiDirty |= DIRTY_MISC;
	return StoreBools(m_kMisc.m_auiBool[0], i, p, n);
}

HRESULT NiDX12Device::SetPixelShaderConstantB(UINT i, const BOOL* p, UINT n)
{
	m_uiDirty |= DIRTY_MISC;
	return StoreBools(m_kMisc.m_auiBool[1], i, p, n);
}

HRESULT NiDX12Device::GetVertexShaderConstantB(UINT i, BOOL* p, UINT n) { return LoadBools(m_kMisc.m_auiBool[0], i, p, n); }
HRESULT NiDX12Device::GetPixelShaderConstantB(UINT i, BOOL* p, UINT n) { return LoadBools(m_kMisc.m_auiBool[1], i, p, n); }

HRESULT NiDX12Device::SetStreamSource(UINT i, IDirect3DVertexBuffer9* pk, UINT uiOffset, UINT uiStride)
{
	if (i >= 16)
		return D3DERR_INVALIDCALL;
	if (Bind(m_apkStreams[i], pk) || m_auiOffset[i] != uiOffset || m_auiStride[i] != uiStride)
	{
		m_auiOffset[i] = uiOffset;
		m_auiStride[i] = uiStride;
		m_uiDirty |= DIRTY_VERTICES;
	}
	return D3D_OK;
}

HRESULT NiDX12Device::GetStreamSource(UINT i, IDirect3DVertexBuffer9** ppk, UINT* puiOffset, UINT* puiStride)
{
	if (i >= 16)
		return D3DERR_INVALIDCALL;
	*puiOffset = m_auiOffset[i];
	*puiStride = m_auiStride[i];
	return Give(m_apkStreams[i], ppk);
}

HRESULT NiDX12Device::SetStreamSourceFreq(UINT i, UINT ui)
{
	if (i >= 16)
		return D3DERR_INVALIDCALL;
	if (m_auiFreq[i] != ui)
	{
		// The number of instances alone does not change the pipeline.
		if ((m_auiFreq[i] ^ ui) & D3DSTREAMSOURCE_INSTANCEDATA)
			m_uiDirty |= DIRTY_PIPELINE;
		m_auiFreq[i] = ui;
	}
	return D3D_OK;
}

HRESULT NiDX12Device::GetStreamSourceFreq(UINT i, UINT* pui)
{
	if (i >= 16)
		return D3DERR_INVALIDCALL;
	*pui = m_auiFreq[i];
	return D3D_OK;
}

HRESULT NiDX12Device::SetIndices(IDirect3DIndexBuffer9* pk)
{
	if (Bind(m_pkIndices, pk))
		m_uiDirty |= DIRTY_VERTICES;
	return D3D_OK;
}

HRESULT NiDX12Device::GetIndices(IDirect3DIndexBuffer9** ppk) { return Give(m_pkIndices, ppk); }
HRESULT NiDX12Device::DrawRectPatch(UINT, const float*, const D3DRECTPATCH_INFO*) { NIDX12_TODO(D3DERR_INVALIDCALL); }
HRESULT NiDX12Device::DrawTriPatch(UINT, const float*, const D3DTRIPATCH_INFO*) { NIDX12_TODO(D3DERR_INVALIDCALL); }
HRESULT NiDX12Device::DeletePatch(UINT) { NIDX12_TODO(D3DERR_INVALIDCALL); }

HRESULT NiDX12Device::CreateQuery(D3DQUERYTYPE, IDirect3DQuery9** ppk)
{
	if (ppk)
		*ppk = nullptr;
	return D3DERR_NOTAVAILABLE;
}

// ----------------------------------------------------------------------------------------- the IDirect3D9 above it

namespace
{
// Direct3D 9 itself still says what the card and the screens can do, so that the renderer takes the same decisions.
class Direct3D final : public IDirect3D9
{
public:
	explicit Direct3D(IDirect3D9* pk) : m_pk(pk) {}
	HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override
	{
		*ppv = riid == IID_IDirect3D9 || riid == IID_IUnknown ? this : nullptr;
		if (*ppv)
			AddRef();
		return *ppv ? S_OK : E_NOINTERFACE;
	}
	ULONG STDMETHODCALLTYPE AddRef() override { return ULONG(++m_iRef); }
	ULONG STDMETHODCALLTYPE Release() override
	{
		const LONG i = --m_iRef;
		if (!i)
		{
			m_pk->Release();
			delete this;
		}
		return ULONG(i);
	}
	HRESULT STDMETHODCALLTYPE RegisterSoftwareDevice(void* p) override { return m_pk->RegisterSoftwareDevice(p); }
	UINT STDMETHODCALLTYPE GetAdapterCount() override { return m_pk->GetAdapterCount(); }
	HRESULT STDMETHODCALLTYPE GetAdapterIdentifier(UINT a, DWORD f, D3DADAPTER_IDENTIFIER9* p) override
		{ return m_pk->GetAdapterIdentifier(a, f, p); }
	UINT STDMETHODCALLTYPE GetAdapterModeCount(UINT a, D3DFORMAT f) override { return m_pk->GetAdapterModeCount(a, f); }
	HRESULT STDMETHODCALLTYPE EnumAdapterModes(UINT a, D3DFORMAT f, UINT m, D3DDISPLAYMODE* p) override
		{ return m_pk->EnumAdapterModes(a, f, m, p); }
	HRESULT STDMETHODCALLTYPE GetAdapterDisplayMode(UINT a, D3DDISPLAYMODE* p) override
		{ return m_pk->GetAdapterDisplayMode(a, p); }
	HRESULT STDMETHODCALLTYPE CheckDeviceType(UINT a, D3DDEVTYPE t, D3DFORMAT f, D3DFORMAT b, BOOL w) override
		{ return m_pk->CheckDeviceType(a, t, f, b, w); }
	HRESULT STDMETHODCALLTYPE CheckDeviceFormat(UINT a, D3DDEVTYPE t, D3DFORMAT f, DWORD u, D3DRESOURCETYPE r, D3DFORMAT c)
		override
	{
		const NiDX12Format* pk = NiDX12FindFormat(c);
		if (r != D3DRTYPE_VERTEXBUFFER && r != D3DRTYPE_INDEXBUFFER)
		{
			if (!pk || pk->m_eResource == DXGI_FORMAT_UNKNOWN || r == D3DRTYPE_VOLUMETEXTURE || r == D3DRTYPE_VOLUME ||
				((u & D3DUSAGE_RENDERTARGET) && pk->m_eTarget == DXGI_FORMAT_UNKNOWN) || (u & D3DUSAGE_AUTOGENMIPMAP))
				return D3DERR_NOTAVAILABLE;
		}
		return m_pk->CheckDeviceFormat(a, t, f, u, r, c);
	}
	HRESULT STDMETHODCALLTYPE CheckDeviceMultiSampleType(UINT a, D3DDEVTYPE t, D3DFORMAT f, BOOL w, D3DMULTISAMPLE_TYPE m,
		DWORD* q) override
	{
		if (m != D3DMULTISAMPLE_NONE)
			return D3DERR_NOTAVAILABLE;
		return m_pk->CheckDeviceMultiSampleType(a, t, f, w, m, q);
	}
	HRESULT STDMETHODCALLTYPE CheckDepthStencilMatch(UINT a, D3DDEVTYPE t, D3DFORMAT f, D3DFORMAT r, D3DFORMAT d) override
	{
		const NiDX12Format* pk = NiDX12FindFormat(d);
		return pk && pk->m_eDepth != DXGI_FORMAT_UNKNOWN ? m_pk->CheckDepthStencilMatch(a, t, f, r, d) : D3DERR_NOTAVAILABLE;
	}
	HRESULT STDMETHODCALLTYPE CheckDeviceFormatConversion(UINT a, D3DDEVTYPE t, D3DFORMAT f, D3DFORMAT g) override
		{ return m_pk->CheckDeviceFormatConversion(a, t, f, g); }
	HRESULT STDMETHODCALLTYPE GetDeviceCaps(UINT a, D3DDEVTYPE t, D3DCAPS9* p) override { return m_pk->GetDeviceCaps(a, t, p); }
	HMONITOR STDMETHODCALLTYPE GetAdapterMonitor(UINT a) override { return m_pk->GetAdapterMonitor(a); }
	HRESULT STDMETHODCALLTYPE CreateDevice(UINT a, D3DDEVTYPE t, HWND h, DWORD b, D3DPRESENT_PARAMETERS* p,
		IDirect3DDevice9** ppk) override
	{
		*ppk = nullptr;
		NiDX12Device* pk = new NiDX12Device(this, a, t, h, b);
		if (!pk->Initialize(*p))
		{
			// Its parts can be half made: left as they are.
			NiDX12Log("the device cannot be made");
			return D3DERR_NOTAVAILABLE;
		}
		*ppk = pk;
		return D3D_OK;
	}

private:
	IDirect3D9* m_pk;
	std::atomic<LONG> m_iRef{ 1 };
};
}

IDirect3D9* WINAPI NiDX12Create9(UINT uiSDKVersion)
{
	// From the folder of the system: an application can have a d3d9.dll of its own.
	wchar_t awc[MAX_PATH];
	const UINT n = GetSystemDirectoryW(awc, MAX_PATH);
	if (!n || n > MAX_PATH - 12)
		return nullptr;
	lstrcatW(awc, L"\\d3d9.dll");
	const HMODULE h = LoadLibraryW(awc);
	if (!h)
		return nullptr;
	typedef IDirect3D9*(WINAPI * Create)(UINT);
	const Create pfn = reinterpret_cast<Create>(GetProcAddress(h, "Direct3DCreate9"));
	IDirect3D9* pk = pfn ? pfn(uiSDKVersion) : nullptr;
	return pk ? new Direct3D(pk) : nullptr;
}

void NiDX12Device::SetStyle(const NiDX12Style& kStyle)
{
	m_kStyle = kStyle;
	m_uiDirty |= DIRTY_MISC | DIRTY_PIPELINE;
}

void NiDX12Device::SetVeils(const float (*pafSpheres)[4], unsigned int uiCount)
{
	float aaf[NIDX12_VEILS][4] = {};
	if (pafSpheres)
		memcpy(aaf, pafSpheres, std::min<unsigned int>(uiCount, NIDX12_VEILS) * sizeof(aaf[0]));
	if (!memcmp(aaf, m_kMisc.m_aafVeil, sizeof(aaf)))
		return;
	memcpy(m_kMisc.m_aafVeil, aaf, sizeof(aaf));
	m_uiDirty |= DIRTY_MISC;
}

bool NiDX12BeginShadows(IDirect3DDevice9* pkDevice, const float afDirection[3], const float afCenter[3], float fRadius)
{
	NiDX12Device* pk = nullptr;
	if (!pkDevice || FAILED(pkDevice->QueryInterface(IID_NiDX12Device, reinterpret_cast<void**>(&pk))))
		return false;
	const bool b = pk->BeginShadows(afDirection, afCenter, fRadius);
	pk->Release();
	return b;
}

bool NiDX12CastShadows(IDirect3DDevice9* pkDevice, float fFogStart, float fFogEnd)
{
	NiDX12Device* pk = nullptr;
	if (!pkDevice || FAILED(pkDevice->QueryInterface(IID_NiDX12Device, reinterpret_cast<void**>(&pk))))
		return false;
	const bool b = pk->CastShadows(fFogStart, fFogEnd);
	pk->Release();
	return b;
}

bool NiDX12BeginScenery(IDirect3DDevice9* pkDevice, const float afDirection[3], const float afCenter[3])
{
	NiDX12Device* pk = nullptr;
	if (!pkDevice || FAILED(pkDevice->QueryInterface(IID_NiDX12Device, reinterpret_cast<void**>(&pk))))
		return false;
	const bool b = pk->BeginScenery(afDirection, afCenter);
	pk->Release();
	return b;
}

void NiDX12EndScenery(IDirect3DDevice9* pkDevice)
{
	NiDX12Device* pk = nullptr;
	if (!pkDevice || FAILED(pkDevice->QueryInterface(IID_NiDX12Device, reinterpret_cast<void**>(&pk))))
		return;
	pk->EndScenery();
	pk->Release();
}

bool NiDX12DrawLast(IDirect3DDevice9* pkDevice, const float afDirection[3])
{
	NiDX12Device* pk = nullptr;
	if (!pkDevice || FAILED(pkDevice->QueryInterface(IID_NiDX12Device, reinterpret_cast<void**>(&pk))))
		return false;
	const bool b = pk->DrawLast(afDirection);
	pk->Release();
	return b;
}

bool NiDX12BeginKind(IDirect3DDevice9* pkDevice, NiDX12Kind eKind, float fSeconds)
{
	NiDX12Device* pk = nullptr;
	if (!pkDevice || FAILED(pkDevice->QueryInterface(IID_NiDX12Device, reinterpret_cast<void**>(&pk))))
		return false;
	const bool b = pk->BeginKind(eKind, fSeconds);
	pk->Release();
	return b;
}

void NiDX12EndKind(IDirect3DDevice9* pkDevice)
{
	NiDX12Device* pk = nullptr;
	if (!pkDevice || FAILED(pkDevice->QueryInterface(IID_NiDX12Device, reinterpret_cast<void**>(&pk))))
		return;
	pk->EndKind();
	pk->Release();
}

bool NiDX12BeginWater(IDirect3DDevice9* pkDevice)
{
	NiDX12Device* pk = nullptr;
	if (!pkDevice || FAILED(pkDevice->QueryInterface(IID_NiDX12Device, reinterpret_cast<void**>(&pk))))
		return false;
	const bool b = pk->BeginWater();
	pk->Release();
	return b;
}

bool NiDX12EndWater(IDirect3DDevice9* pkDevice, const float afDirection[3], float fSeconds, float fFogStart, float fFogEnd)
{
	NiDX12Device* pk = nullptr;
	if (!pkDevice || FAILED(pkDevice->QueryInterface(IID_NiDX12Device, reinterpret_cast<void**>(&pk))))
		return false;
	const bool b = pk->EndWater(afDirection, fSeconds, fFogStart, fFogEnd);
	pk->Release();
	return b;
}

bool NiDX12SetVeils(IDirect3DDevice9* pkDevice, const float (*pafSpheres)[4], unsigned int uiCount)
{
	NiDX12Device* pk = nullptr;
	if (!pkDevice || FAILED(pkDevice->QueryInterface(IID_NiDX12Device, reinterpret_cast<void**>(&pk))))
		return false;
	pk->SetVeils(pafSpheres, uiCount);
	pk->Release();
	return true;
}

bool NiDX12SetStyle(IDirect3DDevice9* pkDevice, const NiDX12Style& kStyle)
{
	NiDX12Device* pk = nullptr;
	if (!pkDevice || FAILED(pkDevice->QueryInterface(IID_NiDX12Device, reinterpret_cast<void**>(&pk))))
		return false;
	pk->SetStyle(kStyle);
	pk->Release();
	return true;
}

bool NiDX12SetDay(IDirect3DDevice9* pkDevice, const NiDX12Day& kDay)
{
	NiDX12Device* pk = nullptr;
	if (!pkDevice || FAILED(pkDevice->QueryInterface(IID_NiDX12Device, reinterpret_cast<void**>(&pk))))
		return false;
	pk->SetDay(kDay);
	pk->Release();
	return true;
}

bool NiDX12GetStats(IDirect3DDevice9* pkDevice, NiDX12Stats& kStats)
{
	NiDX12Device* pk = nullptr;
	if (!pkDevice || FAILED(pkDevice->QueryInterface(IID_NiDX12Device, reinterpret_cast<void**>(&pk))))
		return false;
	kStats = pk->m_kLastStats;
	pk->Release();
	return true;
}

bool NiDX12GetNative(IDirect3DDevice9* pkDevice, NiDX12Native& kNative)
{
	NiDX12Device* pk = nullptr;
	if (!pkDevice || FAILED(pkDevice->QueryInterface(IID_NiDX12Device, reinterpret_cast<void**>(&pk))))
		return false;
	kNative.m_pkDevice = pk->D3D();
	kNative.m_pkQueue = pk->Queue();
	kNative.m_pkList = pk->List();
	pk->Release();
	return true;
}
