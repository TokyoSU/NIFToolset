#include "Model.h"
#include "Lang.h"
#include "Guard.h"
#include "KfmFile.h"
#include "NifDocument.h"
#include <NiAlphaProperty.h>
#include <NiCommonSemantics.h>
#include <NiDataStreamElementLock.h>
#include <NiKFMTool.h>
#include <NiLinFloatKey.h>
#include <NiLinPosKey.h>
#include <NiLinRotKey.h>
#include <NiMaterialProperty.h>
#include <NiMesh.h>
#include <NiQuatTransform.h>
#include <NiSequenceData.h>
#include <NiSkinningMeshModifier.h>
#include <NiSourceTexture.h>
#include <NiStencilProperty.h>
#include <NiTextKeyExtraData.h>
#include <NiTexturingProperty.h>
#include <NiTransformEvaluator.h>
#include <NiVertexColorProperty.h>
#include <NiZBufferProperty.h>
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <map>
#include <set>

NiPoint3 SAffine::Turn(const NiPoint3& v) const
{
	return NiPoint3(m[0][0] * v.x + m[0][1] * v.y + m[0][2] * v.z, m[1][0] * v.x + m[1][1] * v.y + m[1][2] * v.z,
		m[2][0] * v.x + m[2][1] * v.y + m[2][2] * v.z);
}

SAffine SAffine::operator*(const SAffine& k) const
{
	SAffine kOut;
	for (int i = 0; i < 3; ++i)
		for (int j = 0; j < 3; ++j)
			kOut.m[i][j] = m[i][0] * k.m[0][j] + m[i][1] * k.m[1][j] + m[i][2] * k.m[2][j];
	kOut.t = *this * k.t;
	return kOut;
}

float SAffine::Determinant() const
{
	return m[0][0] * (m[1][1] * m[2][2] - m[1][2] * m[2][1]) - m[0][1] * (m[1][0] * m[2][2] - m[1][2] * m[2][0]) +
		m[0][2] * (m[1][0] * m[2][1] - m[1][1] * m[2][0]);
}

SAffine SAffine::Inverse() const
{
	SAffine kOut;
	const float f = Determinant();
	const float fBy = f != 0.0f ? 1.0f / f : 0.0f;
	for (int i = 0; i < 3; ++i)
		for (int j = 0; j < 3; ++j)
		{
			const int a = (j + 1) % 3, b = (j + 2) % 3, c = (i + 1) % 3, d = (i + 2) % 3;
			kOut.m[i][j] = (m[a][c] * m[b][d] - m[a][d] * m[b][c]) * fBy;
		}
	kOut.t = kOut.Turn(t) * -1.0f;
	return kOut;
}

namespace
{
	constexpr float FRAMES = 30.0f;				// a second, for the animations
	constexpr size_t MOST_BONES = 20;			// for the shader, in a part of a mesh
	constexpr size_t MOST_VERTICES = 65535;		// the indices have 16 bits

	// What Gamebryo keeps for an object: a turn, one size for the three axes, and a move.
	struct SPlace
	{
		SAffine m_kTurn;		// without its move
		float m_fScale = 1.0f;
		NiPoint3 m_kMove = NiPoint3(0.0f, 0.0f, 0.0f);

		SAffine Matrix() const
		{
			SAffine k = m_kTurn;
			for (auto& afRow : k.m)
				for (float& f : afRow)
					f *= m_fScale;
			k.t = m_kMove;
			return k;
		}
		NiMatrix3 Rotate() const
		{
			NiMatrix3 k;
			for (int i = 0; i < 3; ++i)
				k.SetCol(i, NiPoint3(m_kTurn.m[0][i], m_kTurn.m[1][i], m_kTurn.m[2][i]));
			return k;
		}
		NiQuaternion Quaternion() const
		{
			const auto& m = m_kTurn.m;
			const float fTrace = m[0][0] + m[1][1] + m[2][2];
			float w, af[3];
			if (fTrace > 0.0f)
			{
				const float f = std::sqrt(fTrace + 1.0f) * 2.0f;
				w = 0.25f * f;
				af[0] = (m[2][1] - m[1][2]) / f;
				af[1] = (m[0][2] - m[2][0]) / f;
				af[2] = (m[1][0] - m[0][1]) / f;
			}
			else
			{
				const int i = m[0][0] > m[1][1] && m[0][0] > m[2][2] ? 0 : m[1][1] > m[2][2] ? 1 : 2, j = (i + 1) % 3, k = (i + 2) % 3;
				const float f = std::sqrt((std::max)(1.0f + m[i][i] - m[j][j] - m[k][k], 1.0e-12f)) * 2.0f;
				w = (m[k][j] - m[j][k]) / f;
				af[i] = 0.25f * f;
				af[j] = (m[j][i] + m[i][j]) / f;
				af[k] = (m[k][i] + m[i][k]) / f;
			}
			return NiQuaternion(w, af[0], af[1], af[2]);
		}
	};

	// The nearest place Gamebryo can keep.
	SPlace Nearest(const SAffine& k)
	{
		SPlace kPlace;
		kPlace.m_kMove = k.t;
		kPlace.m_fScale = std::cbrt(std::fabs(k.Determinant()));
		if (kPlace.m_fScale < 1.0e-9f)
		{
			kPlace.m_fScale = 0.0f;
			return kPlace;
		}
		NiPoint3 kX(k.m[0][0], k.m[1][0], k.m[2][0]), kY(k.m[0][1], k.m[1][1], k.m[2][1]);
		kX.Unitize();
		kY = kY - kX * kX.Dot(kY);
		kY.Unitize();
		const NiPoint3 kZ = kX.Cross(kY);		// a mirror stays for the vertices
		for (int i = 0; i < 3; ++i)
		{
			kPlace.m_kTurn.m[i][0] = kX[i];
			kPlace.m_kTurn.m[i][1] = kY[i];
			kPlace.m_kTurn.m[i][2] = kZ[i];
		}
		return kPlace;
	}

	// What is left of k once Gamebryo has put the object at kPlace.
	SAffine Rest(const SPlace& kPlace, const SAffine& k)
	{
		return kPlace.m_fScale > 0.0f ? kPlace.Matrix().Inverse() * k : SAffine();
	}

	bool IsNear(const SAffine& a, const SAffine& b, float fSize)
	{
		for (int i = 0; i < 3; ++i)
			for (int j = 0; j < 3; ++j)
				if (std::fabs(a.m[i][j] - b.m[i][j]) > 1.0e-3f)
					return false;
		return (a.t - b.t).Length() <= 1.0e-3f * (std::max)(fSize, 1.0f);
	}

	struct SBuild
	{
		SModel m_kModel;
		NiNodePtr m_spRoot;
		std::vector<NiAVObject*> m_kObjects;		// by node of the model
		std::vector<SPlace> m_kPlaces;				// in the scene
		std::vector<NiPointer<NiTexturingProperty>> m_kTextures;
		std::vector<NiPointer<NiMaterialProperty>> m_kMaterials;
		std::vector<NiPointer<NiAlphaProperty>> m_kAlphas;
		NiPointer<NiStencilProperty> m_spTwoSided;
		NiPointer<NiVertexColorProperty> m_spVertexColors;
		std::set<std::string> m_kLost;
	};

	SPlace Local(const SBuild& kBuild, int iNode, const std::vector<SPlace>& kPlaces)
	{
		const int iParent = kBuild.m_kModel.m_kNodes[iNode].m_iParent;
		return iParent < 0 || kPlaces[iParent].m_fScale <= 0.0f ? kPlaces[iNode] : Nearest(kPlaces[iParent].Matrix().Inverse() * kPlaces[iNode].Matrix());
	}

	// A part of a mesh that the card draws at once.
	struct SPart
	{
		std::vector<unsigned int> m_kVertices;		// of the mesh
		std::vector<NiUInt16> m_kIndices;
		std::vector<NiUInt16> m_kBones;
		std::vector<NiUInt8> m_kBlend;				// four by vertex, places in m_kBones
	};

	std::vector<SPart> Cut(const SModelMesh& kMesh)
	{
		std::vector<SPart> kParts;
		std::vector<unsigned int> kLeft(kMesh.m_kTriangles.size() / 3);
		for (size_t ui = 0; ui < kLeft.size(); ++ui)
			kLeft[ui] = (unsigned int)ui;
		while (!kLeft.empty())
		{
			SPart kPart;
			std::vector<int> kNumbers(kMesh.m_kPlaces.size(), -1);
			std::map<int, int> kBones;
			std::vector<unsigned int> kNext;
			for (const unsigned int uiTriangle : kLeft)
			{
				const unsigned int* pui = &kMesh.m_kTriangles[uiTriangle * 3];
				std::set<int> kMore;
				size_t uiVertices = 0;
				for (int i = 0; i < 3; ++i)
				{
					uiVertices += kNumbers[pui[i]] < 0;
					for (int j = 0; j < 4 && !kMesh.m_kBones.empty(); ++j)
						if (kMesh.m_kWeights[pui[i]][j] > 0.0f && !kBones.count(kMesh.m_kWeightBones[pui[i]][j]))
							kMore.insert(kMesh.m_kWeightBones[pui[i]][j]);
				}
				if (kPart.m_kVertices.size() + uiVertices > MOST_VERTICES || kBones.size() + kMore.size() > MOST_BONES)
				{
					kNext.push_back(uiTriangle);
					continue;
				}
				for (const int iBone : kMore)
				{
					kBones.emplace(iBone, (int)kPart.m_kBones.size());
					kPart.m_kBones.push_back((NiUInt16)iBone);
				}
				for (int i = 0; i < 3; ++i)
				{
					int& iNumber = kNumbers[pui[i]];
					if (iNumber < 0)
					{
						iNumber = (int)kPart.m_kVertices.size();
						kPart.m_kVertices.push_back(pui[i]);
						for (int j = 0; j < 4 && !kMesh.m_kBones.empty(); ++j)
							kPart.m_kBlend.push_back(kMesh.m_kWeights[pui[i]][j] > 0.0f ? (NiUInt8)kBones[kMesh.m_kWeightBones[pui[i]][j]] : 0);
					}
					kPart.m_kIndices.push_back((NiUInt16)iNumber);
				}
			}
			kParts.push_back(std::move(kPart));
			kLeft = std::move(kNext);
		}
		return kParts;
	}

	template <class T>
	void AddStream(NiMesh* pkMesh, const NiFixedString& kSemantic, unsigned int uiSet, NiDataStreamElement::Format eFormat, NiDataStream::Usage eUsage,
		const std::vector<std::vector<T>>& kParts, unsigned int uiValues)
	{
		std::vector<T> kAll;
		for (const std::vector<T>& kPart : kParts)
			kAll.insert(kAll.end(), kPart.begin(), kPart.end());
		// The bones of the parts are for the shader, which reads them from the memory.
		const NiUInt8 ucAccess = NiDataStream::ACCESS_CPU_READ | NiDataStream::ACCESS_CPU_WRITE_STATIC |
			(eUsage == NiDataStream::USAGE_USER ? 0 : NiDataStream::ACCESS_GPU_READ);
		NiDataStreamRef* pkRef = pkMesh->AddStream(kSemantic, uiSet, eFormat, (NiUInt32)(kAll.size() / uiValues), ucAccess, eUsage, kAll.data(), true, false);
		NiUInt32 uiStart = 0;
		for (size_t ui = 0; ui < kParts.size(); ++ui)
		{
			const NiUInt32 uiCount = (NiUInt32)(kParts[ui].size() / uiValues);
			pkRef->BindRegionToSubmesh((NiUInt32)ui, pkRef->GetDataStream()->AddRegion(NiDataStream::Region(uiStart, uiCount)));
			uiStart += uiCount;
		}
	}

	NiBound BoundOf(const std::vector<NiPoint3>& kPoints)
	{
		NiPoint3 kMin(FLT_MAX, FLT_MAX, FLT_MAX), kMax(-FLT_MAX, -FLT_MAX, -FLT_MAX);
		for (const NiPoint3& k : kPoints)
			for (int i = 0; i < 3; ++i)
			{
				kMin[i] = (std::min)(kMin[i], k[i]);
				kMax[i] = (std::max)(kMax[i], k[i]);
			}
		NiBound kBound;
		const NiPoint3 kCenter = kPoints.empty() ? NiPoint3::ZERO : (kMin + kMax) * 0.5f;
		float fRadius = 0.0f;
		for (const NiPoint3& k : kPoints)
			fRadius = (std::max)(fRadius, (k - kCenter).Length());
		kBound.SetCenterAndRadius(kCenter, fRadius);
		return kBound;
	}

	void MakeNormals(SModelMesh& kMesh)
	{
		kMesh.m_kNormals.assign(kMesh.m_kPlaces.size(), NiPoint3(0.0f, 0.0f, 0.0f));
		for (size_t ui = 0; ui + 2 < kMesh.m_kTriangles.size(); ui += 3)
		{
			const unsigned int* pui = &kMesh.m_kTriangles[ui];
			const NiPoint3 kNormal = (kMesh.m_kPlaces[pui[1]] - kMesh.m_kPlaces[pui[0]]).Cross(kMesh.m_kPlaces[pui[2]] - kMesh.m_kPlaces[pui[0]]);
			for (int i = 0; i < 3; ++i)
				kMesh.m_kNormals[pui[i]] += kNormal;
		}
		for (NiPoint3& k : kMesh.m_kNormals)
			k = k.Length() > 0.0f ? k / k.Length() : NiPoint3(0.0f, 0.0f, 1.0f);
	}

	// Gives the vertices what Gamebryo cannot keep in the place of an object: other sizes by axis, a mirror.
	void Bake(SModelMesh& kMesh, const SAffine& k)
	{
		const SAffine kInverse = k.Inverse();
		for (NiPoint3& kPoint : kMesh.m_kPlaces)
			kPoint = k * kPoint;
		for (NiPoint3& n : kMesh.m_kNormals)
		{
			const NiPoint3 kNew(kInverse.m[0][0] * n.x + kInverse.m[1][0] * n.y + kInverse.m[2][0] * n.z,
				kInverse.m[0][1] * n.x + kInverse.m[1][1] * n.y + kInverse.m[2][1] * n.z,
				kInverse.m[0][2] * n.x + kInverse.m[1][2] * n.y + kInverse.m[2][2] * n.z);
			n = kNew.Length() > 0.0f ? kNew / kNew.Length() : n;
		}
		if (k.Determinant() < 0.0f)
			for (size_t ui = 0; ui + 2 < kMesh.m_kTriangles.size(); ui += 3)
				std::swap(kMesh.m_kTriangles[ui + 1], kMesh.m_kTriangles[ui + 2]);
	}

	// The directions of the first texture on the surface. The binormal goes to the top of the image, as green in a texture of
	// normals, while V goes down.
	void MakeTangents(const SModelMesh& kMesh, std::vector<NiPoint3>& kTangents, std::vector<NiPoint3>& kBinormals)
	{
		const std::vector<NiPoint2>& kUvs = kMesh.m_kUvs[0];
		kTangents.assign(kMesh.m_kPlaces.size(), NiPoint3(0.0f, 0.0f, 0.0f));
		kBinormals = kTangents;
		for (size_t ui = 0; ui + 2 < kMesh.m_kTriangles.size(); ui += 3)
		{
			const unsigned int* pui = &kMesh.m_kTriangles[ui];
			const NiPoint3 k1 = kMesh.m_kPlaces[pui[1]] - kMesh.m_kPlaces[pui[0]], k2 = kMesh.m_kPlaces[pui[2]] - kMesh.m_kPlaces[pui[0]];
			const float u1 = kUvs[pui[1]].x - kUvs[pui[0]].x, v1 = kUvs[pui[1]].y - kUvs[pui[0]].y;
			const float u2 = kUvs[pui[2]].x - kUvs[pui[0]].x, v2 = kUvs[pui[2]].y - kUvs[pui[0]].y;
			const float fArea = u1 * v2 - u2 * v1;
			if (std::fabs(fArea) < 1.0e-12f)
				continue;
			// By the size of the triangle, not by the one of its part of the image.
			const float fSide = fArea > 0.0f ? 1.0f : -1.0f;
			NiPoint3 kU = (k1 * v2 - k2 * v1) * fSide, kV = (k1 * u2 - k2 * u1) * fSide;
			const float fSize = k1.Cross(k2).Length();
			kU.Unitize();
			kV.Unitize();
			for (int i = 0; i < 3; ++i)
			{
				kTangents[pui[i]] += kU * fSize;
				kBinormals[pui[i]] += kV * fSize;
			}
		}
		for (size_t ui = 0; ui < kTangents.size(); ++ui)
		{
			const NiPoint3& n = kMesh.m_kNormals[ui];
			NiPoint3 &t = kTangents[ui], &b = kBinormals[ui];
			t -= n * n.Dot(t);
			if (t.Unitize() < 1.0e-6f)
			{
				t = n.UnitCross(std::fabs(n.z) < 0.9f ? NiPoint3::UNIT_Z : NiPoint3::UNIT_X);
				t.Unitize();
			}
			const NiPoint3 kAcross = n.Cross(t);
			b = kAcross.Dot(b) < 0.0f ? NiPoint3(-kAcross) : kAcross;
		}
	}

	// All that a mesh has of its own: its triangles and its vertices.
	void FillMesh(NiMesh* pkMesh, SModelMesh& kMesh)
	{
		const bool bSkin = !kMesh.m_kBones.empty();
		if (kMesh.m_kNormals.empty())
			MakeNormals(kMesh);
		const std::vector<SPart> kParts = Cut(kMesh);
		pkMesh->SetPrimitiveType(NiPrimitiveType::PRIMITIVE_TRIANGLES);
		pkMesh->SetSubmeshCount((NiUInt32)kParts.size());
		// The values of the vertices, part after part.
		const auto Values = [&]<class T>(const std::vector<T>& kFrom)
		{
			std::vector<std::vector<T>> kTo(kParts.size());
			for (size_t ui = 0; ui < kParts.size(); ++ui)
				for (const unsigned int uiVertex : kParts[ui].m_kVertices)
					kTo[ui].push_back(kFrom[uiVertex]);
			return kTo;
		};
		using E = NiDataStreamElement;
		using S = NiCommonSemantics;
		std::vector<std::vector<NiUInt16>> kIndices, kBones;
		std::vector<std::vector<NiUInt8>> kBlend;
		for (const SPart& kPart : kParts)
		{
			kIndices.push_back(kPart.m_kIndices);
			kBones.push_back(kPart.m_kBones);
			kBlend.push_back(kPart.m_kBlend);
		}
		AddStream(pkMesh, S::INDEX(), 0, E::F_UINT16_1, NiDataStream::USAGE_VERTEX_INDEX, kIndices, 1);
		if (bSkin)
		{
			std::vector<NiPoint3> kWeights;		// the fourth is what is left of 1
			for (const std::array<float, 4>& k : kMesh.m_kWeights)
				kWeights.push_back(NiPoint3(k[0], k[1], k[2]));
			AddStream(pkMesh, S::BONE_PALETTE(), 0, E::F_UINT16_1, NiDataStream::USAGE_USER, kBones, 1);
			AddStream(pkMesh, S::BLENDWEIGHT(), 0, E::F_FLOAT32_3, NiDataStream::USAGE_VERTEX, Values(kWeights), 1);
			AddStream(pkMesh, S::BLENDINDICES(), 0, E::F_UINT8_4, NiDataStream::USAGE_VERTEX, kBlend, 4);
		}
		AddStream(pkMesh, bSkin ? S::POSITION_BP() : S::POSITION(), 0, E::F_FLOAT32_3, NiDataStream::USAGE_VERTEX, Values(kMesh.m_kPlaces), 1);
		AddStream(pkMesh, bSkin ? S::NORMAL_BP() : S::NORMAL(), 0, E::F_FLOAT32_3, NiDataStream::USAGE_VERTEX, Values(kMesh.m_kNormals), 1);
		if (kMesh.m_bTangents && !kMesh.m_kUvs.empty())
		{
			std::vector<NiPoint3> kTangents, kBinormals;
			MakeTangents(kMesh, kTangents, kBinormals);
			AddStream(pkMesh, bSkin ? S::BINORMAL_BP() : S::BINORMAL(), 0, E::F_FLOAT32_3, NiDataStream::USAGE_VERTEX, Values(kBinormals), 1);
			AddStream(pkMesh, bSkin ? S::TANGENT_BP() : S::TANGENT(), 0, E::F_FLOAT32_3, NiDataStream::USAGE_VERTEX, Values(kTangents), 1);
		}
		if (!kMesh.m_kColors.empty())
		{
			std::vector<std::array<NiUInt8, 4>> kColors;
			const auto Byte = [](float f) { return (NiUInt8)(std::clamp(f, 0.0f, 1.0f) * 255.0f + 0.5f); };
			for (const NiColorA& k : kMesh.m_kColors)
				kColors.push_back({Byte(k.r), Byte(k.g), Byte(k.b), Byte(k.a)});
			AddStream(pkMesh, S::COLOR(), 0, E::F_NORMUINT8_4, NiDataStream::USAGE_VERTEX, Values(kColors), 1);
		}
		for (size_t ui = 0; ui < kMesh.m_kUvs.size(); ++ui)
			AddStream(pkMesh, S::TEXCOORD(), (unsigned int)ui, E::F_FLOAT32_2, NiDataStream::USAGE_VERTEX, Values(kMesh.m_kUvs[ui]), 1);
		pkMesh->SetModelBound(BoundOf(kMesh.m_kPlaces));
	}

	NiMesh* BuildMesh(SBuild& kBuild, SModelMesh& kMesh)
	{
		NiMesh* pkMesh = NiNew NiMesh;
		const std::vector<SModelMaterial>& kMaterials = kBuild.m_kModel.m_kMaterials;
		kMesh.m_bTangents = kMesh.m_iMaterial >= 0 && kMesh.m_iMaterial < (int)kMaterials.size() && !kMaterials[kMesh.m_iMaterial].m_kNormal.m_kTexture.empty();
		FillMesh(pkMesh, kMesh);
		if (!kMesh.m_kColors.empty())
			pkMesh->AttachProperty(kBuild.m_spVertexColors);
		if (kMesh.m_iMaterial >= 0)
		{
			const int i = kMesh.m_iMaterial;
			if (kBuild.m_kTextures[i])
				pkMesh->AttachProperty(kBuild.m_kTextures[i]);
			pkMesh->AttachProperty(kBuild.m_kMaterials[i]);
			if (kBuild.m_kAlphas[i])
				pkMesh->AttachProperty(kBuild.m_kAlphas[i]);
			if (kBuild.m_kModel.m_kMaterials[i].m_bTwoSided)
				pkMesh->AttachProperty(kBuild.m_spTwoSided);
		}
		return pkMesh;
	}

	// kBones and kToBone: by the places in kMesh.m_kBones. False when a bone is stretched, and only approximated.
	bool SetSkin(NiMesh* pkMesh, const SModelMesh& kMesh, const std::vector<NiAVObject*>& kBones, const std::vector<SAffine>& kToBone,
		NiAVObject* pkRootParent, const NiTransform& kRootToSkin)
	{
		bool bExact = true;
		NiSkinningMeshModifier* pkSkin = NiNew NiSkinningMeshModifier((NiUInt32)kBones.size());
		pkSkin->SetSoftwareSkinned(false);
		pkSkin->EnableDynamicBounds();
		pkSkin->SetRootBoneParent(pkRootParent);
		pkSkin->SetRootBoneParentToSkinTransform(kRootToSkin);
		std::vector<SAffine> kKept;
		for (size_t ui = 0; ui < kBones.size(); ++ui)
		{
			const SPlace kPlace = Nearest(kToBone[ui]);
			bExact &= IsNear(kPlace.Matrix(), kToBone[ui], kPlace.m_kMove.Length());
			pkSkin->GetBones()[ui] = kBones[ui];
			NiTransform& kTo = pkSkin->GetSkinToBoneTransforms()[ui];
			kTo.m_Rotate = kPlace.Rotate();
			kTo.m_Translate = kPlace.m_kMove;
			kTo.m_fScale = kPlace.m_fScale;
			kKept.push_back(kPlace.Matrix());
		}
		std::vector<std::vector<NiPoint3>> kHeld(kBones.size());
		for (size_t uj = 0; uj < kMesh.m_kPlaces.size(); ++uj)
			for (int i = 0; i < 4; ++i)
				if (kMesh.m_kWeights[uj][i] > 0.0f)
				{
					const int iBone = kMesh.m_kWeightBones[uj][i];
					kHeld[iBone].push_back(kKept[iBone] * kMesh.m_kPlaces[uj]);
				}
		for (size_t ui = 0; ui < kHeld.size(); ++ui)
			pkSkin->GetBoneBounds()[ui] = BoundOf(kHeld[ui]);
		pkMesh->AddModifier(pkSkin, false);
		return bExact;
	}

	void AddSkin(SBuild& kBuild, const SModelMesh& kMesh, NiMesh* pkMesh)
	{
		std::vector<NiAVObject*> kBones;
		std::vector<SAffine> kToBone;
		for (size_t ui = 0; ui < kMesh.m_kBones.size(); ++ui)
		{
			const int iNode = kMesh.m_kBones[ui];
			kBones.push_back(kBuild.m_kObjects[iNode]);
			kToBone.push_back(Rest(kBuild.m_kPlaces[iNode], kBuild.m_kModel.m_kNodes[iNode].m_kWorld) * kMesh.m_kToBone[ui]);
		}
		NiTransform kSame;
		kSame.MakeIdentity();
		if (!SetSkin(pkMesh, kMesh, kBones, kToBone, kBuild.m_spRoot, kSame))
			kBuild.m_kLost.insert(Tr("Les os étirés ou en miroir sont approchés"));
	}

	void BuildMaterials(SBuild& kBuild)
	{
		using M = NiTexturingProperty;
		for (const SModelMaterial& k : kBuild.m_kModel.m_kMaterials)
		{
			NiTexturingProperty* pkTextures = nullptr;
			const M::ClampMode eEdges = k.m_bRepeatU ? k.m_bRepeatV ? M::WRAP_S_WRAP_T : M::WRAP_S_CLAMP_T : k.m_bRepeatV ? M::CLAMP_S_WRAP_T : M::CLAMP_S_CLAMP_T;
			if (!k.m_kTexture.empty() || !k.m_kNormal.m_kTexture.empty())
				pkTextures = NiNew NiTexturingProperty;
			if (!k.m_kTexture.empty())
				pkTextures->SetBaseMap(NiNew M::Map(NiSourceTexture::Create(k.m_kTexture.c_str()), 0, eEdges, M::FILTER_TRILERP));
			if (!k.m_kNormal.m_kTexture.empty())
				pkTextures->SetNormalMap(NiNew M::Map(NiSourceTexture::Create(k.m_kNormal.m_kTexture.c_str()), 0, eEdges, M::FILTER_TRILERP));
			kBuild.m_kTextures.push_back(pkTextures);
			NiMaterialProperty* pkMaterial = NiNew NiMaterialProperty;
			const NiColor kColor(k.m_kColor.r, k.m_kColor.g, k.m_kColor.b);
			pkMaterial->SetName(k.m_kName.c_str());
			pkMaterial->SetAmbientColor(kColor);
			pkMaterial->SetDiffuseColor(kColor);
			pkMaterial->SetSpecularColor(NiColor(0.0f, 0.0f, 0.0f));
			pkMaterial->SetEmittance(k.m_kEmissive);
			pkMaterial->SetAlpha(k.m_kColor.a);
			kBuild.m_kMaterials.push_back(pkMaterial);
			NiAlphaProperty* pkAlpha = nullptr;
			if (k.m_bBlend || k.m_bTest)
			{
				pkAlpha = NiNew NiAlphaProperty;
				pkAlpha->SetAlphaBlending(k.m_bBlend);
				pkAlpha->SetSrcBlendMode(NiAlphaProperty::ALPHA_SRCALPHA);
				pkAlpha->SetDestBlendMode(NiAlphaProperty::ALPHA_INVSRCALPHA);
				pkAlpha->SetAlphaTesting(k.m_bTest);
				pkAlpha->SetTestMode(NiAlphaProperty::TEST_GREATEREQUAL);
				pkAlpha->SetTestRef((unsigned char)(std::clamp(k.m_fTest, 0.0f, 1.0f) * 255.0f + 0.5f));
			}
			kBuild.m_kAlphas.push_back(pkAlpha);
		}
		kBuild.m_spTwoSided = NiNew NiStencilProperty;
		kBuild.m_spTwoSided->SetStencilOn(false);
		kBuild.m_spTwoSided->SetDrawMode(NiStencilProperty::DRAW_BOTH);
		kBuild.m_spVertexColors = NiNew NiVertexColorProperty;
		kBuild.m_spVertexColors->SetSourceMode(NiVertexColorProperty::SOURCE_AMB_DIFF);
		kBuild.m_spVertexColors->SetLightingMode(NiVertexColorProperty::LIGHTING_E_A_D);
	}

	void SetPlace(NiAVObject* pkObject, const SPlace& kPlace)
	{
		pkObject->SetRotate(kPlace.Rotate());
		pkObject->SetTranslate(kPlace.m_kMove);
		pkObject->SetScale(kPlace.m_fScale);
	}

	void BuildScene(SBuild& kBuild, const std::string& kName)
	{
		SModel& kModel = kBuild.m_kModel;
		// The animations find the nodes by their names.
		std::set<std::string> kNames = {kName};
		for (SModelNode& kNode : kModel.m_kNodes)
		{
			const std::string kBase = kNode.m_kName;
			for (int i = 2; !kNames.insert(kNode.m_kName).second; ++i)
				kNode.m_kName = kBase + " " + std::to_string(i);
			kBuild.m_kPlaces.push_back(Nearest(kNode.m_kWorld));
		}
		BuildMaterials(kBuild);
		kBuild.m_spRoot = NiNew NiNode;
		kBuild.m_spRoot->SetName(kName.c_str());

		std::vector<std::vector<SModelMesh*>> kStill(kModel.m_kNodes.size());
		std::vector<bool> kIsNode(kModel.m_kNodes.size());
		for (const SModelNode& kNode : kModel.m_kNodes)
			if (kNode.m_iParent >= 0)
				kIsNode[kNode.m_iParent] = true;
		for (SModelMesh& kMesh : kModel.m_kMeshes)
		{
			if (kMesh.m_kBones.empty())
				kStill[kMesh.m_iNode].push_back(&kMesh);
			for (const int iBone : kMesh.m_kBones)
				kIsNode[iBone] = true;
		}
		for (size_t ui = 0; ui < kModel.m_kNodes.size(); ++ui)
		{
			const SModelNode& kNode = kModel.m_kNodes[ui];
			// A mirror or uneven sizes cannot be kept by the object.
			const SAffine kRest = Rest(kBuild.m_kPlaces[ui], kNode.m_kWorld);
			for (SModelMesh* pkFrom : kStill[ui])
				if (!IsNear(kRest, SAffine(), 1.0f))
					Bake(*pkFrom, kRest);
			// A mesh alone needs no node around it.
			const bool bAlone = kStill[ui].size() == 1 && !kIsNode[ui];
			NiAVObject* pkObject = bAlone ? (NiAVObject*)BuildMesh(kBuild, *kStill[ui][0]) : NiNew NiNode;
			pkObject->SetName(kNode.m_kName.c_str());
			SetPlace(pkObject, Local(kBuild, (int)ui, kBuild.m_kPlaces));
			kBuild.m_kObjects.push_back(pkObject);
			NiNode* pkParent = kNode.m_iParent < 0 ? (NiNode*)kBuild.m_spRoot : NiVerifyStaticCast(NiNode, kBuild.m_kObjects[kNode.m_iParent]);
			pkParent->AttachChild(pkObject);
			for (size_t uj = 0; uj < kStill[ui].size() && !bAlone; ++uj)
			{
				NiMesh* pkMesh = BuildMesh(kBuild, *kStill[ui][uj]);
				pkMesh->SetName((kNode.m_kName + ":" + std::to_string(uj)).c_str());
				NiVerifyStaticCast(NiNode, pkObject)->AttachChild(pkMesh);
			}
		}
		for (SModelMesh& kMesh : kModel.m_kMeshes)
			if (!kMesh.m_kBones.empty())
			{
				// The bones place it: it stays at the root, without a place of its own.
				if ((kModel.m_kNodes[kMesh.m_kBones[0]].m_kWorld * kMesh.m_kToBone[0]).Determinant() < 0.0f)
					for (size_t ui = 0; ui + 2 < kMesh.m_kTriangles.size(); ui += 3)
						std::swap(kMesh.m_kTriangles[ui + 1], kMesh.m_kTriangles[ui + 2]);
				NiMesh* pkMesh = BuildMesh(kBuild, kMesh);
				std::string kFree = kMesh.m_kName + " mesh";
				for (int i = 2; !kNames.insert(kFree).second; ++i)
					kFree = kMesh.m_kName + " mesh " + std::to_string(i);
				pkMesh->SetName(kFree.c_str());
				kBuild.m_spRoot->AttachChild(pkMesh);
				AddSkin(kBuild, kMesh, pkMesh);
			}
		kBuild.m_spRoot->UpdateProperties();
		kBuild.m_spRoot->Update(0.0f);
	}

	// Without the keys that are on the line between their neighbours. pfnNear: whether the value at a frame is near the one
	// found between two others.
	std::vector<int> Needed(int iFrames, const std::function<bool(int, int, int)>& pfnNear)
	{
		std::vector<int> kTaken = {0};
		for (int iFrom = 0; iFrom < iFrames - 1;)
		{
			int iTo = iFrom + 1;
			for (int iNext = iTo + 1; iNext < iFrames; ++iNext)
			{
				bool bGood = true;
				for (int i = iFrom + 1; i < iNext && bGood; ++i)
					bGood = pfnNear(iFrom, i, iNext);
				if (!bGood)
					break;
				iTo = iNext;
			}
			kTaken.push_back(iTo);
			iFrom = iTo;
		}
		return kTaken;
	}

	std::vector<NiSequenceDataPtr> BuildAnimations(SBuild& kBuild)
	{
		const SModel& kModel = kBuild.m_kModel;
		const size_t uiNodes = kModel.m_kNodes.size();
		std::vector<SPlace> kRest;
		for (size_t ui = 0; ui < uiNodes; ++ui)
			kRest.push_back(Local(kBuild, (int)ui, kBuild.m_kPlaces));
		std::vector<std::vector<std::vector<SPlace>>> kAll;		// by animation, frame and node
		std::vector<bool> kMoves(uiNodes);
		std::vector<float> kSteps;
		for (const SModelAnimation& kAnimation : kModel.m_kAnimations)
		{
			const int iFrames = (std::max)(2, (int)std::ceil(kAnimation.m_fDuration * FRAMES - 0.01f) + 1);
			kSteps.push_back(kAnimation.m_fDuration / (iFrames - 1));
			std::vector<std::vector<SPlace>> kFrames(iFrames);
			for (int i = 0; i < iFrames; ++i)
			{
				std::vector<SAffine> kWorld;
				kAnimation.m_pfnPose(i * kSteps.back(), kWorld);
				std::vector<SPlace> kPlaces;
				for (const SAffine& k : kWorld)
					kPlaces.push_back(Nearest(k));
				for (size_t ui = 0; ui < uiNodes; ++ui)
				{
					kFrames[i].push_back(Local(kBuild, (int)ui, kPlaces));
					if (!IsNear(kFrames[i][ui].Matrix(), kRest[ui].Matrix(), kRest[ui].m_kMove.Length() * 0.1f))
						kMoves[ui] = true;
				}
			}
			kAll.push_back(std::move(kFrames));
		}
		std::vector<NiSequenceDataPtr> kSequences;
		std::set<std::string> kNames;
		for (size_t uiAnimation = 0; uiAnimation < kAll.size(); ++uiAnimation)
		{
			const std::vector<std::vector<SPlace>>& kFrames = kAll[uiAnimation];
			const int iFrames = (int)kFrames.size();
			const float fStep = kSteps[uiAnimation];
			std::string kName = kModel.m_kAnimations[uiAnimation].m_kName;
			for (int i = 2; !kNames.insert(kName).second; ++i)
				kName = kModel.m_kAnimations[uiAnimation].m_kName + " " + std::to_string(i);
			NiSequenceData* pkSequence = NiNew NiSequenceData(kName.c_str(), (unsigned int)std::count(kMoves.begin(), kMoves.end(), true));
			// The same nodes in all the animations, for one to follow another without leaving a node where it was.
			for (size_t ui = 0; ui < uiNodes; ++ui)
			{
				if (!kMoves[ui])
					continue;
				const auto At = [&](int i) -> const SPlace& { return kFrames[i][ui]; };
				std::vector<NiQuaternion> kTurns;
				float fLongest = 0.0f;
				for (int i = 0; i < iFrames; ++i)
				{
					NiQuaternion k = At(i).Quaternion();
					// Of the two that make the same turn, the one near the last.
					if (i && k.GetX() * kTurns.back().GetX() + k.GetY() * kTurns.back().GetY() + k.GetZ() * kTurns.back().GetZ() + k.GetW() * kTurns.back().GetW() < 0.0f)
						k = NiQuaternion(-k.GetW(), -k.GetX(), -k.GetY(), -k.GetZ());
					kTurns.push_back(k);
					fLongest = (std::max)(fLongest, At(i).m_kMove.Length());
				}
				const auto Part = [](int iFrom, int i, int iTo) { return float(i - iFrom) / float(iTo - iFrom); };
				const std::vector<int> kMoveKeys = Needed(iFrames, [&](int a, int i, int b)
					{ return (At(a).m_kMove + (At(b).m_kMove - At(a).m_kMove) * Part(a, i, b) - At(i).m_kMove).Length() <= (std::max)(fLongest * 1.0e-4f, 1.0e-6f); });
				const std::vector<int> kScaleKeys = Needed(iFrames, [&](int a, int i, int b)
					{ return std::fabs(At(a).m_fScale + (At(b).m_fScale - At(a).m_fScale) * Part(a, i, b) - At(i).m_fScale) <= At(i).m_fScale * 1.0e-4f; });
				const std::vector<int> kTurnKeys = Needed(iFrames, [&](int a, int i, int b)
				{
					const float f = Part(a, i, b);
					const float af[4] = {kTurns[a].GetX() + (kTurns[b].GetX() - kTurns[a].GetX()) * f, kTurns[a].GetY() + (kTurns[b].GetY() - kTurns[a].GetY()) * f,
						kTurns[a].GetZ() + (kTurns[b].GetZ() - kTurns[a].GetZ()) * f, kTurns[a].GetW() + (kTurns[b].GetW() - kTurns[a].GetW()) * f};
					return std::fabs(af[0] - kTurns[i].GetX()) + std::fabs(af[1] - kTurns[i].GetY()) + std::fabs(af[2] - kTurns[i].GetZ()) +
						std::fabs(af[3] - kTurns[i].GetW()) < 5.0e-5f;
				});
				NiTransformEvaluator* pkEvaluator = NiNew NiTransformEvaluator(NiQuatTransform(At(0).m_kMove, kTurns[0], At(0).m_fScale));
				pkEvaluator->SetIDTag(kModel.m_kNodes[ui].m_kName.c_str(), NiFixedString(), "NiTransformController", NiFixedString(), NiFixedString());
				const auto Still = [](const std::vector<int>& k, const std::function<bool(int)>& pfnSame) { return k.size() == 2 && pfnSame(k[1]); };
				if (!Still(kMoveKeys, [&](int i) { return (At(i).m_kMove - At(0).m_kMove).Length() <= (std::max)(fLongest * 1.0e-4f, 1.0e-6f); }))
				{
					NiLinPosKey* pkKeys = NiNew NiLinPosKey[(unsigned int)kMoveKeys.size()];
					for (size_t uk = 0; uk < kMoveKeys.size(); ++uk)
					{
						pkKeys[uk].SetTime(kMoveKeys[uk] * fStep);
						pkKeys[uk].SetPos(At(kMoveKeys[uk]).m_kMove);
					}
					pkEvaluator->ReplacePosData(pkKeys, (unsigned int)kMoveKeys.size(), NiPosKey::LINKEY);
				}
				if (!Still(kTurnKeys, [&](int i) { return std::fabs(kTurns[i].GetX() * kTurns[0].GetX() + kTurns[i].GetY() * kTurns[0].GetY() +
					kTurns[i].GetZ() * kTurns[0].GetZ() + kTurns[i].GetW() * kTurns[0].GetW()) > 0.9999999f; }))
				{
					NiLinRotKey* pkKeys = NiNew NiLinRotKey[(unsigned int)kTurnKeys.size()];
					for (size_t uk = 0; uk < kTurnKeys.size(); ++uk)
					{
						pkKeys[uk].SetTime(kTurnKeys[uk] * fStep);
						pkKeys[uk].SetQuaternion(kTurns[kTurnKeys[uk]]);
					}
					pkEvaluator->ReplaceRotData(pkKeys, (unsigned int)kTurnKeys.size(), NiRotKey::LINKEY);
				}
				if (!Still(kScaleKeys, [&](int i) { return std::fabs(At(i).m_fScale - At(0).m_fScale) <= At(0).m_fScale * 1.0e-4f; }))
				{
					NiLinFloatKey* pkKeys = NiNew NiLinFloatKey[(unsigned int)kScaleKeys.size()];
					for (size_t uk = 0; uk < kScaleKeys.size(); ++uk)
					{
						pkKeys[uk].SetTime(kScaleKeys[uk] * fStep);
						pkKeys[uk].SetValue(At(kScaleKeys[uk]).m_fScale);
					}
					pkEvaluator->ReplaceScaleData(pkKeys, (unsigned int)kScaleKeys.size(), NiFloatKey::LINKEY);
				}
				pkSequence->AddEvaluator(pkEvaluator);
			}
			const float fEnd = kModel.m_kAnimations[uiAnimation].m_fDuration;
			NiTextKey* pkText = NiNew NiTextKey[2];
			pkText[0].SetTime(0.0f);
			pkText[0].SetText("start");
			pkText[1].SetTime(fEnd);
			pkText[1].SetText("end");
			pkSequence->SetTextKeys(NiNew NiTextKeyExtraData(pkText, 2));
			pkSequence->SetDuration(fEnd);
			pkSequence->SetFrequency(1.0f);
			pkSequence->SetCycleType(NiTimeController::LOOP);
			kSequences.push_back(pkSequence);
		}
		return kSequences;
	}

	void Resize(SModel& kModel, float f)
	{
		if (f == 1.0f)
			return;
		for (SModelNode& kNode : kModel.m_kNodes)
			kNode.m_kWorld.t = kNode.m_kWorld.t * f;
		for (SModelMesh& kMesh : kModel.m_kMeshes)
		{
			for (NiPoint3& k : kMesh.m_kPlaces)
				k = k * f;
			for (SAffine& k : kMesh.m_kToBone)
				k.t = k.t * f;
		}
		for (SModelAnimation& kAnimation : kModel.m_kAnimations)
			kAnimation.m_pfnPose = [f, pfn = kAnimation.m_pfnPose](float fTime, std::vector<SAffine>& kWorld)
			{
				pfn(fTime, kWorld);
				for (SAffine& k : kWorld)
					k.t = k.t * f;
			};
	}

	struct SFolders
	{
		std::filesystem::path m_kTextures, m_kAnimations, m_kKfm;
	};

	SFolders FoldersOf(const std::string& kNif)
	{
		const std::filesystem::path kFolder = std::filesystem::path(kNif).parent_path();
		std::string kLast = kFolder.filename().string();
		for (char& c : kLast)
			c = (char)tolower((unsigned char)c);
		if (kLast != "model")
			return {kFolder, kFolder, kFolder};
		return {kFolder.parent_path() / "texture", kFolder.parent_path() / "animation", kFolder.parent_path()};
	}

	void WriteTextures(SModel& kModel, const std::string& kNif, const CToDds& pfnToDds, SImportResult& kResult)
	{
		namespace fs = std::filesystem;
		const fs::path kFolder = FoldersOf(kNif).m_kTextures;
		std::error_code kCode;
		std::map<std::string, std::string> kDone;		// an image is often in several materials
		std::set<std::string> kUsed;
		for (SModelMaterial& kMaterial : kModel.m_kMaterials)
			for (SModelImage* pkImage : {(SModelImage*)&kMaterial, &kMaterial.m_kNormal})
			{
				SModelImage& kImage = *pkImage;
				if (kImage.m_kTexture.empty())
					continue;
				const std::string kSource = kImage.m_kTextureFile + "|" + kImage.m_kTexture + "|" + std::to_string(kImage.m_kImage.size());
				if (const auto kFound = kDone.find(kSource); kFound != kDone.end())
				{
					kImage.m_kTexture = kFound->second;
					continue;
				}
				std::string kStem = fs::path(kImage.m_kTexture).stem().string();
				for (char& c : kStem)
					if (strchr("<>:\"/\\|?*", c) || (unsigned char)c < 32 || (unsigned char)c > 126)		// a name any computer can read
						c = '_';
				const std::string kBase = kStem.empty() ? "texture" : kStem;
				kStem = kBase;
				for (int i = 2; !kUsed.insert(kStem).second; ++i)
					kStem = kBase + "-" + std::to_string(i);
				const fs::path kTo = kFolder / (kStem + ".dds");
				kImage.m_kTexture = kStem + ".dds";
				kDone[kSource] = kImage.m_kTexture;
				if (fs::exists(kTo, kCode))
				{
					kResult.m_kKept.push_back(kTo.string());
					continue;
				}
				if (kImage.m_kImage.empty() && !fs::is_regular_file(kImage.m_kTextureFile, kCode))
				{
					kResult.m_kLost.push_back(Tr("Texture introuvable : ") + kImage.m_kTextureFile);
					continue;
				}
				fs::create_directories(kFolder, kCode);
				const std::string kTemporary = kTo.string() + ".tmp";
				std::string kError, kBackup;
				if (pfnToDds(kImage.m_kTextureFile, kImage.m_kImage, kTemporary, &kImage != &kMaterial) && PutInPlace(kTemporary, kTo.string(), kError, kBackup))
					kResult.m_kWritten.push_back(kTo.string());
				else
				{
					fs::remove(kTemporary, kCode);
					kResult.m_kLost.push_back(Tr("Texture illisible : ") + kImage.m_kTexture);
				}
			}
	}

	bool Prepare(const std::string& kPath, const SImportOptions& kOptions, SBuild& kBuild, std::string& kError)
	{
		if (!LoadModel(kPath, kBuild.m_kModel, kError))
			return false;
		if (kBuild.m_kModel.m_kMeshes.empty() && kBuild.m_kModel.m_kAnimations.empty())
		{
			kError = Tr("Ce fichier n'a ni maillage ni animation.");
			return false;
		}
		Resize(kBuild.m_kModel, kOptions.m_fScale);
		return true;
	}

	bool WriteObjects(const std::vector<NiObject*>& kObjects, const std::string& kPath, SImportResult& kResult, std::string& kError)
	{
		std::vector<char> kBytes;
		CNifStream kStream;
		for (NiObject* pkObject : kObjects)
			kStream.InsertObject(pkObject);
		unsigned int uiRead = 0;
		CNifStream kBack;
		if (!kStream.SaveBytes(kBytes) || !kBack.LoadBytes(kBytes, uiRead) || uiRead != kBytes.size())
		{
			kError = Tr("Ce qui a été écrit n'a pas pu être relu.");
			return false;
		}
		std::error_code kCode;
		std::filesystem::create_directories(std::filesystem::path(kPath).parent_path(), kCode);
		std::string kBackup;
		if (!WriteBytes(kPath + ".tmp", kBytes))
		{
			kError = Tr("Le fichier n'a pas pu être écrit :\n") + kPath;
			return false;
		}
		if (!PutInPlace(kPath + ".tmp", kPath, kError, kBackup))
			return false;
		kResult.m_kWritten.push_back(kPath);
		return true;
	}
}

std::string PathText(const std::filesystem::path& kPath)
{
	try
	{
		return kPath.string();
	}
	catch (const std::system_error&)
	{
		return {};
	}
}

bool LoadModel(const std::string& kPath, SModel& kModel, std::string& kError)
{
	std::string kExtension = std::filesystem::path(kPath).extension().string();
	for (char& c : kExtension)
		c = (char)tolower((unsigned char)c);
	if (kExtension == ".gltf" || kExtension == ".glb")
		return LoadGltf(kPath, kModel, kError);
	if (kExtension == ".fbx")
		return LoadFbx(kPath, kModel, kError);
	kError = Tr("Ce type de fichier n'est pas pris en charge : ") + kExtension;
	return false;
}

bool ImportModel(const std::string& kPath, const std::string& kNif, const SImportOptions& kOptions, const CToDds& pfnToDds,
	SImportResult& kResult, std::string& kError)
{
	bool bDone = false;
	if (!Guard([&]
	{
		SPlainStreams kPlain;
		SBuild kBuild;
		if (!Prepare(kPath, kOptions, kBuild, kError))
			return;
		WriteTextures(kBuild.m_kModel, kNif, pfnToDds, kResult);
		BuildScene(kBuild, "Scene Root");
		NiZBufferProperty* pkDepth = NiNew NiZBufferProperty;
		pkDepth->SetZBufferTest(true);
		pkDepth->SetZBufferWrite(true);
		kBuild.m_spRoot->AttachProperty(pkDepth);
		if (!WriteObjects({(NiObject*)(NiNode*)kBuild.m_spRoot}, kNif, kResult, kError))
			return;
		if (kOptions.m_bAnimations && !kBuild.m_kModel.m_kAnimations.empty())
		{
			const std::vector<NiSequenceDataPtr> kSequences = BuildAnimations(kBuild);
			std::vector<NiObject*> kObjects;
			for (const NiSequenceDataPtr& spSequence : kSequences)
				kObjects.push_back((NiSequenceData*)spSequence);
			const std::filesystem::path kModelPath = kNif;
			const std::string kStem = kModelPath.stem().string();
			const SFolders kFolders = FoldersOf(kNif);
			const std::filesystem::path kKf = kFolders.m_kAnimations / (kStem + ".kf"), kKfmPath = kFolders.m_kKfm / (kStem + ".kfm");
			if (!WriteObjects(kObjects, kKf.string(), kResult, kError))
				return;
			SKfm kKfm;
			kKfm.m_kModel = ".\\" + kModelPath.lexically_relative(kFolders.m_kKfm).string();
			kKfm.m_iSyncType = NiKFMTool::TYPE_MORPH;
			kKfm.m_iOtherType = NiKFMTool::TYPE_BLEND;
			kKfm.m_fSyncDuration = kKfm.m_fOtherDuration = 0.1f;
			for (size_t ui = 0; ui < kSequences.size(); ++ui)
			{
				SKfmSequence kSequence;
				kSequence.m_uiId = (unsigned int)ui + 1;
				kSequence.m_kFile = ".\\" + kKf.lexically_relative(kFolders.m_kKfm).string();
				kSequence.m_kName = (const char*)kSequences[ui]->GetName();
				for (size_t uj = 0; uj < kSequences.size() && kSequences.size() <= 100; ++uj)
					if (uj != ui)
					{
						SKfmTransition kTransition;
						kTransition.m_uiTo = (unsigned int)uj + 1;
						kTransition.m_iType = NiKFMTool::TYPE_DEFAULT_NONSYNC;
						kSequence.m_kTransitions.push_back(kTransition);
					}
				kKfm.m_kSequences.push_back(std::move(kSequence));
			}
			std::string kBackup;
			if (!SaveKfm(kKfmPath.string(), kKfm, kError, kBackup))
				return;
			kResult.m_kKfm = kKfmPath.string();
			kResult.m_kWritten.push_back(kResult.m_kKfm);
		}
		kBuild.m_kLost.insert(kBuild.m_kModel.m_kLost.begin(), kBuild.m_kModel.m_kLost.end());
		kResult.m_kLost.insert(kResult.m_kLost.end(), kBuild.m_kLost.begin(), kBuild.m_kLost.end());
		bDone = true;
	}, kError))
		return false;
	return bDone;
}

NiNodePtr ImportNodes(const std::string& kPath, const std::string& kNif, const SImportOptions& kOptions, const CToDds& pfnToDds,
	SImportResult& kResult, std::string& kError)
{
	NiNodePtr spRoot;
	if (!Guard([&]
	{
		SPlainStreams kPlain;
		SBuild kBuild;
		if (!Prepare(kPath, kOptions, kBuild, kError))
			return;
		if (kBuild.m_kModel.m_kMeshes.empty())
		{
			kError = Tr("Ce fichier n'a pas de maillage.");
			return;
		}
		WriteTextures(kBuild.m_kModel, kNif, pfnToDds, kResult);
		BuildScene(kBuild, std::filesystem::path(kPath).stem().string());
		if (!kBuild.m_kModel.m_kAnimations.empty())
			kBuild.m_kLost.insert(Tr("Les animations (importe le modèle dans un nouveau fichier pour les avoir)"));
		kBuild.m_kLost.insert(kBuild.m_kModel.m_kLost.begin(), kBuild.m_kModel.m_kLost.end());
		kResult.m_kLost.insert(kResult.m_kLost.end(), kBuild.m_kLost.begin(), kBuild.m_kLost.end());
		spRoot = kBuild.m_spRoot;
	}, kError))
		return nullptr;
	return spRoot;
}

// ---- A mesh in the place of another ----

namespace
{
	// Without the update of Gamebryo, which would play the animations in the document.
	SAffine WorldOf(const NiAVObject* pkObject)
	{
		SAffine kWorld;
		for (; pkObject; pkObject = pkObject->GetParent())
		{
			SAffine kLocal;
			for (int i = 0; i < 3; ++i)
				for (int j = 0; j < 3; ++j)
					kLocal.m[i][j] = pkObject->GetRotate().GetEntry(i, j) * pkObject->GetScale();
			kLocal.t = pkObject->GetTranslate();
			kWorld = kLocal * kWorld;
		}
		return kWorld;
	}

	SAffine FromTransform(const NiTransform& k)
	{
		SAffine kOut;
		for (int i = 0; i < 3; ++i)
			for (int j = 0; j < 3; ++j)
				kOut.m[i][j] = k.m_Rotate.GetEntry(i, j) * k.m_fScale;
		kOut.t = k.m_Translate;
		return kOut;
	}

	NiAVObject* FindNode(NiAVObject* pkObject, const std::string& kName)
	{
		if (pkObject->GetName().Exists() && kName == (const char*)pkObject->GetName())
			return pkObject;
		if (NiNode* pkNode = NiDynamicCast(NiNode, pkObject))
			for (unsigned int ui = 0; ui < pkNode->GetArrayCount(); ++ui)
				if (NiAVObject* pkChild = pkNode->GetAt(ui))
					if (NiAVObject* pkFound = FindNode(pkChild, kName))
						return pkFound;
		return nullptr;
	}

	// The skin a mesh has: where its vertices are and the bones that hold them.
	struct SOldSkin
	{
		std::vector<NiAVObject*> m_kBones;
		std::vector<SAffine> m_kToBone;
		SAffine m_kFromScene;		// to the space of the skin
		std::vector<NiPoint3> m_kPlaces;
		std::vector<std::array<float, 4>> m_kWeights;
		std::vector<std::array<int, 4>> m_kWeightBones;
		NiAVObject* m_pkRootParent = nullptr;
		NiTransform m_kRootToSkin;
		int m_iTop = 0;				// the highest bone
	};

	SOldSkin ReadSkin(NiMesh* pkMesh, NiSkinningMeshModifier* pkSkin)
	{
		SOldSkin kOld;
		if (!pkSkin->GetBoneCount())
			return kOld;
		for (NiUInt32 ui = 0; ui < pkSkin->GetBoneCount(); ++ui)
		{
			kOld.m_kBones.push_back(pkSkin->GetBones()[ui]);
			kOld.m_kToBone.push_back(FromTransform(pkSkin->GetSkinToBoneTransforms()[ui]));
		}
		kOld.m_pkRootParent = pkSkin->GetRootBoneParent();
		kOld.m_kRootToSkin = pkSkin->GetRootBoneParentToSkinTransform();
		// By the highest bone, as BindPlace does for a model: the space of a skin is often not the one of the scene.
		int iLeast = INT_MAX;
		for (size_t ui = 0; ui < kOld.m_kBones.size(); ++ui)
		{
			int iDepth = 0;
			for (const NiAVObject* pk = kOld.m_kBones[ui]; pk; pk = pk->GetParent())
				++iDepth;
			if (iDepth < iLeast)
			{
				iLeast = iDepth;
				kOld.m_iTop = (int)ui;
			}
		}
		kOld.m_kFromScene = (WorldOf(kOld.m_kBones[kOld.m_iTop]) * kOld.m_kToBone[kOld.m_iTop]).Inverse();
		using S = NiCommonSemantics;
		using E = NiDataStreamElement;
		const NiUInt8 ucRead = NiDataStream::LOCK_TOOL_READ;
		NiDataStreamElementLock kPlaces(pkMesh, S::POSITION_BP(), 0, E::F_FLOAT32_3, ucRead), kWeights(pkMesh, S::BLENDWEIGHT(), 0, E::F_FLOAT32_3, ucRead),
			kBlend(pkMesh, S::BLENDINDICES(), 0, E::F_UINT8_4, ucRead), kPalette(pkMesh, S::BONE_PALETTE(), 0, E::F_UINT16_1, ucRead);
		if (!kPlaces.IsLocked() || !kWeights.IsLocked() || !kBlend.IsLocked())
			return kOld;
		for (NiUInt32 uiPart = 0; uiPart < pkMesh->GetSubmeshCount(); ++uiPart)
		{
			auto itPlace = kPlaces.begin<NiPoint3>(uiPart);
			auto itWeight = kWeights.begin<NiPoint3>(uiPart);
			auto itBlend = kBlend.begin<std::array<NiUInt8, 4>>(uiPart);
			for (NiUInt32 ui = 0; ui < kPlaces.count(uiPart); ++ui)
			{
				const NiPoint3 kWeight = itWeight[ui];
				std::array<float, 4> af = {kWeight.x, kWeight.y, kWeight.z, (std::max)(0.0f, 1.0f - kWeight.x - kWeight.y - kWeight.z)};
				std::array<int, 4> ai = {};
				for (int i = 0; i < 4; ++i)
				{
					const NiUInt32 uiPlace = itBlend[ui][i];
					ai[i] = !kPalette.IsLocked() ? (int)uiPlace : uiPlace < kPalette.count(uiPart) ? (int)kPalette.begin<NiUInt16>(uiPart)[uiPlace] : 0;
					if (ai[i] >= (int)kOld.m_kBones.size() || af[i] < 1.0e-4f)
						af[i] = 0.0f, ai[i] = 0;
				}
				kOld.m_kPlaces.push_back(itPlace[ui]);
				kOld.m_kWeights.push_back(af);
				kOld.m_kWeightBones.push_back(ai);
			}
		}
		return kOld;
	}

	void Move(SModelMesh& kMesh, const SAffine& k)
	{
		if (kMesh.m_kNormals.empty())
			MakeNormals(kMesh);
		Bake(kMesh, k);
	}

	// Where the skin puts the vertices before any animation, by its highest bone.
	SAffine BindPlace(const SModel& kModel, const SModelMesh& kMesh)
	{
		size_t uiTop = 0;
		for (size_t ui = 1; ui < kMesh.m_kBones.size(); ++ui)
			if (kMesh.m_kBones[ui] < kMesh.m_kBones[uiTop])
				uiTop = ui;
		return kModel.m_kNodes[kMesh.m_kBones[uiTop]].m_kWorld * kMesh.m_kToBone[uiTop];
	}

	void Join(SModelMesh& kTo, const SModelMesh& kMore)
	{
		const size_t uiOld = kTo.m_kPlaces.size(), uiNew = uiOld + kMore.m_kPlaces.size();
		kTo.m_kPlaces.insert(kTo.m_kPlaces.end(), kMore.m_kPlaces.begin(), kMore.m_kPlaces.end());
		kTo.m_kNormals.insert(kTo.m_kNormals.end(), kMore.m_kNormals.begin(), kMore.m_kNormals.end());
		if (!kTo.m_kColors.empty() || !kMore.m_kColors.empty())
		{
			kTo.m_kColors.resize(uiOld, NiColorA(1.0f, 1.0f, 1.0f, 1.0f));
			kTo.m_kColors.insert(kTo.m_kColors.end(), kMore.m_kColors.begin(), kMore.m_kColors.end());
			kTo.m_kColors.resize(uiNew, NiColorA(1.0f, 1.0f, 1.0f, 1.0f));
		}
		kTo.m_kUvs.resize((std::max)(kTo.m_kUvs.size(), kMore.m_kUvs.size()));
		for (size_t ui = 0; ui < kTo.m_kUvs.size(); ++ui)
		{
			kTo.m_kUvs[ui].resize(uiOld, NiPoint2(0.0f, 0.0f));
			if (ui < kMore.m_kUvs.size())
				kTo.m_kUvs[ui].insert(kTo.m_kUvs[ui].end(), kMore.m_kUvs[ui].begin(), kMore.m_kUvs[ui].end());
			kTo.m_kUvs[ui].resize(uiNew, NiPoint2(0.0f, 0.0f));
		}
		for (const unsigned int ui : kMore.m_kTriangles)
			kTo.m_kTriangles.push_back(ui + (unsigned int)uiOld);
		kTo.m_kWeights.insert(kTo.m_kWeights.end(), kMore.m_kWeights.begin(), kMore.m_kWeights.end());
		kTo.m_kWeightBones.insert(kTo.m_kWeightBones.end(), kMore.m_kWeightBones.begin(), kMore.m_kWeightBones.end());
	}
}

bool ListMeshes(const std::string& kPath, std::vector<std::string>& kNames, std::string& kError)
{
	bool bRead = false;
	SModel kModel;
	if (!Guard([&] { bRead = LoadModel(kPath, kModel, kError); }, kError) || !bRead)
		return false;
	for (const SModelMesh& kMesh : kModel.m_kMeshes)
		if (std::find(kNames.begin(), kNames.end(), kMesh.m_kName) == kNames.end())
			kNames.push_back(kMesh.m_kName);
	return true;
}

bool ReplaceMesh(NiMesh* pkMesh, const std::string& kPath, const SReplaceOptions& kOptions, std::vector<std::string>& kLost, std::string& kError)
{
	SModel kModel;
	if (!LoadModel(kPath, kModel, kError))
		return false;
	Resize(kModel, kOptions.m_fScale);
	NiSkinningMeshModifier* pkSkin = NiGetModifier(NiSkinningMeshModifier, pkMesh);
	SOldSkin kOld;
	if (pkSkin)
	{
		kOld = ReadSkin(pkMesh, pkSkin);
		if (kOld.m_kPlaces.empty())		// without bones neither
		{
			kError = Tr("La peau de ce maillage n'a pas pu être lue.");
			return false;
		}
	}
	const bool bTangents = pkMesh->FindStreamRef(pkSkin ? NiCommonSemantics::TANGENT_BP() : NiCommonSemantics::TANGENT(), 0) != nullptr;
	const bool bColors = pkMesh->FindStreamRef(NiCommonSemantics::COLOR(), 0) != nullptr;
	SModelMesh kNew;
	std::map<NiAVObject*, int> kPlaces;		// in the new list of bones
	std::vector<NiAVObject*> kBones;
	std::vector<SAffine> kToBone;
	std::set<std::string> kUnknown;
	std::set<int> kMaterials;
	const SPlace* pkFrame = nullptr;
	SPlace kFrame;
	int iLent = 0;
	const auto AddBone = [&](NiAVObject* pkBone)
	{
		const auto [itPlace, bNew] = kPlaces.try_emplace(pkBone, (int)kBones.size());
		if (bNew)
		{
			kBones.push_back(pkBone);
			const auto itOld = std::find(kOld.m_kBones.begin(), kOld.m_kBones.end(), pkBone);
			// One the skin did not have: by where it is beside one that it had.
			kToBone.push_back(itOld != kOld.m_kBones.end() ? kOld.m_kToBone[itOld - kOld.m_kBones.begin()] :
				WorldOf(pkBone).Inverse() * kOld.m_kFromScene.Inverse());
		}
		return itPlace->second;
	};
	NiAVObject* pkTop = pkMesh;
	while (pkTop->GetParent())
		pkTop = pkTop->GetParent();
	for (SModelMesh& kMesh : kModel.m_kMeshes)
	{
		if (!kOptions.m_kMesh.empty() && kMesh.m_kName != kOptions.m_kMesh)
			continue;
		kMaterials.insert(kMesh.m_iMaterial);
		const bool bFromSkin = !kMesh.m_kBones.empty();
		const SAffine kScene = bFromSkin ? BindPlace(kModel, kMesh) : kModel.m_kNodes[kMesh.m_iNode].m_kWorld;
		if (!pkSkin)
		{
			// At the place of the old one, or where the file puts it in the scene.
			if (!pkFrame)
			{
				kFrame = Nearest(kOptions.m_bScene || bFromSkin ? WorldOf(pkMesh) : kScene);
				pkFrame = &kFrame;
			}
			if (kFrame.m_fScale <= 0.0f)
			{
				kError = Tr("Ce maillage a une taille nulle.");
				return false;
			}
			Move(kMesh, kFrame.Matrix().Inverse() * kScene);
			kMesh.m_kWeights.clear();
			kMesh.m_kWeightBones.clear();
			Join(kNew, kMesh);
			continue;
		}
		Move(kMesh, kOld.m_kFromScene * kScene);
		if (bFromSkin)
		{
			// The bones of the open file, by their names; for one it does not have, the nearest above.
			std::vector<int> kFound;
			for (const int iNode : kMesh.m_kBones)
			{
				NiAVObject* pkBone = nullptr;
				for (int i = iNode; i >= 0 && !pkBone; i = kModel.m_kNodes[i].m_iParent)
				{
					for (NiAVObject* pk : kOld.m_kBones)
						if (!pkBone && pk->GetName().Exists() && kModel.m_kNodes[i].m_kName == (const char*)pk->GetName())
							pkBone = pk;
					if (!pkBone)
						pkBone = FindNode(pkTop, kModel.m_kNodes[i].m_kName);
					if (pkBone == pkMesh)
						pkBone = nullptr;
					if (i == iNode && !pkBone)
						kUnknown.insert(kModel.m_kNodes[i].m_kName);
				}
				kFound.push_back(AddBone(pkBone ? pkBone : kOld.m_kBones[kOld.m_iTop]));
			}
			if (kUnknown.size() == kMesh.m_kBones.size())
			{
				kError = Tr("Aucun os du modèle n'a le nom d'un os de ce fichier.");
				return false;
			}
			for (std::array<int, 4>& ai : kMesh.m_kWeightBones)
				for (int& i : ai)
					i = kFound[i];
		}
		else
			for (const NiPoint3& kPoint : kMesh.m_kPlaces)
			{
				// Held as the nearest vertex of the old mesh.
				size_t uiNear = 0;
				float fNear = FLT_MAX;
				for (size_t ui = 0; ui < kOld.m_kPlaces.size(); ++ui)
				{
					const NiPoint3 k = kOld.m_kPlaces[ui] - kPoint;
					if (const float f = k.x * k.x + k.y * k.y + k.z * k.z; f < fNear)
					{
						fNear = f;
						uiNear = ui;
					}
				}
				std::array<int, 4> ai = kOld.m_kWeightBones[uiNear];
				for (int i = 0; i < 4; ++i)
					ai[i] = kOld.m_kWeights[uiNear][i] > 0.0f ? AddBone(kOld.m_kBones[ai[i]]) : 0;
				kMesh.m_kWeights.push_back(kOld.m_kWeights[uiNear]);
				kMesh.m_kWeightBones.push_back(ai);
				++iLent;
			}
		Join(kNew, kMesh);
	}
	if (kNew.m_kTriangles.empty())
	{
		kError = Tr("Ce fichier n'a pas de maillage.");
		return false;
	}
	// The colors of the vertices are for the material that stays: white changes nothing.
	if (bColors && kNew.m_kColors.empty())
		kNew.m_kColors.assign(kNew.m_kPlaces.size(), NiColorA(1.0f, 1.0f, 1.0f, 1.0f));
	for (size_t ui = 0; ui < kBones.size(); ++ui)
		kNew.m_kBones.push_back((int)ui);

	while (pkMesh->GetModifierCount())
	{
		NiMeshModifier* pkModifier = pkMesh->GetModifierAt(0);
		if (pkModifier != pkSkin)
			kLost.push_back(std::string(Tr("Le modificateur ")) + pkModifier->GetRTTI()->GetName());
		if (!pkMesh->RemoveModifierAt(0))
			break;
	}
	pkMesh->RemoveAllStreamRefs();
	kNew.m_bTangents = bTangents;
	FillMesh(pkMesh, kNew);
	if (pkSkin)
		SetSkin(pkMesh, kNew, kBones, kToBone, kOld.m_pkRootParent, kOld.m_kRootToSkin);
	if (!kUnknown.empty())
	{
		std::string kNames;
		for (const std::string& kName : kUnknown)
			kNames += (kNames.empty() ? "" : ", ") + kName;
		kLost.push_back(Tr("Ces os ne sont pas dans le fichier, leur parent les remplace : ") + kNames);
	}
	if (iLent)
		kLost.push_back(Tr("Le modèle n'a pas d'os : ceux de l'ancien maillage lui sont donnés, à vérifier avec une animation"));
	if (kMaterials.size() > 1)
		kLost.push_back(Tr("Les différents matériaux du modèle : l'objet n'en garde qu'un, le sien"));
	return true;
}
