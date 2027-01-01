#include "NiDX12Device.h"

#include <algorithm>
#include <cstdarg>
#include <cstdio>
#include <cstring>

void NiDX12Log(const char* pcFormat, ...)
{
	static std::mutex s_kMutex;
	static FILE* s_pkFile = fopen("dx12.log", "w");
	if (!s_pkFile)
		return;
	std::lock_guard<std::mutex> kLock(s_kMutex);
	va_list kArgs;
	va_start(kArgs, pcFormat);
	vfprintf(s_pkFile, pcFormat, kArgs);
	va_end(kArgs);
	fputc('\n', s_pkFile);
	fflush(s_pkFile);
}

// ---------------------------------------------------------------------------------------------------------- formats

namespace
{
constexpr UINT SWIZZLE = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
constexpr UINT Map(UINT r, UINT g, UINT b, UINT a) { return D3D12_ENCODE_SHADER_4_COMPONENT_MAPPING(r, g, b, a); }
constexpr UINT ONE = D3D12_SHADER_COMPONENT_MAPPING_FORCE_VALUE_1;
constexpr DXGI_FORMAT NONE = DXGI_FORMAT_UNKNOWN;

const NiDX12Format FORMATS[] =
{
	{ D3DFMT_A8R8G8B8, DXGI_FORMAT_B8G8R8A8_TYPELESS, DXGI_FORMAT_B8G8R8A8_UNORM, DXGI_FORMAT_B8G8R8A8_UNORM_SRGB,
		DXGI_FORMAT_B8G8R8A8_UNORM, DXGI_FORMAT_B8G8R8A8_UNORM_SRGB, NONE, 1, 4, SWIZZLE, false },
	{ D3DFMT_X8R8G8B8, DXGI_FORMAT_B8G8R8A8_TYPELESS, DXGI_FORMAT_B8G8R8A8_UNORM, DXGI_FORMAT_B8G8R8A8_UNORM_SRGB,
		DXGI_FORMAT_B8G8R8A8_UNORM, DXGI_FORMAT_B8G8R8A8_UNORM_SRGB, NONE, 1, 4, Map(0, 1, 2, ONE), true },
	{ D3DFMT_A8B8G8R8, DXGI_FORMAT_R8G8B8A8_TYPELESS, DXGI_FORMAT_R8G8B8A8_UNORM, DXGI_FORMAT_R8G8B8A8_UNORM_SRGB,
		DXGI_FORMAT_R8G8B8A8_UNORM, DXGI_FORMAT_R8G8B8A8_UNORM_SRGB, NONE, 1, 4, SWIZZLE, false },
	{ D3DFMT_X8B8G8R8, DXGI_FORMAT_R8G8B8A8_TYPELESS, DXGI_FORMAT_R8G8B8A8_UNORM, DXGI_FORMAT_R8G8B8A8_UNORM_SRGB,
		DXGI_FORMAT_R8G8B8A8_UNORM, DXGI_FORMAT_R8G8B8A8_UNORM_SRGB, NONE, 1, 4, Map(0, 1, 2, ONE), true },
	{ D3DFMT_R5G6B5, DXGI_FORMAT_B5G6R5_UNORM, DXGI_FORMAT_B5G6R5_UNORM, DXGI_FORMAT_B5G6R5_UNORM,
		DXGI_FORMAT_B5G6R5_UNORM, DXGI_FORMAT_B5G6R5_UNORM, NONE, 1, 2, SWIZZLE, true },
	{ D3DFMT_A1R5G5B5, DXGI_FORMAT_B5G5R5A1_UNORM, DXGI_FORMAT_B5G5R5A1_UNORM, DXGI_FORMAT_B5G5R5A1_UNORM,
		DXGI_FORMAT_B5G5R5A1_UNORM, DXGI_FORMAT_B5G5R5A1_UNORM, NONE, 1, 2, SWIZZLE, false },
	{ D3DFMT_X1R5G5B5, DXGI_FORMAT_B5G5R5A1_UNORM, DXGI_FORMAT_B5G5R5A1_UNORM, DXGI_FORMAT_B5G5R5A1_UNORM,
		DXGI_FORMAT_B5G5R5A1_UNORM, DXGI_FORMAT_B5G5R5A1_UNORM, NONE, 1, 2, Map(0, 1, 2, ONE), true },
	{ D3DFMT_A4R4G4B4, DXGI_FORMAT_B4G4R4A4_UNORM, DXGI_FORMAT_B4G4R4A4_UNORM, DXGI_FORMAT_B4G4R4A4_UNORM,
		NONE, NONE, NONE, 1, 2, SWIZZLE, false },
	{ D3DFMT_X4R4G4B4, DXGI_FORMAT_B4G4R4A4_UNORM, DXGI_FORMAT_B4G4R4A4_UNORM, DXGI_FORMAT_B4G4R4A4_UNORM,
		NONE, NONE, NONE, 1, 2, Map(0, 1, 2, ONE), true },
	{ D3DFMT_A8, DXGI_FORMAT_R8_UNORM, DXGI_FORMAT_R8_UNORM, DXGI_FORMAT_R8_UNORM, NONE, NONE, NONE, 1, 1,
		Map(4, 4, 4, 0), false },
	{ D3DFMT_L8, DXGI_FORMAT_R8_UNORM, DXGI_FORMAT_R8_UNORM, DXGI_FORMAT_R8_UNORM, NONE, NONE, NONE, 1, 1,
		Map(0, 0, 0, ONE), true },
	{ D3DFMT_A8L8, DXGI_FORMAT_R8G8_UNORM, DXGI_FORMAT_R8G8_UNORM, DXGI_FORMAT_R8G8_UNORM, NONE, NONE, NONE, 1, 2,
		Map(0, 0, 0, 1), false },
	{ D3DFMT_L16, DXGI_FORMAT_R16_UNORM, DXGI_FORMAT_R16_UNORM, DXGI_FORMAT_R16_UNORM, NONE, NONE, NONE, 1, 2,
		Map(0, 0, 0, ONE), true },
	{ D3DFMT_G16R16, DXGI_FORMAT_R16G16_UNORM, DXGI_FORMAT_R16G16_UNORM, DXGI_FORMAT_R16G16_UNORM,
		DXGI_FORMAT_R16G16_UNORM, DXGI_FORMAT_R16G16_UNORM, NONE, 1, 4, Map(0, 1, ONE, ONE), true },
	{ D3DFMT_A2B10G10R10, DXGI_FORMAT_R10G10B10A2_UNORM, DXGI_FORMAT_R10G10B10A2_UNORM, DXGI_FORMAT_R10G10B10A2_UNORM,
		DXGI_FORMAT_R10G10B10A2_UNORM, DXGI_FORMAT_R10G10B10A2_UNORM, NONE, 1, 4, SWIZZLE, false },
	{ D3DFMT_V8U8, DXGI_FORMAT_R8G8_SNORM, DXGI_FORMAT_R8G8_SNORM, DXGI_FORMAT_R8G8_SNORM, NONE, NONE, NONE, 1, 2,
		Map(0, 1, ONE, ONE), true },
	{ D3DFMT_Q8W8V8U8, DXGI_FORMAT_R8G8B8A8_SNORM, DXGI_FORMAT_R8G8B8A8_SNORM, DXGI_FORMAT_R8G8B8A8_SNORM, NONE, NONE,
		NONE, 1, 4, SWIZZLE, false },
	{ D3DFMT_V16U16, DXGI_FORMAT_R16G16_SNORM, DXGI_FORMAT_R16G16_SNORM, DXGI_FORMAT_R16G16_SNORM, NONE, NONE, NONE, 1, 4,
		Map(0, 1, ONE, ONE), true },
	{ D3DFMT_A16B16G16R16, DXGI_FORMAT_R16G16B16A16_UNORM, DXGI_FORMAT_R16G16B16A16_UNORM, DXGI_FORMAT_R16G16B16A16_UNORM,
		DXGI_FORMAT_R16G16B16A16_UNORM, DXGI_FORMAT_R16G16B16A16_UNORM, NONE, 1, 8, SWIZZLE, false },
	{ D3DFMT_R16F, DXGI_FORMAT_R16_FLOAT, DXGI_FORMAT_R16_FLOAT, DXGI_FORMAT_R16_FLOAT, DXGI_FORMAT_R16_FLOAT,
		DXGI_FORMAT_R16_FLOAT, NONE, 1, 2, Map(0, ONE, ONE, ONE), true },
	{ D3DFMT_G16R16F, DXGI_FORMAT_R16G16_FLOAT, DXGI_FORMAT_R16G16_FLOAT, DXGI_FORMAT_R16G16_FLOAT,
		DXGI_FORMAT_R16G16_FLOAT, DXGI_FORMAT_R16G16_FLOAT, NONE, 1, 4, Map(0, 1, ONE, ONE), true },
	{ D3DFMT_A16B16G16R16F, DXGI_FORMAT_R16G16B16A16_FLOAT, DXGI_FORMAT_R16G16B16A16_FLOAT,
		DXGI_FORMAT_R16G16B16A16_FLOAT, DXGI_FORMAT_R16G16B16A16_FLOAT, DXGI_FORMAT_R16G16B16A16_FLOAT, NONE, 1, 8,
		SWIZZLE, false },
	{ D3DFMT_R32F, DXGI_FORMAT_R32_FLOAT, DXGI_FORMAT_R32_FLOAT, DXGI_FORMAT_R32_FLOAT, DXGI_FORMAT_R32_FLOAT,
		DXGI_FORMAT_R32_FLOAT, NONE, 1, 4, Map(0, ONE, ONE, ONE), true },
	{ D3DFMT_G32R32F, DXGI_FORMAT_R32G32_FLOAT, DXGI_FORMAT_R32G32_FLOAT, DXGI_FORMAT_R32G32_FLOAT,
		DXGI_FORMAT_R32G32_FLOAT, DXGI_FORMAT_R32G32_FLOAT, NONE, 1, 8, Map(0, 1, ONE, ONE), true },
	{ D3DFMT_A32B32G32R32F, DXGI_FORMAT_R32G32B32A32_FLOAT, DXGI_FORMAT_R32G32B32A32_FLOAT,
		DXGI_FORMAT_R32G32B32A32_FLOAT, DXGI_FORMAT_R32G32B32A32_FLOAT, DXGI_FORMAT_R32G32B32A32_FLOAT, NONE, 1, 16,
		SWIZZLE, false },
	{ D3DFMT_DXT1, DXGI_FORMAT_BC1_TYPELESS, DXGI_FORMAT_BC1_UNORM, DXGI_FORMAT_BC1_UNORM_SRGB, NONE, NONE, NONE, 4, 8,
		SWIZZLE, false },
	{ D3DFMT_DXT2, DXGI_FORMAT_BC2_TYPELESS, DXGI_FORMAT_BC2_UNORM, DXGI_FORMAT_BC2_UNORM_SRGB, NONE, NONE, NONE, 4, 16,
		SWIZZLE, false },
	{ D3DFMT_DXT3, DXGI_FORMAT_BC2_TYPELESS, DXGI_FORMAT_BC2_UNORM, DXGI_FORMAT_BC2_UNORM_SRGB, NONE, NONE, NONE, 4, 16,
		SWIZZLE, false },
	{ D3DFMT_DXT4, DXGI_FORMAT_BC3_TYPELESS, DXGI_FORMAT_BC3_UNORM, DXGI_FORMAT_BC3_UNORM_SRGB, NONE, NONE, NONE, 4, 16,
		SWIZZLE, false },
	{ D3DFMT_DXT5, DXGI_FORMAT_BC3_TYPELESS, DXGI_FORMAT_BC3_UNORM, DXGI_FORMAT_BC3_UNORM_SRGB, NONE, NONE, NONE, 4, 16,
		SWIZZLE, false },
	{ D3DFMT_D24S8, DXGI_FORMAT_R24G8_TYPELESS, DXGI_FORMAT_R24_UNORM_X8_TYPELESS, DXGI_FORMAT_R24_UNORM_X8_TYPELESS,
		NONE, NONE, DXGI_FORMAT_D24_UNORM_S8_UINT, 1, 4, Map(0, 0, 0, 0), false },
	{ D3DFMT_D24X8, DXGI_FORMAT_R24G8_TYPELESS, DXGI_FORMAT_R24_UNORM_X8_TYPELESS, DXGI_FORMAT_R24_UNORM_X8_TYPELESS,
		NONE, NONE, DXGI_FORMAT_D24_UNORM_S8_UINT, 1, 4, Map(0, 0, 0, 0), false },
	{ D3DFMT_D16, DXGI_FORMAT_R16_TYPELESS, DXGI_FORMAT_R16_UNORM, DXGI_FORMAT_R16_UNORM, NONE, NONE,
		DXGI_FORMAT_D16_UNORM, 1, 2, Map(0, 0, 0, 0), false },
	{ D3DFMT_D16_LOCKABLE, DXGI_FORMAT_R16_TYPELESS, DXGI_FORMAT_R16_UNORM, DXGI_FORMAT_R16_UNORM, NONE, NONE,
		DXGI_FORMAT_D16_UNORM, 1, 2, Map(0, 0, 0, 0), false },
	{ D3DFMT_D32F_LOCKABLE, DXGI_FORMAT_R32_TYPELESS, DXGI_FORMAT_R32_FLOAT, DXGI_FORMAT_R32_FLOAT, NONE, NONE,
		DXGI_FORMAT_D32_FLOAT, 1, 4, Map(0, 0, 0, 0), false },
	// Only in the memory of the processor (D3DX converts from it).
	{ D3DFMT_R8G8B8, NONE, NONE, NONE, NONE, NONE, NONE, 1, 3, SWIZZLE, true }
};
}

const NiDX12Format* NiDX12FindFormat(D3DFORMAT eFormat)
{
	for (const NiDX12Format& k : FORMATS)
		if (k.m_eD3D9 == eFormat)
			return &k;
	return nullptr;
}

// ------------------------------------------------------------------------------------------------ counted objects

template <class I> ULONG NiDX12Object<I>::AddRef()
{
	const LONG i = ++m_iRef;
	if (i == 1)
		m_pkDevice->AddRef();
	return ULONG(i);
}

template <class I> ULONG NiDX12Object<I>::Release()
{
	NiDX12Device* pkDevice = m_pkDevice;
	const LONG i = --m_iRef;
	if (i == 0)
	{
		if (m_iPrivate == 0)
			delete this;
		pkDevice->Release();
	}
	return ULONG(i);
}

template <class I> void NiDX12Object<I>::ReleasePrivate()
{
	if (--m_iPrivate == 0 && m_iRef == 0)
		delete this;
}

template <class I> HRESULT NiDX12Object<I>::GetDevice(IDirect3DDevice9** ppkDevice)
{
	*ppkDevice = m_pkDevice;
	m_pkDevice->AddRef();
	return D3D_OK;
}

template <class I> bool NiDX12Object<I>::Same(REFIID riid, void** ppv, REFIID kOwn, REFIID kBase)
{
	if (riid == kOwn || riid == kBase || riid == IID_IUnknown)
	{
		*ppv = static_cast<I*>(this);
		AddRef();
		return true;
	}
	*ppv = nullptr;
	return false;
}

template class NiDX12Object<IDirect3DVertexBuffer9>;
template class NiDX12Object<IDirect3DIndexBuffer9>;
template class NiDX12Object<IDirect3DTexture9>;
template class NiDX12Object<IDirect3DCubeTexture9>;
template class NiDX12Object<IDirect3DVertexDeclaration9>;
template class NiDX12Object<IDirect3DVertexShader9>;
template class NiDX12Object<IDirect3DPixelShader9>;
template class NiDX12Object<IDirect3DSwapChain9>;

// ---------------------------------------------------------------------------------------------- parts of big buffers

uint32_t NiDX12RegionHeap::ClassOf(uint32_t uiSize, uint32_t& uiClassSize)
{
	// Four classes for each power of two, from 256 bytes.
	uiSize = std::max(uiSize, 256u);
	uint32_t uiPower = 31;
	while (!(uiSize >> uiPower))
		--uiPower;
	const uint32_t uiStep = 1u << (uiPower - 2);
	const uint32_t uiQuarter = (uiSize - (1u << uiPower) + uiStep - 1) / uiStep;  // 0 to 4
	uiClassSize = (1u << uiPower) + uiQuarter * uiStep;
	return (uiPower - 8) * 4 + uiQuarter;
}

bool NiDX12RegionHeap::Allocate(uint32_t uiSize, NiDX12Region& kRegion)
{
	uint32_t uiClassSize;
	const uint32_t uiClass = ClassOf(uiSize, uiClassSize);
	std::lock_guard<std::mutex> kLock(m_kMutex);
	std::vector<NiDX12Region>& kFree = m_akFree[uiClass];
	if (kFree.empty())
	{
		const uint32_t uiCount = std::max(1u, std::min(uint32_t(1 << 20) / uiClassSize, 256u));
		D3D12_HEAP_PROPERTIES kHeap = {};
		kHeap.Type = m_eType;
		D3D12_RESOURCE_DESC kDesc = {};
		kDesc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
		kDesc.Width = uint64_t(uiClassSize) * uiCount;
		kDesc.Height = kDesc.DepthOrArraySize = kDesc.MipLevels = 1;
		kDesc.SampleDesc.Count = 1;
		kDesc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
		ID3D12Resource* pk = nullptr;
		const HRESULT hr = m_pkDevice->CreateCommittedResource(&kHeap, D3D12_HEAP_FLAG_NONE, &kDesc,
			m_eType == D3D12_HEAP_TYPE_UPLOAD ? D3D12_RESOURCE_STATE_GENERIC_READ : D3D12_RESOURCE_STATE_COMMON, nullptr,
			IID_PPV_ARGS(&pk));
		if (FAILED(hr))
		{
			NiDX12Log("buffer of %u bytes: %08lx", uiClassSize * uiCount, hr);
			return false;
		}
		m_kPages.push_back(pk);
		uint8_t* puc = nullptr;
		if (m_eType == D3D12_HEAP_TYPE_UPLOAD)
			pk->Map(0, nullptr, reinterpret_cast<void**>(&puc));
		for (uint32_t i = uiCount; i-- > 0;)
		{
			NiDX12Region k;
			k.m_pkBuffer = pk;
			k.m_uiOffset = uint64_t(i) * uiClassSize;
			k.m_uiAddress = pk->GetGPUVirtualAddress() + k.m_uiOffset;
			k.m_pucData = puc ? puc + k.m_uiOffset : nullptr;
			k.m_uiClass = uiClass;
			k.m_uiSize = uiClassSize;
			kFree.push_back(k);
		}
	}
	kRegion = kFree.back();
	kFree.pop_back();
	return true;
}

void NiDX12RegionHeap::Free(const NiDX12Region& kRegion)
{
	std::lock_guard<std::mutex> kLock(m_kMutex);
	m_akFree[kRegion.m_uiClass].push_back(kRegion);
}

void NiDX12RegionHeap::Shutdown()
{
	for (ID3D12Resource* pk : m_kPages)
		pk->Release();
	m_kPages.clear();
}

// ------------------------------------------------------------------------------------------------------------ buffers

NiDX12Buffer::NiDX12Buffer(NiDX12Device& kDevice, UINT uiLength, DWORD uiUsage, D3DPOOL ePool)
	: m_kDevice(kDevice), m_uiLength(uiLength), m_uiUsage(uiUsage), m_ePool(ePool),
	m_bDynamic((uiUsage & D3DUSAGE_DYNAMIC) != 0)
{
	if (!m_bDynamic)
		m_pucShadow.reset(new uint8_t[(uiLength + 15) & ~15u]());
}

NiDX12Buffer::~NiDX12Buffer()
{
	if (m_kRegion.m_pkBuffer)
		m_kDevice.Trash(m_kRegion, !m_bDynamic);
}

HRESULT NiDX12Buffer::Lock(UINT uiOffset, UINT uiSize, void** ppv, DWORD uiFlags)
{
	if (uiOffset >= m_uiLength)
		return D3DERR_INVALIDCALL;
	if (!uiSize)
		uiSize = m_uiLength - uiOffset;
	m_bReadOnly = (uiFlags & D3DLOCK_READONLY) != 0;
	if (!m_bDynamic)
	{
		if (!m_bReadOnly)
		{
			m_uiDirtyFrom = std::min(m_uiDirtyFrom, uiOffset);
			m_uiDirtyTo = std::max(m_uiDirtyTo, std::min(uiOffset + uiSize, m_uiLength));
		}
		*ppv = m_pucShadow.get() + uiOffset;
		return D3D_OK;
	}
	std::lock_guard<std::recursive_mutex> kLock(m_kDevice.Mutex());
	const bool bBusy = m_kRegion.m_pkBuffer && m_uiLastUse && m_uiLastUse > m_kDevice.Completed();
	if (!m_kRegion.m_pkBuffer || (bBusy && !(uiFlags & (D3DLOCK_NOOVERWRITE | D3DLOCK_READONLY))))
	{
		// The card still reads the old content: the new one goes elsewhere.
		NiDX12Region kNew;
		if (!m_kDevice.m_kUploadRegions.Allocate(m_uiLength, kNew))
			return E_OUTOFMEMORY;
		if (m_kRegion.m_pkBuffer)
		{
			if (!(uiFlags & D3DLOCK_DISCARD))
				memcpy(kNew.m_pucData, m_kRegion.m_pucData, m_uiLength);
			m_kDevice.Trash(m_kRegion, false);
		}
		m_kRegion = kNew;
		m_uiLastUse = 0;
		++m_kDevice.m_uiEpoch;
	}
	*ppv = m_kRegion.m_pucData + uiOffset;
	return D3D_OK;
}

HRESULT NiDX12Buffer::Unlock()
{
	if (!m_bDynamic && !m_bReadOnly)
		++m_kDevice.m_uiEpoch;
	return D3D_OK;
}

D3D12_GPU_VIRTUAL_ADDRESS NiDX12Buffer::Use()
{
	if (m_bDynamic)
	{
		if (!m_kRegion.m_pkBuffer && !m_kDevice.m_kUploadRegions.Allocate(m_uiLength, m_kRegion))
			return 0;
	}
	else if (m_uiDirtyFrom < m_uiDirtyTo || !m_kRegion.m_pkBuffer)
	{
		if (!m_kRegion.m_pkBuffer || m_uiLastUse == m_kDevice.FrameNumber())
		{
			// Already drawn in this frame with the old content, that the first list would replace too early.
			NiDX12Region kNew;
			if (!m_kDevice.m_kCardRegions.Allocate(m_uiLength, kNew))
				return 0;
			if (m_kRegion.m_pkBuffer)
				m_kDevice.Trash(m_kRegion, true);
			m_kRegion = kNew;
			m_uiDirtyFrom = 0;
			m_uiDirtyTo = m_uiLength;
		}
		const uint32_t uiFrom = m_uiDirtyFrom & ~3u, uiTo = std::min((m_uiDirtyTo + 3) & ~3u, (m_uiLength + 3) & ~3u);
		ID3D12Resource* pkFrom;
		uint64_t uiAt;
		D3D12_GPU_VIRTUAL_ADDRESS uiAddress;
		uint8_t* puc = m_kDevice.UploadMemory(uiTo - uiFrom, 16, pkFrom, uiAt, uiAddress);
		if (!puc)
			return 0;
		memcpy(puc, m_pucShadow.get() + uiFrom, uiTo - uiFrom);
		m_kDevice.FirstList()->CopyBufferRegion(m_kRegion.m_pkBuffer, m_kRegion.m_uiOffset + uiFrom, pkFrom, uiAt,
			uiTo - uiFrom);
		m_uiDirtyFrom = UINT32_MAX;
		m_uiDirtyTo = 0;
	}
	m_uiLastUse = m_kDevice.FrameNumber();
	return m_kRegion.m_uiAddress;
}

NiDX12VertexBuffer::NiDX12VertexBuffer(NiDX12Device* pkDevice, UINT uiLength, DWORD uiUsage, DWORD uiFVF, D3DPOOL ePool)
	: NiDX12Object(pkDevice), m_kBuffer(*pkDevice, uiLength, uiUsage, ePool), m_uiFVF(uiFVF) {}

HRESULT NiDX12VertexBuffer::QueryInterface(REFIID riid, void** ppv)
{
	return Same(riid, ppv, IID_IDirect3DVertexBuffer9, IID_IDirect3DResource9) ? S_OK : E_NOINTERFACE;
}

HRESULT NiDX12VertexBuffer::GetDesc(D3DVERTEXBUFFER_DESC* pk)
{
	pk->Format = D3DFMT_VERTEXDATA;
	pk->Type = D3DRTYPE_VERTEXBUFFER;
	pk->Usage = m_kBuffer.m_uiUsage;
	pk->Pool = m_kBuffer.m_ePool;
	pk->Size = m_kBuffer.m_uiLength;
	pk->FVF = m_uiFVF;
	return D3D_OK;
}

NiDX12IndexBuffer::NiDX12IndexBuffer(NiDX12Device* pkDevice, UINT uiLength, DWORD uiUsage, D3DFORMAT eFormat, D3DPOOL ePool)
	: NiDX12Object(pkDevice), m_kBuffer(*pkDevice, uiLength, uiUsage, ePool), m_eFormat(eFormat) {}

HRESULT NiDX12IndexBuffer::QueryInterface(REFIID riid, void** ppv)
{
	return Same(riid, ppv, IID_IDirect3DIndexBuffer9, IID_IDirect3DResource9) ? S_OK : E_NOINTERFACE;
}

HRESULT NiDX12IndexBuffer::GetDesc(D3DINDEXBUFFER_DESC* pk)
{
	pk->Format = m_eFormat;
	pk->Type = D3DRTYPE_INDEXBUFFER;
	pk->Usage = m_kBuffer.m_uiUsage;
	pk->Pool = m_kBuffer.m_ePool;
	pk->Size = m_kBuffer.m_uiLength;
	return D3D_OK;
}

// ------------------------------------------------------------------------------------------------------------- images

NiDX12Image::NiDX12Image(NiDX12Device& kDevice, UINT uiWidth, UINT uiHeight, UINT uiLevels, UINT uiFaces, DWORD uiUsage,
	D3DFORMAT eFormat, D3DPOOL ePool)
	: m_kDevice(kDevice), m_pkFormat(NiDX12FindFormat(eFormat)), m_uiWidth(uiWidth), m_uiHeight(uiHeight),
	m_uiLevels(uiLevels), m_uiFaces(uiFaces), m_uiUsage(uiUsage), m_ePool(ePool)
{
	m_kShadow.resize(size_t(uiLevels) * uiFaces);
	m_kDirty.resize(size_t(uiLevels) * uiFaces);
	m_kSent.resize(size_t(uiLevels) * uiFaces);
	m_kTargets.assign(size_t(uiLevels) * uiFaces * 2, UINT32_MAX);
}

NiDX12Image::~NiDX12Image()
{
	if (m_bPending)
		m_kDevice.ForgetPending(this);
	m_kDevice.Trash(m_pkResource);
	for (uint32_t ui : m_auiView)
		if (ui != UINT32_MAX)
			m_kDevice.TrashView(ui);
	for (uint32_t ui : m_kTargets)
		if (ui != UINT32_MAX)
			m_kDevice.TrashTarget(ui);
	if (m_uiDepthView != UINT32_MAX)
		m_kDevice.TrashDepth(m_uiDepthView);
}

uint8_t* NiDX12Image::Shadow(UINT uiSub)
{
	if (!m_kShadow[uiSub])
	{
		const UINT l = uiSub % m_uiLevels;
		m_kShadow[uiSub].reset(new uint8_t[size_t(Pitch(l)) * Rows(l)]());
	}
	return m_kShadow[uiSub].get();
}

HRESULT NiDX12Image::Lock(UINT f, UINT l, D3DLOCKED_RECT* pkLock, const RECT* pkRect, DWORD uiFlags)
{
	if (l >= m_uiLevels || f >= m_uiFaces)
		return D3DERR_INVALIDCALL;
	const UINT s = Sub(f, l);
	std::lock_guard<std::recursive_mutex> kLock(m_kDevice.Mutex());
	++m_iLocks;
	const bool bGone = !m_kShadow[s] && m_kSent[s] && !(uiFlags & D3DLOCK_DISCARD);
	if ((IsTarget() || IsDepth() || bGone) && m_pkResource)
	{
		// The picture comes back from the card.
		D3D12_RESOURCE_DESC kDesc = m_pkResource->GetDesc();
		D3D12_PLACED_SUBRESOURCE_FOOTPRINT kFoot;
		uint64_t uiSize;
		m_kDevice.D3D()->GetCopyableFootprints(&kDesc, s, 1, 0, &kFoot, nullptr, nullptr, &uiSize);
		D3D12_HEAP_PROPERTIES kHeap = {};
		kHeap.Type = D3D12_HEAP_TYPE_READBACK;
		D3D12_RESOURCE_DESC kBuffer = {};
		kBuffer.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
		kBuffer.Width = uiSize;
		kBuffer.Height = kBuffer.DepthOrArraySize = kBuffer.MipLevels = 1;
		kBuffer.SampleDesc.Count = 1;
		kBuffer.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
		ID3D12Resource* pk = nullptr;
		if (FAILED(m_kDevice.D3D()->CreateCommittedResource(&kHeap, D3D12_HEAP_FLAG_NONE, &kBuffer,
			D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&pk))))
		{
			--m_iLocks;
			return E_OUTOFMEMORY;
		}
		const D3D12_RESOURCE_STATES eBefore = m_eState;
		m_kDevice.List();
		Barrier(D3D12_RESOURCE_STATE_COPY_SOURCE);
		D3D12_TEXTURE_COPY_LOCATION kTo = {}, kFrom = {};
		kTo.pResource = pk;
		kTo.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
		kTo.PlacedFootprint = kFoot;
		kFrom.pResource = m_pkResource;
		kFrom.SubresourceIndex = s;
		m_kDevice.List()->CopyTextureRegion(&kTo, 0, 0, 0, &kFrom, nullptr);
		Barrier(eBefore);
		m_kDevice.Submit();
		m_kDevice.WaitIdle();
		uint8_t* puc = nullptr;
		pk->Map(0, nullptr, reinterpret_cast<void**>(&puc));
		for (UINT y = 0; puc && y < Rows(l); ++y)
			memcpy(Shadow(s) + size_t(y) * Pitch(l), puc + size_t(y) * kFoot.Footprint.RowPitch, Pitch(l));
		pk->Unmap(0, nullptr);
		pk->Release();
	}
	uint8_t* puc = Shadow(s);
	pkLock->Pitch = INT(Pitch(l));
	if (pkRect)
		puc += size_t(UINT(pkRect->top) / m_pkFormat->m_ucBlock) * Pitch(l) +
			size_t(UINT(pkRect->left) / m_pkFormat->m_ucBlock) * m_pkFormat->m_ucBytes;
	pkLock->pBits = puc;
	if (!(uiFlags & D3DLOCK_READONLY))
		m_kDirty[s] = 1;
	return D3D_OK;
}

HRESULT NiDX12Image::Unlock(UINT f, UINT l)
{
	if (l >= m_uiLevels || f >= m_uiFaces)
		return D3DERR_INVALIDCALL;
	std::lock_guard<std::recursive_mutex> kLock(m_kDevice.Mutex());
	if (m_iLocks > 0)
		--m_iLocks;
	if (m_kDirty[Sub(f, l)] && m_ePool != D3DPOOL_SYSTEMMEM && m_ePool != D3DPOOL_SCRATCH)
	{
		m_bDirty = true;
		++m_kDevice.m_uiEpoch;
		if (m_ePool == D3DPOOL_MANAGED)
			m_kDevice.AddPending(this, size_t(Pitch(l)) * Rows(l));
	}
	return D3D_OK;
}

bool NiDX12Image::Create()
{
	if (m_pkResource)
		return true;
	if (m_pkFormat->m_eResource == DXGI_FORMAT_UNKNOWN)
		return false;
	D3D12_HEAP_PROPERTIES kHeap = {};
	kHeap.Type = D3D12_HEAP_TYPE_DEFAULT;
	D3D12_RESOURCE_DESC kDesc = {};
	kDesc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
	kDesc.Width = m_uiWidth;
	kDesc.Height = m_uiHeight;
	kDesc.DepthOrArraySize = UINT16(m_uiFaces);
	kDesc.MipLevels = UINT16(m_uiLevels);
	kDesc.Format = m_pkFormat->m_eResource;
	kDesc.SampleDesc.Count = 1;
	D3D12_CLEAR_VALUE kClear = {};
	const D3D12_CLEAR_VALUE* pkClear = nullptr;
	if (IsDepth())
	{
		kDesc.Flags = D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL;
		kClear.Format = m_pkFormat->m_eDepth;
		kClear.DepthStencil.Depth = 1.0f;
		pkClear = &kClear;
	}
	else if (IsTarget())
	{
		kDesc.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
		kClear.Format = m_pkFormat->m_eTarget;
		kClear.Color[3] = 1.0f;
		pkClear = &kClear;
	}
	m_eState = D3D12_RESOURCE_STATE_COMMON;
	const HRESULT hr = m_kDevice.D3D()->CreateCommittedResource(&kHeap, D3D12_HEAP_FLAG_NONE, &kDesc, m_eState, pkClear,
		IID_PPV_ARGS(&m_pkResource));
	if (FAILED(hr))
	{
		NiDX12Log("texture %ux%u format %u: %08lx", m_uiWidth, m_uiHeight, unsigned(m_pkFormat->m_eD3D9), hr);
		return false;
	}
	return true;
}

void NiDX12Image::Upload()
{
	if (!Create())
		return;
	if (!m_bDirty)
		return;
	m_bDirty = false;
	// Before the drawing of the frame, unless something of the frame has already read or drawn it.
	const bool bFirst = m_uiLastUse != m_kDevice.FrameNumber();
	ID3D12GraphicsCommandList* pkList = bFirst ? m_kDevice.FirstList() : m_kDevice.List();
	if (bFirst)
	{
		if (m_uiInitFrame != m_kDevice.FrameNumber())
		{
			m_uiInitFrame = m_kDevice.FrameNumber();
			D3D12_RESOURCE_BARRIER k = {};
			k.Transition.pResource = m_pkResource;
			k.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
			if (m_eState != D3D12_RESOURCE_STATE_COPY_DEST)
			{
				k.Transition.StateBefore = m_eState;
				k.Transition.StateAfter = D3D12_RESOURCE_STATE_COPY_DEST;
				pkList->ResourceBarrier(1, &k);
			}
			k.Transition.StateBefore = D3D12_RESOURCE_STATE_COPY_DEST;
			k.Transition.StateAfter = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE | D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;
			m_kDevice.AddFirstBarrier(k);
			m_eState = k.Transition.StateAfter;
		}
	}
	else
		Barrier(D3D12_RESOURCE_STATE_COPY_DEST);
	for (UINT s = 0; s < m_kDirty.size(); ++s)
	{
		if (!m_kDirty[s])
			continue;
		m_kDirty[s] = 0;
		const UINT l = s % m_uiLevels, uiPitch = Pitch(l), uiRows = Rows(l);
		const UINT uiRow = (uiPitch + D3D12_TEXTURE_DATA_PITCH_ALIGNMENT - 1) & ~(D3D12_TEXTURE_DATA_PITCH_ALIGNMENT - 1);
		ID3D12Resource* pkFrom;
		uint64_t uiAt;
		D3D12_GPU_VIRTUAL_ADDRESS uiAddress;
		uint8_t* puc = m_kDevice.UploadMemory(uiRow * uiRows, D3D12_TEXTURE_DATA_PLACEMENT_ALIGNMENT, pkFrom, uiAt, uiAddress);
		if (!puc)
			continue;
		const uint8_t* pucFrom = Shadow(s);
		for (UINT y = 0; y < uiRows; ++y)
			memcpy(puc + size_t(y) * uiRow, pucFrom + size_t(y) * uiPitch, uiPitch);
		m_kSent[s] = 1;
		// The memory is given back: a client of 32 bits has little, and the card has the picture.
		if (m_ePool == D3DPOOL_MANAGED && !m_iLocks)
			m_kShadow[s].reset();
		D3D12_TEXTURE_COPY_LOCATION kTo = {}, kFrom = {};
		kTo.pResource = m_pkResource;
		kTo.SubresourceIndex = s;
		kFrom.pResource = pkFrom;
		kFrom.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
		kFrom.PlacedFootprint.Offset = uiAt;
		D3D12_SUBRESOURCE_FOOTPRINT& kFoot = kFrom.PlacedFootprint.Footprint;
		kFoot.Format = m_pkFormat->m_eView;
		const UINT b = m_pkFormat->m_ucBlock;
		kFoot.Width = (LevelWidth(l) + b - 1) / b * b;
		kFoot.Height = (LevelHeight(l) + b - 1) / b * b;
		kFoot.Depth = 1;
		kFoot.RowPitch = uiRow;
		pkList->CopyTextureRegion(&kTo, 0, 0, 0, &kFrom, nullptr);
	}
	if (!bFirst)
		Barrier(D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE | D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
}

void NiDX12Image::Barrier(D3D12_RESOURCE_STATES eState)
{
	if (m_eState == eState || !m_pkResource)
		return;
	D3D12_RESOURCE_BARRIER k = {};
	k.Transition.pResource = m_pkResource;
	k.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
	k.Transition.StateBefore = m_eState;
	k.Transition.StateAfter = eState;
	m_kDevice.List()->ResourceBarrier(1, &k);
	m_eState = eState;
	m_uiLastUse = m_kDevice.FrameNumber();
}

uint32_t NiDX12Image::View(bool bSRGB)
{
	uint32_t& ui = m_auiView[bSRGB];
	if (ui == UINT32_MAX)
	{
		ui = m_kDevice.NewView();
		D3D12_SHADER_RESOURCE_VIEW_DESC k = {};
		k.Format = bSRGB ? m_pkFormat->m_eViewSRGB : m_pkFormat->m_eView;
		k.Shader4ComponentMapping = m_pkFormat->m_uiSwizzle;
		if (m_uiFaces == 6)
		{
			k.ViewDimension = D3D12_SRV_DIMENSION_TEXTURECUBE;
			k.TextureCube.MipLevels = m_uiLevels;
		}
		else
		{
			k.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
			k.Texture2D.MipLevels = m_uiLevels;
		}
		m_kDevice.D3D()->CreateShaderResourceView(m_pkResource, &k, m_kDevice.ViewHandle(ui));
	}
	return ui;
}

D3D12_CPU_DESCRIPTOR_HANDLE NiDX12Image::Target(UINT f, UINT l, bool bSRGB)
{
	uint32_t& ui = m_kTargets[Sub(f, l) * 2 + bSRGB];
	if (ui == UINT32_MAX)
	{
		ui = m_kDevice.NewTarget();
		D3D12_RENDER_TARGET_VIEW_DESC k = {};
		k.Format = bSRGB ? m_pkFormat->m_eTargetSRGB : m_pkFormat->m_eTarget;
		k.ViewDimension = D3D12_RTV_DIMENSION_TEXTURE2DARRAY;
		k.Texture2DArray.MipSlice = l;
		k.Texture2DArray.FirstArraySlice = f;
		k.Texture2DArray.ArraySize = 1;
		m_kDevice.D3D()->CreateRenderTargetView(m_pkResource, &k, m_kDevice.TargetHandle(ui));
	}
	return m_kDevice.TargetHandle(ui);
}

D3D12_CPU_DESCRIPTOR_HANDLE NiDX12Image::Depth()
{
	if (m_uiDepthView == UINT32_MAX)
	{
		m_uiDepthView = m_kDevice.NewDepth();
		D3D12_DEPTH_STENCIL_VIEW_DESC k = {};
		k.Format = m_pkFormat->m_eDepth;
		k.ViewDimension = D3D12_DSV_DIMENSION_TEXTURE2D;
		m_kDevice.D3D()->CreateDepthStencilView(m_pkResource, &k, m_kDevice.DepthHandle(m_uiDepthView));
	}
	return m_kDevice.DepthHandle(m_uiDepthView);
}

// ------------------------------------------------------------------------------------------ surfaces and textures

NiDX12Surface::NiDX12Surface(NiDX12Device* pkDevice, NiDX12Image* pkImage, UINT uiFace, UINT uiLevel, IUnknown* pkContainer)
	: m_pkDevice(pkDevice), m_pkImage(pkImage), m_uiFace(uiFace), m_uiLevel(uiLevel), m_pkContainer(pkContainer) {}

NiDX12Surface::~NiDX12Surface()
{
	if (!m_pkContainer)
		delete m_pkImage;
}

HRESULT NiDX12Surface::QueryInterface(REFIID riid, void** ppv)
{
	if (riid == IID_IDirect3DSurface9 || riid == IID_IDirect3DResource9 || riid == IID_IUnknown)
	{
		*ppv = static_cast<IDirect3DSurface9*>(this);
		AddRef();
		return S_OK;
	}
	*ppv = nullptr;
	return E_NOINTERFACE;
}

ULONG NiDX12Surface::AddRef()
{
	if (m_pkContainer)
		return m_pkContainer->AddRef();
	const LONG i = ++m_iRef;
	if (i == 1)
		m_pkDevice->AddRef();
	return ULONG(i);
}

ULONG NiDX12Surface::Release()
{
	if (m_pkContainer)
		return m_pkContainer->Release();
	NiDX12Device* pkDevice = m_pkDevice;
	const LONG i = --m_iRef;
	if (i == 0)
	{
		if (m_iPrivate == 0)
			delete this;
		pkDevice->Release();
	}
	return ULONG(i);
}

void NiDX12Surface::AddPrivate()
{
	if (!m_pkContainer)
	{
		++m_iPrivate;
		return;
	}
	if (m_pkImage->m_uiFaces == 6)
		static_cast<NiDX12TextureOf<IDirect3DCubeTexture9>*>(static_cast<IDirect3DCubeTexture9*>(m_pkContainer))->AddPrivate();
	else
		static_cast<NiDX12TextureOf<IDirect3DTexture9>*>(static_cast<IDirect3DTexture9*>(m_pkContainer))->AddPrivate();
}

void NiDX12Surface::ReleasePrivate()
{
	if (!m_pkContainer)
	{
		if (--m_iPrivate == 0 && m_iRef == 0)
			delete this;
		return;
	}
	if (m_pkImage->m_uiFaces == 6)
		static_cast<NiDX12TextureOf<IDirect3DCubeTexture9>*>(static_cast<IDirect3DCubeTexture9*>(m_pkContainer))->ReleasePrivate();
	else
		static_cast<NiDX12TextureOf<IDirect3DTexture9>*>(static_cast<IDirect3DTexture9*>(m_pkContainer))->ReleasePrivate();
}

HRESULT NiDX12Surface::GetDevice(IDirect3DDevice9** ppkDevice)
{
	*ppkDevice = m_pkDevice;
	m_pkDevice->AddRef();
	return D3D_OK;
}

HRESULT NiDX12Surface::GetContainer(REFIID riid, void** ppv)
{
	return m_pkContainer ? m_pkContainer->QueryInterface(riid, ppv) : m_pkDevice->QueryInterface(riid, ppv);
}

HRESULT NiDX12Surface::GetDesc(D3DSURFACE_DESC* pk)
{
	pk->Format = m_pkImage->m_pkFormat->m_eD3D9;
	pk->Type = D3DRTYPE_SURFACE;
	pk->Usage = m_pkImage->m_uiUsage;
	pk->Pool = m_pkImage->m_ePool;
	pk->MultiSampleType = D3DMULTISAMPLE_NONE;
	pk->MultiSampleQuality = 0;
	pk->Width = Width();
	pk->Height = Height();
	return D3D_OK;
}

template <class I>
NiDX12TextureOf<I>::NiDX12TextureOf(NiDX12Device* pkDevice, UINT uiWidth, UINT uiHeight, UINT uiLevels, DWORD uiUsage,
	D3DFORMAT eFormat, D3DPOOL ePool)
	: NiDX12Object<I>(pkDevice), NiDX12Texture(*pkDevice, uiWidth, uiHeight, uiLevels, CUBE ? 6 : 1, uiUsage, eFormat, ePool)
{
	for (UINT f = 0; f < m_kImage.m_uiFaces; ++f)
		for (UINT l = 0; l < uiLevels; ++l)
			m_kSurfaces.emplace_back(new NiDX12Surface(pkDevice, &m_kImage, f, l, static_cast<I*>(this)));
}

template <class I> HRESULT NiDX12TextureOf<I>::QueryInterface(REFIID riid, void** ppv)
{
	const IID& kOwn = CUBE ? IID_IDirect3DCubeTexture9 : IID_IDirect3DTexture9;
	if (riid == IID_IDirect3DResource9)
		return this->Same(kOwn, ppv, kOwn, kOwn) ? S_OK : E_NOINTERFACE;
	return this->Same(riid, ppv, kOwn, IID_IDirect3DBaseTexture9) ? S_OK : E_NOINTERFACE;
}

template <class I> HRESULT NiDX12TextureOf<I>::Surface(UINT f, UINT l, IDirect3DSurface9** ppk)
{
	*ppk = nullptr;
	if (f >= m_kImage.m_uiFaces || l >= m_kImage.m_uiLevels)
		return D3DERR_INVALIDCALL;
	*ppk = m_kSurfaces[m_kImage.Sub(f, l)].get();
	(*ppk)->AddRef();
	return D3D_OK;
}

template class NiDX12TextureOf<IDirect3DTexture9>;
template class NiDX12TextureOf<IDirect3DCubeTexture9>;

// ------------------------------------------------------------------------------------- declarations and shaders

namespace
{
// The same number for the same content: the renderer makes a declaration for each mesh, and a pipeline for each of them
// would be thousands.
uint32_t IdOf(const void* pvData, size_t uiSize)
{
	static std::mutex s_kMutex;
	static std::unordered_map<uint64_t, uint32_t> s_kIds;
	std::lock_guard<std::mutex> kLock(s_kMutex);
	return s_kIds.emplace(NiDX12Hash(pvData, uiSize), uint32_t(s_kIds.size() + 1)).first->second;
}
}

NiDX12Declaration::NiDX12Declaration(NiDX12Device* pkDevice, const D3DVERTEXELEMENT9* pk)
	: NiDX12Object(pkDevice)
{
	for (; pk->Stream != 0xFF; ++pk)
		m_kElements.push_back(*pk);
	m_uiId = IdOf(m_kElements.data(), m_kElements.size() * sizeof(D3DVERTEXELEMENT9));
}

HRESULT NiDX12Declaration::QueryInterface(REFIID riid, void** ppv)
{
	return Same(riid, ppv, IID_IDirect3DVertexDeclaration9, IID_IUnknown) ? S_OK : E_NOINTERFACE;
}

HRESULT NiDX12Declaration::GetDeclaration(D3DVERTEXELEMENT9* pk, UINT* puiCount)
{
	if (pk)
	{
		const D3DVERTEXELEMENT9 kEnd = D3DDECL_END();
		std::copy(m_kElements.begin(), m_kElements.end(), pk);
		pk[m_kElements.size()] = kEnd;
	}
	*puiCount = UINT(m_kElements.size() + 1);
	return D3D_OK;
}

const D3DVERTEXELEMENT9* NiDX12Declaration::Find(uint32_t uiUsage, uint32_t uiIndex) const
{
	for (const D3DVERTEXELEMENT9& k : m_kElements)
		if (k.Usage == uiUsage && k.UsageIndex == uiIndex)
			return &k;
	return nullptr;
}

template <class I> NiDX12ShaderOf<I>::NiDX12ShaderOf(NiDX12Device* pkDevice, const DWORD* puiCode)
	: NiDX12Object<I>(pkDevice)
{
	const uint32_t* p = reinterpret_cast<const uint32_t*>(puiCode);
	m_kTokens.assign(p, p + NiDX12ShaderSize(p));
	m_uiId = IdOf(m_kTokens.data(), m_kTokens.size() * 4);
	if (!NiDX12ParseShader(m_kTokens.data(), m_kInfo))
		NiDX12Log("shader %u, model %u.%u: %s", m_uiId, m_kInfo.m_uiMajor, m_kInfo.m_uiMinor, m_kInfo.m_kError.c_str());
}

template <class I> HRESULT NiDX12ShaderOf<I>::QueryInterface(REFIID riid, void** ppv)
{
	return this->Same(riid, ppv, __uuidof(I), IID_IUnknown) ? S_OK : E_NOINTERFACE;
}

template <class I> HRESULT NiDX12ShaderOf<I>::GetFunction(void* pvData, UINT* puiSize)
{
	const UINT ui = UINT(m_kTokens.size() * 4);
	if (pvData && *puiSize >= ui)
		memcpy(pvData, m_kTokens.data(), ui);
	*puiSize = ui;
	return D3D_OK;
}

template class NiDX12ShaderOf<IDirect3DVertexShader9>;
template class NiDX12ShaderOf<IDirect3DPixelShader9>;

// ----------------------------------------------------------------------------------------------------- the windows

NiDX12SwapChain::NiDX12SwapChain(NiDX12Device* pkDevice, const D3DPRESENT_PARAMETERS& kParams)
	: NiDX12Object(pkDevice), m_kParams(kParams) {}

NiDX12SwapChain::~NiDX12SwapChain()
{
	ReleaseImages();
	if (m_pkBack)
		m_pkBack->ReleasePrivate();
	NiDX12Release(m_pkSwap);
}

void NiDX12SwapChain::ReleaseImages()
{
	for (ID3D12Resource*& pk : m_apkImages)
		NiDX12Release(pk);
}

bool NiDX12SwapChain::Create()
{
	RECT kRect = {};
	GetClientRect(m_kParams.hDeviceWindow, &kRect);
	if (!m_kParams.BackBufferWidth)
		m_kParams.BackBufferWidth = UINT(std::max<LONG>(kRect.right, 1));
	if (!m_kParams.BackBufferHeight)
		m_kParams.BackBufferHeight = UINT(std::max<LONG>(kRect.bottom, 1));
	if (m_kParams.BackBufferFormat == D3DFMT_UNKNOWN)
		m_kParams.BackBufferFormat = D3DFMT_X8R8G8B8;
	const NiDX12Format* pkFormat = NiDX12FindFormat(m_kParams.BackBufferFormat);
	if (!pkFormat || pkFormat->m_eTarget == DXGI_FORMAT_UNKNOWN)
	{
		NiDX12Log("back buffer format %u", unsigned(m_kParams.BackBufferFormat));
		return false;
	}
	NiDX12Image* pkImage = new NiDX12Image(*m_pkDevice, m_kParams.BackBufferWidth, m_kParams.BackBufferHeight, 1, 1,
		D3DUSAGE_RENDERTARGET, m_kParams.BackBufferFormat, D3DPOOL_DEFAULT);
	m_pkBack = new NiDX12Surface(m_pkDevice, pkImage, 0, 0, nullptr);
	m_pkBack->AddPrivate();
	if (!pkImage->Create())
		return false;

	DXGI_SWAP_CHAIN_DESC1 kDesc = {};
	kDesc.Width = m_kParams.BackBufferWidth;
	kDesc.Height = m_kParams.BackBufferHeight;
	kDesc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
	kDesc.SampleDesc.Count = 1;
	kDesc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
	kDesc.BufferCount = 3;
	kDesc.Scaling = DXGI_SCALING_STRETCH;
	kDesc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
	kDesc.AlphaMode = DXGI_ALPHA_MODE_IGNORE;
	kDesc.Flags = m_uiFlags = m_pkDevice->m_bTearing ? DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING : 0;
	HRESULT hr;
	if (m_pkSwap)
		hr = m_pkSwap->ResizeBuffers(3, kDesc.Width, kDesc.Height, kDesc.Format, m_uiFlags);
	else
	{
		IDXGISwapChain1* pk = nullptr;
		hr = m_pkDevice->Factory()->CreateSwapChainForHwnd(m_pkDevice->Queue(), m_kParams.hDeviceWindow, &kDesc, nullptr,
			nullptr, &pk);
		if (SUCCEEDED(hr))
		{
			hr = pk->QueryInterface(IID_PPV_ARGS(&m_pkSwap));
			pk->Release();
			m_pkDevice->Factory()->MakeWindowAssociation(m_kParams.hDeviceWindow, DXGI_MWA_NO_ALT_ENTER | DXGI_MWA_NO_WINDOW_CHANGES);
		}
	}
	for (UINT i = 0; SUCCEEDED(hr) && i < 3; ++i)
		hr = m_pkSwap->GetBuffer(i, IID_PPV_ARGS(&m_apkImages[i]));
	if (FAILED(hr))
		NiDX12Log("swap chain %ux%u: %08lx", kDesc.Width, kDesc.Height, hr);
	return SUCCEEDED(hr);
}

bool NiDX12SwapChain::Reset(const D3DPRESENT_PARAMETERS& kParams)
{
	const HWND hOld = m_kParams.hDeviceWindow;
	m_pkDevice->Submit();
	m_pkDevice->WaitIdle();
	ReleaseImages();
	if (m_pkBack)
	{
		m_pkBack->ReleasePrivate();
		m_pkBack = nullptr;
	}
	m_kParams = kParams;
	if (!m_kParams.hDeviceWindow)
		m_kParams.hDeviceWindow = hOld;
	if (m_kParams.hDeviceWindow != hOld)
		NiDX12Release(m_pkSwap);
	return Create();
}

HRESULT NiDX12SwapChain::QueryInterface(REFIID riid, void** ppv)
{
	return Same(riid, ppv, IID_IDirect3DSwapChain9, IID_IUnknown) ? S_OK : E_NOINTERFACE;
}

HRESULT NiDX12SwapChain::GetBackBuffer(UINT, D3DBACKBUFFER_TYPE, IDirect3DSurface9** ppk)
{
	*ppk = m_pkBack;
	m_pkBack->AddRef();
	return D3D_OK;
}

HRESULT NiDX12SwapChain::GetDisplayMode(D3DDISPLAYMODE* pkMode)
{
	return m_pkDevice->GetDisplayMode(0, pkMode);
}

namespace
{
// For the comparisons: NIDX12_TOON=0.4 sets the soft shadows, NIDX12_RIM=0.35 the edges, NIDX12_OUTLINE=1.5 the outlines, off while
// NIDX12_SHOT.nooutline exists, NIDX12_CAST=0.5 the cast shadows, off with NIDX12_SHOT.nocast, of the quality
// 1 or 3 while the file NIDX12_SHOT.q1 or .q3 exists, NIDX12_AO=0.5 the ambient
// occlusion, off while NIDX12_SHOT.noao exists, NIDX12_BLOOM=0.5 the glow,
// off with NIDX12_SHOT.nobloom, NIDX12_WATER=1 the finer water, off with NIDX12_SHOT.nowater,
// NIDX12_EDGES=1 the smooth edges, off with NIDX12_SHOT.noedges,
// NIDX12_SCENERY=0.5 the shadows of the scenery, off with NIDX12_SHOT.noscenery,
// NIDX12_RAYS=0.5 the rays of the sun, off with NIDX12_SHOT.norays,
// NIDX12_WIND=1 the wind in the plants, off with NIDX12_SHOT.nowind,
// NIDX12_HAIR=1 the hair and the faces, off with NIDX12_SHOT.nohair, and all are off while the file NIDX12_SHOT.off exists.
void StyleForTests(NiDX12Device& kDevice)
{
	static const float s_fToon = [] { char ac[32]; return GetEnvironmentVariableA("NIDX12_TOON", ac, 32) ? float(atof(ac)) : -1.0f; }();
	static const float s_fRim = [] { char ac[32]; return GetEnvironmentVariableA("NIDX12_RIM", ac, 32) ? float(atof(ac)) : 0.0f; }();
	static const float s_fOutline = [] { char ac[32]; return GetEnvironmentVariableA("NIDX12_OUTLINE", ac, 32) ? float(atof(ac)) : 0.0f; }();
	static const float s_fCast = [] { char ac[32]; return GetEnvironmentVariableA("NIDX12_CAST", ac, 32) ? float(atof(ac)) : 0.0f; }();
	static const float s_fOcclusion = [] { char ac[32]; return GetEnvironmentVariableA("NIDX12_AO", ac, 32) ? float(atof(ac)) : 0.0f; }();
	static const float s_fBloom = [] { char ac[32]; return GetEnvironmentVariableA("NIDX12_BLOOM", ac, 32) ? float(atof(ac)) : 0.0f; }();
	static const float s_fWater = [] { char ac[32]; return GetEnvironmentVariableA("NIDX12_WATER", ac, 32) ? float(atof(ac)) : 0.0f; }();
	static const float s_fEdges = [] { char ac[32]; return GetEnvironmentVariableA("NIDX12_EDGES", ac, 32) ? float(atof(ac)) : 0.0f; }();
	static const float s_fScenery = [] { char ac[32]; return GetEnvironmentVariableA("NIDX12_SCENERY", ac, 32) ? float(atof(ac)) : 0.0f; }();
	static const float s_fRays = [] { char ac[32]; return GetEnvironmentVariableA("NIDX12_RAYS", ac, 32) ? float(atof(ac)) : 0.0f; }();
	static const float s_fWind = [] { char ac[32]; return GetEnvironmentVariableA("NIDX12_WIND", ac, 32) ? float(atof(ac)) : 0.0f; }();
	static const float s_fHair = [] { char ac[32]; return GetEnvironmentVariableA("NIDX12_HAIR", ac, 32) ? float(atof(ac)) : 0.0f; }();
	if (s_fToon < 0.0f)
		return;
	char ac[MAX_PATH];
	const DWORD n = GetEnvironmentVariableA("NIDX12_SHOT", ac, MAX_PATH - 4);
	auto Asked = [&](const char* pcEnd) { return n && GetFileAttributesA((std::string(ac) + pcEnd).c_str()) != INVALID_FILE_ATTRIBUTES; };
	const bool bOff = Asked(".off");
	NiDX12Style k;
	k.m_fShadow = bOff ? 0.0f : s_fToon;
	k.m_fRim = bOff ? 0.0f : s_fRim;
	k.m_fOutline = bOff || Asked(".nooutline") ? 0.0f : s_fOutline;
	k.m_fCast = bOff || Asked(".nocast") ? 0.0f : s_fCast;
	k.m_fOcclusion = bOff || Asked(".noao") ? 0.0f : s_fOcclusion;
	k.m_fBloom = bOff || Asked(".nobloom") ? 0.0f : s_fBloom;
	k.m_fWater = bOff || Asked(".nowater") ? 0.0f : s_fWater;
	k.m_fEdges = bOff || Asked(".noedges") ? 0.0f : s_fEdges;
	k.m_fScenery = bOff || Asked(".noscenery") ? 0.0f : s_fScenery;
	k.m_fRays = bOff || Asked(".norays") ? 0.0f : s_fRays;
	k.m_fWind = bOff || Asked(".nowind") ? 0.0f : s_fWind;
	k.m_fHair = k.m_fFace = bOff || Asked(".nohair") ? 0.0f : s_fHair;
	k.m_uiCastQuality = Asked(".q1") ? 1 : (Asked(".q3") ? 3 : 2);
	kDevice.SetStyle(k);
}

// With NIDX12_SHOT=path, a picture is written in path.bmp each time path.ask exists.
void ShotIfAsked(NiDX12Surface& kBack, const NiDX12Stats& kStats)
{
	static const std::string s_kPath = [] { char ac[MAX_PATH]; const DWORD n = GetEnvironmentVariableA("NIDX12_SHOT", ac, MAX_PATH);
		return n && n < MAX_PATH ? std::string(ac) : std::string(); }();
	if (s_kPath.empty() || GetFileAttributesA((s_kPath + ".ask").c_str()) == INVALID_FILE_ATTRIBUTES)
		return;
	NiDX12Log("picture: %u draws, %u changes of pipeline, %u pipelines, %u shaders compiled, %llu bytes sent, card %.2f ms",
		kStats.m_uiDraws, kStats.m_uiPipelineChanges, kStats.m_uiPipelines, kStats.m_uiShaders, kStats.m_uiUploadBytes,
		kStats.m_dGpuMs);
	D3DLOCKED_RECT k;
	if (kBack.m_pkImage->m_pkFormat->m_ucBytes == 4 && SUCCEEDED(kBack.LockRect(&k, nullptr, D3DLOCK_READONLY)))
	{
		if (FILE* pk = fopen((s_kPath + ".tmp").c_str(), "wb"))
		{
			BITMAPFILEHEADER f = {};
			BITMAPINFOHEADER i = {};
			i.biSize = sizeof(i);
			i.biWidth = LONG(kBack.Width());
			i.biHeight = -LONG(kBack.Height());
			i.biPlanes = 1;
			i.biBitCount = 32;
			i.biSizeImage = UINT(k.Pitch) * kBack.Height();
			f.bfType = 0x4D42;
			f.bfOffBits = sizeof(f) + sizeof(i);
			f.bfSize = f.bfOffBits + i.biSizeImage;
			fwrite(&f, sizeof(f), 1, pk);
			fwrite(&i, sizeof(i), 1, pk);
			fwrite(k.pBits, 1, i.biSizeImage, pk);
			fclose(pk);
		}
		MoveFileExA((s_kPath + ".tmp").c_str(), (s_kPath + ".bmp").c_str(), MOVEFILE_REPLACE_EXISTING);
	}
	DeleteFileA((s_kPath + ".ask").c_str());
}
}

HRESULT NiDX12SwapChain::Present(const RECT*, const RECT*, HWND, const RGNDATA*, DWORD)
{
	std::lock_guard<std::recursive_mutex> kLock(m_pkDevice->Mutex());
	StyleForTests(*m_pkDevice);
	ShotIfAsked(*m_pkBack, m_pkDevice->m_kLastStats);
	NiDX12Image& kBack = *m_pkBack->m_pkImage;
	ID3D12Resource* pkImage = m_apkImages[m_pkSwap->GetCurrentBackBufferIndex()];
	ID3D12GraphicsCommandList* pkList = m_pkDevice->List();
	kBack.Barrier(D3D12_RESOURCE_STATE_COPY_SOURCE);
	D3D12_RESOURCE_BARRIER k = {};
	k.Transition.pResource = pkImage;
	k.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
	k.Transition.StateBefore = D3D12_RESOURCE_STATE_PRESENT;
	k.Transition.StateAfter = D3D12_RESOURCE_STATE_COPY_DEST;
	pkList->ResourceBarrier(1, &k);
	pkList->CopyResource(pkImage, kBack.m_pkResource);
	std::swap(k.Transition.StateBefore, k.Transition.StateAfter);
	pkList->ResourceBarrier(1, &k);
	m_pkDevice->Submit();
	const bool bNow = m_kParams.PresentationInterval == D3DPRESENT_INTERVAL_IMMEDIATE;
	const HRESULT hr = m_pkSwap->Present(bNow ? 0 : 1, bNow && m_pkDevice->m_bTearing ? DXGI_PRESENT_ALLOW_TEARING : 0);
	if (FAILED(hr))
	{
		static bool s_bSaid = false;
		if (!s_bSaid)
			NiDX12Log("Present: %08lx, reason %08lx", hr, m_pkDevice->D3D()->GetDeviceRemovedReason());
		s_bSaid = true;
		return D3DERR_DEVICELOST;
	}
	return D3D_OK;
}
