# bgfx renderer port status

This file tracks the renderer migration independently from the legacy Direct3D source that remains in the repository.

## Implemented

- [x] `BgfxRenderer` derives from `NiRenderer` and is installed as the active renderer.
- [x] SDL3 native-window integration through `NiApplication`.
- [x] bgfx initialize/reset/frame/shutdown lifecycle.
- [x] Default Gamebryo back-buffer/depth-buffer objects and render-target group.
- [x] Secondary native-window render-target groups.
- [x] Per-render-pass bgfx view allocation and framebuffer binding.
- [x] Camera, viewport, perspective, orthographic, and screen-space transforms.
- [x] Source 2D textures and cube maps.
- [x] DXT1/BC1, DXT3/BC2, DXT5/BC3 uploads plus conversion of unsupported source layouts to RGBA32.
- [x] Source pixel/palette revision tracking and mip-skip refresh.
- [x] Dynamic textures with lock/staging/upload.
- [x] Rendered 2D textures, rendered cube maps, and depth/stencil textures.
- [x] Render-target framebuffer assembly.
- [x] Offscreen blit and readback used by snapshot generation.
- [x] Common Gamebryo vertex POSITION/TEXCOORD/COLOR formats and 16/32-bit index streams.
- [x] Triangles, triangle strips, lines, line strips, and points.
- [x] World transforms.
- [x] Z test/write, alpha blend/test, culling, and stencil operations.
- [x] Texture clamp/filter modes and anisotropic sampler request.
- [x] Base-map UV-set selection and `NiTextureTransform`.
- [x] Base texture `REPLACE`, `DECAL`, and `MODULATE` apply modes.
- [x] `NiVertexColorProperty` source-mode handling.
- [x] Build-time shader compilation through the bgfx CMake package's `shaderc` target.
- [x] Runtime shader lookup for build trees and installed executable layouts.
- [x] Legacy D3D renderer targets removed from the active bgfx build dependency chain.

- [x] Persistent mesh vertex/index buffers and revision-aware transform buffers for hardware-instanced meshes.
- [x] Hardware instancing is advertised when the backend supports it and the instanced material program is available. Empty visible transform regions skip geometry preparation.
- [x] Hardware skinning is advertised when both regular and shadow skinning programs are available.
- [x] Camera-facing particle quads can share quad geometry and use per-particle instance data.
- [x] Shadow-write shader selection, triangle wireframe edge generation, scaled copies, and native-window screenshot capture have renderer paths.

- [x] Standard forward lighting for regular, instanced and skinned meshes, including layered `NiExtendedMaterial`. Eligible materials interpolate vertex lighting. Forced per-pixel lighting, bound dynamic shadows and tangent-space maps use fragment lighting. The forward pass supports ambient light and up to eight dynamic lights per draw.

- [x] Standard texture stages and layered extended terrain. Parallax displaces maps sharing its generated UV set, bump maps offset environment lookup coordinates, and the material controls texture-stage saturation. Soft-particle depth reserves sampler 15 during projected-effect and shadow allocation.

- [x] Standard material fog. Linear eye-depth and radial range fog use a clamped, interpolated vertex factor. Projected fog maps blend after glow and specular, before property fog. Zero fog depth or maximum fog disables property fog. The standard material descriptor omits vertex-alpha fog.

- [x] Light-prepass material dispatch for standard, terrain, decoration and layered extended materials. The depth/normal pass feeds light-volume accumulation and the final material pass. Extended material swaps retain the original terrain arrays. Transparent and other forward-only objects use the render click's forward pass.

## Remaining parity work

- [ ] **Backend coverage.** The shader build and lookup support Metal. Cross-compilation can be enabled with `NIBGFX_BUILD_METAL_SHADERS`. Native Metal window integration and device validation remain open. The installed bgfx headers expose no WebGPU renderer type.

## Validation notes

D3D11 software-rasterizer readbacks exercised the standard and two-layer extended shaders with ordinary, instanced and skinned vertices. With a point light near the center of a triangle, all six combinations returned red 251/255 for fragment lighting and 53/255 for vertex lighting. Instanced extended terrain also passed directional, spot, ambient-plus-emissive and zero-shininess specular checks. These tests set shader uniforms directly. Game-scene comparisons against the legacy renderer are still pending.

D3D11 offscreen shader readbacks matched calculated colors with all 16 sampler stages bound, for ordinary, instanced and skinned draws using standard and 32-layer extended materials. Patterned-texture readbacks also verified shared-UV parallax, isolated transformed UVs and bump-offset environment sampling on both materials. These tests bind stage inputs directly. Full-scene sampler allocation and visual comparison against the legacy renderer remain unverified.

D3D11 software-rasterizer readbacks compared the shader output with the legacy fog equations using a triangle with different radial distances at its vertices. Disabled fog, midrange eye-depth fog, interpolated range fog and both clamped endpoints passed over a projected fog map for standard and 32-layer extended materials, with ordinary, instanced and skinned vertices. These are equation-based comparisons; matching captures from the legacy renderer remain unavailable.

An MSVC x64 Debug integration scene exercised `NiLPPViewRenderClick::Render`, the material swaps, offscreen depth/stencil and color targets, a directional light, and final readback. A half-red emissive surface under half-green light returned RGB (127, 127, 0) with three draws. Separate D3D11 three-pass fixtures covered standard, layered extended, decoration and terrain shader programs with ordinary, instanced and skinned inputs. A production map comparison is still pending.

The source tree is Windows/Gamebryo specific, so a definitive validation build should be performed with MSVC on Windows and the manifest dependencies installed through vcpkg. CMake is structured so `bgfx[tools]` supplies both the runtime library and shader compiler used by `NiBgfxShaders`.
