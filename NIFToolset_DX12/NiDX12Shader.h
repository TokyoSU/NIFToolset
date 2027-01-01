// The shaders of Direct3D 9 (bytecode of the models 1.1 to 3.0) written again in HLSL for Direct3D 12.
#pragma once
#ifndef NIDX12SHADER_H
#define NIDX12SHADER_H

#include <cstdint>
#include <string>
#include <vector>

struct NiDX12ShaderInput
{
	uint8_t m_ucUsage = 0;   // D3DDECLUSAGE
	uint8_t m_ucIndex = 0;
	uint8_t m_ucRegister = 0;
};

// What the bytecode says, once for each shader.
struct NiDX12ShaderInfo
{
	bool m_bPixel = false;
	uint32_t m_uiMajor = 0, m_uiMinor = 0;
	std::vector<NiDX12ShaderInput> m_kInputs;    // vertex shader: what is read from the vertices
	uint32_t m_uiSamplers = 0;                   // the samplers read, one bit each
	uint8_t m_aucSamplerType[20] = {};           // 2 = 2D, 3 = cube, 4 = volume
	uint32_t m_uiConstants = 0;                  // float constants to send
	bool m_bMisc = false;                        // integer or boolean constants
	bool m_bFogOut = false;
	uint32_t m_uiColorOut = 0;
	bool m_bToon = false;                        // vertex shader of a skinned object lit by a directional light
	std::string m_kBody;                         // HLSL of the main function, without what the variants add
	std::string m_kError;
};

enum NiDX12PixelVariant : uint32_t
{
	NIDX12_PS_ALPHA_MASK = 0xF,   // D3DCMPFUNC of the alpha test, 0 = none
	NIDX12_PS_FLAT = 0x10,
	NIDX12_PS_FOG_VERTEX = 0x20,  // fog factor of the vertices
	NIDX12_PS_FOG_LINEAR = 0x40,  // fog by the depth of the pixel
	NIDX12_PS_FOG_EXP = 0x80,
	NIDX12_PS_FOG_EXP2 = 0x100,
	NIDX12_PS_TOON = 0x200,       // the soft shadows and the edges of the characters
	NIDX12_PS_OUTLINE = 0x400,    // their second drawing, larger and dark
	NIDX12_PS_SHADOW = 0x800,     // their drawing from the light: the alpha test alone
	NIDX12_PS_HAIR = 0x8000,      // with NIDX12_PS_TOON: a shine
	NIDX12_PS_FACE = 0x10000,     // with NIDX12_PS_TOON: softer shadows
	NIDX12_PS_WIND = 0x4000,      // plants moved by the wind: only for the vertices
	NIDX12_PS_SCENERY = 0x2000,   // the scenery from the light: as the shadow, without what the characters give
	NIDX12_PS_WATER = 0x1000      // the second drawing of the water, a shader of its own
};

struct NiDX12VertexVariant
{
	uint32_t m_uiScale255 = 0;    // one bit for each input: bytes given to the shader as 0 to 255
	uint32_t m_uiScale32767 = 0;  // shorts given as integers
	uint32_t m_uiClipPlanes = 0;
	uint32_t m_uiToon = 0;        // 1: gives the light and the normal, 2: the outline, 3: seen from the light
	uint32_t m_uiWind = 0;        // a plant moved by the wind
};

bool NiDX12ParseShader(const uint32_t* puiCode, NiDX12ShaderInfo& kInfo);
size_t NiDX12ShaderSize(const uint32_t* puiCode);  // in 32-bit words, with the end token

std::string NiDX12VertexHLSL(const NiDX12ShaderInfo& kInfo, const NiDX12VertexVariant& kVariant);
std::string NiDX12PixelHLSL(const NiDX12ShaderInfo& kInfo, uint32_t uiVariant);

// The part common to all the shaders: constants, textures, what goes from the vertices to the pixels.
extern const char* const NIDX12_HLSL_COMMON;
extern const char* const NIDX12_WATER_PS;
// The end of a pixel shader: alpha test and fog on "color".
std::string NiDX12PixelEnd(uint32_t uiVariant);

// Compiled, or read from the cache on disk. bNew is true when it had to be compiled.
bool NiDX12Compile(const std::string& kSource, const char* pcProfile, std::vector<uint8_t>& kCode, bool& bNew,
	std::string& kError);

bool NiDX12CompilerReady();

uint64_t NiDX12Hash(const void* pvData, size_t uiSize, uint64_t uiSeed = 0);

#endif
