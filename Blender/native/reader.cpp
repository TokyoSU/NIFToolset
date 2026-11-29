#include "ExportNaming.h"
#include "FbxWriter.h"
#include "effects.h"
#include "topology.h"
#include <NiBillboardNode.h>
#include <NiCamera.h>
#include <NiCollisionSDM.h>
#include <NiEvaluatorSPData.h>
#include <NiGeometryConverter.h>
#include <NiLight.h>
#include <NiPSConverter.h>
#include <NiParticleSDM.h>
#include <NiPortalSDM.h>
#include <NiScratchPad.h>
#include <NiSpotLight.h>
#include <NiStaticDataManager.h>
#include <NiSwitchNode.h>
#include <NiTextureTransform.h>
#include <NiTriBasedGeom.h>
#include <assimp/Exporter.hpp>
#include <assimp/postprocess.h>
#include <cstdlib>
#include <efd/DefaultInitializeMemoryManager.h>
#include <efd/Helpers.h>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <rapidjson/ostreamwrapper.h>
#include <rapidjson/writer.h>
#include <set>
#include <stdexcept>
EE_USE_DEFAULT_ALLOCATOR

namespace fs = std::filesystem;

using namespace std;

static void readAsset(fs::path input, fs::path output, fs::path companion) {
  ExportOptions opts;
  AssetLoader loader(opts);
  fs::path model = input;
  vector<string> files;
  string error;
  auto ext = input.extension().string();
  transform(ext.begin(), ext.end(), ext.begin(), ::tolower);
  if (ext == ".kfm") {
    NiKFMToolPtr manifest;
    if (!loader.LoadKfmTool(input.string(), manifest, error))
      throw runtime_error(error);
    model = manifest->GetFullModelPath().c_str();
    NiUInt32 count = 0;
    NiKFMTool::SequenceID *ids = nullptr;
    manifest->GetSequenceIDs(ids, count);
    set<string> seen;
    for (NiUInt32 i = 0; i < count; ++i) {
      auto name = manifest->GetFullKFFilename(ids[i]);
      if (name.Exists() && seen.insert(name.c_str()).second)
        files.emplace_back(name.c_str());
    }
    NiFree(ids);
  } else if (ext == ".kf") {
    files.push_back(input.string());
    model = companion;
  } else if (ext == ".nif" && !companion.empty()) {
    files.push_back(companion.string());
  } else if (ext != ".nif")
    throw runtime_error("Unsupported file extension");
  LoadedNifAsset asset;
  if (!loader.LoadNifAsset(model.string(), asset, error))
    throw runtime_error(error);
  vector<NiSequenceDataPtr> seqs;
  for (auto &f : files) {
    vector<NiSequenceDataPtr> loaded;
    if (!loader.LoadKfSequences(f, loaded, error))
      throw runtime_error(error);
    seqs.insert(seqs.end(), loaded.begin(), loaded.end());
  }
  AnimationExporter::AppendFromControllerManagers(asset.root, seqs);
  constexpr auto axes =
      ExportAxisPreset::Unity; // glTF is right handed and Y-up
  MeshExtractor extractor("", false, 1.f, axes,
                          MeshExtractionMode::EditableScene);
  vector<IntermediateMesh> meshes;
  vector<IntermediateMaterial> mats;
  NodeIndexMap nodes;
  extractor.Extract(asset.root, meshes, mats, nodes);

  TextureExporter textures("", "");
  FbxWriter meshBuilder(textures, 1.f, axes);
  aiScene scene;
  scene.mNumMeshes = scene.mNumMaterials = static_cast<unsigned>(meshes.size());
  scene.mMeshes = new aiMesh *[meshes.size()]();
  scene.mMaterials = new aiMaterial *[meshes.size()]();
  MeshNodeAssignmentMap assignments;
  ofstream side(output / "asset.json");
  rapidjson::OStreamWrapper stream(side);
  Json j(stream);
  ofstream topology(output / "topology.bin", ios::binary);
  j.StartObject();
  j.Key("model");
  j.String(model.string().c_str());
  j.Key("sources");
  j.StartArray();
  j.String(model.string().c_str());
  for (const auto &file : files)
    j.String(file.c_str());
  j.EndArray();
  j.Key("nodes");
  j.StartArray();
  for (auto &entry : nodes) {
    auto *object = entry.first;
    j.StartArray();
    j.String(GetExportNodeName(object).c_str());
    j.String(object->GetRTTI()->GetName());
    j.Uint(static_cast<unsigned>(object->GetRTTI()->GetTypeMask()));
    j.StartObject();
    if (auto *mesh = NiDynamicCast(NiMesh, object)) {
      j.Key("mesh_id");
      j.Uint(entry.second);
      j.Key("vertices");
      j.Uint(mesh->GetVertexCount());
      j.Key("primitives");
      j.Uint(mesh->GetTotalPrimitiveCount());
      j.Key("primitive_type");
      j.String(mesh->GetPrimitiveTypeString());
    } else if (auto *legacy = NiDynamicCast(NiTriBasedGeom, object)) {
      j.Key("mesh_id");
      j.Uint(entry.second);
      j.Key("vertices");
      j.Uint(legacy->GetVertexCount());
      j.Key("primitives");
      j.Uint(legacy->GetTriangleCount());
      j.Key("primitive_type");
      j.String("TRIANGLES");
    }
    if (auto *camera = NiDynamicCast(NiCamera, object)) {
      auto &f = camera->GetViewFrustum();
      j.Key("frustum");
      j.StartArray();
      j.Bool(f.m_bOrtho);
      for (float v :
           {f.m_fLeft, f.m_fRight, f.m_fBottom, f.m_fTop, f.m_fNear, f.m_fFar})
        j.Double(v);
      j.EndArray();
    }
    if (auto *light = NiDynamicCast(NiLight, object)) {
      j.Key("light");
      j.StartArray();
      auto color = light->GetDiffuseColor();
      for (float v :
           {color.r, color.g, color.b, light->GetDimmer(), light->GetRange()})
        j.Double(v);
      j.EndArray();
      if (auto *spot = NiDynamicCast(NiSpotLight, object)) {
        j.Key("spot");
        j.Double(spot->GetSpotAngle());
      }
    }
    if (auto *billboard = NiDynamicCast(NiBillboardNode, object)) {
      j.Key("billboard");
      j.Int(billboard->GetMode());
    }
    j.EndObject();
    j.EndArray();
  }
  j.EndArray();
  j.Key("materials");
  j.StartArray();
  for (unsigned i = 0; i < meshes.size(); ++i) {
    auto &mesh = meshes[i];
    auto &mat = mats.at(mesh.materialIndex);
    scene.mMeshes[i] = meshBuilder.BuildAiMesh(mesh);
    if (!scene.mMeshes[i])
      throw runtime_error("Invalid mesh " + mesh.name);
    scene.mMeshes[i]->mMaterialIndex = i;
    assignments[mesh.sourceObject].push_back(i);
    auto *am = scene.mMaterials[i] = new aiMaterial;
    aiString name("NifMaterial_" + to_string(i));
    am->AddProperty(&name, AI_MATKEY_NAME);
    j.StartObject();
    j.Key("mesh_id");
    j.Uint(nodes.at(mesh.sourceObject));
    writeTopology(j, topology, *scene.mMeshes[i]);
    j.Key("export_triangles");
    j.Uint(scene.mMeshes[i]->mNumFaces);
    j.Key("export_vertices");
    j.Uint(scene.mMeshes[i]->mNumVertices);
    j.Key("label");
    j.String(mat.name.c_str());
    j.Key("texture");
    j.String(mat.diffuseTexturePath.c_str());
    j.Key("alpha");
    j.Double(mat.opacity);
    j.Key("cutout");
    j.Bool(mat.alphaTest && !mat.alphaBlend);
    j.Key("cutoff");
    j.Double(mat.alphaCutoff);
    j.Key("textureAlpha");
    j.Bool(mat.useTextureAlpha);
    j.Key("ancestors");
    j.StartArray();
    bool hidden = false;
    NiTexturingProperty *tex = nullptr;
    NiMaterialProperty *prop = nullptr;
    for (auto *p = mesh.sourceObject; p; p = p->GetParent()) {
      j.String(GetExportNodeName(p).c_str());
      hidden |= p->GetAppCulled();
      if (auto *select = NiDynamicCast(NiSwitchNode, p->GetParent()))
        hidden |= select->GetActiveChild() != p;
      if (!tex)
        tex = NiDynamicCast(NiTexturingProperty,
                            p->GetProperty(NiProperty::TEXTURING));
      if (!prop)
        prop = NiDynamicCast(NiMaterialProperty,
                             p->GetProperty(NiProperty::MATERIAL));
    }
    j.EndArray();
    j.Key("hidden");
    j.Bool(hidden);
    if (prop) {
      auto colorProperty = [&](const char *name, NiColor color) {
        j.Key(name);
        j.StartArray();
        j.Double(color.r);
        j.Double(color.g);
        j.Double(color.b);
        j.EndArray();
      };
      colorProperty("diffuse", prop->GetDiffuseColor());
      colorProperty("emission", prop->GetEmittance());
      colorProperty("specular", prop->GetSpecularColor());
      colorProperty("ambient", prop->GetAmbientColor());
    }
    if (tex && tex->GetBaseTextureTransform()) {
      auto *t = tex->GetBaseTextureTransform();
      j.Key("uv");
      j.StartArray();
      j.Int(t->GetTransformMethod());
      j.Double(t->GetTranslate().x);
      j.Double(t->GetTranslate().y);
      j.Double(t->GetRotate());
      j.Double(t->GetScale().x);
      j.Double(t->GetScale().y);
      j.Double(t->GetCenter().x);
      j.Double(t->GetCenter().y);
      j.EndArray();
    }
    j.EndObject();
  }
  j.EndArray();
  j.Key("clips");
  j.StartArray();
  for (auto &seq : seqs)
    writeSequenceEffects(j, seq);
  if (seqs.empty())
    writeAttachedEffects(j, nodes);
  j.EndArray();
  j.EndObject();
  scene.mRootNode = extractor.BuildNodeHierarchy(asset.root, assignments);
  auto clips = AnimationExporter::BuildFromSequenceDatas(
      seqs, asset.root, 1, 30, axes, asset.pStream);
  if (clips.empty())
    clips = AnimationExporter::BuildFromNifControllers(asset.root, 1, 30, axes);
  if (!clips.empty()) {
    scene.mNumAnimations = static_cast<unsigned>(clips.size());
    scene.mAnimations = new aiAnimation *[clips.size()];
    copy(clips.begin(), clips.end(), scene.mAnimations);
  }
  Assimp::Exporter writer;
  if (writer.Export(&scene, "gltf2", (output / "scene.gltf").string(),
                    aiProcess_FlipUVs) != AI_SUCCESS)
    throw runtime_error(writer.GetErrorString());
}

int main(int argc, char **argv) {
  if (argc != 4)
    return 2;
  try {
    NiInit(nullptr, true);
    // A reader subprocess has no interactive assertion dialog. Preserve the
    // diagnostic and fail this import so the Blender editor can report it
    // immediately.
    efd::AssertHelper::SetAssertHandler(
        [](const char *, efd::SInt32, const char *function,
           const char *predicate, const char *message, const char *,
           efd::Bool) -> efd::SInt8 {
          cerr << "Import failed: " << (function ? function : "Gamebryo")
               << ": "
               << (message     ? message
                   : predicate ? predicate
                               : "assertion")
               << endl;
          std::_Exit(EXIT_FAILURE);
        });
    NiCollisionSDM::Init();
    NiParticleSDM::Init();
    NiPortalSDM::Init();
    NiStream::UnregisterPostProcessFunction(NiPSConverter::Convert);
    NiStream::UnregisterPostProcessFunction(
        NiGeometryConverter::ConvertToNiMesh);
    readAsset(argv[1], argv[2], argv[3]);
    // The isolated reader exits after exactly one asset.
    return 0;
  } catch (const exception &e) {
    cerr << "Import failed: " << e.what() << endl;
    return 1;
  }
}
