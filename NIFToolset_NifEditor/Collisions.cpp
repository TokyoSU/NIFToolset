#include "Collisions.h"
#include "Fields.h"
#include "Lang.h"
#include "NifDocument.h"
#include "NifView.h"
#include <NiBoxBV.h>
#include <NiCapsuleBV.h>
#include <NiCollisionData.h>
#include <NiCommonSemantics.h>
#include <NiDataStreamElementLock.h>
#include <NiHalfSpaceBV.h>
#include <NiMesh.h>
#include <NiSphereBV.h>
#include <NiUnionBV.h>
#include <algorithm>
#include <cmath>
#include <functional>

namespace
{
	const char* const TESTS_BY[] = {"Aucun", "Les triangles, par boîtes", "Les triangles", "La forme", "La sphère du modèle"};
	const NiCollisionData::CollisionMode MODES[] = {NiCollisionData::NOTEST, NiCollisionData::USE_OBB, NiCollisionData::USE_TRI, NiCollisionData::USE_ABV,
		NiCollisionData::USE_NIBOUND};
	const char* const PROPAGATIONS[] = {"Si l'objet est touché", "S'il n'est pas touché", "Toujours", "Jamais"};
	const char* const SHAPES[] = {"Aucune", "Sphère", "Boîte", "Capsule"};
	const unsigned int MAX_TRIANGLES = 4000;

	using CLine = std::function<void(const NiPoint3&, const NiPoint3&)>;

	// A new shape around the object.
	NiBoundingVolume* MakeShape(int iShape, NiAVObject* pkObject)
	{
		NiBound kBound;
		kBound.SetCenterAndRadius(NiPoint3::ZERO, 1.0f);
		if (NiMesh* pkMesh = NiDynamicCast(NiMesh, pkObject))
			kBound = pkMesh->GetModelBound();
		const float fRadius = kBound.GetRadius() > 0.0f ? kBound.GetRadius() : 1.0f;
		const NiPoint3 kCenter = kBound.GetCenter();
		if (iShape == 1)
		{
			NiSphereBV* pk = NiNew NiSphereBV;
			pk->SetCenter(kCenter);
			pk->SetRadius(fRadius);
			return pk;
		}
		if (iShape == 2)
		{
			NiBoxBV* pk = NiNew NiBoxBV;
			pk->SetCenter(kCenter);
			const NiPoint3 akAxes[] = {NiPoint3::UNIT_X, NiPoint3::UNIT_Y, NiPoint3::UNIT_Z};
			for (int i = 0; i < 3; ++i)
			{
				pk->SetAxis(i, akAxes[i]);
				pk->SetExtent(i, fRadius);
			}
			return pk;
		}
		if (iShape == 3)
		{
			NiCapsuleBV* pk = NiNew NiCapsuleBV;
			pk->SetCenter(kCenter);
			pk->SetAxis(NiPoint3::UNIT_Z);
			pk->SetRadius(fRadius * 0.5f);
			pk->SetExtent(fRadius);
			return pk;
		}
		return nullptr;
	}

	template <class SETTER>
	void Vector(CFields& kFields, const char* pcLabel, NiPoint3 kValue, SETTER pfnSet)
	{
		const bool bEdited = ImGui::DragFloat3(pcLabel, &kValue.x, 0.05f, 0.0f, 0.0f, "%.3f");
		kFields.Done(bEdited, pcLabel, kValue, pfnSet);
	}

	void Circle(const NiPoint3& kCenter, const NiPoint3& kU, const NiPoint3& kV, const CLine& pfnLine, float fFrom = 0.0f, float fTurn = NI_TWO_PI)
	{
		const int iCount = 32;
		for (int i = 0; i < iCount; ++i)
		{
			const float f0 = fFrom + fTurn * i / iCount, f1 = fFrom + fTurn * (i + 1) / iCount;
			pfnLine(kCenter + kU * std::cos(f0) + kV * std::sin(f0), kCenter + kU * std::cos(f1) + kV * std::sin(f1));
		}
	}

	// Two axes across the first.
	void Across(const NiPoint3& kAxis, NiPoint3& kU, NiPoint3& kV)
	{
		kU = kAxis.UnitCross(std::fabs(kAxis.z) < 0.9f ? NiPoint3::UNIT_Z : NiPoint3::UNIT_X);
		kV = kAxis.UnitCross(kU);
	}

	// In the space of the shape.
	void DrawShape(const NiBoundingVolume* pkShape, const CLine& pfnLine)
	{
		switch (pkShape->Type())
		{
		case NiBoundingVolume::SPHERE_BV:
		{
			const NiSphereBV* pk = (const NiSphereBV*)pkShape;
			const float f = pk->GetRadius();
			Circle(pk->GetCenter(), NiPoint3::UNIT_X * f, NiPoint3::UNIT_Y * f, pfnLine);
			Circle(pk->GetCenter(), NiPoint3::UNIT_Y * f, NiPoint3::UNIT_Z * f, pfnLine);
			Circle(pk->GetCenter(), NiPoint3::UNIT_Z * f, NiPoint3::UNIT_X * f, pfnLine);
			break;
		}
		case NiBoundingVolume::BOX_BV:
		{
			const NiBoxBV* pk = (const NiBoxBV*)pkShape;
			const auto Corner = [&](int i)
			{
				NiPoint3 k = pk->GetCenter();
				for (int iAxis = 0; iAxis < 3; ++iAxis)
					k += pk->GetAxis(iAxis) * (pk->GetExtent(iAxis) * (i >> iAxis & 1 ? 1.0f : -1.0f));
				return k;
			};
			for (int i = 0; i < 8; ++i)
				for (int iAxis = 0; iAxis < 3; ++iAxis)
					if (!(i >> iAxis & 1))
						pfnLine(Corner(i), Corner(i | 1 << iAxis));
			break;
		}
		case NiBoundingVolume::CAPSULE_BV:
		{
			// The extent goes to the end of the round part.
			const NiCapsuleBV* pk = (const NiCapsuleBV*)pkShape;
			const float f = pk->GetRadius(), fHalf = (std::max)(0.0f, pk->GetExtent() - f);
			NiPoint3 kU, kV;
			Across(pk->GetAxis(), kU, kV);
			for (const float fSide : {-1.0f, 1.0f})
			{
				const NiPoint3 kEnd = pk->GetCenter() + pk->GetAxis() * (fHalf * fSide), kOut = pk->GetAxis() * (f * fSide);
				Circle(kEnd, kU * f, kV * f, pfnLine);
				Circle(kEnd, kU * f, kOut, pfnLine, 0.0f, NI_PI);
				Circle(kEnd, kV * f, kOut, pfnLine, 0.0f, NI_PI);
			}
			for (const NiPoint3& k : {kU * f, kV * f, kU * -f, kV * -f})
				pfnLine(pk->GetCenter() + pk->GetAxis() * fHalf + k, pk->GetCenter() - pk->GetAxis() * fHalf + k);
			break;
		}
		case NiBoundingVolume::HALFSPACE_BV:
		{
			// A part of its plane, and the side it leaves free.
			const NiHalfSpaceBV* pk = (const NiHalfSpaceBV*)pkShape;
			NiPoint3 kU, kV;
			Across(pk->GetNormal(), kU, kV);
			for (int i = -5; i <= 5; ++i)
			{
				pfnLine(pk->GetCenter() + kU * (float)i - kV * 5.0f, pk->GetCenter() + kU * (float)i + kV * 5.0f);
				pfnLine(pk->GetCenter() + kV * (float)i - kU * 5.0f, pk->GetCenter() + kV * (float)i + kU * 5.0f);
			}
			pfnLine(pk->GetCenter(), pk->GetCenter() + pk->GetNormal() * 3.0f);
			break;
		}
		case NiBoundingVolume::UNION_BV:
			for (unsigned int ui = 0; ui < ((const NiUnionBV*)pkShape)->GetSize(); ++ui)
				if (const NiBoundingVolume* pkPart = ((const NiUnionBV*)pkShape)->GetBoundingVolume(ui))
					DrawShape(pkPart, pfnLine);
			break;
		default:
			break;
		}
	}

	void DrawTriangles(NiMesh* pkMesh, const CLine& pfnLine)
	{
		using S = NiCommonSemantics;
		using E = NiDataStreamElement;
		const NiUInt8 ucRead = NiDataStream::LOCK_TOOL_READ;
		if (pkMesh->GetPrimitiveType() != NiPrimitiveType::PRIMITIVE_TRIANGLES)
			return;
		NiDataStreamElementLock kPlaces(pkMesh, S::POSITION(), 0, E::F_FLOAT32_3, ucRead), kPlacesBp(pkMesh, S::POSITION_BP(), 0, E::F_FLOAT32_3, ucRead),
			kIndices(pkMesh, S::INDEX(), 0, E::F_UINT16_1, ucRead);
		NiDataStreamElementLock& kFrom = kPlaces.IsLocked() ? kPlaces : kPlacesBp;
		if (!kFrom.IsLocked() || !kIndices.IsLocked())
			return;
		unsigned int uiLeft = MAX_TRIANGLES;
		for (NiUInt32 uiPart = 0; uiPart < pkMesh->GetSubmeshCount(); ++uiPart)
		{
			auto itPlace = kFrom.begin<NiPoint3>(uiPart);
			auto itIndex = kIndices.begin<NiUInt16>(uiPart);
			const NiUInt32 uiPlaces = kFrom.count(uiPart);
			for (NiUInt32 ui = 0; ui + 2 < kIndices.count(uiPart) && uiLeft; ui += 3, --uiLeft)
				for (int i = 0; i < 3; ++i)
				{
					const NiUInt16 usA = itIndex[ui + i], usB = itIndex[ui + (i + 1) % 3];
					if (usA < uiPlaces && usB < uiPlaces)
						pfnLine(itPlace[usA], itPlace[usB]);
				}
		}
	}
}

void DrawCollision(CFields& kFields, NiCollisionData* pk)
{
	ImGui::SeparatorText("Collision");
	int iMode = 0;
	for (int i = 0; i < 5; ++i)
		if (MODES[i] == pk->GetCollisionMode())
			iMode = i;
	kFields.Choice(Tr("Test"), iMode, TESTS_BY, [=](int i) { pk->SetCollisionMode(MODES[i]); });
	kFields.Choice(Tr("Teste les enfants"), (int)pk->GetPropagationMode(), PROPAGATIONS, [=](int i) { pk->SetPropagationMode((NiCollisionData::PropagationMode)i); });
	NiBoundingVolume* pkShape = pk->GetModelSpaceABV();
	const int iType = pkShape ? pkShape->Type() : NiBoundingVolume::BASE_BV;
	if (iType > NiBoundingVolume::CAPSULE_BV)
	{
		ImGui::TextDisabled(Tr("Cette forme est seulement montrée."));
		return;
	}
	kFields.Choice(Tr("Forme"), iType + 1, SHAPES, [=](int i)
	{
		if (i == iType + 1)
			return;
		pk->SetModelSpaceABV(MakeShape(i, pk->GetSceneGraphObject()));
		if (i && pk->GetCollisionMode() == NiCollisionData::NOTEST)
			pk->SetCollisionMode(NiCollisionData::USE_ABV);
	});
	if (iType == NiBoundingVolume::SPHERE_BV)
	{
		NiSphereBV* pkSphere = (NiSphereBV*)pkShape;
		Vector(kFields, Tr("Centre"), pkSphere->GetCenter(), [=](const NiPoint3& k) { pkSphere->SetCenter(k); });
		kFields.Float(Tr("Rayon"), pkSphere->GetRadius(), [=](float f) { pkSphere->SetRadius(f); }, 0.05f, 0.0f, 1000000.0f);
	}
	else if (iType == NiBoundingVolume::BOX_BV)
	{
		NiBoxBV* pkBox = (NiBoxBV*)pkShape;
		Vector(kFields, Tr("Centre"), pkBox->GetCenter(), [=](const NiPoint3& k) { pkBox->SetCenter(k); });
		Vector(kFields, Tr("Demi-côtés"), NiPoint3(pkBox->GetExtent(0), pkBox->GetExtent(1), pkBox->GetExtent(2)), [=](const NiPoint3& k)
		{
			for (int i = 0; i < 3; ++i)
				pkBox->SetExtent(i, (std::max)(0.0f, k[i]));
		});
	}
	else if (iType == NiBoundingVolume::CAPSULE_BV)
	{
		NiCapsuleBV* pkCapsule = (NiCapsuleBV*)pkShape;
		Vector(kFields, Tr("Centre"), pkCapsule->GetCenter(), [=](const NiPoint3& k) { pkCapsule->SetCenter(k); });
		Vector(kFields, Tr("Axe"), pkCapsule->GetAxis(), [=](NiPoint3 k)
		{
			if (k.Unitize() > 0.0f)
				pkCapsule->SetAxis(k);
		});
		kFields.Float(Tr("Demi-longueur"), pkCapsule->GetExtent(), [=](float f) { pkCapsule->SetExtent((std::max)(f, pkCapsule->GetRadius())); }, 0.05f, 0.0f, 1000000.0f);
		kFields.Float(Tr("Rayon"), pkCapsule->GetRadius(), [=](float f) { pkCapsule->SetRadius((std::min)(f, pkCapsule->GetExtent())); }, 0.05f, 0.0f, 1000000.0f);
	}
	if (MODES[iMode] == NiCollisionData::USE_ABV && !pkShape)
		ImGui::TextWrapped("%s", Tr("Sans forme, ce test ne trouve rien."));
}

void DrawCollisionLines(ImDrawList* pkList, const CNifDocument& kDocument, const CNifView& kView, bool bAll, int iSelected)
{
	if (!kView.IsOf(kDocument))
		return;
	const ImVec4& kArea = kView.GetArea();
	pkList->PushClipRect(ImVec2(kArea.x, kArea.y), ImVec2(kArea.z, kArea.w));
	const std::vector<SNifBlock>& kBlocks = kDocument.GetBlocks();
	for (int iBlock = 0; iBlock < (int)kBlocks.size(); ++iBlock)
	{
		NiCollisionData* pkCollision = NiDynamicCast(NiCollisionData, kBlocks[iBlock].m_pkObject);
		if (!pkCollision)
			continue;
		NiAVObject* pkOwner = pkCollision->GetSceneGraphObject();
		const int iOwner = kDocument.FindBlock(pkOwner);
		const bool bChosen = iSelected == iBlock || (iSelected >= 0 && iSelected == iOwner);
		NiAVObject* pkInView = NiDynamicCast(NiAVObject, kView.GetObject(iOwner));
		if (!pkInView || (!bAll && !bChosen))
			continue;
		// The shape of the document at the place the view gives to its object.
		const NiTransform kWorld = pkInView->GetWorldTransform();
		const ImU32 uiColor = bChosen ? IM_COL32(255, 170, 60, 255) : IM_COL32(255, 120, 200, 200);
		const CLine pfnLine = [&](const NiPoint3& kA, const NiPoint3& kB)
		{
			ImVec2 k0, k1;
			if (kView.Project(kWorld * kA, k0) && kView.Project(kWorld * kB, k1))
				pkList->AddLine(k0, k1, uiColor, bChosen ? 2.0f : 1.5f);
		};
		const NiCollisionData::CollisionMode eMode = pkCollision->GetCollisionMode();
		NiMesh* pkMesh = NiDynamicCast(NiMesh, pkOwner);
		if (pkMesh && (eMode == NiCollisionData::USE_OBB || eMode == NiCollisionData::USE_TRI))
			DrawTriangles(pkMesh, pfnLine);
		else if (pkMesh && eMode == NiCollisionData::USE_NIBOUND)
		{
			NiSphereBV kSphere;
			kSphere.SetCenter(pkMesh->GetModelBound().GetCenter());
			kSphere.SetRadius(pkMesh->GetModelBound().GetRadius());
			DrawShape(&kSphere, pfnLine);
		}
		else if (const NiBoundingVolume* pkShape = pkCollision->GetModelSpaceABV())
			DrawShape(pkShape, pfnLine);
	}
	pkList->PopClipRect();
}
