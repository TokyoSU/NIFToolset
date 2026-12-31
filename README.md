<div align="center">

# NIFToolset

**C++ libraries for loading, animating, and rendering Gamebryo assets on Windows.**

Work with NIF scene graphs, KF animation sequences, and KFM animation data. The bgfx and Direct3D 9 renderers connect those assets to a native application window.

![Language](https://img.shields.io/badge/C%2B%2B-20-00599C)
![Platform](https://img.shields.io/badge/Windows-x86%20%7C%20x64-0078D4)
![Renderer](https://img.shields.io/badge/Renderer-bgfx%20%7C%20Direct3D%209-59636E)

</div>

---

## Features

- **Asset loading and animation** — Read scene objects with `NiStream`, manage KFM data with `NiKFMTool`, and attach animation controllers to scene objects.
- **Rendering** — Draw meshes and particles with bgfx. The renderer supports offscreen render targets, cube maps, depth and stencil state, and texture readback.
- **Direct3D 12** — Draw the Direct3D 9 renderer with Direct3D 12 through `NIFToolset_DX12`: same materials and same picture, less work for the processor. Call `NiDX9Renderer::SetDirect3DCreate(NiDX12Create9)` before the first `NiDX9Renderer::Create`. It needs a card with resource binding tier 2; multisampling, volume textures, state blocks and the fixed pipeline (used by Dear ImGui) are not done.
- **Image formats** — Load BMP, TGA, SGI, and DDS textures through the image readers in `NIFToolset_Main`.
- **Scene queries** — Use collision bounds and picking to query geometry, and rooms and portals to cull scene objects.
- **Audio** — Play WAV, OGG, MP3, and FLAC files in 2D or 3D with `NiOpenALAudioSystem`, from memory or streamed from disk.
- **Tool interface** — Draw Dear ImGui windows with docking, notifications and message boxes on Direct3D 9 with `NIFToolset_ImGui`.
- **NIF editor** — Open `.nif`, `.kf` and `.kfm` files with `NIFToolset_NifEditor`, see them in 3D with their animations, change their properties and their materials in nodes, add or remove blocks with a compatibility check, and import `.gltf`, `.glb` and `.fbx` models.
- **Video** — Play MP4 files into a dynamic texture with `NiVideoPlayer`. The pictures follow the audio clock.

---

## Requirements

| Component | Used for |
| --- | --- |
| Visual Studio with Desktop development with C++ | The solution uses MSVC toolset `v145`, C++20, and the Windows SDK. |
| bgfx and bx | The renderer uses bgfx for graphics and bx for math. Its Visual Studio project selects static vcpkg packages. |
| dxsdk-d3dx | The Direct3D 9 project uses the D3DX9 headers, import library, and matching runtime DLLs from vcpkg. |
| openal-soft and libsndfile | `NIFToolset_Audio` uses OpenAL Soft for playback and libsndfile to decode files. Both are static vcpkg packages under the LGPL. |
| Dear ImGui | `NIFToolset_ImGui` uses the docking version of Dear ImGui, a static vcpkg package under the MIT license. |
| Media Foundation | `NIFToolset_Video` decodes with the Media Foundation of Windows. It needs no package. |
| bgfx shader compiler | The shader build expects `shaderc.exe` in `NIFToolset_BgfxRenderer/Shaders/` and needs the matching `bgfx_shader.sh` include. |

EFD builds its own adapted copy of **TinyXML 2.5.3**. It includes SAX callbacks used by the EFD parser. Building EFD requires no separate TinyXML installation. [Bundled TinyXML source](NIFToolset_Efd/efdXML/tinyxml.h)

---

## Building from source

1. Install the C++ toolset and Windows SDK listed above. From a terminal where `vcpkg` is available, install the renderer dependencies for your target and enable Visual Studio integration. For an x64 build, run the following commands.

   ```bat
   vcpkg install bgfx:x64-windows-static dxsdk-d3dx:x64-windows-static openal-soft:x64-windows-static libsndfile:x64-windows-static "imgui[docking-experimental,dx9-binding,win32-binding,freetype]:x64-windows-static"
   vcpkg integrate install
   ```

   For an x86 build, use the `x86-windows-static` triplet for all the packages.

2. Check that `NIFToolset_BgfxRenderer/Shaders/shaderc.exe` exists. If it is missing, copy the shader compiler from your matching bgfx tools build to that path.
3. Open [NIFToolset_Reloaded.slnx](NIFToolset_Reloaded.slnx), choose **Debug** or **Release** and the matching platform, then select **Build → Build Solution**. For x64 Release, you can also run this from a Visual Studio Developer Command Prompt at the repository root.

   ```bat
   msbuild NIFToolset_Reloaded.slnx /m /p:Configuration=Release /p:Platform=x64
   ```

### Build outputs

| Location | Contents |
| --- | --- |
| `Install/Include/` | Headers for applications that use the libraries |
| `Install/Lib/<platform>/<configuration>/` | Static libraries, grouped by `Win32` or `x64` and by build configuration |
| `Install/Bin/Shaders/bgfx/` | Compiled shaders in `dx11`, `glsl`, and `spirv` subdirectories |

If the shader build reports that it cannot find `bgfx_shader.sh`, set the MSBuild property `BgfxShaderIncludeDir` to the **directory containing that file**. [Shader build rules](NIFToolset_BgfxRenderer/BgfxShaders.targets)

---

## Using bgfx

Pass your application's native window handle and its client dimensions to `BgfxRenderer::Create`. To use the default shader layout, copy the generated `Shaders/bgfx/` directory next to your executable, preserving its backend subdirectories.

```cpp
#include "NiBgfxRenderer.h"

// hwnd is the application's HWND. width and height are the client dimensions.
auto* renderer = BgfxRenderer::Create(hwnd, width, height, true);
```

The fourth argument enables vertical sync. To load shaders from another directory, pass its path as the optional fifth argument. [Renderer interface](NIFToolset_BgfxRenderer/NiBgfxRenderer.h)

---

## Using Direct3D 9

Build the **NIFToolset_DirectX9** project and add it as a project reference in your application. It references the EFD, System, Main, Floodgate, and Mesh projects. Use the same architecture and Debug or Release configuration throughout.

In the application's startup translation unit, register the DX9 module alongside the existing engine modules before calling `NiInit()`. Create the renderer before loading meshes so their data streams use the DX9 factory.

```cpp
#include "NiDX9Renderer.h"

static NiDX9RendererSDM dx9Registration;

// After NiInit(), with an existing application window:
NiRendererPtr CreateWindowRenderer(HWND hwnd, unsigned int width, unsigned int height)
{
    return NiDX9Renderer::Create(width, height, NiDX9Renderer::USE_NOFLAGS, hwnd, hwnd);
}
```

Check the returned pointer before rendering. Release scene objects and the renderer before `NiShutdown()`. A standalone statically linked application using EFD's default allocator also needs `EE_USE_DEFAULT_ALLOCATOR` in one source file. [Renderer creation options](NIFToolset_DirectX9/NiDX9Renderer.h) · [Allocator setup](NIFToolset_Efd/efd/DefaultInitializeMemoryManager.h)

The executable needs the matching D3DX runtime even with a static vcpkg triplet. Make `D3DX9_43.dll` and `D3DCompiler_43.dll` available next to the executable or on its DLL search path. For development with Debug libraries use `D3DX9d_43.dll` and the compiler DLL from the triplet's `debug/bin` directory.

---

## Project structure

| Project | Responsibility |
| --- | --- |
| `NIFToolset_Efd` | Foundation types, services, networking, and XML parsing |
| `NIFToolset_System` | Memory, files, threads, and platform utilities |
| `NIFToolset_Main` | Scene graph, streaming, textures, and renderer interfaces |
| `NIFToolset_Mesh` | Meshes, vertex data streams, and modifiers |
| `NIFToolset_Animation` | Animation controllers, sequences, and KFM support |
| `NIFToolset_BgfxRenderer` | bgfx renderer and shader sources |
| `NIFToolset_DirectX9` | Native Direct3D 9 renderer, D3DX shaders, and hardware-instanced mesh submission |
| `NIFToolset_Particle` | Particle systems and simulation |
| `NIFToolset_Collision` | Intersection tests, bounding volumes, and picking |
| `NIFToolset_Portal` | Rooms, portals, and visibility culling |
| `NIFToolset_Floodgate` | Task and data stream processing |

---

## License

The repository includes the [Emergent Game Technologies license notice](LICENSE). Third-party components carry their own notices, including the [TinyXML notice](NIFToolset_Efd/efdXML/tinyxml.h).
