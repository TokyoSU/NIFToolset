#include "NifProperties.h"
#include "Collisions.h"
#include "Objects.h"
#include "Particles.h"
#include "Preview.h"
#include "Shaders.h"
#include "Lang.h"
#include "Fields.h"
#include <NiAlphaProperty.h>
#include <NiAmbientLight.h>
#include <NiBooleanExtraData.h>
#include <NiCollisionData.h>
#include <NiColorExtraData.h>
#include <NiDitherProperty.h>
#include <NiFloatExtraData.h>
#include <NiFloatsExtraData.h>
#include <NiFogProperty.h>
#include <NiIntegerExtraData.h>
#include <NiIntegersExtraData.h>
#include <NiInterpController.h>
#include <NiMaterialProperty.h>
#include <NiMesh.h>
#include <NiNode.h>
#include <NiPSEmitParticlesCtlr.h>
#include <NiPointLight.h>
#include <NiShadeProperty.h>
#include <NiSequenceData.h>
#include <NiSourceTexture.h>
#include <NiSpecularProperty.h>
#include <NiSpotLight.h>
#include <NiStencilProperty.h>
#include <NiStringExtraData.h>
#include <NiStringsExtraData.h>
#include <NiSwitchNode.h>
#include <NiTextKeyExtraData.h>
#include <NiTexturingProperty.h>
#include <NiTimeController.h>
#include <NiVectorExtraData.h>
#include <NiVertexColorProperty.h>
#include <NiWireframeProperty.h>
#include <NiZBufferProperty.h>
#include <imgui.h>
#include <algorithm>
#include <iterator>
#include <vector>

namespace
{
	void DrawNamed(CFields& kFields, NiObjectNET* pkObject)
	{
		kFields.Text(Tr("Nom"), pkObject->GetName(), [=](const std::string& k) { pkObject->SetName(k.empty() ? NiFixedString() : NiFixedString(k.c_str())); });
	}

	void DrawObject(CFields& kFields, NiAVObject* pkObject)
	{
		ImGui::SeparatorText("Position");
		NiPoint3 kPlace = pkObject->GetTranslate();
		bool bEdited = ImGui::DragFloat3("Translation", &kPlace.x, 0.05f, 0.0f, 0.0f, "%.4f");
		kFields.Done(bEdited, "Translation", kPlace, [=](const NiPoint3& k) { pkObject->SetTranslate(k); });
		NiPoint3 kAngles;
		pkObject->GetRotate().ToEulerAnglesXYZ(kAngles.x, kAngles.y, kAngles.z);
		kAngles *= 180.0f / NI_PI;
		bEdited = ImGui::DragFloat3("Rotation (°)", &kAngles.x, 0.5f, 0.0f, 0.0f, "%.2f");
		kFields.Done(bEdited, "Rotation", kAngles, [=](const NiPoint3& k)
		{
			NiMatrix3 kRotate;
			kRotate.FromEulerAnglesXYZ(k.x * NI_PI / 180.0f, k.y * NI_PI / 180.0f, k.z * NI_PI / 180.0f);
			pkObject->SetRotate(kRotate);
		});
		kFields.Float(Tr("Échelle"), pkObject->GetScale(), [=](float f) { pkObject->SetScale(f); }, 0.005f, 0.0001f, 100000.0f);
		kFields.Bool(Tr("Caché"), pkObject->GetAppCulled(), [=](bool b) { pkObject->SetAppCulled(b); });
	}

	void DrawLight(CFields& kFields, NiLight* pkLight)
	{
		ImGui::SeparatorText(Tr("Lumière"));
		kFields.Bool(Tr("Allumée"), pkLight->GetSwitch(), [=](bool b) { pkLight->SetSwitch(b); });
		kFields.Float(Tr("Intensité"), pkLight->GetDimmer(), [=](float f) { pkLight->SetDimmer(f); });
		kFields.Color(Tr("Ambiante"), pkLight->GetAmbientColor(), [=](const NiColor& k) { pkLight->SetAmbientColor(k); });
		kFields.Color(Tr("Diffuse"), pkLight->GetDiffuseColor(), [=](const NiColor& k) { pkLight->SetDiffuseColor(k); });
		kFields.Color(Tr("Spéculaire"), pkLight->GetSpecularColor(), [=](const NiColor& k) { pkLight->SetSpecularColor(k); });
		if (NiIsKindOf(NiPointLight, pkLight))
		{
			kFields.Float(Tr("Portée"), pkLight->GetRange(), [=](float f) { pkLight->SetRange(f); }, 0.5f);
			kFields.Float(Tr("Atténuation"), pkLight->GetFalloff(), [=](float f) { pkLight->SetFalloff(f); });
		}
		if (NiSpotLight* pkSpot = NiDynamicCast(NiSpotLight, pkLight))
		{
			kFields.Float("Angle (°)", pkSpot->GetSpotAngle(), [=](float f) { pkSpot->SetSpotAngle(f); }, 0.2f, 0.0f, 90.0f);
			kFields.Float(Tr("Angle intérieur (°)"), pkSpot->GetInnerSpotAngle(), [=](float f) { pkSpot->SetInnerSpotAngle(f); }, 0.2f, 0.0f, 90.0f);
			kFields.Float(Tr("Exposant"), pkSpot->GetSpotExponent(), [=](float f) { pkSpot->SetSpotExponent(f); }, 0.1f);
		}
	}

	void DrawMesh(NiMesh* pkMesh)
	{
		ImGui::SeparatorText(Tr("Géométrie"));
		ImGui::Text(Tr("%u sommets, %u primitives (%s), %u partie(s)"), pkMesh->GetVertexCount(), pkMesh->GetTotalPrimitiveCount(),
			pkMesh->GetPrimitiveTypeString(), pkMesh->GetSubmeshCount());
		for (unsigned int ui = 0; ui < pkMesh->GetStreamRefCount(); ++ui)
		{
			const NiDataStreamRef* pkStream = pkMesh->GetStreamRefAt(ui);
			std::string kElements;
			for (unsigned int uj = 0; uj < pkStream->GetElementDescCount(); ++uj)
			{
				const NiFixedString& kSemantic = pkStream->GetSemanticNameAt(uj);
				kElements += (uj ? ", " : "") + std::string(kSemantic.Exists() ? (const char*)kSemantic : "?");
			}
			ImGui::BulletText("%s", kElements.c_str());
		}
	}

	void DrawMap(CFields& kFields, NiTexturingProperty* pkProperty, int iMap, const char* pcName)
	{
		NiTexturingProperty::Map* pkMap = MapAt(pkProperty, iMap);
		if (!pkMap)
			return;
		ImGui::PushID(iMap);
		if (ImGui::TreeNodeEx(pcName, ImGuiTreeNodeFlags_DefaultOpen))
		{
			if (NiSourceTexture* pkTexture = NiDynamicCast(NiSourceTexture, pkMap->GetTexture()))
				kFields.Text(Tr("Fichier"), pkTexture->GetFilename(), [=](const std::string& k) { pkTexture->SetFilename(k.c_str()); });
			Preview::Draw(pkMap->GetTexture(), ImGui::GetFontSize() * 6.0f);
			kFields.Choice(Tr("Bords"), pkMap->GetClampMode(), CLAMP_MODES, [=](int i) { pkMap->SetClampMode((NiTexturingProperty::ClampMode)i); });
			kFields.Choice(Tr("Filtre"), pkMap->GetFilterMode(), FILTER_MODES, [=](int i) { pkMap->SetFilterMode((NiTexturingProperty::FilterMode)i); });
			kFields.Int(Tr("Jeu d'UV"), (int)pkMap->GetTextureIndex(), [=](int i) { pkMap->SetTextureIndex((unsigned int)i); }, 0, 7);
			DrawAnisotropy(kFields, pkMap);
			if (iMap == NiTexturingProperty::BUMP_INDEX)
				DrawBump(kFields, (NiTexturingProperty::BumpMap*)pkMap);
			else if (iMap == NiTexturingProperty::PARALLAX_INDEX)
				DrawParallax(kFields, (NiTexturingProperty::ParallaxMap*)pkMap);
			else if (iMap >= SHADER_MAPS)
				DrawShaderMap(kFields, (NiTexturingProperty::ShaderMap*)pkMap);
			ImGui::TreePop();
		}
		ImGui::PopID();
	}

	void DrawProperty(CFields& kFields, NiProperty* pkObject)
	{
		ImGui::SeparatorText(Tr("Réglages"));
		if (auto* pk = NiDynamicCast(NiZBufferProperty, pkObject))
		{
			kFields.Bool(Tr("Test de profondeur"), pk->GetZBufferTest(), [=](bool b) { pk->SetZBufferTest(b); });
			kFields.Bool(Tr("Écriture de profondeur"), pk->GetZBufferWrite(), [=](bool b) { pk->SetZBufferWrite(b); });
			kFields.Choice(Tr("Fonction"), pk->GetTestFunction(), TESTS, [=](int i) { pk->SetTestFunction((NiZBufferProperty::TestFunction)i); });
		}
		else if (auto* pk = NiDynamicCast(NiAlphaProperty, pkObject))
		{
			kFields.Bool(Tr("Transparence"), pk->GetAlphaBlending(), [=](bool b) { pk->SetAlphaBlending(b); });
			kFields.Choice("Source", pk->GetSrcBlendMode(), ALPHA_MODES, [=](int i) { pk->SetSrcBlendMode((NiAlphaProperty::AlphaFunction)i); });
			kFields.Choice("Destination", pk->GetDestBlendMode(), ALPHA_MODES, [=](int i) { pk->SetDestBlendMode((NiAlphaProperty::AlphaFunction)i); });
			kFields.Bool(Tr("Test alpha"), pk->GetAlphaTesting(), [=](bool b) { pk->SetAlphaTesting(b); });
			kFields.Choice(Tr("Fonction du test"), pk->GetTestMode(), TESTS, [=](int i) { pk->SetTestMode((NiAlphaProperty::TestFunction)i); });
			kFields.Int(Tr("Seuil"), pk->GetTestRef(), [=](int i) { pk->SetTestRef((unsigned char)i); }, 0, 255);
			kFields.Bool(Tr("Sans tri"), pk->GetNoSorter(), [=](bool b) { pk->SetNoSorter(b); });
		}
		else if (auto* pk = NiDynamicCast(NiMaterialProperty, pkObject))
		{
			kFields.Color(Tr("Ambiante"), pk->GetAmbientColor(), [=](const NiColor& k) { pk->SetAmbientColor(k); });
			kFields.Color(Tr("Diffuse"), pk->GetDiffuseColor(), [=](const NiColor& k) { pk->SetDiffuseColor(k); });
			kFields.Color(Tr("Spéculaire"), pk->GetSpecularColor(), [=](const NiColor& k) { pk->SetSpecularColor(k); });
			kFields.Color(Tr("Émission"), pk->GetEmittance(), [=](const NiColor& k) { pk->SetEmittance(k); });
			kFields.Float(Tr("Brillance"), pk->GetShineness(), [=](float f) { pk->SetShineness(f); }, 0.2f, 0.0f, 1000.0f);
			kFields.Float("Alpha", pk->GetAlpha(), [=](float f) { pk->SetAlpha(f); }, 0.005f, 0.0f, 1.0f);
		}
		else if (auto* pk = NiDynamicCast(NiStencilProperty, pkObject))
		{
			kFields.Choice(Tr("Faces dessinées"), pk->GetDrawMode(), DRAW_MODES, [=](int i) { pk->SetDrawMode((NiStencilProperty::DrawMode)i); });
			kFields.Bool("Stencil", pk->GetStencilOn(), [=](bool b) { pk->SetStencilOn(b); });
			kFields.Choice(Tr("Fonction"), pk->GetStencilFunction(), STENCIL_TESTS, [=](int i) { pk->SetStencilFunction((NiStencilProperty::TestFunc)i); });
			kFields.Int(Tr("Référence"), (int)pk->GetStencilReference(), [=](int i) { pk->SetStencilReference((unsigned int)i); }, 0, 255);
			kFields.Bits(Tr("Masque de lecture"), pk->GetStencilMask(), [=](unsigned int ui) { pk->SetStencilMask(ui); });
			kFields.Bits(Tr("Masque d'écriture"), pk->GetStencilWriteMask(), [=](unsigned int ui) { pk->SetStencilWriteMask(ui); });
			kFields.Choice(Tr("Si échec"), pk->GetStencilFailAction(), STENCIL_ACTIONS, [=](int i) { pk->SetStencilFailAction((NiStencilProperty::Action)i); });
			kFields.Choice(Tr("Si échec de Z"), pk->GetStencilPassZFailAction(), STENCIL_ACTIONS, [=](int i) { pk->SetStencilPassZFailAction((NiStencilProperty::Action)i); });
			kFields.Choice(Tr("Si réussite"), pk->GetStencilPassAction(), STENCIL_ACTIONS, [=](int i) { pk->SetStencilPassAction((NiStencilProperty::Action)i); });
		}
		else if (auto* pk = NiDynamicCast(NiVertexColorProperty, pkObject))
		{
			kFields.Choice(Tr("Couleurs des sommets"), pk->GetSourceMode(), VERTEX_SOURCES, [=](int i) { pk->SetSourceMode((NiVertexColorProperty::SourceVertexMode)i); });
			kFields.Choice(Tr("Éclairage"), pk->GetLightingMode(), LIGHTING_MODES, [=](int i) { pk->SetLightingMode((NiVertexColorProperty::LightingMode)i); });
		}
		else if (auto* pk = NiDynamicCast(NiFogProperty, pkObject))
		{
			kFields.Bool(Tr("Brouillard"), pk->GetFog(), [=](bool b) { pk->SetFog(b); });
			kFields.Choice(Tr("Fonction"), pk->GetFogFunction(), FOG_MODES, [=](int i) { pk->SetFogFunction((NiFogProperty::FogFunction)i); });
			kFields.Color(Tr("Couleur"), pk->GetFogColor(), [=](const NiColor& k) { pk->SetFogColor(k); });
			kFields.Float(Tr("Profondeur"), pk->GetDepth(), [=](float f) { pk->SetDepth(f); });
		}
		else if (auto* pk = NiDynamicCast(NiSpecularProperty, pkObject))
			kFields.Bool(Tr("Spéculaire"), pk->GetSpecular(), [=](bool b) { pk->SetSpecular(b); });
		else if (auto* pk = NiDynamicCast(NiShadeProperty, pkObject))
			kFields.Bool(Tr("Ombrage lissé"), pk->GetSmooth(), [=](bool b) { pk->SetSmooth(b); });
		else if (auto* pk = NiDynamicCast(NiDitherProperty, pkObject))
			kFields.Bool(Tr("Tramage"), pk->GetDithering(), [=](bool b) { pk->SetDithering(b); });
		else if (auto* pk = NiDynamicCast(NiWireframeProperty, pkObject))
			kFields.Bool(Tr("Fil de fer"), pk->GetWireframe(), [=](bool b) { pk->SetWireframe(b); });
		else if (auto* pk = NiDynamicCast(NiTexturingProperty, pkObject))
		{
			kFields.Choice(Tr("Application"), pk->GetApplyMode(), APPLY_MODES, [=](int i) { pk->SetApplyMode((NiTexturingProperty::ApplyMode)i); });
			if (!pk->GetBaseMap() && ImGui::Button(Tr("Ajouter une texture de base")))
				kFields.Done(true, Tr("Ajouter une texture"), 0, [=](int)
				{
					pk->SetBaseMap(NiNew NiTexturingProperty::Map(NiSourceTexture::Create("texture.dds"), 0));
				});
			static const char* const s_apcMaps[] = {"Base", "Sombre", "Détail", "Brillance", "Lueur", "Relief", "Normales", "Parallaxe",
				"Décalque 1", "Décalque 2", "Décalque 3"};
			for (unsigned int ui = 0; ui < std::size(s_apcMaps); ++ui)
				DrawMap(kFields, pk, (int)ui, Tr(s_apcMaps[ui]));
			for (int i = 0; i < (int)pk->GetShaderArrayCount(); ++i)
				DrawMap(kFields, pk, SHADER_MAPS + i, (Tr("Shader ") + std::to_string(i + 1)).c_str());
		}
	}

	void DrawExtraData(CFields& kFields, NiExtraData* pkObject)
	{
		ImGui::SeparatorText(Tr("Valeur"));
		if (auto* pk = NiDynamicCast(NiStringExtraData, pkObject))
		{
			std::string kText = pk->GetValue().Exists() ? (const char*)pk->GetValue() : "";
			ImGui::InputTextMultiline("##valeur", &kText, ImVec2(-FLT_MIN, ImGui::GetTextLineHeight() * 8));
			const bool bEdited = ImGui::IsItemDeactivatedAfterEdit();
			kFields.Done(bEdited, Tr("Texte"), kText, [=](const std::string& k) { pk->SetValue(k.c_str()); });
		}
		else if (auto* pk = NiDynamicCast(NiIntegerExtraData, pkObject))
			kFields.Int(Tr("Entier"), pk->GetValue(), [=](int i) { pk->SetValue(i); });
		else if (auto* pk = NiDynamicCast(NiFloatExtraData, pkObject))
			kFields.Float(Tr("Nombre"), pk->GetValue(), [=](float f) { pk->SetValue(f); });
		else if (auto* pk = NiDynamicCast(NiBooleanExtraData, pkObject))
			kFields.Bool(Tr("Vrai"), pk->GetValue(), [=](bool b) { pk->SetValue(b); });
		else if (auto* pk = NiDynamicCast(NiColorExtraData, pkObject))
		{
			NiColorA kColor = pk->GetValue();
			const bool bEdited = ImGui::ColorEdit4(Tr("Couleur"), &kColor.r, ImGuiColorEditFlags_Float);
			kFields.Done(bEdited, Tr("Couleur"), kColor, [=](const NiColorA& k) { pk->SetValue(k); });
		}
		else if (auto* pk = NiDynamicCast(NiVectorExtraData, pkObject))
		{
			struct SVector { float m_af[4]; } kVector;
			std::copy_n(pk->GetValue(), 4, kVector.m_af);
			const bool bEdited = ImGui::DragFloat4(Tr("Vecteur"), kVector.m_af, 0.01f);
			kFields.Done(bEdited, Tr("Vecteur"), kVector, [=](const SVector& k) { pk->SetValue(k.m_af); });
		}
		else if (auto* pk = NiDynamicCast(NiIntegersExtraData, pkObject))
		{
			unsigned int uiSize = 0;
			int* piValues = nullptr;
			pk->GetArray(uiSize, piValues);
			for (unsigned int ui = 0; ui < uiSize; ++ui)
				kFields.Int(("[" + std::to_string(ui) + "]").c_str(), piValues[ui], [=](int i) { pk->SetValue(ui, i); });
		}
		else if (auto* pk = NiDynamicCast(NiFloatsExtraData, pkObject))
		{
			unsigned int uiSize = 0;
			float* pfValues = nullptr;
			pk->GetArray(uiSize, pfValues);
			for (unsigned int ui = 0; ui < uiSize; ++ui)
				kFields.Float(("[" + std::to_string(ui) + "]").c_str(), pfValues[ui], [=](float f) { pk->SetValue(ui, f); });
		}
		else if (auto* pk = NiDynamicCast(NiStringsExtraData, pkObject))
		{
			unsigned int uiSize = 0;
			char** ppcValues = nullptr;
			pk->GetArray(uiSize, ppcValues);
			for (unsigned int ui = 0; ui < uiSize; ++ui)
				kFields.Text(("[" + std::to_string(ui) + "]").c_str(), ppcValues[ui], [=](std::string k) { pk->SetValue(ui, k.data()); });
		}
		else
			ImGui::TextDisabled(Tr("Pas de champ modifiable pour ce type."));
	}

	// The events of an animation: the sounds, the hits, its start and its end.
	void DrawTextKeys(CFields& kFields, NiTextKeyExtraData* pkObject)
	{
		using CKeys = std::vector<std::pair<float, std::string>>;
		unsigned int uiCount = 0;
		const NiTextKey* pkKeys = pkObject->GetKeys(uiCount);
		CKeys kKeys;
		for (unsigned int ui = 0; ui < uiCount; ++ui)
			kKeys.push_back({pkKeys[ui].GetTime(), pkKeys[ui].GetText().Exists() ? (const char*)pkKeys[ui].GetText() : ""});
		auto pfnSet = [=](CKeys kNew)
		{
			std::stable_sort(kNew.begin(), kNew.end(), [](const auto& kA, const auto& kB) { return kA.first < kB.first; });
			NiTextKey* pkNew = kNew.empty() ? nullptr : NiNew NiTextKey[(unsigned int)kNew.size()];
			for (size_t ui = 0; ui < kNew.size(); ++ui)
			{
				pkNew[ui].SetTime(kNew[ui].first);
				pkNew[ui].SetText(kNew[ui].second.c_str());
			}
			pkObject->SetKeys(pkNew, (unsigned int)kNew.size());
		};
		ImGui::SeparatorText(Tr("Évènements"));
		for (size_t ui = 0; ui < kKeys.size(); ++ui)
		{
			ImGui::PushID((int)ui);
			ImGui::SetNextItemWidth(ImGui::GetFontSize() * 5);
			bool bEdited = ImGui::InputFloat("##temps", &kKeys[ui].first, 0.0f, 0.0f, "%.3f s", ImGuiInputTextFlags_EnterReturnsTrue);
			kFields.Done(bEdited, Tr("Évènement"), kKeys, pfnSet);
			ImGui::SameLine();
			ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x - ImGui::GetFontSize() * 2);
			ImGui::InputText("##texte", &kKeys[ui].second);
			bEdited = ImGui::IsItemDeactivatedAfterEdit();
			kFields.Done(bEdited, Tr("Évènement"), kKeys, pfnSet);
			ImGui::SameLine();
			if (ImGui::Button("x"))
			{
				CKeys kLess = kKeys;
				kLess.erase(kLess.begin() + ui);
				kFields.Done(true, Tr("Retirer un évènement"), kLess, pfnSet);
			}
			ImGui::PopID();
		}
		if (ImGui::Button(Tr("Ajouter un évènement")))
		{
			kKeys.push_back({kKeys.empty() ? 0.0f : kKeys.back().first, "nouveau"});
			kFields.Done(true, Tr("Ajouter un évènement"), kKeys, pfnSet);
		}
	}

	void DrawSequence(CFields& kFields, NiSequenceData* pkObject)
	{
		kFields.Text(Tr("Nom"), pkObject->GetName(), [=](const std::string& k) { pkObject->SetName(k.c_str()); });
		kFields.Float(Tr("Durée (s)"), pkObject->GetDuration(), [=](float f) { pkObject->SetDuration(f); }, 0.01f, 0.0f, 10000.0f);
		kFields.Float(Tr("Vitesse"), pkObject->GetFrequency(), [=](float f) { pkObject->SetFrequency(f); }, 0.01f, 0.001f, 1000.0f);
		kFields.Choice(Tr("Répétition"), pkObject->GetCycleType(), CYCLE_MODES, [=](int i) { pkObject->SetCycleType((NiTimeController::CycleType)i); });
		ImGui::TextDisabled(Tr("%u courbe(s)"), pkObject->GetNumEvaluators());
		if (pkObject->GetTextKeys())
			DrawTextKeys(kFields, pkObject->GetTextKeys());
	}

	void DrawController(CFields& kFields, NiTimeController* pkObject)
	{
		ImGui::SeparatorText("Animation");
		kFields.Bool(Tr("Actif"), pkObject->GetActive(), [=](bool b) { pkObject->SetActive(b); });
		kFields.Choice(Tr("Répétition"), pkObject->GetCycleType(), CYCLE_MODES, [=](int i) { pkObject->SetCycleType((NiTimeController::CycleType)i); });
		kFields.Float(Tr("Vitesse"), pkObject->GetFrequency(), [=](float f) { pkObject->SetFrequency(f); });
		kFields.Float(Tr("Décalage (s)"), pkObject->GetPhase(), [=](float f) { pkObject->SetPhase(f); });
		kFields.Float(Tr("Début (s)"), pkObject->GetBeginKeyTime(), [=](float f) { pkObject->SetBeginKeyTime(f); });
		kFields.Float(Tr("Fin (s)"), pkObject->GetEndKeyTime(), [=](float f) { pkObject->SetEndKeyTime(f); });
		if (NiInterpController* pk = NiDynamicCast(NiInterpController, pkObject); pk && !NiIsKindOf(NiPSEmitParticlesCtlr, pk))
			for (unsigned short us = 0; us < pk->GetInterpolatorCount(); ++us)
				DrawCurve(kFields, us ? (std::string(Tr("Valeur")) + " " + std::to_string(us + 1)).c_str() : Tr("Valeur"), pk->GetInterpolator(us));
	}

	void DrawViewerStrings(NiObject* pkObject)
	{
		if (ImGui::BeginTable("champs", 2, ImGuiTableFlags_RowBg | ImGuiTableFlags_Resizable | ImGuiTableFlags_BordersInnerV))
		{
			for (const std::string& kText : ReadFields(pkObject))
			{
				const size_t uiEqual = kText.find('=');
				ImGui::TableNextRow();
				ImGui::TableNextColumn();
				if (uiEqual == std::string::npos)
				{
					ImGui::TextDisabled("%s", kText.c_str());
					continue;
				}
				ImGui::TextUnformatted(kText.substr(0, uiEqual).c_str());
				ImGui::TableNextColumn();
				ImGui::TextWrapped("%s", kText.substr(kText.find_first_not_of(' ', uiEqual + 1) == std::string::npos ? kText.size() :
					kText.find_first_not_of(' ', uiEqual + 1)).c_str());
			}
			ImGui::EndTable();
		}
	}
}

std::vector<std::string> ReadFields(NiObject* pkObject)
{
	std::vector<std::string> kFields;
	NiViewerStringsArray kStrings;
	pkObject->GetViewerStrings(&kStrings);
	for (unsigned int ui = 0; ui < kStrings.GetSize(); ++ui)
	{
		kFields.push_back(kStrings.GetAt(ui) ? kStrings.GetAt(ui) : "");
		NiFree(kStrings.GetAt(ui));
	}
	return kFields;
}

std::optional<SPropertyChange> DrawProperties(NiObject* pkObject)
{
	std::optional<SPropertyChange> kChange;
	CFields kFields(kChange, pkObject);
	ImGui::PushID(pkObject);
	ImGui::PushItemWidth(ImGui::GetContentRegionAvail().x * 0.58f);
	if (NiObjectNET* pkNamed = NiDynamicCast(NiObjectNET, pkObject))
		DrawNamed(kFields, pkNamed);
	if (NiAVObject* pkVisible = NiDynamicCast(NiAVObject, pkObject))
		DrawObject(kFields, pkVisible);
	if (NiSwitchNode* pkSwitch = NiDynamicCast(NiSwitchNode, pkObject))
		kFields.Int(Tr("Enfant actif"), pkSwitch->GetIndex(), [=](int i) { pkSwitch->SetIndex(i); }, -1, (int)pkSwitch->GetArrayCount() - 1);
	if (NiLight* pkLight = NiDynamicCast(NiLight, pkObject))
		DrawLight(kFields, pkLight);
	if (NiMesh* pkMesh = NiDynamicCast(NiMesh, pkObject))
		DrawMesh(pkMesh);
	if (NiRenderObject* pkDrawn = NiDynamicCast(NiRenderObject, pkObject))
	{
		ImGui::SeparatorText("Shader");
		DrawShaders(kFields, pkDrawn);
	}
	if (NiProperty* pkProperty = NiDynamicCast(NiProperty, pkObject))
		DrawProperty(kFields, pkProperty);
	if (NiTextKeyExtraData* pkKeys = NiDynamicCast(NiTextKeyExtraData, pkObject))
		DrawTextKeys(kFields, pkKeys);
	else if (NiExtraData* pkExtra = NiDynamicCast(NiExtraData, pkObject))
		DrawExtraData(kFields, pkExtra);
	if (NiSequenceData* pkSequence = NiDynamicCast(NiSequenceData, pkObject))
		DrawSequence(kFields, pkSequence);
	if (NiTimeController* pkController = NiDynamicCast(NiTimeController, pkObject))
		DrawController(kFields, pkController);
	DrawObjects(kFields, pkObject);
	DrawParticles(kFields, pkObject);
	if (NiCollisionData* pkCollision = NiDynamicCast(NiCollisionData, pkObject))
		DrawCollision(kFields, pkCollision);
	if (NiSourceTexture* pkTexture = NiDynamicCast(NiSourceTexture, pkObject))
	{
		kFields.Text(Tr("Fichier"), pkTexture->GetFilename(), [=](const std::string& k) { pkTexture->SetFilename(k.c_str()); });
		Preview::Draw(pkTexture, ImGui::GetFontSize() * 14.0f);
	}
	ImGui::PopItemWidth();
	ImGui::Spacing();
	if (ImGui::CollapsingHeader(Tr("Tous les champs (lecture seule)"), ImGuiTreeNodeFlags_DefaultOpen))
		DrawViewerStrings(pkObject);
	ImGui::PopID();
	return kChange;
}
