#include "NiD3DRendererPCH.h"
#include "NiDX9TextureAtlas.h"
#include "NiDX9PixelFormat.h"
#include <NiPixelData.h>
#include <dxgiformat.h>
#include <algorithm>
#include <bit>
#include <cstring>

namespace
{
struct AtlasFormat
{
    D3DFORMAT native = D3DFMT_UNKNOWN;
    unsigned int block = 1, bytes = 0;
    bool bc4 = false;
};

AtlasFormat GetFormat(unsigned int dxgi)
{
    switch (dxgi)
    {
    case DXGI_FORMAT_BC1_UNORM:
    case DXGI_FORMAT_BC1_UNORM_SRGB:
        return {D3DFMT_DXT1, 4, 8};
    case DXGI_FORMAT_BC2_UNORM:
    case DXGI_FORMAT_BC2_UNORM_SRGB:
        return {D3DFMT_DXT3, 4, 16};
    case DXGI_FORMAT_BC3_UNORM:
    case DXGI_FORMAT_BC3_UNORM_SRGB:
        return {D3DFMT_DXT5, 4, 16};
    case DXGI_FORMAT_BC4_UNORM:
        return {D3DFMT_L8, 4, 8, true};
    case DXGI_FORMAT_R8_UNORM:
        return {D3DFMT_L8, 1, 1};
    case DXGI_FORMAT_R8G8B8A8_UNORM:
    case DXGI_FORMAT_R8G8B8A8_UNORM_SRGB:
        return {D3DFMT_A8B8G8R8, 1, 4};
    case DXGI_FORMAT_B8G8R8A8_UNORM:
    case DXGI_FORMAT_B8G8R8A8_UNORM_SRGB:
        return {D3DFMT_A8R8G8B8, 1, 4};
    default:
        return {};
    }
}

void DecodeBC4(const unsigned char *src, unsigned char *dst, unsigned int pitch, unsigned int width,
               unsigned int height)
{
    unsigned char v[8] = {src[0], src[1], 0, 0, 0, 0, 0, 255};
    const int steps = v[0] > v[1] ? 7 : 5;
    for (int i = 1; i < steps; ++i)
        v[i + 1] = static_cast<unsigned char>(((steps - i) * v[0] + i * v[1]) / steps);
    uint64_t bits = 0;
    std::memcpy(&bits, src + 2, 6);
    for (unsigned int y = 0; y < height; ++y)
        for (unsigned int x = 0; x < width; ++x)
            dst[y * pitch + x] = v[(bits >> (3 * (4 * y + x))) & 7];
}

template <class GetMip>
IDirect3DTexture9 *Upload(IDirect3DDevice9 *device, unsigned int width, unsigned int height,
                          unsigned int layers, unsigned int mips, unsigned int skip,
                          AtlasFormat fmt, bool wrapDiffuse, NiDX9AtlasLayout &layout, GetMip getMip)
{
    if (!fmt.bytes || !width || !height || !layers || !mips || width > 16384 || height > 16384 ||
        layers > 2048 || mips > static_cast<unsigned int>(std::bit_width(std::max(width, height))))
        return nullptr;

    D3DCAPS9 caps{};
    if (FAILED(device->GetDeviceCaps(&caps)))
        return nullptr;
    unsigned int cols = 1;
    while (cols * cols < layers)
        cols *= 2;
    const unsigned int rows = std::bit_ceil((layers + cols - 1) / cols);
    // A 2x2 periodic copy per diffuse slice gives half a tile of wrap
    // padding on every side of the sampling window, even at the last BC mip.
    const bool padded = wrapDiffuse && layers > 1 && !fmt.bc4;
    const unsigned int copies = padded ? 2u : 1u;
    const unsigned int atlasCols = cols * copies;
    const unsigned int atlasRows = rows * copies;
    skip = std::min(skip, mips - 1);
    while (skip + 1 < mips && (std::max(1u, width >> skip) * atlasCols > caps.MaxTextureWidth ||
                               std::max(1u, height >> skip) * atlasRows > caps.MaxTextureHeight))
        ++skip;
    const unsigned int w0 = std::max(1u, width >> skip), h0 = std::max(1u, height >> skip);
    if (w0 * atlasCols > caps.MaxTextureWidth || h0 * atlasRows > caps.MaxTextureHeight)
        return nullptr;

    // Each tile must occupy whole blocks at every uploaded level. Stop before
    // the hardware would combine two independent slices into the same mip.
    unsigned int levels = 0;
    for (unsigned int l = skip; l < mips; ++l)
    {
        unsigned int w = std::max(1u, width >> l), h = std::max(1u, height >> l);
        if ((w0 * atlasCols >> levels) != w * atlasCols || (h0 * atlasRows >> levels) != h * atlasRows ||
            (!fmt.bc4 && fmt.block == 4 && ((w | h) & 3)))
            break;
        ++levels;
    }
    IDirect3DTexture9 *tex = nullptr;
    if (!levels || FAILED(device->CreateTexture(w0 * atlasCols, h0 * atlasRows, levels, 0, fmt.native,
                                                D3DPOOL_MANAGED, &tex, nullptr)))
        return nullptr;
    for (unsigned int l = 0; l < levels; ++l)
    {
        unsigned int w = std::max(1u, w0 >> l), h = std::max(1u, h0 >> l);
        unsigned int bw = (w + fmt.block - 1) / fmt.block, bh = (h + fmt.block - 1) / fmt.block;
        D3DLOCKED_RECT lock{};
        if (FAILED(tex->LockRect(l, &lock, nullptr, 0)))
        {
            tex->Release();
            return nullptr;
        }
        bool valid = true;
        for (unsigned int slice = 0; slice < layers; ++slice)
        {
            auto src = getMip(slice, l + skip);
            const unsigned int pitch = bw * fmt.bytes;
            if (src.size() < size_t(pitch) * bh)
            {
                valid = false;
                break;
            }
            unsigned char *dst = static_cast<unsigned char *>(lock.pBits);
            if (fmt.bc4)
            {
                dst += size_t(slice / cols) * h * lock.Pitch + (slice % cols) * w;
                for (unsigned int y = 0; y < bh; ++y)
                    for (unsigned int x = 0; x < bw; ++x)
                        DecodeBC4(src.data() + y * pitch + x * 8, dst + 4 * y * lock.Pitch + 4 * x,
                                  lock.Pitch, std::min(4u, w - 4 * x), std::min(4u, h - 4 * y));
            }
            else
            {
                dst += size_t(slice / cols) * copies * bh * lock.Pitch +
                       size_t(slice % cols) * copies * pitch;
                for (unsigned int row = 0; row < copies * bh; ++row)
                {
                    const auto* sourceRow = src.data() + size_t(row % bh) * pitch;
                    auto* destRow = dst + size_t(row) * lock.Pitch;
                    std::memcpy(destRow, sourceRow, pitch);
                    if (padded)
                        std::memcpy(destRow + pitch, sourceRow, pitch);
                }
            }
        }
        tex->UnlockRect(l);
        if (!valid)
        {
            tex->Release();
            return nullptr;
        }
    }
    layout = {cols, rows, layers, w0, h0, padded};
    return tex;
}
} // namespace

IDirect3DTexture9 *NiDX9LoadDDSAtlas(IDirect3DDevice9 *device, std::span<const unsigned char> data,
                                     unsigned int skip, bool wrapDiffuse, NiDX9AtlasLayout &layout)
{
    unsigned int header[37];
    if (data.size() < sizeof(header))
        return nullptr;
    std::memcpy(header, data.data(), sizeof(header));
    if (header[0] != MAKEFOURCC('D', 'D', 'S', ' ') || header[1] != 124 || header[19] != 32 ||
        header[21] != MAKEFOURCC('D', 'X', '1', '0') || header[33] != 3 || (header[34] & 4))
        return nullptr;
    const unsigned int width = header[4], height = header[3], layers = header[35],
                       mips = std::max(1u, header[7]);
    const AtlasFormat fmt = GetFormat(header[32]);
    if (!fmt.bytes || !width || !height || width > 16384 || height > 16384 || !layers ||
        layers > 2048 || mips > static_cast<unsigned int>(std::bit_width(std::max(width, height))))
        return nullptr;
    size_t offsets[17]{};
    for (unsigned int l = 0; l < mips; ++l)
    {
        const size_t bw = (std::max(1u, width >> l) + fmt.block - 1) / fmt.block;
        const size_t bh = (std::max(1u, height >> l) + fmt.block - 1) / fmt.block;
        offsets[l + 1] = offsets[l] + bw * bh * fmt.bytes;
    }
    data = data.subspan(sizeof(header));
    if (data.size() / layers < offsets[mips])
        return nullptr;
    return Upload(device, width, height, layers, mips, skip, fmt, wrapDiffuse, layout,
                  [&](unsigned int s, unsigned int l) {
                      return data.subspan(s * offsets[mips] + offsets[l],
                                          offsets[l + 1] - offsets[l]);
                  });
}

IDirect3DTexture9 *NiDX9LoadPixelAtlas(IDirect3DDevice9 *device, const NiPixelData &pixels,
                                       unsigned int skip, bool wrapDiffuse, NiDX9AtlasLayout &layout)
{
    D3DFORMAT native = NiDX9PixelFormat::DetermineD3DFormat(pixels.GetPixelFormat());
    AtlasFormat fmt{native, 1, pixels.GetPixelStride()};
    if (native == D3DFMT_DXT1)
        fmt = {native, 4, 8};
    else if (native == D3DFMT_DXT3 || native == D3DFMT_DXT5)
        fmt = {native, 4, 16};
    if (native == D3DFMT_UNKNOWN)
        return nullptr;
    return Upload(device, pixels.GetWidth(), pixels.GetHeight(), pixels.GetNumFaces(),
                  pixels.GetNumMipmapLevels(), skip, fmt, wrapDiffuse, layout,
                  [&](unsigned int s, unsigned int l) {
                      return std::span(pixels.GetPixels(l, s), pixels.GetSizeInBytes(l, s));
                  });
}
