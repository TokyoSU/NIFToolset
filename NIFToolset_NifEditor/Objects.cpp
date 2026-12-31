#include "Objects.h"
#include "Fields.h"
#include "Preview.h"
#include <NiAudio.h>
#include <NiBillboardNode.h>
#include <NiCamera.h>
#include <NiLODNode.h>
#include <NiPortal.h>
#include <NiRangeLODData.h>
#include <NiRoom.h>
#include <NiScreenLODData.h>
#include <NiSortAdjustNode.h>
#include <NiSourceTexture.h>
#include <NiTextureEffect.h>
#include <algorithm>
#include <cmath>
#include <utility>
#include <vector>

namespace
{
	const char* const FACE_MODES[] = {"Face à la caméra", "Tourne autour de la verticale", "Face à la caméra, sans rouler",
		"Face au centre de la caméra", "Face au centre, sans rouler"};
	const char* const SORT_MODES[] = {"Comme le node au-dessus", "Sans tri"};
	const char* const EFFECT_TYPES[] = {"Lumière projetée", "Ombre projetée", "Reflet de l'environnement", "Brouillard",
		"Éclairage différé (G-buffer)", "Éclairage différé (L-buffer)"};
	const char* const EFFECT_COORDS[] = {"Projection parallèle", "Projection en perspective", "Sphère", "Cube, spéculaire", "Cube, diffus"};
	const float DEGREES = 180.0f / NI_PI;

	// Gamebryo keeps these to itself.
	struct SConeAccess : NiAudioSource
	{
		static bool Get(const NiAudioSource* pk) { return (pk->*(&SConeAccess::GetCone))(); }
		static void Set(NiAudioSource* pk, bool b) { (pk->*(&SConeAccess::SetCone))(b); }
	};

	template <class SETTER>
	void Vector(CFields& kFields, const char* pcLabel, NiPoint3 kValue, SETTER pfnSet)
	{
		const bool bEdited = ImGui::DragFloat3(pcLabel, &kValue.x, 0.01f, 0.0f, 0.0f, "%.3f");
		kFields.Done(bEdited, pcLabel, kValue, pfnSet);
	}

	void ShowName(const char* pcLabel, NiAVObject* pkObject)
	{
		ImGui::Text("%s : %s", pcLabel, !pkObject ? Tr("(aucun)") : pkObject->GetName().Exists() ? (const char*)pkObject->GetName() : pkObject->GetRTTI()->GetName());
	}

	void DrawCamera(CFields& kFields, NiCamera* pk)
	{
		ImGui::SeparatorText(Tr("Caméra"));
		const NiFrustum kView = pk->GetViewFrustum();
		const auto Set = [=](auto pfnChange) { return [=](auto kValue) { NiFrustum kNew = pk->GetViewFrustum(); pfnChange(kNew, kValue); pk->SetViewFrustum(kNew); }; };
		kFields.Bool(Tr("Sans perspective"), kView.m_bOrtho, Set([](NiFrustum& k, bool b) { k.m_bOrtho = b; }));
		if (!kView.m_bOrtho && kView.m_fTop > kView.m_fBottom)
			// The sides are at a distance of one: they all follow, and the image keeps its shape.
			kFields.Float(Tr("Angle de vue (°)"), (std::atan(kView.m_fTop) - std::atan(kView.m_fBottom)) * DEGREES, Set([](NiFrustum& k, float f)
			{
				const float fScale = 2.0f * std::tan(f / DEGREES * 0.5f) / (k.m_fTop - k.m_fBottom);
				for (float* pf : {&k.m_fLeft, &k.m_fRight, &k.m_fTop, &k.m_fBottom})
					*pf *= fScale;
			}), 0.2f, 1.0f, 170.0f);
		kFields.Float(Tr("Gauche"), kView.m_fLeft, Set([](NiFrustum& k, float f) { k.m_fLeft = f; }));
		kFields.Float(Tr("Droite"), kView.m_fRight, Set([](NiFrustum& k, float f) { k.m_fRight = f; }));
		kFields.Float(Tr("Haut"), kView.m_fTop, Set([](NiFrustum& k, float f) { k.m_fTop = f; }));
		kFields.Float(Tr("Bas"), kView.m_fBottom, Set([](NiFrustum& k, float f) { k.m_fBottom = f; }));
		kFields.Float(Tr("Distance la plus proche"), kView.m_fNear, Set([](NiFrustum& k, float f) { k.m_fNear = f; }), 0.1f, 0.0001f, kView.m_fFar);
		kFields.Float(Tr("Distance la plus loin"), kView.m_fFar, Set([](NiFrustum& k, float f) { k.m_fFar = f; }), 1.0f, kView.m_fNear, 1.0e7f);
		kFields.Float(Tr("Niveaux de détail, facteur"), pk->GetLODAdjust(), [=](float f) { pk->SetLODAdjust(f); }, 0.01f, 0.0001f, 1000.0f);
		const NiRect<float> kPort = pk->GetViewPort();
		float afPort[] = {kPort.m_left, kPort.m_right, kPort.m_top, kPort.m_bottom};
		const bool bEdited = ImGui::DragFloat4(Tr("Zone de l'écran"), afPort, 0.005f, 0.0f, 1.0f, "%.3f", ImGuiSliderFlags_AlwaysClamp);
		kFields.Done(bEdited, Tr("Zone de l'écran"), NiRect<float>(afPort[0], afPort[1], afPort[2], afPort[3]), [=](const NiRect<float>& k) { pk->SetViewPort(k); });
		ImGui::SetItemTooltip("%s", Tr("Gauche, droite, haut, bas : de 0 à 1"));
	}

	void DrawRanges(CFields& kFields, NiRangeLODData* pk)
	{
		Vector(kFields, Tr("Centre"), pk->GetCenter(), [=](const NiPoint3& k) { pk->SetCenter(k); });
		const unsigned int uiCount = pk->GetNumRanges();
		kFields.Int(Tr("Niveaux"), (int)uiCount, [=](int i)
		{
			std::vector<std::pair<float, float>> kOld(uiCount);
			for (unsigned int ui = 0; ui < uiCount; ++ui)
				pk->GetRange(ui, kOld[ui].first, kOld[ui].second);
			pk->SetNumRanges((unsigned int)i);
			for (unsigned int ui = 0; ui < (unsigned int)i; ++ui)
				if (ui < uiCount)
					pk->SetRange(ui, kOld[ui].first, kOld[ui].second);
				else
				{
					// It starts where the one before ends.
					float fNear = 0.0f, fFar = 0.0f;
					if (ui)
						pk->GetRange(ui - 1, fNear, fFar);
					pk->SetRange(ui, fFar, fFar + 100.0f);
				}
		}, 1, 32);
		for (unsigned int ui = 0; ui < uiCount; ++ui)
		{
			std::pair<float, float> kRange;
			pk->GetRange(ui, kRange.first, kRange.second);
			const std::string kLabel = Tr("Enfant ") + std::to_string(ui) + Tr(" : de, à");
			const bool bEdited = ImGui::DragFloatRange2(kLabel.c_str(), &kRange.first, &kRange.second, 0.5f, 0.0f, 1.0e7f, "%.1f", nullptr, ImGuiSliderFlags_AlwaysClamp);
			kFields.Done(bEdited, kLabel.c_str(), kRange, [=](const std::pair<float, float>& k) { pk->SetRange(ui, k.first, k.second); });
		}
	}

	void DrawProportions(CFields& kFields, NiScreenLODData* pk)
	{
		const NiBound kBound = pk->GetBound();
		Vector(kFields, Tr("Centre"), kBound.GetCenter(), [=](const NiPoint3& k) { NiBound kNew = kBound; kNew.SetCenter(k); pk->SetBound(kNew); });
		kFields.Float(Tr("Rayon"), kBound.GetRadius(), [=](float f) { NiBound kNew = kBound; kNew.SetRadius(f); pk->SetBound(kNew); }, 0.1f, 0.0f, 1.0e7f);
		for (unsigned int ui = 0; ui < pk->GetNumProportions(); ++ui)
			kFields.Float((Tr("Part de l'écran ") + std::to_string(ui + 1)).c_str(), pk->GetProportion(ui), [=](float f) { pk->SetProportion(ui, f); }, 0.002f, 0.0f, 1.0f);
	}

	void DrawLOD(CFields& kFields, NiLODData* pkData)
	{
		ImGui::SeparatorText(Tr("Niveaux de détail"));
		if (NiRangeLODData* pk = NiDynamicCast(NiRangeLODData, pkData))
			DrawRanges(kFields, pk);
		else if (NiScreenLODData* pk = NiDynamicCast(NiScreenLODData, pkData))
			DrawProportions(kFields, pk);
	}

	void DrawLODNode(CFields& kFields, NiLODNode* pk)
	{
		kFields.Bool(Tr("Change avec la distance"), pk->GetLODActive(), [=](bool b) { pk->SetLODActive(b); });
		if (pk->GetLODData())
			return DrawLOD(kFields, pk->GetLODData());
		const bool bMake = ImGui::Button(Tr("Créer les distances"));
		kFields.Done(bMake, Tr("Créer les distances"), (std::max)(pk->GetArrayCount(), 1u), [=](unsigned int uiCount)
		{
			NiRangeLODData* pkNew = NiNew NiRangeLODData;
			pkNew->SetCenter(NiPoint3::ZERO);
			pkNew->SetNumRanges(uiCount);
			for (unsigned int ui = 0; ui < uiCount; ++ui)
				pkNew->SetRange(ui, ui * 100.0f, (ui + 1) * 100.0f);
			pk->SetLODData(pkNew);
		});
	}

	void DrawEffect(CFields& kFields, NiTextureEffect* pk)
	{
		ImGui::SeparatorText(Tr("Texture projetée"));
		kFields.Bool(Tr("Allumée"), pk->GetSwitch(), [=](bool b) { pk->SetSwitch(b); });
		kFields.Choice("Type", pk->GetTextureType(), EFFECT_TYPES, [=](int i) { pk->SetTextureType((NiTextureEffect::TextureType)i); });
		kFields.Choice("Projection", pk->GetTextureCoordGen(), EFFECT_COORDS, [=](int i) { pk->SetTextureCoordGen((NiTextureEffect::CoordGenType)i); });
		if (NiSourceTexture* pkTexture = NiDynamicCast(NiSourceTexture, pk->GetEffectTexture()))
		{
			kFields.Text(Tr("Fichier"), pkTexture->GetFilename(), [=](const std::string& k) { pkTexture->SetFilename(k.c_str()); });
			Preview::Draw(pkTexture, ImGui::GetFontSize() * 6.0f);
		}
		else if (!pk->GetEffectTexture())
		{
			const bool bAdd = ImGui::Button(Tr("Ajouter une texture"));
			kFields.Done(bAdd, Tr("Ajouter une texture"), 0, [=](int) { pk->SetEffectTexture(NiSourceTexture::Create("texture.dds")); });
		}
		kFields.Choice(Tr("Bords"), pk->GetTextureClamp(), CLAMP_MODES, [=](int i) { pk->SetTextureClamp((NiTexturingProperty::ClampMode)i); });
		kFields.Choice(Tr("Filtre"), pk->GetTextureFilter(), FILTER_MODES, [=](int i) { pk->SetTextureFilter((NiTexturingProperty::FilterMode)i); });
		kFields.Int(Tr("Anisotropie"), pk->GetMaxAnisotropy(), [=](int i) { pk->SetMaxAnisotropy((unsigned short)i); }, 1, 16);
		kFields.Bool(Tr("Coupée par un plan"), pk->GetClippingPlaneEnable(), [=](bool b) { pk->SetClippingPlaneEnable(b); });
		if (pk->GetClippingPlaneEnable())
		{
			const NiPlane kPlane = pk->GetModelClippingPlane();
			Vector(kFields, Tr("Direction du plan"), kPlane.GetNormal(), [=](const NiPoint3& k) { pk->SetModelClippingPlane(NiPlane(k, kPlane.GetConstant())); });
			kFields.Float(Tr("Distance du plan"), kPlane.GetConstant(), [=](float f) { pk->SetModelClippingPlane(NiPlane(kPlane.GetNormal(), f)); });
		}
	}

	void DrawPortal(CFields& kFields, NiPortal* pk)
	{
		ImGui::SeparatorText(Tr("Portail"));
		kFields.Bool(Tr("Ouvert"), pk->GetActive(), [=](bool b) { pk->SetActive(b); });
		ShowName(Tr("Mène à"), pk->GetAdjoiner());
		for (unsigned short us = 0; us < pk->GetVertexCount(); ++us)
			Vector(kFields, (Tr("Coin ") + std::to_string(us + 1)).c_str(), pk->GetVertices()[us], [=](const NiPoint3& k) { pk->GetVertices()[us] = k; });
	}

	void DrawRoom(NiRoom* pk)
	{
		ImGui::SeparatorText(Tr("Salle"));
		ImGui::Text(Tr("%u mur(s)"), pk->GetWallArray().GetSize());
		for (NiTListIterator kPos = pk->GetOutgoingPortalList().GetHeadPos(); kPos;)
			ShowName(Tr("Portail de sortie"), pk->GetOutgoingPortalList().GetNext(kPos));
		for (NiTListIterator kPos = pk->GetIncomingPortalList().GetHeadPos(); kPos;)
			ShowName(Tr("Portail d'entrée"), pk->GetIncomingPortalList().GetNext(kPos));
	}

	void DrawSound(CFields& kFields, NiAudioSource* pk)
	{
		ImGui::SeparatorText(Tr("Son"));
		kFields.Text(Tr("Fichier"), pk->GetFilename(), [=](const std::string& k) { pk->SetFilename(k.c_str()); });
		kFields.Float("Volume", pk->GetGain(), [=](float f) { pk->SetGain(f); }, 0.005f, 0.0f, 1.0f);
		std::pair<float, float> kDistance;
		pk->GetMinMaxDistance(kDistance.first, kDistance.second);
		const bool bEdited = ImGui::DragFloatRange2(Tr("Distances"), &kDistance.first, &kDistance.second, 0.5f, 0.0f, 1.0e7f, "%.1f", nullptr, ImGuiSliderFlags_AlwaysClamp);
		kFields.Done(bEdited, Tr("Distances"), kDistance, [=](const std::pair<float, float>& k) { pk->SetMinMaxDistance(k.first, k.second); });
		ImGui::SetItemTooltip("%s", Tr("Au volume entier jusqu'à la première, ne baisse plus après la seconde"));
		kFields.Bool(Tr("En boucle"), pk->GetLoopCount() == NiAudioSource::LOOP_INFINITE, [=](bool b) { pk->SetLoopCount(b ? NiAudioSource::LOOP_INFINITE : NiAudioSource::LOOP_SINGLE); });
		if (pk->GetLoopCount() != NiAudioSource::LOOP_INFINITE)
			kFields.Int(Tr("Nombre de fois"), pk->GetLoopCount(), [=](int i) { pk->SetLoopCount(i); }, 1, 1000);
		kFields.Bool(Tr("Lu pendant qu'il joue"), pk->GetStreamed(), [=](bool b) { pk->SetStreamed(b); });
		kFields.Bool(Tr("Dans une direction"), SConeAccess::Get(pk), [=](bool b) { SConeAccess::Set(pk, b); });
		if (SConeAccess::Get(pk))
		{
			NiPoint3 kCone;
			pk->GetConeData(kCone.x, kCone.y, kCone.z);
			const auto Set = [=](float NiPoint3::* pfMember) { return [=](float f) { NiPoint3 k = kCone; k.*pfMember = f; pk->SetConeData(k.x, k.y, k.z); }; };
			kFields.Float(Tr("Angle intérieur (°)"), kCone.x, Set(&NiPoint3::x), 0.5f, 0.0f, 360.0f);
			kFields.Float(Tr("Angle extérieur (°)"), kCone.y, Set(&NiPoint3::y), 0.5f, 0.0f, 360.0f);
			kFields.Float(Tr("Volume en dehors"), kCone.z, Set(&NiPoint3::z), 0.005f, 0.0f, 1.0f);
		}
	}
}

void DrawObjects(CFields& kFields, NiObject* pkObject)
{
	if (auto* pk = NiDynamicCast(NiBillboardNode, pkObject))
		kFields.Choice(Tr("Orientation"), pk->GetMode(), FACE_MODES, [=](int i) { pk->SetMode((NiBillboardNode::FaceMode)i); });
	else if (auto* pk = NiDynamicCast(NiSortAdjustNode, pkObject))
		kFields.Choice(Tr("Tri de la transparence"), pk->GetSortingMode(), SORT_MODES, [=](int i) { pk->SetSortingMode((NiSortAdjustNode::SortingMode)i); });
	else if (auto* pk = NiDynamicCast(NiLODNode, pkObject))
		DrawLODNode(kFields, pk);
	else if (auto* pk = NiDynamicCast(NiLODData, pkObject))
		DrawLOD(kFields, pk);
	else if (auto* pk = NiDynamicCast(NiCamera, pkObject))
		DrawCamera(kFields, pk);
	else if (auto* pk = NiDynamicCast(NiTextureEffect, pkObject))
		DrawEffect(kFields, pk);
	else if (auto* pk = NiDynamicCast(NiPortal, pkObject))
		DrawPortal(kFields, pk);
	else if (auto* pk = NiDynamicCast(NiRoom, pkObject))
		DrawRoom(pk);
	else if (auto* pk = NiDynamicCast(NiAudioSource, pkObject))
		DrawSound(kFields, pk);
}
