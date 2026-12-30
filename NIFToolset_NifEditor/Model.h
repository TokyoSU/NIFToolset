#pragma once
// A model of another program on its way to a .nif: plain data, in the axes of Gamebryo (Z up, looking towards -Y).
#include <NiColor.h>
#include <NiNode.h>
#include <NiPoint2.h>
#include <NiPoint3.h>
#include <array>
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

// A place in the scene: v -> m * v + t.
struct SAffine
{
	float m[3][3] = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}};
	NiPoint3 t = NiPoint3(0.0f, 0.0f, 0.0f);

	NiPoint3 Turn(const NiPoint3& v) const;
	NiPoint3 operator*(const NiPoint3& v) const { return Turn(v) + t; }
	SAffine operator*(const SAffine& k) const;
	float Determinant() const;
	SAffine Inverse() const;
};

struct SModelImage
{
	std::string m_kTexture;			// the name of the image, without its folder
	std::string m_kTextureFile;		// where it is
	std::vector<char> m_kImage;		// or its bytes, when it is inside the file
};

struct SModelMaterial : SModelImage
{
	std::string m_kName;
	SModelImage m_kNormal;		// the texture of its normals, with green to the top of the image
	NiColorA m_kColor = NiColorA(1.0f, 1.0f, 1.0f, 1.0f);
	NiColor m_kEmissive = NiColor(0.0f, 0.0f, 0.0f);
	bool m_bBlend = false;
	bool m_bTest = false;
	float m_fTest = 0.5f;
	bool m_bTwoSided = false;
	bool m_bRepeatU = true, m_bRepeatV = true;
};

// The triangles of a material. The vectors are empty or have one value per vertex.
struct SModelMesh
{
	std::string m_kName;
	int m_iNode = 0;
	int m_iMaterial = -1;
	std::vector<NiPoint3> m_kPlaces;
	std::vector<NiPoint3> m_kNormals;
	bool m_bTangents = false;				// for a texture of normals
	std::vector<NiColorA> m_kColors;
	std::vector<std::vector<NiPoint2>> m_kUvs;			// by set
	std::vector<unsigned int> m_kTriangles;
	// The skin: a vertex goes to the bone by m_kToBone, then to the scene with it.
	std::vector<int> m_kBones;							// nodes
	std::vector<SAffine> m_kToBone;
	std::vector<std::array<float, 4>> m_kWeights;		// their sum is 1
	std::vector<std::array<int, 4>> m_kWeightBones;		// places in m_kBones
};

struct SModelNode
{
	std::string m_kName;
	int m_iParent = -1;				// always before its children
	SAffine m_kWorld;
};

struct SModelAnimation
{
	std::string m_kName;
	float m_fDuration = 0.0f;
	// The places of all the nodes in the scene at a time.
	std::function<void(float, std::vector<SAffine>&)> m_pfnPose;
};

struct SModel
{
	std::vector<SModelNode> m_kNodes;
	std::vector<SModelMesh> m_kMeshes;
	std::vector<SModelMaterial> m_kMaterials;
	std::vector<SModelAnimation> m_kAnimations;
	std::vector<std::string> m_kLost;		// what the .nif will not have, a line each
};

// As the other functions want it, empty when Windows cannot write it in the characters of this computer.
std::string PathText(const std::filesystem::path& kPath);
// By the extension of the file: .gltf, .glb or .fbx.
bool LoadModel(const std::string& kPath, SModel& kModel, std::string& kError);
bool LoadGltf(const std::string& kPath, SModel& kModel, std::string& kError);
bool LoadFbx(const std::string& kPath, SModel& kModel, std::string& kError);

struct SImportOptions
{
	float m_fScale = 1.0f;
	bool m_bAnimations = true;
};

struct SImportResult
{
	std::string m_kKfm;						// empty without animations
	std::vector<std::string> m_kWritten;	// all the files, the textures included
	std::vector<std::string> m_kKept;		// the textures that were there already
	std::vector<std::string> m_kLost;
};

// Writes a texture file as a .dds with its mipmaps, from another file or from its bytes. bNormals: without loss, for a texture
// of normals.
using CToDds = std::function<bool(const std::string& kFrom, const std::vector<char>& kBytes, const std::string& kTo, bool bNormals)>;

// Writes the .nif, its textures as .dds, and its animations as a .kf with its .kfm. In a folder named "model" the others go
// to the folders "texture" and "animation" beside it, as in the game; otherwise all go together. The .nif, the .kf and the
// .kfm that were there are kept beside; a texture that is there already is not touched.
bool ImportModel(const std::string& kPath, const std::string& kNif, const SImportOptions& kOptions, const CToDds& pfnToDds,
	SImportResult& kResult, std::string& kError);
// The names of the meshes of a model, once each.
bool ListMeshes(const std::string& kPath, std::vector<std::string>& kNames, std::string& kError);

struct SReplaceOptions
{
	std::string m_kMesh;		// the one to take, empty: all of them together
	float m_fScale = 1.0f;
	bool m_bScene = false;		// where the model has it in its scene, instead of at the place of the old one. A skin always is
};
// Gives a mesh the triangles of a model. All the rest stays: its name, its place, its material with its effects, its
// controllers. A skin keeps its bones, found by their names; when the model has none, the weights are those of the nearest
// vertices of the old mesh. To call in CNifDocument::Change.
class NiMesh;
bool ReplaceMesh(NiMesh* pkMesh, const std::string& kPath, const SReplaceOptions& kOptions, std::vector<std::string>& kLost, std::string& kError);

// The same as an object to put in an open file, whose folders receive the textures. Without the animations.
NiNodePtr ImportNodes(const std::string& kPath, const std::string& kNif, const SImportOptions& kOptions, const CToDds& pfnToDds,
	SImportResult& kResult, std::string& kError);
