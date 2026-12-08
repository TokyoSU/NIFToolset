#pragma once

#include <NiSourceTexture.h>
#include <NiFixedString.h>

class NiDX9Renderer;
class NiExtendedMaterial;
class NiRenderCallContext;

class NiDX9TerrainBinding : public NiMemObject
{
  public:
    NiDX9TerrainBinding();

    static NiSourceTexture *GetSource(const NiRenderCallContext &context,
                                      const NiExtendedMaterial &material, unsigned int slot);
    NiSourceTexture *GetParameters(NiDX9Renderer &renderer, const NiRenderCallContext &context,
                                   const NiExtendedMaterial &material);

  private:
    // Three atlas/control texels followed by up to 32 layer vectors.
    enum { PARAMETER_ROWS = 35 };
    float m_afLast[PARAMETER_ROWS][4];
    bool m_bHasLast;
    NiSourceTexturePtr m_texture;

    // Interned once per binding: building an NiFixedString from a const char*
    // goes through the global string table (hash + lock) on every call.
    NiFixedString m_kTerrainInfoName;
    NiFixedString m_kTerrainLayerDataName;
};
