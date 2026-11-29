# Gamebryo import for Blender

The Windows add-on adds **File → Import → Gamebryo (.kfm, .kf, .nif)** in Blender 5.2. Each import creates a collection. Select one of its objects and open **3D Viewport → Sidebar → NIFToolset** to switch the entire monster to a clip.

| Input | Result |
| --- | --- |
| KFM | Reads the manifest, opens its referenced model, and loads each referenced KF once. |
| KF | Opens the animation with the matching NIF from the same directory or the adjacent model directory. The companion NIF and texture folder can also be selected explicitly. |
| NIF | Opens the scene and its embedded sequences or attached controllers. Select **Choose an animation KF** to add an external clip set. |

Each clip uses one Blender Action. Its slots animate the armature, auxiliary objects, visibility, and material node trees together. Blender adds a numeric suffix when two imported assets have identically named clips. The panel selects actions belonging to the selected collection.

## Geometry and materials

The native reader uses NIFToolset to read the source files and evaluate animation. A temporary glTF scene carries the skeleton into Blender. A separate indexed mesh buffer carries the source geometry, skinning, normals, and base UVs so coincident vertices stay distinct. Blender reads the original textures and packs the loaded images into the scene. The importer handles base-map UV offset, rotation and scale, material color, alpha, and stepped mesh visibility. Effect curves are sampled at 30 Hz. KFM uses the neighboring **model**, **animation**, and **texture** layout automatically. The standalone KF and NIF file choosers offer checkboxes for an explicit companion and a custom texture folder. Confirm the asset first. Blender then opens each requested picker in order. When a KF has no discoverable companion, the NIF picker opens automatically.

Each collection points to two Blender Text datablocks in its custom properties. The mesh report compares native vertex counts, strip/list primitive counts, decoded triangles, distinct triangles, and actual Blender mesh counts. The source inventory records the input paths and the packed source datablocks. The archive uses zlib and Base85 and preserves the original file bytes. The inventory indexes every serialized block in Grand Fantasia's little-endian 20.2.0.8 and 20.3.0.9 streams. Legacy shape counts are independently read from the original geometry-data blocks before the Blender mesh comparison.

## Node coverage

Packaging generates the type catalog from the repository's NiTypeMask enum. Scene nodes retain their hierarchy and runtime type as object or bone properties. The reader includes inactive switch and LOD branches. Cameras and punctual lights have Blender representations. Engine services, dynamic LOD selection, particle simulation, custom shaders, and other Gamebryo runtime behavior have incomplete Blender equivalents. An archived class or a type tag alone does not establish visual parity.

## Build and install

With a configured Windows NIFToolset build that enables AssimpExporter, run the following from the repository root.

```powershell
cmake --build "Build/x64-debug (local)" --target NifBlenderReader
python Blender/package_addon.py "Build/x64-debug (local)"
```

Use **Preferences → Add-ons → Install from Disk** and select the resulting **NIFToolset-Blender.zip** from the build directory. The local debug package uses the Visual Studio debug runtime. Use a release build to package for other Windows machines and provide its matching MSVC runtime.

The Blender regression script exercises all three input types, one Action per clip, visibility, topology counts, and save/reopen behavior. With the add-on enabled, run Blender in background mode with `--python-exit-code 1 --python Blender/tests/import_monsters.py -- <monster-directory>`.
