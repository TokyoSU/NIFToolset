#include "Shaders.h"
#include "Fields.h"
#include <NiMaterial.h>
#include <NiRenderer.h>
#include <NiRenderObject.h>
#include <NiShaderConstantMap.h>
#include <NiShaderFactory.h>
#include <NiSingleShaderMaterial.h>
#include <NiSourceTexture.h>
#include <algorithm>
#include <vector>

namespace
{
	const char* NameOf(const NiMaterial* pkMaterial)
	{
		return pkMaterial && pkMaterial->GetName().Exists() ? (const char*)pkMaterial->GetName() : "?";
	}

	// A file only has the name: this is what Gamebryo makes of one that it does not know.
	bool IsMissing(const NiMaterial* pkMaterial, unsigned int uiExtraData)
	{
		if (!NiIsKindOf(NiSingleShaderMaterial, pkMaterial))
			return false;
		NiShaderFactory* pkFactory = NiShaderFactory::GetInstance();
		return !pkFactory || !pkFactory->RetrieveShader(pkMaterial->GetName(), uiExtraData, false);
	}

	std::vector<std::string> KnownShaders()
	{
		std::vector<std::string> kNames;
		NiMaterial::BeginReadMaterialList();
		for (NiMaterialIterator kPos = NiMaterial::GetFirstMaterialIter(); kPos;)
			if (const NiMaterial* pkMaterial = NiMaterial::GetNextMaterial(kPos))
				kNames.push_back(NameOf(pkMaterial));
		NiMaterial::EndReadMaterialList();
		std::sort(kNames.begin(), kNames.end());
		return kNames;
	}

	// The constants of the shader leave the object with it: they are in the file, they stay.
	template <class CHANGE>
	void KeepConstants(NiRenderObject* pkObject, CHANGE pfnChange)
	{
		const NiExtraDataPtr spConstants = NiShaderConstantMap::GetSCMExtraData(pkObject);
		pfnChange();
		if (spConstants && !NiShaderConstantMap::GetSCMExtraData(pkObject))
			NiShaderConstantMap::SetSCMExtraData(pkObject, (NiSCMExtraData*)(NiExtraData*)spConstants);
	}
}

void UseShader(NiRenderObject* pkObject, const std::string& kName)
{
	KeepConstants(pkObject, [&] { pkObject->ApplyAndSetActiveMaterial(NiFixedString(kName.c_str())); });
}

void RemoveShader(NiRenderObject* pkObject, unsigned int ui)
{
	KeepConstants(pkObject, [&]
	{
		const NiMaterialPtr spRemoved = pkObject->GetMaterialInstance(ui)->GetMaterial();
		const NiMaterialPtr spActive = (NiMaterial*)pkObject->GetActiveMaterial();
		// None is active meanwhile: Gamebryo loses the active one when it was the last of the list.
		pkObject->SetActiveMaterial((const NiMaterial*)nullptr);
		pkObject->RemoveMaterial(spRemoved);
		if (spActive && spActive != spRemoved)
			pkObject->SetActiveMaterial((const NiMaterial*)spActive);
		else if (pkObject->GetMaterialCount())
			pkObject->SetActiveMaterial((NiUInt32)0);
	});
}

void SetTextureFile(NiSourceTexture* pkTexture, const std::string& kFile)
{
	pkTexture->SetFilename(kFile.c_str());
	pkTexture->DestroyAppPixelData();
	pkTexture->SetPersistentSourceRendererData(nullptr);
	pkTexture->SetSourceRendererDataIsPersistent(false);
}

NiTexturingProperty::Map* MapAt(NiTexturingProperty* pkProperty, int iMap)
{
	if (iMap >= SHADER_MAPS)
		return iMap - SHADER_MAPS < (int)pkProperty->GetShaderArrayCount() ? pkProperty->GetShaderMap(iMap - SHADER_MAPS) : nullptr;
	const NiTexturingProperty::NiMapArray& kMaps = pkProperty->GetMaps();
	return iMap >= 0 && iMap < (int)kMaps.GetSize() ? kMaps.GetAt(iMap) : nullptr;
}

void DrawAnisotropy(CFields& kFields, NiTexturingProperty::Map* pkMap)
{
	kFields.Int(Tr("Anisotropie"), pkMap->GetMaxAnisotropy(), [=](int i) { pkMap->SetMaxAnisotropy((unsigned short)i); }, 1, 16);
	if (pkMap->GetFilterMode() != NiTexturingProperty::FILTER_ANISOTROPIC)
		ImGui::TextDisabled(Tr("Sert avec le filtre « Anisotrope »"));
}

void DrawBump(CFields& kFields, NiTexturingProperty::BumpMap* pkMap)
{
	kFields.Float(Tr("Luminosité"), pkMap->GetLumaScale(), [=](float f) { pkMap->SetLumaScale(f); });
	kFields.Float(Tr("Luminosité, décalage"), pkMap->GetLumaOffset(), [=](float f) { pkMap->SetLumaOffset(f); });
	kFields.Float(Tr("Relief UU"), pkMap->GetBumpMat00(), [=](float f) { pkMap->SetBumpMat00(f); });
	kFields.Float(Tr("Relief UV"), pkMap->GetBumpMat01(), [=](float f) { pkMap->SetBumpMat01(f); });
	kFields.Float(Tr("Relief VU"), pkMap->GetBumpMat10(), [=](float f) { pkMap->SetBumpMat10(f); });
	kFields.Float(Tr("Relief VV"), pkMap->GetBumpMat11(), [=](float f) { pkMap->SetBumpMat11(f); });
}

void DrawParallax(CFields& kFields, NiTexturingProperty::ParallaxMap* pkMap)
{
	kFields.Float(Tr("Profondeur"), pkMap->GetOffset(), [=](float f) { pkMap->SetOffset(f); }, 0.001f);
}

void DrawShaderMap(CFields& kFields, NiTexturingProperty::ShaderMap* pkMap)
{
	kFields.Int(Tr("Identifiant"), (int)pkMap->GetID(), [=](int i) { pkMap->SetID((unsigned int)i); }, 0, 1000000);
}

std::string ShaderOf(NiRenderObject* pkObject)
{
	const NiMaterial* pkActive = pkObject->GetActiveMaterial();
	return pkActive ? NameOf(pkActive) : Tr("(standard)");
}

void DrawShaders(CFields& kFields, NiRenderObject* pkObject)
{
	const unsigned int uiCount = pkObject->GetMaterialCount();
	if (!uiCount)
		ImGui::TextWrapped("%s", Tr("Aucun : le shader standard du jeu est utilisé"));
	bool bMissing = false;
	for (unsigned int ui = 0; ui < uiCount; ++ui)
	{
		const NiMaterialInstance* pkInstance = pkObject->GetMaterialInstance(ui);
		const std::string kName = NameOf(pkInstance->GetMaterial());
		bMissing |= IsMissing(pkInstance->GetMaterial(), pkInstance->GetMaterialExtraData());
		ImGui::PushID((int)ui);
		const bool bUsed = ImGui::RadioButton(kName.c_str(), pkObject->GetActiveMaterial() == pkInstance->GetMaterial());
		kFields.Done(bUsed, Tr("Choisir le shader"), kName, [=](const std::string& k) { UseShader(pkObject, k); });
		ImGui::SameLine(ImGui::GetContentRegionMax().x - ImGui::GetFontSize() * 1.6f);
		const bool bRemoved = ImGui::Button("x");
		kFields.Done(bRemoved, Tr("Retirer le shader"), ui, [=](unsigned int uiGone) { RemoveShader(pkObject, uiGone); });
		ImGui::PopID();
	}
	if (bMissing)
		ImGui::TextWrapped("%s", Tr("Un shader n'est pas connu de l'éditeur : son nom est gardé dans le fichier, et la vue 3D dessine avec le shader standard."));
	std::string kPicked;
	if (ImGui::BeginCombo(Tr("Ajouter"), Tr("Choisir..."), ImGuiComboFlags_HeightLarge))
	{
		for (const std::string& kName : KnownShaders())
			if (!pkObject->IsMaterialApplied(NiFixedString(kName.c_str())) && ImGui::Selectable(kName.c_str()))
				kPicked = kName;
		ImGui::EndCombo();
	}
	std::string kTyped;
	ImGui::InputTextWithHint(Tr("Autre nom"), Tr("nom du shader du jeu"), &kTyped);
	if (ImGui::IsItemDeactivatedAfterEdit() && !kTyped.empty())
		kPicked = kTyped;
	kFields.Done(!kPicked.empty(), Tr("Ajouter un shader"), kPicked, [=](const std::string& k) { UseShader(pkObject, k); });
}

void ReplaceMissingShader(NiRenderObject* pkObject)
{
	const NiMaterialInstance* pkInstance = pkObject->GetActiveMaterialInstance();
	if (pkInstance && IsMissing(pkInstance->GetMaterial(), pkInstance->GetMaterialExtraData()) && NiRenderer::GetRenderer())
		pkObject->ApplyAndSetActiveMaterial(NiRenderer::GetRenderer()->GetDefaultMaterial());
}
