#pragma once

#include <NiSourceTexture.h>
#include <array>

class NiDX9Renderer;
class NiExtendedMaterial;
class NiRenderCallContext;

class NiDX9TerrainBinding : public NiMemObject
{
  public:
    static NiSourceTexture *GetSource(const NiRenderCallContext &context,
                                      const NiExtendedMaterial &material, unsigned int slot);
    NiSourceTexture *GetParameters(NiDX9Renderer &renderer, const NiRenderCallContext &context,
                                   const NiExtendedMaterial &material);

  private:
    // Three atlas/control texels followed by up to 32 layer vectors.
    using Parameters = std::array<std::array<float, 4>, 35>;
    Parameters m_last{};
    NiSourceTexturePtr m_texture;
};
