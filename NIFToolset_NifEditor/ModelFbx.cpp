#include "Model.h"
#include "Lang.h"
#include "ufbx/ufbx.h"
#include <algorithm>
#include <filesystem>
#include <map>
#include <memory>
#include <set>

namespace
{
	// ufbx has already put the scene in the axes of Gamebryo, in meters.
	NiPoint3 Point(const ufbx_vec3& k)
	{
		return NiPoint3((float)k.x, (float)k.y, (float)k.z);
	}

	SAffine Matrix(const ufbx_matrix& k)
	{
		SAffine kOut;
		for (int i = 0; i < 3; ++i)
		{
			const NiPoint3 kColumn = Point(k.cols[i]);
			for (int j = 0; j < 3; ++j)
				kOut.m[j][i] = kColumn[j];
		}
		kOut.t = Point(k.cols[3]);
		return kOut;
	}

	std::string Text(const ufbx_string& k)
	{
		return std::string(k.data, k.length);
	}

	void AddNodes(const ufbx_node* pkNode, std::vector<const ufbx_node*>& kNodes)
	{
		if (!pkNode->is_root)
			kNodes.push_back(pkNode);
		for (size_t ui = 0; ui < pkNode->children.count; ++ui)
			AddNodes(pkNode->children.data[ui], kNodes);
	}

	// A layered or shader texture gives the first file it uses.
	const ufbx_texture* FileOf(const ufbx_texture* pkTexture)
	{
		return pkTexture && pkTexture->type != UFBX_TEXTURE_FILE && pkTexture->file_textures.count ? pkTexture->file_textures.data[0] : pkTexture;
	}

	void ReadImage(const ufbx_texture* pkTexture, const std::string& kPath, SModelImage& kTo)
	{
		namespace fs = std::filesystem;
		if (pkTexture->content.size)
			kTo.m_kImage.assign((const char*)pkTexture->content.data, (const char*)pkTexture->content.data + pkTexture->content.size);
		// The path is often the one of another computer: the image may be beside the model.
		const fs::path kFolder = fs::path(kPath).parent_path();
		std::error_code kCode;
		fs::path kName;
		for (const ufbx_string& k : {pkTexture->filename, pkTexture->relative_filename, pkTexture->absolute_filename})
		{
			if (!k.length)
				continue;
			const fs::path kFile = fs::path((const char8_t*)k.data);
			if (kName.empty())
				kName = kFile;
			for (const fs::path& kTry : {kFile, kFolder / kFile, kFolder / kFile.filename(), kFolder / "textures" / kFile.filename(), kFolder / "texture" / kFile.filename()})
				if (kTo.m_kTextureFile.empty() && kTry.is_absolute() && fs::is_regular_file(kTry, kCode))
					kTo.m_kTextureFile = PathText(kTry);
		}
		if (kTo.m_kTextureFile.empty())
			kTo.m_kTextureFile = PathText(kName);
		kTo.m_kTexture = kName.empty() ? Text(pkTexture->name) : PathText(kName.filename());
		if (kTo.m_kTexture.empty())
			kTo.m_kTexture = "texture";
	}

	SModelMaterial ReadMaterial(const ufbx_material& kFrom, const std::string& kPath, std::set<std::string>& kLost)
	{
		SModelMaterial kMaterial;
		kMaterial.m_kName = Text(kFrom.name);
		const ufbx_material_map& kBase = kFrom.pbr.base_color.has_value || kFrom.pbr.base_color.texture ? kFrom.pbr.base_color : kFrom.fbx.diffuse_color;
		const ufbx_texture* pkTexture = kBase.texture ? kBase.texture : kFrom.fbx.diffuse_color.texture;
		pkTexture = FileOf(pkTexture);
		const float fAlpha = kFrom.pbr.opacity.has_value ? std::clamp((float)kFrom.pbr.opacity.value_real, 0.0f, 1.0f) : 1.0f;
		if (pkTexture)
			kMaterial.m_kColor = NiColorA(1.0f, 1.0f, 1.0f, fAlpha);	// the texture replaces the color in the FBX programs
		else
			kMaterial.m_kColor = NiColorA((float)kBase.value_vec3.x, (float)kBase.value_vec3.y, (float)kBase.value_vec3.z, fAlpha);
		kMaterial.m_bBlend = fAlpha < 0.999f || kFrom.pbr.opacity.texture || kFrom.fbx.transparency_color.texture;
		kMaterial.m_bTwoSided = kFrom.features.double_sided.enabled;
		if (kFrom.pbr.emission_color.texture)
			kLost.insert(Tr("Les textures d'émission"));
		else if (kFrom.pbr.emission_color.has_value)
		{
			const float f = kFrom.pbr.emission_factor.has_value ? (float)kFrom.pbr.emission_factor.value_real : 1.0f;
			const ufbx_vec3& k = kFrom.pbr.emission_color.value_vec3;
			kMaterial.m_kEmissive = NiColor((std::min)((float)k.x * f, 1.0f), (std::min)((float)k.y * f, 1.0f), (std::min)((float)k.z * f, 1.0f));
		}
		if (const ufbx_texture* pkNormal = FileOf(kFrom.fbx.normal_map.texture ? kFrom.fbx.normal_map.texture : kFrom.pbr.normal_map.texture);
			pkNormal && pkNormal != FileOf(kFrom.fbx.bump.texture))
			ReadImage(pkNormal, kPath, kMaterial.m_kNormal);
		else if (kFrom.fbx.bump.texture)
			kLost.insert(Tr("Les textures de relief en niveaux de gris"));
		if (kFrom.pbr.metalness.texture || kFrom.pbr.roughness.texture || kFrom.fbx.specular_color.texture)
			kLost.insert(Tr("Les textures de reflets"));
		if (!pkTexture)
			return kMaterial;
		kMaterial.m_bRepeatU = pkTexture->wrap_u == UFBX_WRAP_REPEAT;
		kMaterial.m_bRepeatV = pkTexture->wrap_v == UFBX_WRAP_REPEAT;
		if (pkTexture->has_uv_transform)
			kLost.insert(Tr("Les déplacements de textures (à refaire dans la vue matériau)"));
		ReadImage(pkTexture, kPath, kMaterial);
		return kMaterial;
	}

	struct SCorner
	{
		unsigned int m_uiVertex;
		NiPoint3 m_kPlace, m_kNormal;
		NiColorA m_kColor;
		NiPoint2 m_akUv[4];
	};

	// The triangles of a part of a mesh, a vertex for each different corner.
	bool ReadPart(const ufbx_mesh& kFrom, const ufbx_mesh_part& kPart, SModelMesh& kMesh, std::vector<unsigned int>& kVertices)
	{
		const size_t uiSets = (std::min)(kFrom.uv_sets.count, (size_t)4);
		std::vector<SCorner> kCorners;
		std::vector<uint32_t> kTriangle((std::max)(kFrom.max_face_triangles, (size_t)1) * 3);
		for (size_t ui = 0; ui < kPart.face_indices.count; ++ui)
		{
			const uint32_t uiTriangles = ufbx_triangulate_face(kTriangle.data(), kTriangle.size(), &kFrom, kFrom.faces.data[kPart.face_indices.data[ui]]);
			for (uint32_t uj = 0; uj < uiTriangles * 3; ++uj)
			{
				const uint32_t uiCorner = kTriangle[uj];
				SCorner k;
				memset((void*)&k, 0, sizeof(k));		// compared byte by byte
				k.m_uiVertex = kFrom.vertex_indices.data[uiCorner];
				k.m_kPlace = Point(ufbx_get_vertex_vec3(&kFrom.vertex_position, uiCorner));
				if (kFrom.vertex_normal.exists)
					k.m_kNormal = Point(ufbx_get_vertex_vec3(&kFrom.vertex_normal, uiCorner));
				if (kFrom.vertex_color.exists)
				{
					const ufbx_vec4 kColor = ufbx_get_vertex_vec4(&kFrom.vertex_color, uiCorner);
					k.m_kColor = NiColorA((float)kColor.x, (float)kColor.y, (float)kColor.z, (float)kColor.w);
				}
				for (size_t uk = 0; uk < uiSets; ++uk)
				{
					// V goes up in a .fbx.
					const ufbx_vec2 kUv = ufbx_get_vertex_vec2(&kFrom.uv_sets.data[uk].vertex_uv, uiCorner);
					k.m_akUv[uk] = NiPoint2((float)kUv.x, 1.0f - (float)kUv.y);
				}
				kCorners.push_back(k);
			}
		}
		if (kCorners.empty())
			return false;
		kMesh.m_kTriangles.resize(kCorners.size());
		const ufbx_vertex_stream kStream = {kCorners.data(), kCorners.size(), sizeof(SCorner)};
		ufbx_error kError;
		const size_t uiCount = ufbx_generate_indices(&kStream, 1, kMesh.m_kTriangles.data(), kMesh.m_kTriangles.size(), nullptr, &kError);
		if (kError.type != UFBX_ERROR_NONE)
			return false;
		kMesh.m_kUvs.resize(uiSets);
		for (size_t ui = 0; ui < uiCount; ++ui)
		{
			const SCorner& k = kCorners[ui];
			kVertices.push_back(k.m_uiVertex);
			kMesh.m_kPlaces.push_back(k.m_kPlace);
			if (kFrom.vertex_normal.exists)
				kMesh.m_kNormals.push_back(k.m_kNormal);
			if (kFrom.vertex_color.exists)
				kMesh.m_kColors.push_back(k.m_kColor);
			for (size_t uk = 0; uk < uiSets; ++uk)
				kMesh.m_kUvs[uk].push_back(k.m_akUv[uk]);
		}
		return true;
	}

	void ReadSkin(const ufbx_skin_deformer& kFrom, const std::map<const ufbx_node*, int>& kIndices, const SAffine& kToNode,
		const std::vector<unsigned int>& kVertices, SModelMesh& kMesh, std::set<std::string>& kLost)
	{
		std::vector<int> kBones;		// by cluster
		for (size_t ui = 0; ui < kFrom.clusters.count; ++ui)
		{
			const ufbx_skin_cluster& kCluster = *kFrom.clusters.data[ui];
			const auto kFound = kIndices.find(kCluster.bone_node);
			kBones.push_back(kFound == kIndices.end() ? -1 : (int)kMesh.m_kBones.size());
			if (kFound == kIndices.end())
				continue;
			kMesh.m_kBones.push_back(kFound->second);
			kMesh.m_kToBone.push_back(Matrix(kCluster.geometry_to_bone));
		}
		int iOwn = -1;
		for (const unsigned int uiVertex : kVertices)
		{
			std::vector<std::pair<float, int>> kHeld;
			if (uiVertex < kFrom.vertices.count)
			{
				const ufbx_skin_vertex& kVertex = kFrom.vertices.data[uiVertex];
				for (uint32_t ui = 0; ui < kVertex.num_weights; ++ui)
				{
					const ufbx_skin_weight& kWeight = kFrom.weights.data[kVertex.weight_begin + ui];
					if (kBones[kWeight.cluster_index] >= 0 && kWeight.weight > 0.0)
						kHeld.push_back({(float)kWeight.weight, kBones[kWeight.cluster_index]});
				}
			}
			std::sort(kHeld.begin(), kHeld.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
			if (kHeld.size() > 4)
			{
				kHeld.resize(4);
				kLost.insert(Tr("Plus de 4 os par sommet : les 4 plus forts sont gardés"));
			}
			if (kHeld.empty())
			{
				// Without a bone, a vertex follows its own object.
				if (iOwn < 0)
				{
					iOwn = (int)kMesh.m_kBones.size();
					kMesh.m_kBones.push_back(kMesh.m_iNode);
					kMesh.m_kToBone.push_back(kToNode);
				}
				kHeld.push_back({1.0f, iOwn});
			}
			float fSum = 0.0f;
			for (const auto& k : kHeld)
				fSum += k.first;
			std::array<float, 4> afWeights = {};
			std::array<int, 4> aiBones = {};
			for (size_t ui = 0; ui < kHeld.size(); ++ui)
			{
				afWeights[ui] = kHeld[ui].first / fSum;
				aiBones[ui] = kHeld[ui].second;
			}
			kMesh.m_kWeights.push_back(afWeights);
			kMesh.m_kWeightBones.push_back(aiBones);
		}
	}
}

bool LoadFbx(const std::string& kPath, SModel& kModel, std::string& kError)
{
	ufbx_load_opts kOptions = {};
	kOptions.target_axes = ufbx_axes_right_handed_z_up;
	kOptions.target_unit_meters = 1.0f;
	kOptions.space_conversion = UFBX_SPACE_CONVERSION_MODIFY_GEOMETRY;
	kOptions.geometry_transform_handling = UFBX_GEOMETRY_TRANSFORM_HANDLING_MODIFY_GEOMETRY;
	kOptions.generate_missing_normals = true;
	kOptions.clean_skin_weights = true;
	ufbx_error kProblem;
	// The path of ufbx is in UTF-8.
	const std::u8string kUtf8 = std::filesystem::path(kPath).u8string();
	const std::shared_ptr<ufbx_scene> spScene(ufbx_load_file((const char*)kUtf8.c_str(), &kOptions, &kProblem), ufbx_free_scene);
	if (!spScene)
	{
		kError = Tr("Ce fichier FBX n'a pas pu être lu :\n") + std::string(kProblem.description.data, kProblem.description.length);
		if (kProblem.info_length)
			kError += " (" + std::string(kProblem.info, kProblem.info_length) + ")";
		return false;
	}
	const ufbx_scene& kScene = *spScene;
	std::set<std::string> kLost;
	std::vector<const ufbx_node*> kNodes;
	AddNodes(kScene.root_node, kNodes);
	std::map<const ufbx_node*, int> kIndices;
	for (size_t ui = 0; ui < kNodes.size(); ++ui)
	{
		kIndices[kNodes[ui]] = (int)ui;
		SModelNode kNode;
		kNode.m_kName = kNodes[ui]->name.length ? Text(kNodes[ui]->name) : "node " + std::to_string(ui + 1);
		kNode.m_iParent = kNodes[ui]->parent && !kNodes[ui]->parent->is_root ? kIndices.at(kNodes[ui]->parent) : -1;
		kNode.m_kWorld = Matrix(kNodes[ui]->node_to_world);
		kModel.m_kNodes.push_back(kNode);
		if (kNodes[ui]->camera)
			kLost.insert(Tr("Les caméras"));
		if (kNodes[ui]->light)
			kLost.insert(Tr("Les lumières"));
		if (kNodes[ui]->attrib_type == UFBX_ELEMENT_NURBS_SURFACE || kNodes[ui]->attrib_type == UFBX_ELEMENT_NURBS_CURVE || kNodes[ui]->attrib_type == UFBX_ELEMENT_LINE_CURVE)
			kLost.insert(Tr("Les courbes et les surfaces NURBS"));
	}
	for (size_t ui = 0; ui < kScene.materials.count; ++ui)
		kModel.m_kMaterials.push_back(ReadMaterial(*kScene.materials.data[ui], kPath, kLost));
	for (size_t ui = 0; ui < kNodes.size(); ++ui)
	{
		const ufbx_node& kNode = *kNodes[ui];
		if (!kNode.mesh)
			continue;
		const ufbx_mesh& kFrom = *kNode.mesh;
		if (kFrom.blend_deformers.count)
			kLost.insert(Tr("Les formes (morph)"));
		if (kFrom.uv_sets.count > 4)
			kLost.insert(Tr("Les jeux d'UV après le quatrième"));
		if (kFrom.skin_deformers.count > 1)
			kLost.insert(Tr("La seconde peau d'un maillage"));
		const SAffine kToNode = Matrix(kNode.geometry_to_node);
		for (size_t uj = 0; uj < kFrom.material_parts.count; ++uj)
		{
			SModelMesh kMesh;
			kMesh.m_kName = kModel.m_kNodes[ui].m_kName;
			kMesh.m_iNode = (int)ui;
			const ufbx_material* pkMaterial = uj < kNode.materials.count ? kNode.materials.data[uj] : uj < kFrom.materials.count ? kFrom.materials.data[uj] : nullptr;
			if (pkMaterial)
				kMesh.m_iMaterial = (int)pkMaterial->typed_id;
			std::vector<unsigned int> kVertices;
			if (!ReadPart(kFrom, kFrom.material_parts.data[uj], kMesh, kVertices))
				continue;
			if (kFrom.skin_deformers.count)
				ReadSkin(*kFrom.skin_deformers.data[0], kIndices, kToNode, kVertices, kMesh, kLost);
			else
			{
				const SAffine kInverse = kToNode.Inverse();
				for (NiPoint3& k : kMesh.m_kPlaces)
					k = kToNode * k;
				for (NiPoint3& n : kMesh.m_kNormals)
				{
					const NiPoint3 k(kInverse.m[0][0] * n.x + kInverse.m[1][0] * n.y + kInverse.m[2][0] * n.z,
						kInverse.m[0][1] * n.x + kInverse.m[1][1] * n.y + kInverse.m[2][1] * n.z, kInverse.m[0][2] * n.x + kInverse.m[1][2] * n.y + kInverse.m[2][2] * n.z);
					n = k.Length() > 0.0f ? k / k.Length() : n;
				}
				if (kToNode.Determinant() < 0.0f)
					for (size_t uk = 0; uk + 2 < kMesh.m_kTriangles.size(); uk += 3)
						std::swap(kMesh.m_kTriangles[uk + 1], kMesh.m_kTriangles[uk + 2]);
			}
			kModel.m_kMeshes.push_back(std::move(kMesh));
		}
	}
	for (size_t ui = 0; ui < kScene.anim_stacks.count; ++ui)
	{
		const ufbx_anim_stack* pkStack = kScene.anim_stacks.data[ui];
		SModelAnimation kAnimation;
		// Blender writes the object before the name: "Armature|walk".
		const std::string kName = Text(pkStack->name);
		kAnimation.m_kName = kName.substr(kName.rfind('|') + 1);
		if (kAnimation.m_kName.empty())
			kAnimation.m_kName = "animation " + std::to_string(ui + 1);
		kAnimation.m_fDuration = (float)(pkStack->time_end - pkStack->time_begin);
		kAnimation.m_pfnPose = [spScene, pkStack, kIndices](float fTime, std::vector<SAffine>& kWorld)
		{
			kWorld.assign(kIndices.size(), SAffine());
			ufbx_scene* pkPosed = ufbx_evaluate_scene(spScene.get(), pkStack->anim, pkStack->time_begin + fTime, nullptr, nullptr);
			for (const auto& [pkNode, iNode] : kIndices)
				kWorld[iNode] = Matrix((pkPosed ? pkPosed->nodes.data[pkNode->typed_id] : pkNode)->node_to_world);
			ufbx_free_scene(pkPosed);
		};
		if (kAnimation.m_fDuration > 0.0f && kScene.anim_curves.count)
			kModel.m_kAnimations.push_back(std::move(kAnimation));
	}
	kModel.m_kLost.assign(kLost.begin(), kLost.end());
	return true;
}
