#include "NiD3DRendererPCH.h"
#include "NiDX9TerrainBinding.h"
#include "NiDX9SourceTextureData.h"
#include <NiExtendedMaterial.h>
#include <NiFloatsExtraData.h>
#include <algorithm>
#include <cmath>

NiSourceTexture *NiDX9TerrainBinding::GetSource(const NiRenderCallContext &context,
                                                const NiExtendedMaterial &material,
                                                unsigned int slot)
{
    const auto *prop = context.m_pkState ? context.m_pkState->GetTexturing() : nullptr;
    const auto *map =
        prop && slot < prop->GetShaderArrayCount() ? prop->GetShaderMap(slot) : nullptr;
    if (map && map->GetTexture())
        return NiDynamicCast(NiSourceTexture, map->GetTexture());
    return slot == 0 ? material.GetTerrainTextureArray() : material.GetTerrainAlphaArray();
}

NiSourceTexture *NiDX9TerrainBinding::GetParameters(NiDX9Renderer &renderer,
                                                    const NiRenderCallContext &context,
                                                    const NiExtendedMaterial &material)
{
    Parameters params{};
    unsigned int available = NiExtendedMaterial::MAX_TERRAIN_LAYERS;
    bool wrapPadded = false;
    for (unsigned int slot = 0; slot < 2; ++slot)
    {
        auto *source = GetSource(context, material, slot);
        if (!source || (!source->GetRendererData() && !renderer.PrecacheTexture(source)))
            return nullptr;
        const auto *data = static_cast<NiDX9SourceTextureData *>(source->GetRendererData());
        if (!data || !data->GetWidth() || !data->GetHeight())
            return nullptr;
        const auto &layout = data->GetAtlasLayout();
        if (slot == 0)
            wrapPadded = layout.wrapPadded;
        available = std::min(available, layout.layers);
        params[1 + slot] = {float(layout.columns), float(layout.rows),
                            1.f / (layout.width ? layout.width : data->GetWidth()),
                            1.f / (layout.height ? layout.height : data->GetHeight())};
    }
    const auto read = [&](const char *name, unsigned int &count) -> const float * {
        auto *extra = NiDynamicCast(NiFloatsExtraData, context.m_pkMesh->GetExtraData(name));
        float *values = nullptr;
        count = 0;
        if (extra)
            extra->GetArray(count, values);
        return values;
    };
    params[0] = {float(material.GetTerrainLayerCount()), 0.f, 0.001f, 0.f};
    unsigned int count;
    if (auto *values = read("TerrainInfo", count))
        std::copy_n(values, std::min(4u, count), params[0].begin());
    params[0][3] = wrapPadded ? 1.f : 0.f; // DX9 diffuse atlas layout
    const float *extra = read("TerrainLayerData", count);
    if (extra && params[0][0] <= 0)
        params[0][0] = float(count / 4);
    params[0][0] = std::isfinite(params[0][0])
                       ? std::clamp(std::floor(params[0][0] + 0.5f), 0.f, float(available))
                       : 0.f;
    params[0][1] = std::max(0.f, params[0][1]);
    params[0][2] = std::max(0.001f, params[0][2]);
    for (unsigned int i = 0; i < static_cast<unsigned int>(params[0][0]); ++i)
    {
        const auto &v = material.GetTerrainLayerData()[i];
        params[3 + i] = {v.X(), v.Y(), v.Z(), v.W()};
        if (extra && i < count / 4)
            std::copy_n(extra + 4 * i, 4, params[3 + i].begin());
    }
    if (m_texture && params == m_last)
        return m_texture;
    if (!m_texture)
        m_texture = NiDX9SourceTextureData::CreateTerrainParameters(&renderer);
    if (!m_texture)
        return nullptr;
    auto *data = static_cast<NiDX9SourceTextureData *>(m_texture->GetRendererData());
    auto *texture = static_cast<IDirect3DTexture9 *>(data->GetD3DTexture());
    D3DLOCKED_RECT lock{};
    if (FAILED(texture->LockRect(0, &lock, nullptr, 0)))
        return nullptr;
    std::memcpy(lock.pBits, params.data(), sizeof(params));
    if (FAILED(texture->UnlockRect(0)))
        return nullptr;
    m_last = params;
    return m_texture;
}
