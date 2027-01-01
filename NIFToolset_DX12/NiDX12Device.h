// The device of Direct3D 9 over Direct3D 12 and its resources. Internal to NIFToolset_DX12.
#pragma once
#ifndef NIDX12DEVICE_H
#define NIDX12DEVICE_H

#include "NiDX12.h"
#include "NiDX12Shader.h"

#include <d3d12.h>
#include <d3d12sdklayers.h>
#include <dxgi1_6.h>
#include <atomic>
#include <memory>
#include <mutex>
#include <unordered_map>
#include <vector>

class NiDX12Device;
class NiDX12Texture;
class NiDX12SwapChain;

void NiDX12Log(const char* pcFormat, ...);
// A call that this library does not do: said once in the log.
#define NIDX12_TODO(result) \
	do { static bool s_bSaid = false; if (!s_bSaid) { s_bSaid = true; NiDX12Log("not done: %s", __FUNCTION__); } \
		return result; } while (0)

template <class T> void NiDX12Release(T*& pk) { if (pk) { pk->Release(); pk = nullptr; } }

struct NiDX12Format
{
	D3DFORMAT m_eD3D9;
	DXGI_FORMAT m_eResource;
	DXGI_FORMAT m_eView, m_eViewSRGB;
	DXGI_FORMAT m_eTarget, m_eTargetSRGB;
	DXGI_FORMAT m_eDepth;
	uint8_t m_ucBlock;   // pixels on a side of a block
	uint8_t m_ucBytes;   // of a block
	UINT m_uiSwizzle;
	bool m_bNoAlpha;     // the alpha is always 1
};
const NiDX12Format* NiDX12FindFormat(D3DFORMAT eFormat);

// The base of what Direct3D 9 counts: the references of the game, and those of the device (bound objects).
template <class I>
class NiDX12Object : public I
{
public:
	ULONG STDMETHODCALLTYPE AddRef() override;
	ULONG STDMETHODCALLTYPE Release() override;
	HRESULT STDMETHODCALLTYPE GetDevice(IDirect3DDevice9** ppkDevice) override;
	void AddPrivate() { ++m_iPrivate; }
	void ReleasePrivate();

protected:
	explicit NiDX12Object(NiDX12Device* pkDevice) : m_pkDevice(pkDevice) {}
	virtual ~NiDX12Object() {}
	bool Same(REFIID riid, void** ppv, REFIID kOwn, REFIID kBase);

	NiDX12Device* m_pkDevice;
	std::atomic<LONG> m_iRef{ 0 };
	std::atomic<LONG> m_iPrivate{ 0 };
};

#define NIDX12_PRIVATE_DATA \
	HRESULT STDMETHODCALLTYPE SetPrivateData(REFGUID, const void*, DWORD, DWORD) override { return D3DERR_INVALIDCALL; } \
	HRESULT STDMETHODCALLTYPE GetPrivateData(REFGUID, void*, DWORD*) override { return D3DERR_NOTFOUND; } \
	HRESULT STDMETHODCALLTYPE FreePrivateData(REFGUID) override { return D3D_OK; } \
	DWORD STDMETHODCALLTYPE SetPriority(DWORD) override { return 0; } \
	DWORD STDMETHODCALLTYPE GetPriority() override { return 0; } \
	void STDMETHODCALLTYPE PreLoad() override {}

// A part of a big buffer.
struct NiDX12Region
{
	ID3D12Resource* m_pkBuffer = nullptr;
	uint64_t m_uiOffset = 0;
	D3D12_GPU_VIRTUAL_ADDRESS m_uiAddress = 0;
	uint8_t* m_pucData = nullptr;  // upload memory only
	uint32_t m_uiClass = 0;
	uint32_t m_uiSize = 0;
};

// Vertices and indices: regions of the same size class cut in pages, so that thousands of small buffers stay cheap.
class NiDX12RegionHeap
{
public:
	void Initialize(ID3D12Device* pkDevice, D3D12_HEAP_TYPE eType) { m_pkDevice = pkDevice; m_eType = eType; }
	bool Allocate(uint32_t uiSize, NiDX12Region& kRegion);
	void Free(const NiDX12Region& kRegion);
	void Shutdown();

private:
	static uint32_t ClassOf(uint32_t uiSize, uint32_t& uiClassSize);
	ID3D12Device* m_pkDevice = nullptr;
	D3D12_HEAP_TYPE m_eType = D3D12_HEAP_TYPE_UPLOAD;
	std::mutex m_kMutex;
	std::vector<NiDX12Region> m_akFree[96];
	std::vector<ID3D12Resource*> m_kPages;
};

class NiDX12Buffer
{
public:
	NiDX12Buffer(NiDX12Device& kDevice, UINT uiLength, DWORD uiUsage, D3DPOOL ePool);
	~NiDX12Buffer();
	HRESULT Lock(UINT uiOffset, UINT uiSize, void** ppv, DWORD uiFlags);
	HRESULT Unlock();
	// The address for the frame being recorded; what was written is sent before.
	D3D12_GPU_VIRTUAL_ADDRESS Use();
	const uint8_t* Read() const { return m_pucShadow ? m_pucShadow.get() : m_kRegion.m_pucData; }

	NiDX12Device& m_kDevice;
	UINT m_uiLength;
	DWORD m_uiUsage;
	D3DPOOL m_ePool;

private:
	bool m_bDynamic;
	bool m_bReadOnly = false;
	uint32_t m_uiDirtyFrom = UINT32_MAX, m_uiDirtyTo = 0;
	uint64_t m_uiLastUse = 0;
	NiDX12Region m_kRegion;
	std::unique_ptr<uint8_t[]> m_pucShadow;
};

class NiDX12VertexBuffer final : public NiDX12Object<IDirect3DVertexBuffer9>
{
public:
	NiDX12VertexBuffer(NiDX12Device* pkDevice, UINT uiLength, DWORD uiUsage, DWORD uiFVF, D3DPOOL ePool);
	HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override;
	NIDX12_PRIVATE_DATA
	D3DRESOURCETYPE STDMETHODCALLTYPE GetType() override { return D3DRTYPE_VERTEXBUFFER; }
	HRESULT STDMETHODCALLTYPE Lock(UINT o, UINT s, void** p, DWORD f) override { return m_kBuffer.Lock(o, s, p, f); }
	HRESULT STDMETHODCALLTYPE Unlock() override { return m_kBuffer.Unlock(); }
	HRESULT STDMETHODCALLTYPE GetDesc(D3DVERTEXBUFFER_DESC* pkDesc) override;
	NiDX12Buffer m_kBuffer;
	DWORD m_uiFVF;
};

class NiDX12IndexBuffer final : public NiDX12Object<IDirect3DIndexBuffer9>
{
public:
	NiDX12IndexBuffer(NiDX12Device* pkDevice, UINT uiLength, DWORD uiUsage, D3DFORMAT eFormat, D3DPOOL ePool);
	HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override;
	NIDX12_PRIVATE_DATA
	D3DRESOURCETYPE STDMETHODCALLTYPE GetType() override { return D3DRTYPE_INDEXBUFFER; }
	HRESULT STDMETHODCALLTYPE Lock(UINT o, UINT s, void** p, DWORD f) override { return m_kBuffer.Lock(o, s, p, f); }
	HRESULT STDMETHODCALLTYPE Unlock() override { return m_kBuffer.Unlock(); }
	HRESULT STDMETHODCALLTYPE GetDesc(D3DINDEXBUFFER_DESC* pkDesc) override;
	NiDX12Buffer m_kBuffer;
	D3DFORMAT m_eFormat;
};

// The pixels of a texture, of a render target or of a depth buffer, with their copy in memory when it can be locked.
class NiDX12Image
{
public:
	NiDX12Image(NiDX12Device& kDevice, UINT uiWidth, UINT uiHeight, UINT uiLevels, UINT uiFaces, DWORD uiUsage,
		D3DFORMAT eFormat, D3DPOOL ePool);
	~NiDX12Image();
	bool IsTarget() const { return (m_uiUsage & D3DUSAGE_RENDERTARGET) != 0; }
	bool IsDepth() const { return (m_uiUsage & D3DUSAGE_DEPTHSTENCIL) != 0; }
	UINT LevelWidth(UINT l) const { return m_uiWidth >> l ? m_uiWidth >> l : 1; }
	UINT LevelHeight(UINT l) const { return m_uiHeight >> l ? m_uiHeight >> l : 1; }
	UINT Pitch(UINT l) const { return (LevelWidth(l) + m_pkFormat->m_ucBlock - 1) / m_pkFormat->m_ucBlock * m_pkFormat->m_ucBytes; }
	UINT Rows(UINT l) const { return (LevelHeight(l) + m_pkFormat->m_ucBlock - 1) / m_pkFormat->m_ucBlock; }
	UINT Sub(UINT f, UINT l) const { return f * m_uiLevels + l; }
	uint8_t* Shadow(UINT uiSub);
	HRESULT Lock(UINT f, UINT l, D3DLOCKED_RECT* pkLock, const RECT* pkRect, DWORD uiFlags);
	HRESULT Unlock(UINT f, UINT l);

	bool Create();                                   // the resource of the card
	void Upload();                                   // what was written in memory
	void Barrier(D3D12_RESOURCE_STATES eState);      // in the commands of the frame
	uint32_t View(bool bSRGB);                       // the index of its descriptor
	D3D12_CPU_DESCRIPTOR_HANDLE Target(UINT f, UINT l, bool bSRGB);
	D3D12_CPU_DESCRIPTOR_HANDLE Depth();

	NiDX12Device& m_kDevice;
	const NiDX12Format* m_pkFormat;
	UINT m_uiWidth, m_uiHeight, m_uiLevels, m_uiFaces;
	DWORD m_uiUsage;
	D3DPOOL m_ePool;
	ID3D12Resource* m_pkResource = nullptr;
	D3D12_RESOURCE_STATES m_eState = D3D12_RESOURCE_STATE_COMMON;
	uint64_t m_uiLastUse = 0;
	uint64_t m_uiInitFrame = 0;  // the frame whose first list has already received it
	bool m_bDirty = false;
	bool m_bPending = false;     // in the list of the device
	bool Locked() const { return m_iLocks > 0; }

private:
	std::vector<std::unique_ptr<uint8_t[]>> m_kShadow;
	std::vector<uint8_t> m_kDirty;
	std::vector<uint8_t> m_kSent;  // the card has it
	int m_iLocks = 0;
	uint32_t m_auiView[2] = { UINT32_MAX, UINT32_MAX };
	std::vector<uint32_t> m_kTargets;  // twice for each part: linear, sRGB
	uint32_t m_uiDepthView = UINT32_MAX;
};

class NiDX12Surface final : public IDirect3DSurface9
{
public:
	// pkTexture: the texture that owns it, or null for a surface of its own.
	NiDX12Surface(NiDX12Device* pkDevice, NiDX12Image* pkImage, UINT uiFace, UINT uiLevel, IUnknown* pkContainer);
	~NiDX12Surface();
	HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override;
	ULONG STDMETHODCALLTYPE AddRef() override;
	ULONG STDMETHODCALLTYPE Release() override;
	HRESULT STDMETHODCALLTYPE GetDevice(IDirect3DDevice9** ppkDevice) override;
	NIDX12_PRIVATE_DATA
	D3DRESOURCETYPE STDMETHODCALLTYPE GetType() override { return D3DRTYPE_SURFACE; }
	HRESULT STDMETHODCALLTYPE GetContainer(REFIID riid, void** ppv) override;
	HRESULT STDMETHODCALLTYPE GetDesc(D3DSURFACE_DESC* pkDesc) override;
	HRESULT STDMETHODCALLTYPE LockRect(D3DLOCKED_RECT* pkLock, const RECT* pkRect, DWORD uiFlags) override
		{ return m_pkImage->Lock(m_uiFace, m_uiLevel, pkLock, pkRect, uiFlags); }
	HRESULT STDMETHODCALLTYPE UnlockRect() override { return m_pkImage->Unlock(m_uiFace, m_uiLevel); }
	HRESULT STDMETHODCALLTYPE GetDC(HDC*) override { NIDX12_TODO(D3DERR_INVALIDCALL); }
	HRESULT STDMETHODCALLTYPE ReleaseDC(HDC) override { return D3DERR_INVALIDCALL; }
	void AddPrivate();
	void ReleasePrivate();
	UINT Width() const { return m_pkImage->LevelWidth(m_uiLevel); }
	UINT Height() const { return m_pkImage->LevelHeight(m_uiLevel); }

	NiDX12Device* m_pkDevice;
	NiDX12Image* m_pkImage;
	UINT m_uiFace, m_uiLevel;
	IUnknown* m_pkContainer;
	std::atomic<LONG> m_iRef{ 0 }, m_iPrivate{ 0 };
};

// The textures, 2D or cube, under one class so that the device draws both the same way.
class NiDX12Texture
{
public:
	NiDX12Texture(NiDX12Device& kDevice, UINT uiWidth, UINT uiHeight, UINT uiLevels, UINT uiFaces, DWORD uiUsage,
		D3DFORMAT eFormat, D3DPOOL ePool) : m_kImage(kDevice, uiWidth, uiHeight, uiLevels, uiFaces, uiUsage, eFormat, ePool) {}
	virtual ~NiDX12Texture() {}
	virtual IDirect3DBaseTexture9* Base() = 0;
	virtual void AddPrivateRef() = 0;
	virtual void ReleasePrivateRef() = 0;
	NiDX12Image m_kImage;
	std::vector<std::unique_ptr<NiDX12Surface>> m_kSurfaces;
};

template <class I>
class NiDX12TextureOf final : public NiDX12Object<I>, public NiDX12Texture
{
public:
	NiDX12TextureOf(NiDX12Device* pkDevice, UINT uiWidth, UINT uiHeight, UINT uiLevels, DWORD uiUsage, D3DFORMAT eFormat,
		D3DPOOL ePool);
	static constexpr bool CUBE = std::is_same<I, IDirect3DCubeTexture9>::value;
	HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override;
	NIDX12_PRIVATE_DATA
	D3DRESOURCETYPE STDMETHODCALLTYPE GetType() override { return CUBE ? D3DRTYPE_CUBETEXTURE : D3DRTYPE_TEXTURE; }
	DWORD STDMETHODCALLTYPE SetLOD(DWORD) override { return 0; }
	DWORD STDMETHODCALLTYPE GetLOD() override { return 0; }
	DWORD STDMETHODCALLTYPE GetLevelCount() override { return m_kImage.m_uiLevels; }
	HRESULT STDMETHODCALLTYPE SetAutoGenFilterType(D3DTEXTUREFILTERTYPE) override { return D3D_OK; }
	D3DTEXTUREFILTERTYPE STDMETHODCALLTYPE GetAutoGenFilterType() override { return D3DTEXF_LINEAR; }
	void STDMETHODCALLTYPE GenerateMipSubLevels() override {}
	HRESULT STDMETHODCALLTYPE GetLevelDesc(UINT l, D3DSURFACE_DESC* pkDesc) override
		{ return l < m_kImage.m_uiLevels ? m_kSurfaces[l]->GetDesc(pkDesc) : D3DERR_INVALIDCALL; }
	// The methods of a 2D texture and those of a cube: each class overrides those of its interface.
	virtual HRESULT STDMETHODCALLTYPE GetSurfaceLevel(UINT l, IDirect3DSurface9** ppk) { return Surface(0, l, ppk); }
	virtual HRESULT STDMETHODCALLTYPE LockRect(UINT l, D3DLOCKED_RECT* pkLock, const RECT* pkRect, DWORD f)
		{ return m_kImage.Lock(0, l, pkLock, pkRect, f); }
	virtual HRESULT STDMETHODCALLTYPE UnlockRect(UINT l) { return m_kImage.Unlock(0, l); }
	virtual HRESULT STDMETHODCALLTYPE AddDirtyRect(const RECT*) { return D3D_OK; }
	virtual HRESULT STDMETHODCALLTYPE GetCubeMapSurface(D3DCUBEMAP_FACES f, UINT l, IDirect3DSurface9** ppk)
		{ return Surface(f, l, ppk); }
	virtual HRESULT STDMETHODCALLTYPE LockRect(D3DCUBEMAP_FACES e, UINT l, D3DLOCKED_RECT* pkLock, const RECT* pkRect, DWORD f)
		{ return m_kImage.Lock(e, l, pkLock, pkRect, f); }
	virtual HRESULT STDMETHODCALLTYPE UnlockRect(D3DCUBEMAP_FACES e, UINT l) { return m_kImage.Unlock(e, l); }
	virtual HRESULT STDMETHODCALLTYPE AddDirtyRect(D3DCUBEMAP_FACES, const RECT*) { return D3D_OK; }

	IDirect3DBaseTexture9* Base() override { return this; }
	void AddPrivateRef() override { this->AddPrivate(); }
	void ReleasePrivateRef() override { this->ReleasePrivate(); }

private:
	HRESULT Surface(UINT f, UINT l, IDirect3DSurface9** ppk);
};

class NiDX12Declaration final : public NiDX12Object<IDirect3DVertexDeclaration9>
{
public:
	NiDX12Declaration(NiDX12Device* pkDevice, const D3DVERTEXELEMENT9* pkElements);
	HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override;
	HRESULT STDMETHODCALLTYPE GetDeclaration(D3DVERTEXELEMENT9* pkElements, UINT* puiCount) override;
	const D3DVERTEXELEMENT9* Find(uint32_t uiUsage, uint32_t uiIndex) const;
	std::vector<D3DVERTEXELEMENT9> m_kElements;  // without the end
	uint32_t m_uiId;
};

struct NiDX12Code
{
	std::vector<uint8_t> m_kBytes;
};

template <class I>
class NiDX12ShaderOf final : public NiDX12Object<I>
{
public:
	NiDX12ShaderOf(NiDX12Device* pkDevice, const DWORD* puiCode);
	HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override;
	HRESULT STDMETHODCALLTYPE GetFunction(void* pvData, UINT* puiSize) override;
	std::vector<uint32_t> m_kTokens;
	NiDX12ShaderInfo m_kInfo;
	uint32_t m_uiId;
	std::unordered_map<uint64_t, NiDX12Code> m_kVariants;
};
typedef NiDX12ShaderOf<IDirect3DVertexShader9> NiDX12VertexShader;
typedef NiDX12ShaderOf<IDirect3DPixelShader9> NiDX12PixelShader;

// The window: its own pictures, and the surface where the game draws, which keeps its content.
class NiDX12SwapChain final : public NiDX12Object<IDirect3DSwapChain9>
{
public:
	NiDX12SwapChain(NiDX12Device* pkDevice, const D3DPRESENT_PARAMETERS& kParams);
	~NiDX12SwapChain();
	bool Create();
	bool Reset(const D3DPRESENT_PARAMETERS& kParams);
	HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override;
	HRESULT STDMETHODCALLTYPE Present(const RECT*, const RECT*, HWND hWnd, const RGNDATA*, DWORD) override;
	HRESULT STDMETHODCALLTYPE GetFrontBufferData(IDirect3DSurface9*) override { NIDX12_TODO(D3DERR_INVALIDCALL); }
	HRESULT STDMETHODCALLTYPE GetBackBuffer(UINT, D3DBACKBUFFER_TYPE, IDirect3DSurface9** ppk) override;
	HRESULT STDMETHODCALLTYPE GetRasterStatus(D3DRASTER_STATUS*) override { return D3DERR_INVALIDCALL; }
	HRESULT STDMETHODCALLTYPE GetDisplayMode(D3DDISPLAYMODE* pkMode) override;
	HRESULT STDMETHODCALLTYPE GetPresentParameters(D3DPRESENT_PARAMETERS* pk) override { *pk = m_kParams; return D3D_OK; }

	D3DPRESENT_PARAMETERS m_kParams;
	NiDX12Surface* m_pkBack = nullptr;

private:
	void ReleaseImages();
	IDXGISwapChain3* m_pkSwap = nullptr;
	ID3D12Resource* m_apkImages[3] = {};
	UINT m_uiFlags = 0;
};

// Memory written by the processor for one frame.
struct NiDX12Upload
{
	ID3D12Resource* m_pkBuffer = nullptr;
	uint8_t* m_pucData = nullptr;
	D3D12_GPU_VIRTUAL_ADDRESS m_uiAddress = 0;
	uint32_t m_uiSize = 0;
};

struct NiDX12Frame
{
	ID3D12CommandAllocator* m_pkFirst = nullptr;  // the copies done before the drawing
	ID3D12CommandAllocator* m_pkMain = nullptr;
	uint64_t m_uiFence = 0;
	std::vector<NiDX12Upload> m_kUploads;
	std::vector<ID3D12Resource*> m_kGarbage;
	std::vector<std::pair<NiDX12Region, bool>> m_kRegions;  // true: of the memory of the card
	std::vector<uint32_t> m_kViews;
	std::vector<uint32_t> m_kTargetViews;
	std::vector<uint32_t> m_kDepthViews;
	bool m_bTimed = false;
};

class NiDX12Device final : public IDirect3DDevice9
{
public:
	enum { FRAMES = 3, UPLOAD_PAGE = 4 << 20, PENDING = 32 << 20, FREE_PAGES = 8, VIEWS = 65536, SAMPLERS = 2048, TARGETS = 4096, DEPTHS = 1024 };

	NiDX12Device(IDirect3D9* pkD3D, UINT uiAdapter, D3DDEVTYPE eType, HWND hFocus, DWORD uiBehavior);
	bool Initialize(D3DPRESENT_PARAMETERS& kParams);

#include "NiDX12DeviceMethods.h"

	// For the resources.
	std::recursive_mutex& Mutex() { return m_kMutex; }
	uint64_t FrameNumber() const { return m_uiFrame; }
	uint64_t Completed() const { return m_pkFence->GetCompletedValue(); }
	ID3D12Device* D3D() const { return m_pkD3D12; }
	IDXGIFactory5* Factory() const { return m_pkFactory; }
	ID3D12CommandQueue* Queue() const { return m_pkQueue; }
	ID3D12GraphicsCommandList* List() { Open(); return m_pkList; }
	ID3D12GraphicsCommandList* FirstList() { Open(); m_bFirstUsed = true; return m_pkFirst; }
	uint8_t* UploadMemory(uint32_t uiSize, uint32_t uiAlign, ID3D12Resource*& pkBuffer, uint64_t& uiOffset,
		D3D12_GPU_VIRTUAL_ADDRESS& uiAddress);
	void Submit();                  // the frame goes to the card, a new one starts
	void WaitIdle();
	// The textures written in memory and not sent yet: they go with the frame, or before when they are too many.
	void AddPending(NiDX12Image* pkImage, size_t uiBytes);
	void ForgetPending(NiDX12Image* pkImage);
	void SendPending();
	void Trash(ID3D12Resource* pk);
	void Trash(const NiDX12Region& kRegion, bool bCard);
	uint32_t NewView();
	void TrashView(uint32_t ui);
	uint32_t NewTarget();
	uint32_t NewDepth();
	void TrashTarget(uint32_t ui);
	void TrashDepth(uint32_t ui);
	D3D12_CPU_DESCRIPTOR_HANDLE ViewHandle(uint32_t ui) const { return { m_uiViewBase + SIZE_T(ui) * m_uiViewStep }; }
	D3D12_CPU_DESCRIPTOR_HANDLE TargetHandle(uint32_t ui) const { return { m_uiTargetBase + SIZE_T(ui) * m_uiTargetStep }; }
	D3D12_CPU_DESCRIPTOR_HANDLE DepthHandle(uint32_t ui) const { return { m_uiDepthBase + SIZE_T(ui) * m_uiDepthStep }; }
	void AddFirstBarrier(const D3D12_RESOURCE_BARRIER& k) { m_kFirstBarriers.push_back(k); }
	bool Blit(NiDX12Image& kSrc, UINT uiSrcSub, const RECT& kSrcRect, NiDX12Surface& kDst, const RECT& kDstRect, bool bLinear);
	NiDX12RegionHeap m_kUploadRegions, m_kCardRegions;
	std::atomic<uint32_t> m_uiEpoch{ 1 };  // grows when the content or the place of a resource changes
	NiDX12Stats m_kStats, m_kLastStats;
	void SetStyle(const NiDX12Style& kStyle);
	void SetDay(const NiDX12Day& kDay) { m_kDay = kDay; }
	bool BeginShadows(const float afDirection[3], const float afCenter[3], float fRadius);
	bool CastShadows(float fFogStart, float fFogEnd);
	bool DrawLast(const float afDirection[3]);
	bool BeginScenery(const float afDirection[3], const float afCenter[3]);
	void EndScenery();
	bool BeginWater();
	bool BeginKind(NiDX12Kind eKind, float fSeconds);
	void EndKind();
	bool EndWater(const float afDirection[3], float fSeconds, float fFogStart, float fFogEnd);
	void SetVeils(const float (*pafSpheres)[4], unsigned int uiCount);
	bool m_bTearing = false;

private:
	enum : uint32_t { DIRTY_TARGETS = 1, DIRTY_VIEWPORT = 2, DIRTY_PIPELINE = 4, DIRTY_VERTICES = 8, DIRTY_TEXTURES = 16,
		DIRTY_VSF = 32, DIRTY_PSF = 64, DIRTY_MISC = 128, DIRTY_ROOT = 256, DIRTY_ALL = 0xFFFFFFFF };

	~NiDX12Device();
	void Open();
	void LogMessages();
	void BindTargets();
	void ApplyViewport();
	bool Prepare(D3D12_PRIMITIVE_TOPOLOGY eTopology);
	bool SelectPipeline(uint32_t uiTopologyType);
	ID3D12PipelineState* FindPipeline(uint32_t uiTopologyType);
	void BindVertices();
	void BindTextures();
	void BindConstants();
	uint32_t SamplerIndex(uint32_t uiStage);
	NiDX12Image* DefaultImage(uint32_t uiType);
	bool Fixed(bool bVertex);
	ID3D12PipelineState* BlitPipeline(DXGI_FORMAT eFormat);

	std::atomic<LONG> m_iRef{ 1 };
	std::recursive_mutex m_kMutex;
	IDirect3D9* m_pkD3D9;
	UINT m_uiAdapter;
	D3DDEVTYPE m_eType;
	HWND m_hFocus;
	DWORD m_uiBehavior;

	IDXGIFactory5* m_pkFactory = nullptr;
	ID3D12InfoQueue* m_pkMessages = nullptr;
	ID3D12Device* m_pkD3D12 = nullptr;
	ID3D12CommandQueue* m_pkQueue = nullptr;
	ID3D12Fence* m_pkFence = nullptr;
	ID3D12Fence* m_pkIdle = nullptr;
	uint64_t m_uiIdle = 0;
	HANDLE m_hEvent = nullptr;
	ID3D12GraphicsCommandList* m_pkList = nullptr;
	ID3D12GraphicsCommandList* m_pkFirst = nullptr;
	ID3D12RootSignature* m_pkRoot = nullptr;
	ID3D12QueryHeap* m_pkTimes = nullptr;
	ID3D12Resource* m_pkTimesRead = nullptr;
	uint64_t m_uiTimeFrequency = 1;
	NiDX12Frame m_akFrames[FRAMES];
	uint64_t m_uiFrame = 1;
	bool m_bOpen = false, m_bFirstUsed = false;
	std::vector<D3D12_RESOURCE_BARRIER> m_kFirstBarriers;
	std::vector<NiDX12Upload> m_kFreeUploads;
	std::vector<NiDX12Image*> m_kPending;
	size_t m_uiPending = 0;
	NiDX12Upload m_kUpload;
	uint32_t m_uiUploadAt = 0;

	ID3D12DescriptorHeap *m_pkViews = nullptr, *m_pkSamplers = nullptr, *m_pkTargets = nullptr, *m_pkDepths = nullptr;
	SIZE_T m_uiViewBase = 0, m_uiTargetBase = 0, m_uiDepthBase = 0;
	UINT m_uiViewStep = 0, m_uiTargetStep = 0, m_uiDepthStep = 0, m_uiSamplerStep = 0;
	std::vector<uint32_t> m_kFreeViews, m_kFreeTargets, m_kFreeDepths;
	uint32_t m_uiViewCount = 0, m_uiTargetCount = 0, m_uiDepthCount = 0;
	std::unordered_map<uint64_t, uint32_t> m_kSamplerIndex;

	// The state of Direct3D 9.
	uint32_t m_uiDirty = DIRTY_ALL;
	DWORD m_auiRS[256] = {};
	DWORD m_auiSamp[20][16] = {};
	DWORD m_auiTSS[8][40] = {};
	NiDX12Texture* m_apkTextures[20] = {};
	uint32_t m_uiSamplerDirty = 0xFFFFF;
	uint8_t m_aucSampler[20] = {};
	NiDX12VertexBuffer* m_apkStreams[16] = {};
	UINT m_auiOffset[16] = {}, m_auiStride[16] = {}, m_auiFreq[16];
	NiDX12IndexBuffer* m_pkIndices = nullptr;
	NiDX12Declaration* m_pkDeclaration = nullptr;
	std::unordered_map<DWORD, NiDX12Declaration*> m_kFVF;
	DWORD m_uiFVF = 0;
	NiDX12VertexShader* m_pkVS = nullptr;
	NiDX12PixelShader* m_pkPS = nullptr;
	float m_aafVS[256][4] = {}, m_aafPS[224][4] = {};
	struct Misc
	{
		int m_aaiVS[16][4]; int m_aaiPS[16][4]; uint32_t m_auiBool[4]; float m_afFogColor[4]; float m_afFog[4];
		float m_aafClip[6][4]; float m_afToon[4]; float m_afToonColor[4]; float m_afEye[4]; float m_afRim[4];
		float m_afOutX[4]; float m_afOutY[4]; float m_afOut[4]; float m_afOutColor[4];
		float m_aafVeil[NIDX12_VEILS][4];
		float m_aafLight[3][4];
		float m_aafWind[7][4];   // from the screen to the world, the moves along x and y on the screen, time and strength
	} m_kMisc = {};
	NiDX12Surface* m_apkRT[4] = {};
	NiDX12Surface* m_pkDS = nullptr;
	NiDX12SwapChain* m_pkSwapChain = nullptr;
	D3DVIEWPORT9 m_kViewport = {};
	RECT m_kScissor = {};
	D3DMATRIX m_akTransform[512];
	D3DMATERIAL9 m_kMaterial = {};
	struct Light { D3DLIGHT9 m_kLight; BOOL m_bOn; };
	std::unordered_map<DWORD, Light> m_kLights;

	// What the list of the frame has.
	std::unordered_map<uint64_t, ID3D12PipelineState*> m_kPipelines;
	std::unordered_map<DXGI_FORMAT, ID3D12PipelineState*> m_kBlits;
	std::vector<uint8_t> m_kBlitVS, m_kBlitPS;
	ID3D12PipelineState* m_pkPipeline = nullptr;
	uint32_t m_uiTopologyType = 0;
	D3D12_PRIMITIVE_TOPOLOGY m_eTopology = D3D_PRIMITIVE_TOPOLOGY_UNDEFINED;
	uint32_t m_uiSeenEpoch = 0;
	uint32_t m_auiRoot[16] = {};
	uint32_t m_uiVSConstants = 0, m_uiPSConstants = 0;  // sent for the bound shaders
	uint32_t m_uiMinInstanceStep = 1;
	D3D12_GPU_VIRTUAL_ADDRESS m_uiZeroVertex = 0;
	NiDX12Region m_kZeroVertex;
	NiDX12TextureOf<IDirect3DTexture9>* m_pkDefault2D = nullptr;
	NiDX12TextureOf<IDirect3DCubeTexture9>* m_pkDefaultCube = nullptr;
	bool m_bInScene = false;
	NiDX12Style m_kStyle;
	NiDX12Day m_kDay;
	bool m_bOutline = false;               // the second drawing of an object
	bool SelectOutline();
	// The objects that cast a shadow, kept as they were drawn (NiDX12Shadow.cpp).
	enum : UINT { VERTEX_SLOTS = 17, SHADOW_QUALITIES = 3 };
	struct ShadowDraw
	{
		ID3D12PipelineState* m_pkPipeline;
		D3D12_VERTEX_BUFFER_VIEW m_akVertices[VERTEX_SLOTS];
		D3D12_INDEX_BUFFER_VIEW m_kIndices;
		uint32_t m_auiRoot[16];
		D3D12_GPU_VIRTUAL_ADDRESS m_auiConstants[3];
		D3D12_PRIMITIVE_TOPOLOGY m_eTopology;
		UINT m_uiVertices, m_uiInstances, m_uiStart;
		INT m_iBase;
	};
	bool Casts() const;
	void KeepDraw(std::vector<ShadowDraw>& kDraws, bool& bPass, UINT uiVertices, UINT uiInstances, UINT uiStart, INT iBase);
	void Replay(const std::vector<ShadowDraw>& kDraws, D3D12_GPU_VIRTUAL_ADDRESS uiPixelConstants = 0);
	void ReplaySorted(std::vector<ShadowDraw>& kDraws);   // by pipeline, where the order changes nothing
	std::vector<const ShadowDraw*> m_kSorted;
	struct OtherPipeline
	{
		ID3D12PipelineState *m_pkFirst = nullptr, *m_pkOther = nullptr;
	};
	OtherPipeline m_akOthers[3];           // the last ones found by KeepDraw, for each pass
	std::vector<ShadowDraw> m_kOutlineDraws;
	static bool HasStencil(const NiDX12Surface* pk);
	D3D12_CPU_DESCRIPTOR_HANDLE ReadDepth(NiDX12Image& kDepth);   // to test and read it at the same time
	void MarkObject();
	UINT ShadowQuality() const;            // from 0
	struct ShadowMap
	{
		ID3D12Resource* m_pkResource = nullptr;
		UINT m_uiSize = 0;
		uint32_t m_uiView = 0, m_uiDepth = 0;
	};
	bool CreateMap(ShadowMap& kMap, UINT uiSize);
	void DrawMap(const ShadowMap& kMap, std::vector<ShadowDraw>& kDraws);
	enum Pass : uint32_t { PASS_CAST, PASS_CAST_PEOPLE, PASS_OCCLUSION, PASS_OCCLUSION_ON, PASS_BLOOM_FIRST, PASS_BLOOM_DOWN,
		PASS_BLOOM_UP, PASS_BLOOM_ON, PASS_EDGES, PASS_RAYS, PASS_RAYS_ON, PASSES };   // on the whole picture
	ID3D12PipelineState* PassPipeline(Pass ePass, DXGI_FORMAT eFormat, bool bStencil, const char* pcPixel = nullptr);
	bool DrawEdges(NiDX12Image& kPicture);
	bool DrawRays(NiDX12Image& kPicture, const float afDirection[3]);
	NiDX12Image* m_pkRays = nullptr;
	bool DrawBloom(NiDX12Image& kPicture);
	NiDX12Image* CopyPicture(NiDX12Image& kPicture);
	bool NewPassImage(NiDX12Image*& pk, UINT uiWidth, UINT uiHeight, D3DFORMAT eFormat);
	std::vector<ShadowDraw> m_kShadowDraws;
	bool m_bShadows = false;               // between Begin and Cast
	bool m_bShadow = false;                // the drawing from the light is chosen
	std::vector<ShadowDraw> m_kWaterDraws; // the surfaces of the water, drawn twice (NiDX12Water.cpp)
	NiDX12Kind m_eKind = NIDX12_KIND_NONE; // of what is drawn
	bool m_bWater = false;                 // between Begin and End
	bool m_bWaterPass = false;             // their second drawing is chosen
	NiDX12Image* m_pkPicture = nullptr;    // the copy of the picture that a pass reads
	uint32_t m_uiStencilRef = 0;           // given to the list
	D3D12_VERTEX_BUFFER_VIEW m_akVertexViews[VERTEX_SLOTS] = {};
	D3D12_INDEX_BUFFER_VIEW m_kIndexView = {};
	D3D12_GPU_VIRTUAL_ADDRESS m_auiConstants[3] = {};
	ShadowMap m_kShadowMap, m_kSceneryMap;
	std::vector<ShadowDraw> m_kSceneryDraws;
	bool m_bScenery = false;               // the scenery is drawn in its map
	bool m_bSceneryOn = false;             // its map is used in this frame
	float m_aafScenery[3][4] = {};         // from the world to this map
	float m_afSceneryCenter[3] = {}, m_afSceneryLight[3] = {};
	uint64_t m_uiSceneryTime = 0;
	UINT m_uiShadowQuality = 0;            // of the shadows being drawn
	ID3D12Resource* m_pkReadDepth = nullptr;   // the depth of the scene that m_uiReadDepth looks at
	uint32_t m_uiReadDepth = UINT32_MAX;
	std::unordered_map<uint32_t, ID3D12PipelineState*> m_kPassPipelines;
	NiDX12Image* m_pkOcclusion = nullptr;      // how dark each point is
	enum : UINT { BLOOMS = 5 };
	NiDX12Image* m_apkBloom[BLOOMS] = {};      // what is bright, each half the size of the one before
	bool m_bRemoved = false;
};

#endif
