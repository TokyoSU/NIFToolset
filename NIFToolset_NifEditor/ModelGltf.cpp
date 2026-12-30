#include "Model.h"
#include "Lang.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <map>
#include <memory>
#include <set>
#define CGLTF_IMPLEMENTATION
#pragma warning(push, 0)
#include <cgltf.h>
#pragma warning(pop)

namespace
{
	// A .gltf has Y up and looks towards +Z.
	NiPoint3 Axes(const float* pf)
	{
		return NiPoint3(pf[0], -pf[2], pf[1]);
	}

	// From the columns of a matrix of the file. In both axes at once: C * M * C^-1.
	SAffine Axes16(const float* pf)
	{
		SAffine k;
		const NiPoint3 kX = Axes(pf), kY = Axes(pf + 4), kZ = Axes(pf + 8);
		for (int i = 0; i < 3; ++i)
		{
			k.m[i][0] = kX[i];
			k.m[i][1] = -kZ[i];
			k.m[i][2] = kY[i];
		}
		k.t = Axes(pf + 12);
		return k;
	}

	float ToScreen(float f)
	{
		// The colors of a .gltf are linear, those of Gamebryo are as on the screen.
		f = std::clamp(f, 0.0f, 1.0f);
		return f <= 0.0031308f ? f * 12.92f : 1.055f * std::pow(f, 1.0f / 2.4f) - 0.055f;
	}

	std::string Named(const char* pcName, const char* pcElse, size_t ui)
	{
		if (!pcName || !*pcName)
			return pcElse + std::to_string(ui + 1);
		std::string kName = pcName;
		kName.resize(cgltf_decode_string(kName.data()));
		return kName;
	}

	struct SGltf
	{
		cgltf_data* m_pk = nullptr;
		std::vector<const cgltf_node*> m_kNodes;		// the parents before their children
		std::map<const cgltf_node*, int> m_kIndices;
		~SGltf() { cgltf_free(m_pk); }

		void Add(const cgltf_node* pkNode)
		{
			if (!m_kIndices.try_emplace(pkNode, (int)m_kNodes.size()).second)
				return;
			m_kNodes.push_back(pkNode);
			for (cgltf_size ui = 0; ui < pkNode->children_count; ++ui)
				Add(pkNode->children[ui]);
		}
	};

	struct SPose
	{
		float m_afMove[3];
		float m_afTurn[4];
		float m_afScale[3];
		bool m_bMatrix;
	};

	void Mix(const cgltf_animation_sampler& kSampler, float fTime, bool bTurn, float* pfOut)
	{
		const cgltf_size uiParts = bTurn ? 4 : 3, uiKeys = kSampler.input->count;
		if (!uiKeys)
			return;
		const bool bCubic = kSampler.interpolation == cgltf_interpolation_type_cubic_spline;
		const auto Time = [&](cgltf_size ui) { float f = 0.0f; cgltf_accessor_read_float(kSampler.input, ui, &f, 1); return f; };
		// A cubic key has its two tangents around its value.
		const auto Value = [&](cgltf_size ui, int iPart, float* pf) { cgltf_accessor_read_float(kSampler.output, bCubic ? ui * 3 + iPart : ui, pf, uiParts); };
		cgltf_size uiLow = 0, uiHigh = uiKeys;
		while (uiHigh - uiLow > 1)
		{
			const cgltf_size uiMiddle = (uiLow + uiHigh) / 2;
			(Time(uiMiddle) <= fTime ? uiLow : uiHigh) = uiMiddle;
		}
		float afFrom[4] = {}, afTo[4] = {};
		Value(uiLow, 1, afFrom);
		const float fFrom = Time(uiLow);
		if (uiLow + 1 >= uiKeys || fTime <= fFrom || kSampler.interpolation == cgltf_interpolation_type_step)
		{
			std::copy(afFrom, afFrom + uiParts, pfOut);
			return;
		}
		Value(uiLow + 1, 1, afTo);
		const float fLength = Time(uiLow + 1) - fFrom, f = fLength > 0.0f ? (fTime - fFrom) / fLength : 1.0f;
		if (bCubic)
		{
			float afOut[4] = {}, afIn[4] = {};
			Value(uiLow, 2, afOut);
			Value(uiLow + 1, 0, afIn);
			const float f2 = f * f, f3 = f2 * f;
			for (cgltf_size ui = 0; ui < uiParts; ++ui)
				pfOut[ui] = (2 * f3 - 3 * f2 + 1) * afFrom[ui] + fLength * (f3 - 2 * f2 + f) * afOut[ui] + (3 * f2 - 2 * f3) * afTo[ui] + fLength * (f3 - f2) * afIn[ui];
		}
		else
		{
			float fNear = 1.0f - f, fFar = f;
			if (bTurn)
			{
				// By the short way, at an even speed.
				float fCos = 0.0f;
				for (int i = 0; i < 4; ++i)
					fCos += afFrom[i] * afTo[i];
				const float fSign = fCos < 0.0f ? -1.0f : 1.0f;
				fCos = (std::min)(std::fabs(fCos), 1.0f);
				if (fCos < 0.9995f)
				{
					const float fAngle = std::acos(fCos), fSin = std::sin(fAngle);
					fNear = std::sin(fNear * fAngle) / fSin;
					fFar = std::sin(fFar * fAngle) / fSin;
				}
				fFar *= fSign;
			}
			for (cgltf_size ui = 0; ui < uiParts; ++ui)
				pfOut[ui] = afFrom[ui] * fNear + afTo[ui] * fFar;
		}
		if (bTurn)
		{
			const float fSize = std::sqrt(pfOut[0] * pfOut[0] + pfOut[1] * pfOut[1] + pfOut[2] * pfOut[2] + pfOut[3] * pfOut[3]);
			for (int i = 0; fSize > 0.0f && i < 4; ++i)
				pfOut[i] /= fSize;
		}
	}

	void PoseOf(const SGltf& kFile, const cgltf_animation& kAnimation, float fTime, std::vector<SAffine>& kWorld)
	{
		std::vector<cgltf_node> kNodes;		// copies, changed by the animation
		for (const cgltf_node* pkNode : kFile.m_kNodes)
		{
			kNodes.push_back(*pkNode);
			if (!pkNode->has_scale)
				std::fill_n(kNodes.back().scale, 3, 1.0f);
		}
		for (cgltf_size ui = 0; ui < kAnimation.channels_count; ++ui)
		{
			const cgltf_animation_channel& kChannel = kAnimation.channels[ui];
			const auto kFound = kFile.m_kIndices.find(kChannel.target_node);
			if (kFound == kFile.m_kIndices.end() || !kChannel.sampler)
				continue;
			cgltf_node& kNode = kNodes[kFound->second];
			if (kChannel.target_path == cgltf_animation_path_type_translation)
				Mix(*kChannel.sampler, fTime, false, kNode.translation), kNode.has_translation = 1;
			else if (kChannel.target_path == cgltf_animation_path_type_rotation)
				Mix(*kChannel.sampler, fTime, true, kNode.rotation), kNode.has_rotation = 1;
			else if (kChannel.target_path == cgltf_animation_path_type_scale)
				Mix(*kChannel.sampler, fTime, false, kNode.scale), kNode.has_scale = 1;
		}
		kWorld.resize(kNodes.size());
		for (size_t ui = 0; ui < kNodes.size(); ++ui)
		{
			float af[16];
			cgltf_node_transform_local(&kNodes[ui], af);
			const cgltf_node* pkParent = kFile.m_kNodes[ui]->parent;
			const SAffine kLocal = Axes16(af);
			kWorld[ui] = pkParent ? kWorld[kFile.m_kIndices.at(pkParent)] * kLocal : kLocal;
		}
	}

	void ReadImage(const cgltf_image& kImage, const cgltf_image* pkImages, const std::string& kPath, SModelImage& kTo)
	{
		namespace fs = std::filesystem;
		const size_t uiImage = (size_t)(&kImage - pkImages);
		if (kImage.buffer_view)
		{
			const uint8_t* puc = cgltf_buffer_view_data(kImage.buffer_view);
			if (puc)
				kTo.m_kImage.assign((const char*)puc, (const char*)puc + kImage.buffer_view->size);
		}
		else if (kImage.uri && !strncmp(kImage.uri, "data:", 5))
		{
			const char* pcData = strchr(kImage.uri, ',');
			const size_t uiLength = pcData ? strlen(pcData + 1) : 0;
			size_t uiSize = uiLength / 4 * 3;
			for (size_t ui = uiLength; ui > 0 && pcData[ui] == '='; --ui)
				--uiSize;
			void* pvData = nullptr;
			const cgltf_options kOptions = {};
			if (uiSize && cgltf_load_buffer_base64(&kOptions, uiSize, pcData + 1, &pvData) == cgltf_result_success)
			{
				kTo.m_kImage.assign((const char*)pvData, (const char*)pvData + uiSize);
				free(pvData);
			}
		}
		else if (kImage.uri)
		{
			std::string kUri = kImage.uri;
			kUri.resize(cgltf_decode_string(kUri.data()));
			kUri.resize(cgltf_decode_uri(kUri.data()));
			kTo.m_kTextureFile = PathText(fs::path(kPath).parent_path() / fs::path((const char8_t*)kUri.c_str()));
		}
		std::string kName = kImage.name && *kImage.name ? Named(kImage.name, "", 0) : !kTo.m_kTextureFile.empty() ? fs::path(kTo.m_kTextureFile).filename().string() :
			fs::path(kPath).stem().string() + "-" + std::to_string(uiImage + 1);
		kTo.m_kTexture = kName;
	}

	void ReadMaterial(const cgltf_material& kFrom, size_t uiPlace, const cgltf_image* pkImages, const std::string& kPath, SModel& kModel, std::set<std::string>& kLost)
	{
		SModelMaterial kMaterial;
		kMaterial.m_kName = Named(kFrom.name, "matière ", uiPlace);
		const cgltf_texture_view* pkView = nullptr;
		const float* pfColor = nullptr;
		if (kFrom.has_pbr_metallic_roughness)
		{
			pkView = &kFrom.pbr_metallic_roughness.base_color_texture;
			pfColor = kFrom.pbr_metallic_roughness.base_color_factor;
			if (kFrom.pbr_metallic_roughness.metallic_roughness_texture.texture)
				kLost.insert(Tr("Les textures de métal et de rugosité"));
		}
		else if (kFrom.has_pbr_specular_glossiness)
		{
			pkView = &kFrom.pbr_specular_glossiness.diffuse_texture;
			pfColor = kFrom.pbr_specular_glossiness.diffuse_factor;
		}
		if (pfColor)
			kMaterial.m_kColor = NiColorA(ToScreen(pfColor[0]), ToScreen(pfColor[1]), ToScreen(pfColor[2]), pfColor[3]);
		kMaterial.m_kEmissive = NiColor(ToScreen(kFrom.emissive_factor[0]), ToScreen(kFrom.emissive_factor[1]), ToScreen(kFrom.emissive_factor[2]));
		if (kFrom.unlit)
			kMaterial.m_kEmissive = NiColor(kMaterial.m_kColor.r, kMaterial.m_kColor.g, kMaterial.m_kColor.b);
		else if (kFrom.emissive_texture.texture)
		{
			// The factor alone would light the whole object.
			kMaterial.m_kEmissive = NiColor(0.0f, 0.0f, 0.0f);
			kLost.insert(Tr("Les textures d'émission"));
		}
		if (kFrom.normal_texture.texture && kFrom.normal_texture.texture->image && !kFrom.normal_texture.texcoord)
			ReadImage(*kFrom.normal_texture.texture->image, pkImages, kPath, kMaterial.m_kNormal);
		else if (kFrom.normal_texture.texture)
			kLost.insert(Tr("Les textures de normales"));
		if (kFrom.occlusion_texture.texture)
			kLost.insert(Tr("Les textures d'occlusion"));
		kMaterial.m_bBlend = kFrom.alpha_mode == cgltf_alpha_mode_blend;
		kMaterial.m_bTest = kFrom.alpha_mode == cgltf_alpha_mode_mask;
		kMaterial.m_fTest = kFrom.alpha_cutoff;
		kMaterial.m_bTwoSided = kFrom.double_sided;
		if (pkView && pkView->texture && pkView->texture->image)
		{
			const cgltf_image& kImage = *pkView->texture->image;
			if (pkView->has_transform)
				kLost.insert(Tr("Les déplacements de textures (à refaire dans la vue matériau)"));
			if (pkView->texcoord)
				kLost.insert(Tr("Le second jeu d'UV pour la texture de base (à choisir dans la vue matériau)"));
			if (const cgltf_sampler* pk = pkView->texture->sampler)
			{
				kMaterial.m_bRepeatU = pk->wrap_s != cgltf_wrap_mode_clamp_to_edge;
				kMaterial.m_bRepeatV = pk->wrap_t != cgltf_wrap_mode_clamp_to_edge;
			}
			ReadImage(kImage, pkImages, kPath, kMaterial);
		}
		kModel.m_kMaterials.push_back(std::move(kMaterial));
	}

	bool ReadPrimitive(const cgltf_primitive& kFrom, SModelMesh& kMesh, std::set<std::string>& kLost)
	{
		if (kFrom.type != cgltf_primitive_type_triangles && kFrom.type != cgltf_primitive_type_triangle_strip && kFrom.type != cgltf_primitive_type_triangle_fan)
		{
			kLost.insert(Tr("Les points et les lignes"));
			return false;
		}
		if (kFrom.targets_count)
			kLost.insert(Tr("Les formes (morph)"));
		const cgltf_accessor* pkJoints = nullptr;
		const cgltf_accessor* pkWeights = nullptr;
		for (cgltf_size ui = 0; ui < kFrom.attributes_count; ++ui)
		{
			const cgltf_attribute& kAttribute = kFrom.attributes[ui];
			const cgltf_accessor& kData = *kAttribute.data;
			const auto Points = [&](std::vector<NiPoint3>& kTo)
			{
				kTo.resize(kData.count);
				for (cgltf_size uj = 0; uj < kData.count; ++uj)
				{
					float af[3] = {};
					cgltf_accessor_read_float(&kData, uj, af, 3);
					kTo[uj] = Axes(af);
				}
			};
			if (kAttribute.type == cgltf_attribute_type_position)
				Points(kMesh.m_kPlaces);
			else if (kAttribute.type == cgltf_attribute_type_normal)
				Points(kMesh.m_kNormals);
			else if (kAttribute.type == cgltf_attribute_type_texcoord && kAttribute.index >= 0 && kAttribute.index < 8)
			{
				if ((int)kMesh.m_kUvs.size() <= kAttribute.index)
					kMesh.m_kUvs.resize(kAttribute.index + 1);
				std::vector<NiPoint2>& kTo = kMesh.m_kUvs[kAttribute.index];
				kTo.resize(kData.count);
				for (cgltf_size uj = 0; uj < kData.count; ++uj)
				{
					float af[2] = {};
					cgltf_accessor_read_float(&kData, uj, af, 2);
					kTo[uj] = NiPoint2(af[0], af[1]);
				}
			}
			else if (kAttribute.type == cgltf_attribute_type_color && kAttribute.index == 0)
			{
				kMesh.m_kColors.resize(kData.count);
				for (cgltf_size uj = 0; uj < kData.count; ++uj)
				{
					float af[4] = {1.0f, 1.0f, 1.0f, 1.0f};
					cgltf_accessor_read_float(&kData, uj, af, cgltf_num_components(kData.type));
					kMesh.m_kColors[uj] = NiColorA(ToScreen(af[0]), ToScreen(af[1]), ToScreen(af[2]), af[3]);
				}
			}
			else if (kAttribute.type == cgltf_attribute_type_joints)
			{
				if (kAttribute.index == 0)
					pkJoints = &kData;
				else
					kLost.insert(Tr("Plus de 4 os par sommet"));
			}
			else if (kAttribute.type == cgltf_attribute_type_weights && kAttribute.index == 0)
				pkWeights = &kData;
		}
		const size_t uiVertices = kMesh.m_kPlaces.size();
		if (!uiVertices)
			return false;
		if (kMesh.m_kNormals.size() != uiVertices)
			kMesh.m_kNormals.clear();
		if (kMesh.m_kColors.size() != uiVertices)
			kMesh.m_kColors.clear();
		for (std::vector<NiPoint2>& kUv : kMesh.m_kUvs)
			kUv.resize(uiVertices, NiPoint2(0.0f, 0.0f));
		if (!kMesh.m_kBones.empty() && pkJoints && pkWeights && pkJoints->count == uiVertices && pkWeights->count == uiVertices)
		{
			kMesh.m_kWeights.resize(uiVertices);
			kMesh.m_kWeightBones.resize(uiVertices);
			for (size_t ui = 0; ui < uiVertices; ++ui)
			{
				cgltf_uint auiJoints[4] = {};
				float af[4] = {}, fSum = 0.0f;
				cgltf_accessor_read_uint(pkJoints, ui, auiJoints, 4);
				cgltf_accessor_read_float(pkWeights, ui, af, 4);
				for (int i = 0; i < 4; ++i)
				{
					if (af[i] < 0.0f || auiJoints[i] >= kMesh.m_kBones.size())
						af[i] = 0.0f;
					fSum += af[i];
				}
				for (int i = 0; i < 4; ++i)
				{
					kMesh.m_kWeights[ui][i] = fSum > 0.0f ? af[i] / fSum : i ? 0.0f : 1.0f;
					kMesh.m_kWeightBones[ui][i] = af[i] > 0.0f ? (int)auiJoints[i] : 0;
				}
			}
		}
		else
		{
			kMesh.m_kBones.clear();
			kMesh.m_kToBone.clear();
		}
		std::vector<unsigned int> kIndices(kFrom.indices ? kFrom.indices->count : uiVertices);
		for (size_t ui = 0; ui < kIndices.size(); ++ui)
			kIndices[ui] = kFrom.indices ? (unsigned int)cgltf_accessor_read_index(kFrom.indices, ui) : (unsigned int)ui;
		const auto Triangle = [&](unsigned int a, unsigned int b, unsigned int c)
		{
			if (a < uiVertices && b < uiVertices && c < uiVertices && a != b && b != c && a != c)
				kMesh.m_kTriangles.insert(kMesh.m_kTriangles.end(), {a, b, c});
		};
		if (kFrom.type == cgltf_primitive_type_triangles)
			for (size_t ui = 0; ui + 2 < kIndices.size(); ui += 3)
				Triangle(kIndices[ui], kIndices[ui + 1], kIndices[ui + 2]);
		else
			for (size_t ui = 0; ui + 2 < kIndices.size(); ++ui)
			{
				if (kFrom.type == cgltf_primitive_type_triangle_fan)
					Triangle(kIndices[0], kIndices[ui + 1], kIndices[ui + 2]);
				else
					Triangle(kIndices[ui], kIndices[ui + 1 + ui % 2], kIndices[ui + 2 - ui % 2]);
			}
		return !kMesh.m_kTriangles.empty();
	}
}

bool LoadGltf(const std::string& kPath, SModel& kModel, std::string& kError)
{
	const std::shared_ptr<SGltf> spFile = std::make_shared<SGltf>();
	const cgltf_options kOptions = {};
	cgltf_result eResult = cgltf_parse_file(&kOptions, kPath.c_str(), &spFile->m_pk);
	if (eResult == cgltf_result_success)
		eResult = cgltf_load_buffers(&kOptions, spFile->m_pk, kPath.c_str());
	if (eResult == cgltf_result_success)
		eResult = cgltf_validate(spFile->m_pk);
	if (eResult != cgltf_result_success)
	{
		kError = eResult == cgltf_result_file_not_found ? Tr("Un fichier manque : le .gltf, ou le .bin qui va avec.") :
			eResult == cgltf_result_legacy_gltf ? Tr("C'est un ancien glTF 1.0 : exporte-le en glTF 2.0.") : Tr("Ce fichier glTF est abîmé ou incomplet.");
		return false;
	}
	const cgltf_data& kData = *spFile->m_pk;
	// What must be understood to read the file at all.
	for (cgltf_size ui = 0; ui < kData.extensions_required_count; ++ui)
	{
		const std::string kNeeds = kData.extensions_required[ui];
		if (kNeeds == "KHR_draco_mesh_compression" || kNeeds == "EXT_meshopt_compression" || kNeeds == "KHR_texture_basisu")
		{
			kError = Tr("Ce fichier est compressé (") + kNeeds + Tr(") : exporte-le sans compression.");
			return false;
		}
	}
	std::set<std::string> kLost;
	const cgltf_scene* pkScene = kData.scene ? kData.scene : kData.scenes_count ? kData.scenes : nullptr;
	if (pkScene)
		for (cgltf_size ui = 0; ui < pkScene->nodes_count; ++ui)
			spFile->Add(pkScene->nodes[ui]);
	else
		for (cgltf_size ui = 0; ui < kData.nodes_count; ++ui)
			if (!kData.nodes[ui].parent)
				spFile->Add(&kData.nodes[ui]);
	std::vector<SAffine> kWorld;
	PoseOf(*spFile, cgltf_animation{}, 0.0f, kWorld);
	for (size_t ui = 0; ui < spFile->m_kNodes.size(); ++ui)
	{
		const cgltf_node& kFrom = *spFile->m_kNodes[ui];
		SModelNode kNode;
		kNode.m_kName = Named(kFrom.name, "node ", ui);
		kNode.m_iParent = kFrom.parent ? spFile->m_kIndices.at(kFrom.parent) : -1;
		kNode.m_kWorld = kWorld[ui];
		kModel.m_kNodes.push_back(kNode);
		if (kFrom.camera)
			kLost.insert(Tr("Les caméras"));
		if (kFrom.light)
			kLost.insert(Tr("Les lumières"));
	}
	for (cgltf_size ui = 0; ui < kData.materials_count; ++ui)
		ReadMaterial(kData.materials[ui], ui, kData.images, kPath, kModel, kLost);
	for (size_t ui = 0; ui < spFile->m_kNodes.size(); ++ui)
	{
		const cgltf_node& kNode = *spFile->m_kNodes[ui];
		for (cgltf_size uj = 0; kNode.mesh && uj < kNode.mesh->primitives_count; ++uj)
		{
			SModelMesh kMesh;
			kMesh.m_kName = Named(kNode.name, "mesh ", ui);
			kMesh.m_iNode = (int)ui;
			if (const cgltf_material* pk = kNode.mesh->primitives[uj].material)
				kMesh.m_iMaterial = (int)(pk - kData.materials);
			if (kNode.skin)
				for (cgltf_size uk = 0; uk < kNode.skin->joints_count; ++uk)
				{
					const auto kFound = spFile->m_kIndices.find(kNode.skin->joints[uk]);
					float af[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
					if (kNode.skin->inverse_bind_matrices)
						cgltf_accessor_read_float(kNode.skin->inverse_bind_matrices, uk, af, 16);
					kMesh.m_kBones.push_back(kFound == spFile->m_kIndices.end() ? 0 : kFound->second);
					kMesh.m_kToBone.push_back(Axes16(af));
				}
			if (ReadPrimitive(kNode.mesh->primitives[uj], kMesh, kLost))
				kModel.m_kMeshes.push_back(std::move(kMesh));
		}
	}
	for (cgltf_size ui = 0; ui < kData.animations_count; ++ui)
	{
		const cgltf_animation& kFrom = kData.animations[ui];
		SModelAnimation kAnimation;
		kAnimation.m_kName = Named(kFrom.name, "animation ", ui);
		for (cgltf_size uj = 0; uj < kFrom.channels_count; ++uj)
		{
			if (kFrom.channels[uj].target_path == cgltf_animation_path_type_weights)
				kLost.insert(Tr("Les formes (morph)"));
			float fLast = 0.0f;
			if (const cgltf_animation_sampler* pk = kFrom.channels[uj].sampler; pk && pk->input->count)
				cgltf_accessor_read_float(pk->input, pk->input->count - 1, &fLast, 1);
			kAnimation.m_fDuration = (std::max)(kAnimation.m_fDuration, fLast);
		}
		kAnimation.m_pfnPose = [spFile, ui](float fTime, std::vector<SAffine>& k) { PoseOf(*spFile, spFile->m_pk->animations[ui], fTime, k); };
		if (kAnimation.m_fDuration > 0.0f)
			kModel.m_kAnimations.push_back(std::move(kAnimation));
	}
	kModel.m_kLost.assign(kLost.begin(), kLost.end());
	return true;
}
