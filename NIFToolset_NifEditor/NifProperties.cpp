#include "NifProperties.h"
#include <NiAlphaProperty.h>
#include <NiAmbientLight.h>
#include <NiBillboardNode.h>
#include <NiBooleanExtraData.h>
#include <NiColorExtraData.h>
#include <NiDitherProperty.h>
#include <NiFloatExtraData.h>
#include <NiFloatsExtraData.h>
#include <NiFogProperty.h>
#include <NiIntegerExtraData.h>
#include <NiIntegersExtraData.h>
#include <NiMaterialProperty.h>
#include <NiMesh.h>
#include <NiNode.h>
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
#include <imgui_stdlib.h>
#include <algorithm>
#include <iterator>
#include <vector>

namespace
{
	const char* const ALPHA_MODES[] = {"Un", "Zéro", "Couleur source", "1 - couleur source", "Couleur dessous", "1 - couleur dessous",
		"Alpha source", "1 - alpha source", "Alpha dessous", "1 - alpha dessous", "Alpha source saturé"};
	const char* const TESTS[] = {"Toujours", "Plus petit", "Égal", "Plus petit ou égal", "Plus grand", "Différent",
		"Plus grand ou égal", "Jamais"};
	const char* const STENCIL_TESTS[] = {"Jamais", "Plus petit", "Égal", "Plus petit ou égal", "Plus grand", "Différent",
		"Plus grand ou égal", "Toujours"};
	const char* const STENCIL_ACTIONS[] = {"Garder", "Zéro", "Remplacer", "Incrémenter", "Décrémenter", "Inverser"};
	const char* const DRAW_MODES[] = {"Face avant (ou les deux)", "Face avant", "Face arrière", "Les deux faces"};
	const char* const VERTEX_SOURCES[] = {"Ignorées", "Émission", "Ambiante et diffuse"};
	const char* const LIGHTING_MODES[] = {"Émission seule", "Émission, ambiante et diffuse"};
	const char* const FOG_MODES[] = {"Selon Z", "Selon la distance", "Alpha des sommets"};
	const char* const APPLY_MODES[] = {"Remplacer", "Décalque", "Moduler"};
	const char* const CLAMP_MODES[] = {"Bord / bord", "Bord / répété", "Répété / bord", "Répété / répété"};
	const char* const FILTER_MODES[] = {"Aucun", "Bilinéaire", "Trilinéaire", "Aucun, mip proche", "Aucun, mip lissé",
		"Bilinéaire, mip proche", "Anisotrope"};
	const char* const CYCLE_MODES[] = {"Boucle", "Aller-retour", "Une fois"};

	// Draws the widgets of one object; what the user does with them becomes the change to make once all is drawn.
	class CFields
	{
	public:
		CFields(std::optional<SPropertyChange>& kChange, const void* pkObject) : m_kChange(kChange), m_pkObject(pkObject) {}

		template <class T, class SETTER>
		void Done(bool bEdited, const char* pcLabel, const T& kValue, SETTER pfnSet)
		{
			// One step for Undo while the same widget is held.
			static unsigned int s_uiHold = 0;
			if (ImGui::IsItemActivated())
				++s_uiHold;
			if (bEdited)
				m_kChange = SPropertyChange{pcLabel, std::string(pcLabel) + std::to_string((size_t)m_pkObject) + "/" + std::to_string(s_uiHold),
					[kValue, pfnSet] { pfnSet(kValue); }};
		}
		template <class SETTER>
		void Bool(const char* pcLabel, bool bValue, SETTER pfnSet)
		{
			const bool bEdited = ImGui::Checkbox(pcLabel, &bValue);
			Done(bEdited, pcLabel, bValue, pfnSet);
		}
		template <class SETTER>
		void Float(const char* pcLabel, float fValue, SETTER pfnSet, float fSpeed = 0.01f, float fMin = 0.0f, float fMax = 0.0f)
		{
			const bool bEdited = ImGui::DragFloat(pcLabel, &fValue, fSpeed, fMin, fMax, "%.4f", ImGuiSliderFlags_AlwaysClamp);
			Done(bEdited, pcLabel, fValue, pfnSet);
		}
		template <class SETTER>
		void Int(const char* pcLabel, int iValue, SETTER pfnSet, int iMin = 0, int iMax = 0)
		{
			const bool bEdited = ImGui::DragInt(pcLabel, &iValue, 0.2f, iMin, iMax, "%d", ImGuiSliderFlags_AlwaysClamp);
			Done(bEdited, pcLabel, iValue, pfnSet);
		}
		template <class SETTER>
		void Color(const char* pcLabel, const NiColor& kValue, SETTER pfnSet)
		{
			float afColor[] = {kValue.r, kValue.g, kValue.b};
			const bool bEdited = ImGui::ColorEdit3(pcLabel, afColor, ImGuiColorEditFlags_Float);
			Done(bEdited, pcLabel, NiColor(afColor[0], afColor[1], afColor[2]), pfnSet);
		}
		template <class SETTER>
		void Text(const char* pcLabel, const NiFixedString& kValue, SETTER pfnSet)
		{
			std::string kText = kValue.Exists() ? (const char*)kValue : "";
			// Written when the user leaves the field, not at each letter.
			ImGui::InputText(pcLabel, &kText);
			const bool bEdited = ImGui::IsItemDeactivatedAfterEdit();
			Done(bEdited, pcLabel, kText, pfnSet);
		}
		template <size_t N, class SETTER>
		void Choice(const char* pcLabel, int iValue, const char* const (&apcNames)[N], SETTER pfnSet)
		{
			const bool bEdited = ImGui::Combo(pcLabel, &iValue, apcNames, (int)N);
			Done(bEdited, pcLabel, iValue, pfnSet);
		}

	private:
		std::optional<SPropertyChange>& m_kChange;
		const void* m_pkObject;
	};

	void DrawNamed(CFields& kFields, NiObjectNET* pkObject)
	{
		kFields.Text("Nom", pkObject->GetName(), [=](const std::string& k) { pkObject->SetName(k.empty() ? NiFixedString() : NiFixedString(k.c_str())); });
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
		kFields.Float("Échelle", pkObject->GetScale(), [=](float f) { pkObject->SetScale(f); }, 0.005f, 0.0001f, 100000.0f);
		kFields.Bool("Caché", pkObject->GetAppCulled(), [=](bool b) { pkObject->SetAppCulled(b); });
	}

	void DrawLight(CFields& kFields, NiLight* pkLight)
	{
		ImGui::SeparatorText("Lumière");
		kFields.Bool("Allumée", pkLight->GetSwitch(), [=](bool b) { pkLight->SetSwitch(b); });
		kFields.Float("Intensité", pkLight->GetDimmer(), [=](float f) { pkLight->SetDimmer(f); });
		kFields.Color("Ambiante", pkLight->GetAmbientColor(), [=](const NiColor& k) { pkLight->SetAmbientColor(k); });
		kFields.Color("Diffuse", pkLight->GetDiffuseColor(), [=](const NiColor& k) { pkLight->SetDiffuseColor(k); });
		kFields.Color("Spéculaire", pkLight->GetSpecularColor(), [=](const NiColor& k) { pkLight->SetSpecularColor(k); });
		if (NiIsKindOf(NiPointLight, pkLight))
		{
			kFields.Float("Portée", pkLight->GetRange(), [=](float f) { pkLight->SetRange(f); }, 0.5f);
			kFields.Float("Atténuation", pkLight->GetFalloff(), [=](float f) { pkLight->SetFalloff(f); });
		}
		if (NiSpotLight* pkSpot = NiDynamicCast(NiSpotLight, pkLight))
		{
			kFields.Float("Angle (°)", pkSpot->GetSpotAngle(), [=](float f) { pkSpot->SetSpotAngle(f); }, 0.2f, 0.0f, 90.0f);
			kFields.Float("Angle intérieur (°)", pkSpot->GetInnerSpotAngle(), [=](float f) { pkSpot->SetInnerSpotAngle(f); }, 0.2f, 0.0f, 90.0f);
			kFields.Float("Exposant", pkSpot->GetSpotExponent(), [=](float f) { pkSpot->SetSpotExponent(f); }, 0.1f);
		}
	}

	void DrawMesh(NiMesh* pkMesh)
	{
		ImGui::SeparatorText("Géométrie");
		ImGui::Text("%u sommets, %u primitives (%s), %u partie(s)", pkMesh->GetVertexCount(), pkMesh->GetTotalPrimitiveCount(),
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

	void DrawMap(CFields& kFields, NiTexturingProperty* pkProperty, unsigned int uiMap, const char* pcName)
	{
		NiTexturingProperty::Map* pkMap = pkProperty->GetMaps().GetSize() > uiMap ? pkProperty->GetMaps().GetAt(uiMap) : nullptr;
		if (!pkMap)
			return;
		ImGui::PushID((int)uiMap);
		if (ImGui::TreeNodeEx(pcName, ImGuiTreeNodeFlags_DefaultOpen))
		{
			if (NiSourceTexture* pkTexture = NiDynamicCast(NiSourceTexture, pkMap->GetTexture()))
				kFields.Text("Fichier", pkTexture->GetFilename(), [=](const std::string& k) { pkTexture->SetFilename(k.c_str()); });
			kFields.Choice("Bords", pkMap->GetClampMode(), CLAMP_MODES, [=](int i) { pkMap->SetClampMode((NiTexturingProperty::ClampMode)i); });
			kFields.Choice("Filtre", pkMap->GetFilterMode(), FILTER_MODES, [=](int i) { pkMap->SetFilterMode((NiTexturingProperty::FilterMode)i); });
			kFields.Int("Jeu d'UV", (int)pkMap->GetTextureIndex(), [=](int i) { pkMap->SetTextureIndex((unsigned int)i); }, 0, 7);
			ImGui::TreePop();
		}
		ImGui::PopID();
	}

	void DrawProperty(CFields& kFields, NiProperty* pkObject)
	{
		ImGui::SeparatorText("Réglages");
		if (auto* pk = NiDynamicCast(NiZBufferProperty, pkObject))
		{
			kFields.Bool("Test de profondeur", pk->GetZBufferTest(), [=](bool b) { pk->SetZBufferTest(b); });
			kFields.Bool("Écriture de profondeur", pk->GetZBufferWrite(), [=](bool b) { pk->SetZBufferWrite(b); });
			kFields.Choice("Fonction", pk->GetTestFunction(), TESTS, [=](int i) { pk->SetTestFunction((NiZBufferProperty::TestFunction)i); });
		}
		else if (auto* pk = NiDynamicCast(NiAlphaProperty, pkObject))
		{
			kFields.Bool("Transparence", pk->GetAlphaBlending(), [=](bool b) { pk->SetAlphaBlending(b); });
			kFields.Choice("Source", pk->GetSrcBlendMode(), ALPHA_MODES, [=](int i) { pk->SetSrcBlendMode((NiAlphaProperty::AlphaFunction)i); });
			kFields.Choice("Destination", pk->GetDestBlendMode(), ALPHA_MODES, [=](int i) { pk->SetDestBlendMode((NiAlphaProperty::AlphaFunction)i); });
			kFields.Bool("Test alpha", pk->GetAlphaTesting(), [=](bool b) { pk->SetAlphaTesting(b); });
			kFields.Choice("Fonction du test", pk->GetTestMode(), TESTS, [=](int i) { pk->SetTestMode((NiAlphaProperty::TestFunction)i); });
			kFields.Int("Seuil", pk->GetTestRef(), [=](int i) { pk->SetTestRef((unsigned char)i); }, 0, 255);
			kFields.Bool("Sans tri", pk->GetNoSorter(), [=](bool b) { pk->SetNoSorter(b); });
		}
		else if (auto* pk = NiDynamicCast(NiMaterialProperty, pkObject))
		{
			kFields.Color("Ambiante", pk->GetAmbientColor(), [=](const NiColor& k) { pk->SetAmbientColor(k); });
			kFields.Color("Diffuse", pk->GetDiffuseColor(), [=](const NiColor& k) { pk->SetDiffuseColor(k); });
			kFields.Color("Spéculaire", pk->GetSpecularColor(), [=](const NiColor& k) { pk->SetSpecularColor(k); });
			kFields.Color("Émission", pk->GetEmittance(), [=](const NiColor& k) { pk->SetEmittance(k); });
			kFields.Float("Brillance", pk->GetShineness(), [=](float f) { pk->SetShineness(f); }, 0.2f, 0.0f, 1000.0f);
			kFields.Float("Alpha", pk->GetAlpha(), [=](float f) { pk->SetAlpha(f); }, 0.005f, 0.0f, 1.0f);
		}
		else if (auto* pk = NiDynamicCast(NiStencilProperty, pkObject))
		{
			kFields.Choice("Faces dessinées", pk->GetDrawMode(), DRAW_MODES, [=](int i) { pk->SetDrawMode((NiStencilProperty::DrawMode)i); });
			kFields.Bool("Stencil", pk->GetStencilOn(), [=](bool b) { pk->SetStencilOn(b); });
			kFields.Choice("Fonction", pk->GetStencilFunction(), STENCIL_TESTS, [=](int i) { pk->SetStencilFunction((NiStencilProperty::TestFunc)i); });
			kFields.Int("Référence", (int)pk->GetStencilReference(), [=](int i) { pk->SetStencilReference((unsigned int)i); }, 0, 255);
			kFields.Choice("Si échec", pk->GetStencilFailAction(), STENCIL_ACTIONS, [=](int i) { pk->SetStencilFailAction((NiStencilProperty::Action)i); });
			kFields.Choice("Si échec de Z", pk->GetStencilPassZFailAction(), STENCIL_ACTIONS, [=](int i) { pk->SetStencilPassZFailAction((NiStencilProperty::Action)i); });
			kFields.Choice("Si réussite", pk->GetStencilPassAction(), STENCIL_ACTIONS, [=](int i) { pk->SetStencilPassAction((NiStencilProperty::Action)i); });
		}
		else if (auto* pk = NiDynamicCast(NiVertexColorProperty, pkObject))
		{
			kFields.Choice("Couleurs des sommets", pk->GetSourceMode(), VERTEX_SOURCES, [=](int i) { pk->SetSourceMode((NiVertexColorProperty::SourceVertexMode)i); });
			kFields.Choice("Éclairage", pk->GetLightingMode(), LIGHTING_MODES, [=](int i) { pk->SetLightingMode((NiVertexColorProperty::LightingMode)i); });
		}
		else if (auto* pk = NiDynamicCast(NiFogProperty, pkObject))
		{
			kFields.Bool("Brouillard", pk->GetFog(), [=](bool b) { pk->SetFog(b); });
			kFields.Choice("Fonction", pk->GetFogFunction(), FOG_MODES, [=](int i) { pk->SetFogFunction((NiFogProperty::FogFunction)i); });
			kFields.Color("Couleur", pk->GetFogColor(), [=](const NiColor& k) { pk->SetFogColor(k); });
			kFields.Float("Profondeur", pk->GetDepth(), [=](float f) { pk->SetDepth(f); });
		}
		else if (auto* pk = NiDynamicCast(NiSpecularProperty, pkObject))
			kFields.Bool("Spéculaire", pk->GetSpecular(), [=](bool b) { pk->SetSpecular(b); });
		else if (auto* pk = NiDynamicCast(NiShadeProperty, pkObject))
			kFields.Bool("Ombrage lissé", pk->GetSmooth(), [=](bool b) { pk->SetSmooth(b); });
		else if (auto* pk = NiDynamicCast(NiDitherProperty, pkObject))
			kFields.Bool("Tramage", pk->GetDithering(), [=](bool b) { pk->SetDithering(b); });
		else if (auto* pk = NiDynamicCast(NiWireframeProperty, pkObject))
			kFields.Bool("Fil de fer", pk->GetWireframe(), [=](bool b) { pk->SetWireframe(b); });
		else if (auto* pk = NiDynamicCast(NiTexturingProperty, pkObject))
		{
			kFields.Choice("Application", pk->GetApplyMode(), APPLY_MODES, [=](int i) { pk->SetApplyMode((NiTexturingProperty::ApplyMode)i); });
			if (!pk->GetBaseMap() && ImGui::Button("Ajouter une texture de base"))
				kFields.Done(true, "Ajouter une texture", 0, [=](int)
				{
					pk->SetBaseMap(NiNew NiTexturingProperty::Map(NiSourceTexture::Create("texture.dds"), 0));
				});
			static const char* const s_apcMaps[] = {"Base", "Sombre", "Détail", "Brillance", "Lueur", "Relief", "Normales", "Parallaxe",
				"Décalque 1", "Décalque 2", "Décalque 3"};
			for (unsigned int ui = 0; ui < std::size(s_apcMaps); ++ui)
				DrawMap(kFields, pk, ui, s_apcMaps[ui]);
		}
	}

	void DrawExtraData(CFields& kFields, NiExtraData* pkObject)
	{
		ImGui::SeparatorText("Valeur");
		if (auto* pk = NiDynamicCast(NiStringExtraData, pkObject))
		{
			std::string kText = pk->GetValue().Exists() ? (const char*)pk->GetValue() : "";
			ImGui::InputTextMultiline("##valeur", &kText, ImVec2(-FLT_MIN, ImGui::GetTextLineHeight() * 8));
			const bool bEdited = ImGui::IsItemDeactivatedAfterEdit();
			kFields.Done(bEdited, "Texte", kText, [=](const std::string& k) { pk->SetValue(k.c_str()); });
		}
		else if (auto* pk = NiDynamicCast(NiIntegerExtraData, pkObject))
			kFields.Int("Entier", pk->GetValue(), [=](int i) { pk->SetValue(i); });
		else if (auto* pk = NiDynamicCast(NiFloatExtraData, pkObject))
			kFields.Float("Nombre", pk->GetValue(), [=](float f) { pk->SetValue(f); });
		else if (auto* pk = NiDynamicCast(NiBooleanExtraData, pkObject))
			kFields.Bool("Vrai", pk->GetValue(), [=](bool b) { pk->SetValue(b); });
		else if (auto* pk = NiDynamicCast(NiColorExtraData, pkObject))
		{
			NiColorA kColor = pk->GetValue();
			const bool bEdited = ImGui::ColorEdit4("Couleur", &kColor.r, ImGuiColorEditFlags_Float);
			kFields.Done(bEdited, "Couleur", kColor, [=](const NiColorA& k) { pk->SetValue(k); });
		}
		else if (auto* pk = NiDynamicCast(NiVectorExtraData, pkObject))
		{
			struct SVector { float m_af[4]; } kVector;
			std::copy_n(pk->GetValue(), 4, kVector.m_af);
			const bool bEdited = ImGui::DragFloat4("Vecteur", kVector.m_af, 0.01f);
			kFields.Done(bEdited, "Vecteur", kVector, [=](const SVector& k) { pk->SetValue(k.m_af); });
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
			ImGui::TextDisabled("Pas de champ modifiable pour ce type.");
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
		ImGui::SeparatorText("Évènements");
		for (size_t ui = 0; ui < kKeys.size(); ++ui)
		{
			ImGui::PushID((int)ui);
			ImGui::SetNextItemWidth(ImGui::GetFontSize() * 5);
			bool bEdited = ImGui::InputFloat("##temps", &kKeys[ui].first, 0.0f, 0.0f, "%.3f s", ImGuiInputTextFlags_EnterReturnsTrue);
			kFields.Done(bEdited, "Évènement", kKeys, pfnSet);
			ImGui::SameLine();
			ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x - ImGui::GetFontSize() * 2);
			ImGui::InputText("##texte", &kKeys[ui].second);
			bEdited = ImGui::IsItemDeactivatedAfterEdit();
			kFields.Done(bEdited, "Évènement", kKeys, pfnSet);
			ImGui::SameLine();
			if (ImGui::Button("x"))
			{
				CKeys kLess = kKeys;
				kLess.erase(kLess.begin() + ui);
				kFields.Done(true, "Retirer un évènement", kLess, pfnSet);
			}
			ImGui::PopID();
		}
		if (ImGui::Button("Ajouter un évènement"))
		{
			kKeys.push_back({kKeys.empty() ? 0.0f : kKeys.back().first, "nouveau"});
			kFields.Done(true, "Ajouter un évènement", kKeys, pfnSet);
		}
	}

	void DrawSequence(CFields& kFields, NiSequenceData* pkObject)
	{
		kFields.Text("Nom", pkObject->GetName(), [=](const std::string& k) { pkObject->SetName(k.c_str()); });
		kFields.Float("Durée (s)", pkObject->GetDuration(), [=](float f) { pkObject->SetDuration(f); }, 0.01f, 0.0f, 10000.0f);
		kFields.Float("Vitesse", pkObject->GetFrequency(), [=](float f) { pkObject->SetFrequency(f); }, 0.01f, 0.001f, 1000.0f);
		kFields.Choice("Répétition", pkObject->GetCycleType(), CYCLE_MODES, [=](int i) { pkObject->SetCycleType((NiTimeController::CycleType)i); });
		ImGui::TextDisabled("%u courbe(s)", pkObject->GetNumEvaluators());
		if (pkObject->GetTextKeys())
			DrawTextKeys(kFields, pkObject->GetTextKeys());
	}

	void DrawController(CFields& kFields, NiTimeController* pkObject)
	{
		ImGui::SeparatorText("Animation");
		kFields.Bool("Actif", pkObject->GetActive(), [=](bool b) { pkObject->SetActive(b); });
		kFields.Choice("Répétition", pkObject->GetCycleType(), CYCLE_MODES, [=](int i) { pkObject->SetCycleType((NiTimeController::CycleType)i); });
		kFields.Float("Vitesse", pkObject->GetFrequency(), [=](float f) { pkObject->SetFrequency(f); });
		kFields.Float("Décalage (s)", pkObject->GetPhase(), [=](float f) { pkObject->SetPhase(f); });
		kFields.Float("Début (s)", pkObject->GetBeginKeyTime(), [=](float f) { pkObject->SetBeginKeyTime(f); });
		kFields.Float("Fin (s)", pkObject->GetEndKeyTime(), [=](float f) { pkObject->SetEndKeyTime(f); });
	}

	// What each class says of itself, whatever its type.
	void DrawViewerStrings(NiObject* pkObject)
	{
		NiViewerStringsArray kStrings;
		pkObject->GetViewerStrings(&kStrings);
		if (ImGui::BeginTable("champs", 2, ImGuiTableFlags_RowBg | ImGuiTableFlags_Resizable | ImGuiTableFlags_BordersInnerV))
		{
			for (unsigned int ui = 0; ui < kStrings.GetSize(); ++ui)
			{
				const std::string kText = kStrings.GetAt(ui) ? kStrings.GetAt(ui) : "";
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
		for (unsigned int ui = 0; ui < kStrings.GetSize(); ++ui)
			NiFree(kStrings.GetAt(ui));
	}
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
		kFields.Int("Enfant actif", pkSwitch->GetIndex(), [=](int i) { pkSwitch->SetIndex(i); }, -1, (int)pkSwitch->GetArrayCount() - 1);
	if (NiLight* pkLight = NiDynamicCast(NiLight, pkObject))
		DrawLight(kFields, pkLight);
	if (NiMesh* pkMesh = NiDynamicCast(NiMesh, pkObject))
		DrawMesh(pkMesh);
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
	if (NiSourceTexture* pkTexture = NiDynamicCast(NiSourceTexture, pkObject))
		kFields.Text("Fichier", pkTexture->GetFilename(), [=](const std::string& k) { pkTexture->SetFilename(k.c_str()); });
	ImGui::PopItemWidth();
	ImGui::Spacing();
	if (ImGui::CollapsingHeader("Tous les champs (lecture seule)"))
		DrawViewerStrings(pkObject);
	ImGui::PopID();
	return kChange;
}
