#pragma once

#include <d3d9.h>
#include <span>

class NiPixelData;

struct NiDX9AtlasLayout
{
    unsigned int columns = 1, rows = 1, layers = 1;
    unsigned int width = 0, height = 0;
    bool wrapPadded = false;
};

// Returned managed textures transfer one COM reference to the caller.
IDirect3DTexture9 *NiDX9LoadDDSAtlas(IDirect3DDevice9 *device, std::span<const unsigned char> file,
                                     unsigned int skip, bool wrapDiffuse, NiDX9AtlasLayout &layout);
IDirect3DTexture9 *NiDX9LoadPixelAtlas(IDirect3DDevice9 *device, const NiPixelData &pixels,
                                       unsigned int skip, bool wrapDiffuse, NiDX9AtlasLayout &layout);
