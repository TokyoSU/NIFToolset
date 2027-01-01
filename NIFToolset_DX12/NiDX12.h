// NIFToolset_DX12: the renderer of NIFToolset_DirectX9 drawn with Direct3D 12.
//
// NiDX9Renderer keeps its logic (materials, passes, states). This library gives it an IDirect3D9 whose device records
// Direct3D 12 commands, so that both renderers take the same decisions and draw the same picture.
#pragma once
#ifndef NIDX12_H
#define NIDX12_H

#include <d3d9.h>
#include <cstdint>

struct ID3D12Device;
struct ID3D12CommandQueue;
struct ID3D12GraphicsCommandList;
struct ID3D12Resource;

// Same signature as Direct3DCreate9. Null when the system has no Direct3D 12 card that can be used.
IDirect3D9* WINAPI NiDX12Create9(UINT uiSDKVersion);

// Whether the system and its first card can do it, to know before NiDX9Renderer::SetDirect3DCreate.
bool NiDX12Available();

struct NiDX12Stats
{
	double m_dGpuMs = 0.0;             // time of the last frame read back from the card
	uint32_t m_uiDraws = 0;            // of the last frame
	uint32_t m_uiPipelineChanges = 0;  // of the last frame
	uint32_t m_uiPipelines = 0;        // created since the start
	uint32_t m_uiShaders = 0;          // compiled since the start (not found in the cache)
	uint64_t m_uiUploadBytes = 0;      // of the last frame
};

// The Direct3D 12 objects under a device made by NiDX12Create9, for the features that Direct3D 9 does not have.
struct NiDX12Native
{
	ID3D12Device* m_pkDevice = nullptr;
	ID3D12CommandQueue* m_pkQueue = nullptr;
	ID3D12GraphicsCommandList* m_pkList = nullptr;  // the commands of the frame being recorded
};

// What the original does not have, drawn on top of its picture. All off by default.
struct NiDX12Style
{
	// Soft shadows of the skinned objects (characters, monsters): 0 = none, 1 = the whole color of the shadow.
	float m_fShadow = 0.0f;
	float m_afShadowColor[3] = { 0.35f, 0.30f, 0.55f };
	float m_fShadowFrom = 0.35f, m_fShadowTo = 0.65f;  // 0: away from the light, 1: facing it
	// Light on the edges of the same objects.
	float m_fRim = 0.0f;
	float m_afRimColor[3] = { 1.0f, 0.96f, 0.88f };
	// Thin outlines around the same objects, each drawn a second time, when they are not blended: the width in pixels for
	// a height of 720, 0 = none, the distance where it starts to shrink, and what the texture is multiplied by.
	float m_fOutline = 0.0f;
	float m_fOutlineNear = 25.0f;
	float m_afOutlineColor[3] = { 0.36f, 0.28f, 0.36f };
	// Shadows of the same objects on the others: 0 = none, 1 = the whole color. Between NiDX12BeginShadows and
	// NiDX12CastShadows only.
	float m_fCast = 0.0f;
	// How fine these shadows are: 1 = a map of 1024 x 1024 points (4 MB), 2 = 2048 (16 MB), 3 = 4096 (64 MB).
	unsigned int m_uiCastQuality = 2;
	// Shadows of the scenery, on everything: 0 = none, 1 = the whole color. Between NiDX12BeginShadows and
	// NiDX12CastShadows, with what was drawn between NiDX12BeginScenery and NiDX12EndScenery.
	float m_fScenery = 0.0f;
	// Ambient occlusion: the corners and the feet of what stands on the ground a little darker, but not on the same objects.
	// 0 = none, 1 = the whole color. Between NiDX12BeginShadows and NiDX12CastShadows only.
	float m_fOcclusion = 0.0f;
	float m_fOcclusionRadius = 1.5f;       // in the units of the scene
	float m_afOcclusionColor[3] = { 0.30f, 0.26f, 0.38f };
	// A soft glow around what is bright, drawn by NiDX12DrawLast: 0 = none; the brightness where it starts and is whole.
	float m_fBloom = 0.0f;
	float m_fBloomFrom = 0.6f, m_fBloomTo = 1.0f;
	// The steps along the edges of the objects made smooth, by NiDX12DrawLast: 0 = none, 1 = the whole.
	float m_fEdges = 0.0f;
	// The shine on the hair, and the shadows of m_fShadow softer on the faces (1: almost none): what is drawn between
	// NiDX12BeginKind and NiDX12EndKind. 0 = none.
	float m_fHair = 0.0f;
	float m_fFace = 0.0f;
	// The plants moved by the wind: what is drawn with the alpha test between NiDX12BeginKind and NiDX12EndKind. 0 = none.
	float m_fWind = 0.0f;
	// The rays of the sun between the objects, by NiDX12DrawLast: 0 = none.
	float m_fRays = 0.0f;
	// Reflections, small waves, lights of the sun and foam on what is drawn between NiDX12BeginWater and NiDX12EndWater.
	float m_fWater = 0.0f;
};
bool NiDX12SetStyle(IDirect3DDevice9* pkDevice, const NiDX12Style& kStyle);
// The hour of the day: how strong the shadows on the ground and the rays are (1: as in the style), and their colors.
struct NiDX12Day
{
	float m_fShadow = 1.0f;
	float m_afShadowColor[3] = { 0.30f, 0.28f, 0.45f };
	float m_fRays = 1.0f;
	float m_afRaysColor[3] = { 1.0f, 0.93f, 0.78f };
};
bool NiDX12SetDay(IDirect3DDevice9* pkDevice, const NiDX12Day& kDay);
// Around the drawing of the opaque objects: from Begin on, the skinned ones are kept; Cast then darkens what is behind them
// on the way of the light. afDirection: of the light, afCenter and fRadius: where there are shadows, fFogStart and
// fFogEnd: the distances where they fade. The ambient occlusion is drawn by Cast too. False without m_fCast and
// m_fOcclusion, or with Direct3D 9.
bool NiDX12BeginShadows(IDirect3DDevice9* pkDevice, const float afDirection[3], const float afCenter[3], float fRadius);
bool NiDX12CastShadows(IDirect3DDevice9* pkDevice, float fFogStart, float fFogEnd);
// Before NiDX12BeginShadows, each frame where the scenery has shadows. True when its map has to be drawn again (the place or
// the light moved, or it is old): then the scenery is drawn with a parallel camera on the way of the light, which makes only
// the map and nothing on the picture, until NiDX12EndScenery. False without m_fScenery or with Direct3D 9.
bool NiDX12BeginScenery(IDirect3DDevice9* pkDevice, const float afDirection[3], const float afCenter[3]);
void NiDX12EndScenery(IDirect3DDevice9* pkDevice);
// The rays of the sun, the smooth edges and the glow, once the scene is drawn and before the interface. False without
// m_fRays, m_fEdges and m_fBloom, or with Direct3D 9. afDirection: of the light.
bool NiDX12DrawLast(IDirect3DDevice9* pkDevice, const float afDirection[3]);
// What is drawn next, until NiDX12EndKind. False when the style has nothing for it, or with Direct3D 9.
enum NiDX12Kind { NIDX12_KIND_NONE, NIDX12_KIND_PLANT, NIDX12_KIND_HAIR, NIDX12_KIND_FACE, NIDX12_KINDS };
bool NiDX12BeginKind(IDirect3DDevice9* pkDevice, NiDX12Kind eKind, float fSeconds);
void NiDX12EndKind(IDirect3DDevice9* pkDevice);
// Around the drawing of the surfaces of the water, after all that is under it. afDirection: of the light. False without
// m_fWater or with Direct3D 9.
bool NiDX12BeginWater(IDirect3DDevice9* pkDevice);
bool NiDX12EndWater(IDirect3DDevice9* pkDevice, const float afDirection[3], float fSeconds, float fFogStart, float fFogEnd);
// The storms and the mists (blended particles, drawn after the objects): at most NIDX12_VEILS spheres, x y z and radius.
// The effects of the style fade behind them: else they would show who is hidden in a storm. 0 spheres: none.
enum { NIDX12_VEILS = 8 };
bool NiDX12SetVeils(IDirect3DDevice9* pkDevice, const float (*pafSpheres)[4], unsigned int uiCount);

bool NiDX12GetStats(IDirect3DDevice9* pkDevice, NiDX12Stats& kStats);
bool NiDX12GetNative(IDirect3DDevice9* pkDevice, NiDX12Native& kNative);

#endif
