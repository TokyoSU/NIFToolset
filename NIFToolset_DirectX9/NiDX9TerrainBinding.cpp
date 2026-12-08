#include "NiD3DRendererPCH.h"
#include "NiDX9TerrainBinding.h"
#include "NiDX9SourceTextureData.h"
#include <NiExtendedMaterial.h>
#include <NiFloatsExtraData.h>
#include <cmath>
#include <cstring>

NiDX9TerrainBinding::NiDX9TerrainBinding()
    : m_bHasLast(false), m_kTerrainInfoName("TerrainInfo"),
      m_kTerrainLayerDataName("TerrainLayerData")
{
    std::memset(m_afLast, 0, sizeof(m_afLast));
}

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

// Called for every terrain draw, every frame. Plain float arrays, memcpy and
// memcmp instead of std::array / std::min / std::copy_n / operator==, which
// are out-of-line calls in Debug (the nested std::array compare alone was
// ~35 x 4 calls per draw). Same output as before.
NiSourceTexture *NiDX9TerrainBinding::GetParameters(NiDX9Renderer &renderer,
                                                    const NiRenderCallContext &context,
                                                    const NiExtendedMaterial &material)
{
    float params[PARAMETER_ROWS][4];
    std::memset(params, 0, sizeof(params));

    unsigned int available = NiExtendedMaterial::MAX_TERRAIN_LAYERS;
    bool wrapPadded = false;
    for (unsigned int slot = 0; slot < 2; ++slot)
    {
        NiSourceTexture *source = GetSource(context, material, slot);
        if (!source || (!source->GetRendererData() && !renderer.PrecacheTexture(source)))
            return nullptr;
        const NiDX9SourceTextureData *data =
            static_cast<NiDX9SourceTextureData *>(source->GetRendererData());
        if (!data || !data->GetWidth() || !data->GetHeight())
            return nullptr;
        const auto &layout = data->GetAtlasLayout();
        if (slot == 0)
            wrapPadded = layout.wrapPadded;
        if (layout.layers < available)
            available = layout.layers;
        float *row = params[1 + slot];
        row[0] = float(layout.columns);
        row[1] = float(layout.rows);
        row[2] = 1.f / (layout.width ? layout.width : data->GetWidth());
        row[3] = 1.f / (layout.height ? layout.height : data->GetHeight());
    }

    const NiRenderObject *mesh = context.m_pkMesh;
    unsigned int infoCount = 0;
    float *info = nullptr;
    if (NiFloatsExtraData *extra =
            NiDynamicCast(NiFloatsExtraData, mesh->GetExtraData(m_kTerrainInfoName)))
        extra->GetArray(infoCount, info);
    unsigned int count = 0;
    float *extra = nullptr;
    if (NiFloatsExtraData *layerExtra =
            NiDynamicCast(NiFloatsExtraData, mesh->GetExtraData(m_kTerrainLayerDataName)))
        layerExtra->GetArray(count, extra);

    float *row0 = params[0];
    row0[0] = float(material.GetTerrainLayerCount());
    row0[1] = 0.f;
    row0[2] = 0.001f;
    row0[3] = 0.f;
    if (info)
        std::memcpy(row0, info, sizeof(float) * (infoCount < 4u ? infoCount : 4u));
    row0[3] = wrapPadded ? 1.f : 0.f; // DX9 diffuse atlas layout
    if (extra && row0[0] <= 0)
        row0[0] = float(count / 4);
    if (std::isfinite(row0[0]))
    {
        float layers = std::floor(row0[0] + 0.5f);
        if (layers < 0.f)
            layers = 0.f;
        if (layers > float(available))
            layers = float(available);
        row0[0] = layers;
    }
    else
    {
        row0[0] = 0.f;
    }
    if (row0[1] < 0.f)
        row0[1] = 0.f;
    if (row0[2] < 0.001f)
        row0[2] = 0.001f;

    const unsigned int layerCount = static_cast<unsigned int>(row0[0]);
    const NiPoint4 *layerData = material.GetTerrainLayerData();
    const unsigned int extraLayers = extra ? count / 4 : 0;
    for (unsigned int i = 0; i < layerCount; ++i)
    {
        float *row = params[3 + i];
        if (i < extraLayers)
        {
            std::memcpy(row, extra + 4 * i, sizeof(float) * 4);
        }
        else
        {
            const NiPoint4 &v = layerData[i];
            row[0] = v.X();
            row[1] = v.Y();
            row[2] = v.Z();
            row[3] = v.W();
        }
    }

    if (m_texture && m_bHasLast && std::memcmp(params, m_afLast, sizeof(params)) == 0)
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
    std::memcpy(lock.pBits, params, sizeof(params));
    if (FAILED(texture->UnlockRect(0)))
        return nullptr;
    std::memcpy(m_afLast, params, sizeof(params));
    m_bHasLast = true;
    return m_texture;
}
