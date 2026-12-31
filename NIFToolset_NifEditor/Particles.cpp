#include "Particles.h"
#include "Fields.h"
#include "Lang.h"
#include <NiBoolData.h>
#include <NiBoolInterpolator.h>
#include <NiFloatData.h>
#include <NiFloatInterpolator.h>
#include <NiPSAirFieldForce.h>
#include <NiPSAlignedQuadGenerator.h>
#include <NiPSBombForce.h>
#include <NiPSBoxEmitter.h>
#include <NiPSCurveEmitter.h>
#include <NiPSCylinderEmitter.h>
#include <NiPSDragFieldForce.h>
#include <NiPSDragForce.h>
#include <NiPSEmitParticlesCtlr.h>
#include <NiPSGravityFieldForce.h>
#include <NiPSGravityForce.h>
#include <NiPSMeshEmitter.h>
#include <NiPSParticleSystem.h>
#include <NiPSPlanarCollider.h>
#include <NiPSRadialFieldForce.h>
#include <NiPSSimulator.h>
#include <NiPSSimulatorCollidersStep.h>
#include <NiPSSimulatorForcesStep.h>
#include <NiPSSimulatorGeneralStep.h>
#include <NiPSSpawner.h>
#include <NiPSSphereEmitter.h>
#include <NiPSSphericalCollider.h>
#include <NiPSTorusEmitter.h>
#include <NiPSTurbulenceFieldForce.h>
#include <NiPSVortexFieldForce.h>
#include <algorithm>
#include <cmath>
#include <vector>

namespace
{
	const char* const LOOP_MODES[] = {"Garde la première clé", "Garde la dernière clé", "Sur toute la vie", "Boucle", "Aller-retour"};
	const char* const GRAVITY_TYPES[] = {"Dans une direction", "Vers un point"};
	const char* const MESH_EMISSIONS[] = {"Les sommets", "Le centre des faces", "Le milieu des arêtes", "Toute la surface des faces",
		"Toute la longueur des arêtes"};
	const char* const MESH_DIRECTIONS[] = {"Selon les normales", "Au hasard", "Selon l'inclinaison et la direction"};
	const float DEGREES = 180.0f / NI_PI;

	template <class SETTER>
	void Angle(CFields& kFields, const char* pcLabel, float fValue, SETTER pfnSet)
	{
		kFields.Float(pcLabel, fValue * DEGREES, [=](float f) { pfnSet(f / DEGREES); }, 0.5f);
	}

	template <class SETTER>
	void Vector(CFields& kFields, const char* pcLabel, NiPoint3 kValue, SETTER pfnSet)
	{
		const bool bEdited = ImGui::DragFloat3(pcLabel, &kValue.x, 0.01f, 0.0f, 0.0f, "%.3f");
		kFields.Done(bEdited, pcLabel, kValue, pfnSet);
	}

	void DrawEmitter(CFields& kFields, NiPSEmitter* pk)
	{
		kFields.Float(Tr("Durée de vie (s)"), pk->GetLifeSpan(), [=](float f) { pk->SetLifeSpan(f); }, 0.01f, 0.001f, 1000.0f);
		kFields.Float(Tr("Durée de vie, écart"), pk->GetLifeSpanVar(), [=](float f) { pk->SetLifeSpanVar(f); }, 0.01f, 0.0f, 1000.0f);
		kFields.Float(Tr("Taille"), pk->GetSize(), [=](float f) { pk->SetSize(f); }, 0.01f, 0.0f, 100000.0f);
		kFields.Float(Tr("Taille, écart"), pk->GetSizeVar(), [=](float f) { pk->SetSizeVar(f); }, 0.01f, 0.0f, 100000.0f);
		kFields.Float(Tr("Vitesse"), pk->GetSpeed(), [=](float f) { pk->SetSpeed(f); });
		kFields.Float(Tr("Vitesse, écart"), pk->GetSpeedVar(), [=](float f) { pk->SetSpeedVar(f); });
		Angle(kFields, Tr("Inclinaison (°)"), pk->GetDeclination(), [=](float f) { pk->SetDeclination(f); });
		Angle(kFields, Tr("Inclinaison, écart (°)"), pk->GetDeclinationVar(), [=](float f) { pk->SetDeclinationVar(f); });
		Angle(kFields, Tr("Direction (°)"), pk->GetPlanarAngle(), [=](float f) { pk->SetPlanarAngle(f); });
		Angle(kFields, Tr("Direction, écart (°)"), pk->GetPlanarAngleVar(), [=](float f) { pk->SetPlanarAngleVar(f); });
		Angle(kFields, Tr("Angle de départ (°)"), pk->GetRotAngle(), [=](float f) { pk->SetRotAngle(f); });
		Angle(kFields, Tr("Angle de départ, écart (°)"), pk->GetRotAngleVar(), [=](float f) { pk->SetRotAngleVar(f); });
		Angle(kFields, Tr("Rotation (°/s)"), pk->GetRotSpeed(), [=](float f) { pk->SetRotSpeed(f); });
		Angle(kFields, Tr("Rotation, écart (°/s)"), pk->GetRotSpeedVar(), [=](float f) { pk->SetRotSpeedVar(f); });
		kFields.Bool(Tr("Rotation dans les deux sens"), pk->GetRandomRotSpeedSign(), [=](bool b) { pk->SetRandomRotSpeedSign(b); });
		if (auto* pkBox = NiDynamicCast(NiPSBoxEmitter, pk))
		{
			kFields.Float(Tr("Largeur de la zone"), pkBox->GetEmitterWidth(), [=](float f) { pkBox->SetEmitterWidth(f); }, 0.05f, 0.0f, 100000.0f);
			kFields.Float(Tr("Hauteur de la zone"), pkBox->GetEmitterHeight(), [=](float f) { pkBox->SetEmitterHeight(f); }, 0.05f, 0.0f, 100000.0f);
			kFields.Float(Tr("Profondeur de la zone"), pkBox->GetEmitterDepth(), [=](float f) { pkBox->SetEmitterDepth(f); }, 0.05f, 0.0f, 100000.0f);
		}
		else if (auto* pkSphere = NiDynamicCast(NiPSSphereEmitter, pk))
			kFields.Float(Tr("Rayon de la zone"), pkSphere->GetEmitterRadius(), [=](float f) { pkSphere->SetEmitterRadius(f); }, 0.05f, 0.0f, 100000.0f);
		else if (auto* pkCylinder = NiDynamicCast(NiPSCylinderEmitter, pk))
		{
			kFields.Float(Tr("Rayon de la zone"), pkCylinder->GetEmitterRadius(), [=](float f) { pkCylinder->SetEmitterRadius(f); }, 0.05f, 0.0f, 100000.0f);
			kFields.Float(Tr("Hauteur de la zone"), pkCylinder->GetEmitterHeight(), [=](float f) { pkCylinder->SetEmitterHeight(f); }, 0.05f, 0.0f, 100000.0f);
		}
		else if (auto* pkTorus = NiDynamicCast(NiPSTorusEmitter, pk))
		{
			kFields.Float(Tr("Rayon de la zone"), pkTorus->GetEmitterRadius(), [=](float f) { pkTorus->SetEmitterRadius(f); }, 0.05f, 0.0f, 100000.0f);
			kFields.Float(Tr("Épaisseur de l'anneau"), pkTorus->GetEmitterSectionRadius(), [=](float f) { pkTorus->SetEmitterSectionRadius(f); }, 0.05f, 0.0f, 100000.0f);
		}
		else if (auto* pkMesh = NiDynamicCast(NiPSMeshEmitter, pk))
		{
			kFields.Choice(Tr("Sortent de"), pkMesh->GetMeshEmissionType(), MESH_EMISSIONS, [=](int i) { pkMesh->SetMeshEmissionType((NiPSMeshEmitter::MeshEmissionType)i); });
			kFields.Choice(Tr("Partent"), pkMesh->GetInitialVelocityType(), MESH_DIRECTIONS, [=](int i) { pkMesh->SetInitialVelocityType((NiPSMeshEmitter::InitialVelocityType)i); });
			for (NiUInt32 ui = 0; ui < pkMesh->GetMeshEmitterCount(); ++ui)
				if (NiMesh* pkFrom = pkMesh->GetMeshEmitter(ui))
					ImGui::Text(Tr("Maillage : %s"), pkFrom->GetName().Exists() ? (const char*)pkFrom->GetName() : "?");
		}
		else if (auto* pkCurve = NiDynamicCast(NiPSCurveEmitter, pk))
			ImGui::Text(Tr("Courbe de : %s"), pkCurve->GetCurveParent() && pkCurve->GetCurveParent()->GetName().Exists() ? (const char*)pkCurve->GetCurveParent()->GetName() : "?");
	}

	void DrawForce(CFields& kFields, NiPSForce* pkForce)
	{
		kFields.Bool(Tr("Actif"), pkForce->GetActive(), [=](bool b) { pkForce->SetActive(b); });
		if (auto* pk = NiDynamicCast(NiPSGravityForce, pkForce))
		{
			kFields.Float(Tr("Force"), pk->GetStrength(), [=](float f) { pk->SetStrength(f); });
			kFields.Choice(Tr("Type"), pk->GetForceType(), GRAVITY_TYPES, [=](int i) { pk->SetForceType((NiPSForceDefinitions::GravityData::ForceType)i); });
			Vector(kFields, Tr("Axe"), pk->GetGravityAxis(), [=](const NiPoint3& k) { pk->SetGravityAxis(k); });
			kFields.Float(Tr("Baisse avec la distance"), pk->GetDecay(), [=](float f) { pk->SetDecay(f); });
			kFields.Float("Turbulence", pk->GetTurbulence(), [=](float f) { pk->SetTurbulence(f); });
			kFields.Float(Tr("Échelle de la turbulence"), pk->GetTurbulenceScale(), [=](float f) { pk->SetTurbulenceScale(f); });
		}
		else if (auto* pk = NiDynamicCast(NiPSDragForce, pkForce))
		{
			kFields.Float(Tr("Freinage (0 à 1)"), pk->GetPercentage(), [=](float f) { pk->SetPercentage(f); }, 0.005f, 0.0f, 1.0f);
			Vector(kFields, Tr("Axe"), pk->GetDragAxis(), [=](const NiPoint3& k) { pk->SetDragAxis(k); });
			kFields.Float(Tr("Portée"), pk->GetRange(), [=](float f) { pk->SetRange(f); });
			kFields.Float(Tr("Bord de la portée"), pk->GetRangeFalloff(), [=](float f) { pk->SetRangeFalloff(f); });
		}
		else if (auto* pk = NiDynamicCast(NiPSBombForce, pkForce))
		{
			kFields.Float(Tr("Force"), pk->GetDeltaV(), [=](float f) { pk->SetDeltaV(f); });
			Vector(kFields, Tr("Axe"), pk->GetBombAxis(), [=](const NiPoint3& k) { pk->SetBombAxis(k); });
			kFields.Float(Tr("Baisse avec la distance"), pk->GetDecay(), [=](float f) { pk->SetDecay(f); });
		}
		else if (auto* pk = NiDynamicCast(NiPSFieldForce, pkForce))
		{
			kFields.Float(Tr("Force"), pk->GetMagnitude(), [=](float f) { pk->SetMagnitude(f); });
			kFields.Float(Tr("Baisse avec la distance"), pk->GetAttenuation(), [=](float f) { pk->SetAttenuation(f); });
			kFields.Bool(Tr("Portée limitée"), pk->GetUseMaxDistance(), [=](bool b) { pk->SetUseMaxDistance(b); });
			kFields.Float(Tr("Portée"), pk->GetMaxDistance(), [=](float f) { pk->SetMaxDistance(f); });
			if (auto* pkGravity = NiDynamicCast(NiPSGravityFieldForce, pk))
				Vector(kFields, "Direction", pkGravity->GetDirection(), [=](const NiPoint3& k) { pkGravity->SetDirection(k); });
			else if (auto* pkDrag = NiDynamicCast(NiPSDragFieldForce, pk))
			{
				kFields.Bool(Tr("Dans une direction"), pkDrag->GetUseDirection(), [=](bool b) { pkDrag->SetUseDirection(b); });
				Vector(kFields, "Direction", pkDrag->GetDirection(), [=](const NiPoint3& k) { pkDrag->SetDirection(k); });
			}
			else if (auto* pkRadial = NiDynamicCast(NiPSRadialFieldForce, pk))
				kFields.Float(Tr("Part radiale"), pkRadial->GetRadialFactor(), [=](float f) { pkRadial->SetRadialFactor(f); });
			else if (auto* pkTurbulence = NiDynamicCast(NiPSTurbulenceFieldForce, pk))
				kFields.Float(Tr("Fréquence"), pkTurbulence->GetFrequency(), [=](float f) { pkTurbulence->SetFrequency(f); });
			else if (auto* pkVortex = NiDynamicCast(NiPSVortexFieldForce, pk))
				Vector(kFields, "Direction", pkVortex->GetDirection(), [=](const NiPoint3& k) { pkVortex->SetDirection(k); });
			else if (auto* pkAir = NiDynamicCast(NiPSAirFieldForce, pk))
			{
				Vector(kFields, "Direction", pkAir->GetDirection(), [=](const NiPoint3& k) { pkAir->SetDirection(k); });
				kFields.Float(Tr("Frottement de l'air"), pkAir->GetAirFriction(), [=](float f) { pkAir->SetAirFriction(f); });
				kFields.Float(Tr("Vitesse transmise"), pkAir->GetInheritedVelocity(), [=](float f) { pkAir->SetInheritedVelocity(f); });
			}
		}
	}

	void DrawCollider(CFields& kFields, NiPSCollider* pk)
	{
		kFields.Bool(Tr("Actif"), pk->GetActive(), [=](bool b) { pk->SetActive(b); });
		kFields.Float(Tr("Rebond"), pk->GetBounce(), [=](float f) { pk->SetBounce(f); });
		kFields.Bool(Tr("Meurt au contact"), pk->GetDieOnCollide(), [=](bool b) { pk->SetDieOnCollide(b); });
		kFields.Bool(Tr("En crée d'autres au contact"), pk->GetSpawnOnCollide(), [=](bool b) { pk->SetSpawnOnCollide(b); });
		if (auto* pkPlane = NiDynamicCast(NiPSPlanarCollider, pk))
		{
			kFields.Float(Tr("Largeur"), pkPlane->GetWidth(), [=](float f) { pkPlane->SetWidth(f); });
			kFields.Float(Tr("Hauteur"), pkPlane->GetHeight(), [=](float f) { pkPlane->SetHeight(f); });
		}
		else if (auto* pkSphere = NiDynamicCast(NiPSSphericalCollider, pk))
			kFields.Float(Tr("Rayon"), pkSphere->GetRadius(), [=](float f) { pkSphere->SetRadius(f); });
	}

	void DrawSpawner(CFields& kFields, NiPSSpawner* pk)
	{
		kFields.Int(Tr("Générations"), pk->GetNumSpawnGenerations(), [=](int i) { pk->SetNumSpawnGenerations((NiUInt16)i); }, 0, 65535);
		kFields.Float(Tr("Part qui en crée (0 à 1)"), pk->GetPercentageSpawned(), [=](float f) { pk->SetPercentageSpawned(f); }, 0.005f, 0.0f, 1.0f);
		kFields.Int(Tr("Nombre, au moins"), (int)pk->GetMinNumToSpawn(), [=](int i) { pk->SetMinNumToSpawn((NiUInt32)i); }, 0, 65535);
		kFields.Int(Tr("Nombre, au plus"), (int)pk->GetMaxNumToSpawn(), [=](int i) { pk->SetMaxNumToSpawn((NiUInt32)i); }, 0, 65535);
		kFields.Float(Tr("Durée de vie (s)"), pk->GetLifeSpan(), [=](float f) { pk->SetLifeSpan(f); }, 0.01f, 0.0f, 1000.0f);
		kFields.Float(Tr("Durée de vie, écart"), pk->GetLifeSpanVar(), [=](float f) { pk->SetLifeSpanVar(f); }, 0.01f, 0.0f, 1000.0f);
		kFields.Float(Tr("Vitesse"), pk->GetSpawnSpeedFactor(), [=](float f) { pk->SetSpawnSpeedFactor(f); });
		kFields.Float(Tr("Dispersion"), pk->GetSpawnDirChaos(), [=](float f) { pk->SetSpawnDirChaos(f); });
	}

	// The keys over the life of a particle. pfnRow: the widgets of one, after its time. pfnSet: all of them again.
	template <class KEY, class ROW, class SETTER>
	void DrawKeys(CFields& kFields, const char* pcName, const KEY* pkKeys, unsigned int uiCount, const KEY& kFirst, ROW pfnRow, SETTER pfnSet)
	{
		if (!ImGui::TreeNodeEx(pcName, 0, "%s (%u)", pcName, uiCount))
			return;
		std::vector<KEY> kKeys(pkKeys, pkKeys + (pkKeys ? uiCount : 0));
		for (size_t ui = 0; ui < kKeys.size(); ++ui)
		{
			ImGui::PushID((int)ui);
			ImGui::SetNextItemWidth(ImGui::GetFontSize() * 5.0f);
			float fTime = kKeys[ui].m_fTime;
			const float fLeast = ui ? kKeys[ui - 1].m_fTime : 0.0f, fMost = ui + 1 < kKeys.size() ? kKeys[ui + 1].m_fTime : 1000.0f;
			const bool bTime = ImGui::DragFloat("##temps", &fTime, 0.005f, fLeast, fMost, "%.3f", ImGuiSliderFlags_AlwaysClamp);
			kFields.Done(bTime, pcName, fTime, [=](float f) { std::vector<KEY> k = kKeys; k[ui].m_fTime = f; pfnSet(k); });
			ImGui::SameLine();
			pfnRow(kKeys[ui], [=](const KEY& kNew) { std::vector<KEY> k = kKeys; k[ui] = kNew; pfnSet(k); });
			ImGui::PopID();
		}
		ImGui::BeginDisabled(kKeys.size() > 250);
		const bool bAdd = ImGui::Button(Tr("Ajouter une clé"));
		kFields.Done(bAdd, Tr("Ajouter une clé"), 0, [=](int)
		{
			std::vector<KEY> k = kKeys;
			k.push_back(k.empty() ? kFirst : k.back());
			if (k.size() > 1)
				k.back().m_fTime = (std::max)(1.0f, k.back().m_fTime);
			pfnSet(k);
		});
		ImGui::EndDisabled();
		ImGui::SameLine();
		ImGui::BeginDisabled(kKeys.empty());
		const bool bLess = ImGui::Button(Tr("Retirer la dernière"));
		kFields.Done(bLess, Tr("Retirer une clé"), 0, [=](int) { std::vector<KEY> k = kKeys; k.pop_back(); pfnSet(k); });
		ImGui::EndDisabled();
		ImGui::TreePop();
	}

	void DrawLife(CFields& kFields, NiPSSimulatorGeneralStep* pk)
	{
		kFields.Float(Tr("Grandit pendant (s)"), pk->GetGrowTime(), [=](float f) { pk->SetGrowTime(f); }, 0.01f, 0.0f, 1000.0f);
		kFields.Float(Tr("Rétrécit pendant (s)"), pk->GetShrinkTime(), [=](float f) { pk->SetShrinkTime(f); }, 0.01f, 0.0f, 1000.0f);
		const auto Number = [&](const char* pcName, float fSpeed, float fScale)
		{
			return [&kFields, pcName, fSpeed, fScale](const NiPSKernelFloatKey& kKey, const auto& pfnKey)
			{
				float f = kKey.m_fValue * fScale;
				const bool bEdited = ImGui::DragFloat(pcName, &f, fSpeed);
				kFields.Done(bEdited, pcName, f, [=](float fNew) { NiPSKernelFloatKey k = kKey; k.m_fValue = fNew / fScale; pfnKey(k); });
			};
		};
		NiUInt8 ucCount = 0;
		const NiPSKernelFloatKey kOne = {1.0f, 0.0f}, kZero = {0.0f, 0.0f};
		const NiPSKernelFloatKey* pkFloats = pk->GetSizeKeys(ucCount);
		DrawKeys(kFields, Tr("Taille dans le temps"), pkFloats, pkFloats ? ucCount : 0, kOne, Number(Tr("Taille"), 0.01f, 1.0f),
			[=](const std::vector<NiPSKernelFloatKey>& k) { pk->CopySizeKeys(k.empty() ? nullptr : k.data(), (NiUInt8)k.size()); });
		if (pkFloats && ucCount)
			kFields.Choice(Tr("Répétition de la taille"), pk->GetSizeLoopBehavior(), LOOP_MODES, [=](int i) { pk->SetSizeLoopBehavior((NiPSLoopBehavior)i); });
		const NiPSKernelColorKey* pkColors = pk->GetColorKeys(ucCount);
		DrawKeys(kFields, Tr("Couleur dans le temps"), pkColors, pkColors ? ucCount : 0, NiPSKernelColorKey{NiRGBA(255, 255, 255, 255), 0.0f},
			[&](const NiPSKernelColorKey& kKey, const auto& pfnKey)
			{
				ImVec4 kColor(kKey.m_kColor.r() / 255.0f, kKey.m_kColor.g() / 255.0f, kKey.m_kColor.b() / 255.0f, kKey.m_kColor.a() / 255.0f);
				ImGui::SetNextItemWidth(ImGui::GetFontSize() * 14.0f);
				const bool bEdited = ImGui::ColorEdit4("##couleur", &kColor.x, ImGuiColorEditFlags_AlphaPreviewHalf);
				kFields.Done(bEdited, Tr("Couleur"), kColor, [=](const ImVec4& c)
				{
					NiPSKernelColorKey k = kKey;
					const auto Byte = [](float f) { return (NiUInt8)(std::clamp(f, 0.0f, 1.0f) * 255.0f + 0.5f); };
					k.m_kColor = NiRGBA(Byte(c.x), Byte(c.y), Byte(c.z), Byte(c.w));
					pfnKey(k);
				});
			},
			[=](const std::vector<NiPSKernelColorKey>& k) { pk->CopyColorKeys(k.empty() ? nullptr : k.data(), (NiUInt8)k.size()); });
		if (pkColors && ucCount)
			kFields.Choice(Tr("Répétition de la couleur"), pk->GetColorLoopBehavior(), LOOP_MODES, [=](int i) { pk->SetColorLoopBehavior((NiPSLoopBehavior)i); });
		pkFloats = pk->GetRotationKeys(ucCount);
		DrawKeys(kFields, Tr("Rotation dans le temps"), pkFloats, pkFloats ? ucCount : 0, kZero, Number("Rotation (°)", 0.5f, DEGREES),
			[=](const std::vector<NiPSKernelFloatKey>& k) { pk->CopyRotationKeys(k.empty() ? nullptr : k.data(), (NiUInt8)k.size()); });
	}

	template <class T, class DRAW>
	void Part(CFields& kFields, const std::string& kName, T* pkPart, DRAW pfnDraw)
	{
		if (!pkPart)
			return;
		ImGui::PushID(pkPart);
		if (ImGui::TreeNodeEx("partie", ImGuiTreeNodeFlags_DefaultOpen | ImGuiTreeNodeFlags_SpanAvailWidth, "%s", kName.c_str()))
		{
			pfnDraw(kFields, pkPart);
			ImGui::TreePop();
		}
		ImGui::PopID();
	}

	std::string NameOf(const char* pcKind, const NiFixedString& kName)
	{
		return std::string(pcKind) + (kName.Exists() ? std::string("  ") + (const char*)kName : "");
	}

	void DrawSystem(CFields& kFields, NiPSParticleSystem* pk)
	{
		ImGui::SeparatorText(Tr("Particules"));
		ImGui::TextDisabled(Tr("%u particules au plus"), pk->GetMaxNumParticles());
		kFields.Bool(Tr("Ne suivent pas l'objet"), pk->GetWorldSpace(), [=](bool b) { pk->SetWorldSpace(b); });
		for (NiTimeController* pkNext = pk->GetControllers(); pkNext; pkNext = pkNext->GetNext())
			if (auto* pkEmit = NiDynamicCast(NiPSEmitParticlesCtlr, pkNext))
				Part(kFields, NameOf(Tr("Débit"), pkEmit->GetEmitterName()), pkEmit, [](CFields& kTo, NiPSEmitParticlesCtlr* pkOne) { DrawParticles(kTo, pkOne); });
		for (NiUInt32 ui = 0; ui < pk->GetEmitterCount(); ++ui)
			if (NiPSEmitter* pkEmitter = pk->GetEmitterAt(ui))
				Part(kFields, NameOf(Tr("Émetteur"), pkEmitter->GetName()), pkEmitter, DrawEmitter);
		if (NiPSSimulator* pkSimulator = pk->GetSimulator())
			for (NiUInt32 ui = 0; ui < pkSimulator->GetStepCount(); ++ui)
			{
				NiPSSimulatorStep* pkStep = pkSimulator->GetStepAt(ui);
				Part(kFields, Tr("Au cours de la vie"), NiDynamicCast(NiPSSimulatorGeneralStep, pkStep), DrawLife);
				if (auto* pkForces = NiDynamicCast(NiPSSimulatorForcesStep, pkStep))
					for (NiUInt32 uj = 0; uj < pkForces->GetForcesCount(); ++uj)
						if (NiPSForce* pkForce = pkForces->GetForceAt(uj))
							Part(kFields, NameOf(pkForce->GetRTTI()->GetName(), pkForce->GetName()), pkForce, DrawForce);
				if (auto* pkColliders = NiDynamicCast(NiPSSimulatorCollidersStep, pkStep))
					for (NiUInt32 uj = 0; uj < pkColliders->GetCollidersCount(); ++uj)
						if (NiPSCollider* pkCollider = pkColliders->GetColliderAt(uj))
							Part(kFields, pkCollider->GetRTTI()->GetName(), pkCollider, DrawCollider);
			}
		for (NiUInt32 ui = 0; ui < pk->GetSpawnerCount(); ++ui)
			if (NiPSSpawner* pkSpawner = pk->GetSpawnerAt(ui))
				Part(kFields, Tr("Particules créées par les autres"), pkSpawner, DrawSpawner);
	}
}

void DrawCurve(CFields& kFields, const char* pcName, NiInterpolator* pkCurve)
{
	if (auto* pk = NiDynamicCast(NiFloatInterpolator, pkCurve))
	{
		unsigned int uiCount = 0;
		NiAnimationKey::KeyType eType = NiAnimationKey::NOINTERP;
		unsigned char ucSize = 0;
		NiFloatKey* pkKeys = pk->GetFloatData() ? pk->GetFloatData()->GetAnim(uiCount, eType, ucSize) : nullptr;
		if (!pkKeys || !uiCount)
		{
			float fValue = 0.0f;
			pk->Update(0.0f, nullptr, fValue);
			kFields.Float(pcName, fValue, [=](float f) { pk->SetPoseValue(f); }, (std::max)(0.01f, std::fabs(fValue) * 0.005f));
		}
		else if (ImGui::TreeNodeEx(pcName, uiCount <= 8 ? ImGuiTreeNodeFlags_DefaultOpen : 0, Tr("%s, %u clé(s)"), pcName, uiCount))
		{
			// The values only: the times and the shape of the curve stay.
			for (unsigned int ui = 0; ui < uiCount && ui < 64; ++ui)
			{
				char acTime[32];
				sprintf_s(acTime, "%.3f s##%u", pkKeys->GetKeyAt(ui, ucSize)->GetTime(), ui);
				kFields.Float(acTime, pkKeys->GetKeyAt(ui, ucSize)->GetValue(), [=](float f) { pkKeys->GetKeyAt(ui, ucSize)->SetValue(f); });
			}
			ImGui::TreePop();
		}
	}
	else if (auto* pk = NiDynamicCast(NiBoolInterpolator, pkCurve); pk && !pk->GetBoolData())
	{
		bool bValue = false;
		pk->Update(0.0f, nullptr, bValue);
		kFields.Bool(pcName, bValue, [=](bool b) { pk->SetPoseValue(b); });
	}
}

void DrawParticles(CFields& kFields, NiObject* pkObject)
{
	if (auto* pk = NiDynamicCast(NiPSParticleSystem, pkObject))
		DrawSystem(kFields, pk);
	else if (auto* pk = NiDynamicCast(NiPSEmitter, pkObject))
		DrawEmitter(kFields, pk);
	else if (auto* pk = NiDynamicCast(NiPSForce, pkObject))
		DrawForce(kFields, pk);
	else if (auto* pk = NiDynamicCast(NiPSCollider, pkObject))
		DrawCollider(kFields, pk);
	else if (auto* pk = NiDynamicCast(NiPSSpawner, pkObject))
		DrawSpawner(kFields, pk);
	else if (auto* pk = NiDynamicCast(NiPSSimulatorGeneralStep, pkObject))
		DrawLife(kFields, pk);
	else if (auto* pk = NiDynamicCast(NiPSEmitParticlesCtlr, pkObject))
	{
		DrawCurve(kFields, Tr("Particules par seconde"), pk->GetBirthRateInterpolator());
		DrawCurve(kFields, Tr("Émet"), pk->GetEmitterActiveInterpolator());
	}
}
