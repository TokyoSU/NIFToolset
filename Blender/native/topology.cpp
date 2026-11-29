#include "topology.h"
#include <algorithm>
#include <array>
#include <vector>

void writeTopology(Json &j, std::ostream &stream, const aiMesh &mesh) {
  auto start = [&](const char *key) {
    j.Key(key);
    j.Uint64(static_cast<uint64_t>(stream.tellp()));
  };
  auto write = [&](const auto &value) {
    stream.write(reinterpret_cast<const char *>(&value), sizeof(value));
  };
  j.Key("topology");
  j.StartObject();
  start("positions");
  for (unsigned i = 0; i < mesh.mNumVertices; ++i)
    write(mesh.mVertices[i]);
  if (mesh.HasNormals()) {
    start("normals");
    for (unsigned i = 0; i < mesh.mNumVertices; ++i)
      write(mesh.mNormals[i]);
  }
  if (mesh.HasTextureCoords(0)) {
    start("uv");
    for (unsigned i = 0; i < mesh.mNumVertices; ++i) {
      write(mesh.mTextureCoords[0][i].x);
      write(mesh.mTextureCoords[0][i].y);
    }
  }
  start("indices");
  for (unsigned i = 0; i < mesh.mNumFaces; ++i) {
    const auto &f = mesh.mFaces[i];
    for (unsigned n = 0; n < f.mNumIndices; ++n)
      write(f.mIndices[n]);
  }
  if (mesh.HasBones()) {
    std::vector<std::vector<std::pair<uint16_t, float>>> weights(
        mesh.mNumVertices);
    j.Key("bones");
    j.StartArray();
    for (unsigned b = 0; b < mesh.mNumBones; ++b) {
      auto *bone = mesh.mBones[b];
      j.String(bone->mName.C_Str());
      for (unsigned w = 0; w < bone->mNumWeights; ++w) {
        const auto &influence = bone->mWeights[w];
        weights.at(influence.mVertexId).emplace_back(b, influence.mWeight);
      }
    }
    j.EndArray();
    size_t maxWeights = 0;
    for (auto &w : weights)
      maxWeights = std::max(maxWeights, w.size());
    j.Key("sets");
    j.Uint(static_cast<unsigned>((maxWeights + 3) / 4));
    start("influences");
    for (size_t i = 0; i < maxWeights; i += 4) {
      for (auto &vertex : weights) {
        std::array<uint16_t, 4> joints{};
        std::array<float, 4> values{};
        for (size_t k = 0; k < 4 && i + k < vertex.size(); ++k) {
          joints[k] = vertex[i + k].first;
          values[k] = vertex[i + k].second;
        }
        write(joints);
        write(values);
      }
    }
  }
  j.EndObject();
}
