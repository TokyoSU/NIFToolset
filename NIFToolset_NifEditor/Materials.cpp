#include "Materials.h"
#include "Preview.h"
#include "Lang.h"
#include "MaterialCopy.h"
#include "NifClipboard.h"
#include "Dialogs.h"
#include "Fields.h"
#include "Messages.h"
#include "NifRules.h"
#include "Shaders.h"
#include <NiAlphaController.h>
#include <NiAlphaProperty.h>
#include <NiFlipController.h>
#include <NiFloatData.h>
#include <NiFloatInterpolator.h>
#include <NiLinFloatKey.h>
#include <NiLinPosKey.h>
#include <NiMaterialColorController.h>
#include <NiMaterialProperty.h>
#include <NiMesh.h>
#include <NiNode.h>
#include <NiPoint3Interpolator.h>
#include <NiPosData.h>
#include <NiSourceTexture.h>
#include <NiStencilProperty.h>
#include <NiTextureTransformController.h>
#include <NiTexturingProperty.h>
#include <NiVertexColorProperty.h>
#include <NiZBufferProperty.h>
#include <filesystem>
#include <iterator>

using namespace NiImGui;

namespace
{
	const char* const MAP = "map";
	const char* const IMAGE = "image";
	const char* const UV = "uv";
	const char* const COLOR = "color";
	const char* const OPACITY = "opacity";
	const char* const OTHER = "other";

	struct SKind
	{
		const char* m_pcClass;
		const char* m_pcName;
		ImU32 m_uiColor;
		bool m_bAlways;		// its line is there without the property too
	};
	const SKind KINDS[] = {
		{"NiTexturingProperty", "Textures", IM_COL32(58, 110, 175, 255), true},
		{"NiMaterialProperty", "Matière", IM_COL32(185, 115, 40, 255), true},
		{"NiAlphaProperty", "Transparence", IM_COL32(45, 130, 135, 255), true},
		{"NiZBufferProperty", "Profondeur", IM_COL32(90, 95, 105, 255), true},
		{"NiStencilProperty", "Faces et stencil", IM_COL32(120, 80, 160, 255), true},
		{"NiVertexColorProperty", "Couleurs des sommets", IM_COL32(160, 135, 40, 255), true},
		{"NiSpecularProperty", "Reflets", IM_COL32(165, 62, 58, 255), false},
		{"NiFogProperty", "Brouillard", IM_COL32(80, 105, 125, 255), false},
		{"NiShadeProperty", "Ombrage", IM_COL32(90, 95, 105, 255), false},
		{"NiDitherProperty", "Tramage", IM_COL32(90, 95, 105, 255), false},
		{"NiWireframeProperty", "Fil de fer", IM_COL32(90, 95, 105, 255), false}};

	const char* const MAP_NAMES[] = {"Base", "Sombre", "Détail", "Brillance", "Lueur", "Relief", "Normales", "Parallaxe"};
	const char* const UV_NAMES[] = {"Défilement U", "Défilement V", "Rotation (°)", "Échelle U", "Échelle V"};
	const char* const UV_TAGS[] = {"u", "v", "rotation", "scale-u", "scale-v"};
	const char* const COLOR_NAMES[] = {"Ambiante", "Diffuse", "Spéculaire", "Émission"};
	const char* const COLOR_TAGS[] = {"ambient", "diffuse", "specular", "emissive"};
	constexpr float DEGREES = 180.0f / 3.14159265f;
	const ImU32 ANIMATION_COLOR = IM_COL32(62, 135, 80, 255);

	// Gamebryo keeps these to itself, and the pointer it gives is not set in a file just read.
	struct SUvAccess : NiTextureTransformController
	{
		static int Map(const NiTextureTransformController* pk) { return (pk->*(&SUvAccess::m_bShaderMap) ? SHADER_MAPS : 0) + (int)(pk->*(&SUvAccess::m_uiMapIndex)); }
	};
	struct SFlipAccess : NiFlipController
	{
		static int Map(const NiFlipController* pk) { return (int)(pk->*(&SFlipAccess::m_uiAffectedMap)); }
	};

	std::string MapName(unsigned int uiMap)
	{
		if (uiMap >= SHADER_MAPS)
			return Tr("Shader ") + std::to_string(uiMap - SHADER_MAPS + 1);
		return uiMap < std::size(MAP_NAMES) ? Tr(MAP_NAMES[uiMap]) : Tr("Décalque ") + std::to_string(uiMap - std::size(MAP_NAMES) + 1);
	}

	// A bump, parallax or shader map has its own class, and a decal its own count.
	bool IsPlainMap(int iMap)
	{
		return iMap >= 0 && iMap < (int)std::size(MAP_NAMES) && iMap != NiTexturingProperty::BUMP_INDEX && iMap != NiTexturingProperty::PARALLAX_INDEX;
	}

	std::string Number(float f, const char* pcFormat = "%.3g")
	{
		char acText[64];
		sprintf_s(acText, pcFormat, f);
		return acText;
	}

	std::string ColorText(const NiColor& k)
	{
		char acText[64];
		sprintf_s(acText, "%.2f  %.2f  %.2f", k.r, k.g, k.b);
		return acText;
	}

	std::string Text(const NiFixedString& k)
	{
		return k.Exists() ? (const char*)k : "";
	}

	std::string FileOf(NiTexture* pkTexture)
	{
		NiSourceTexture* pkSource = NiDynamicCast(NiSourceTexture, pkTexture);
		if (!pkSource)
			return pkTexture ? Tr("(rendu)") : Tr("(aucune)");
		const std::string kFile = Text(pkSource->GetFilename());
		return kFile.empty() ? Tr("(dans le fichier)") : std::filesystem::path(kFile).filename().string();
	}

	const char* const MANAGED = "Cette animation est jouée par une séquence du fichier : la séquence ne la trouverait plus";

	NiTextureTransform* NeedTransform(NiTexturingProperty::Map* pkMap)
	{
		// The same as the one Gamebryo makes for an animation.
		if (!pkMap->GetTextureTransform())
			pkMap->SetTextureTransform(NiNew NiTextureTransform(NiPoint2(0.0f, 0.0f), 0.0f, NiPoint2(1.0f, 1.0f), NiPoint2(0.5f, 0.5f),
				NiTextureTransform::MAYA_TRANSFORM));
		return pkMap->GetTextureTransform();
	}

	float GetUv(NiTexturingProperty::Map* pkMap, int iMember)
	{
		const NiTextureTransform* pk = pkMap->GetTextureTransform();
		switch (iMember)
		{
		case NiTextureTransformController::TT_TRANSLATE_U: return pk ? pk->GetTranslate().x : 0.0f;
		case NiTextureTransformController::TT_TRANSLATE_V: return pk ? pk->GetTranslate().y : 0.0f;
		case NiTextureTransformController::TT_ROTATE: return pk ? pk->GetRotate() * DEGREES : 0.0f;
		case NiTextureTransformController::TT_SCALE_U: return pk ? pk->GetScale().x : 1.0f;
		default: return pk ? pk->GetScale().y : 1.0f;
		}
	}

	void SetUv(NiTexturingProperty::Map* pkMap, int iMember, float f)
	{
		NiTextureTransform* pk = NeedTransform(pkMap);
		NiPoint2 kMove = pk->GetTranslate(), kScale = pk->GetScale();
		switch (iMember)
		{
		case NiTextureTransformController::TT_TRANSLATE_U: kMove.x = f; break;
		case NiTextureTransformController::TT_TRANSLATE_V: kMove.y = f; break;
		case NiTextureTransformController::TT_ROTATE: pk->SetRotate(f / DEGREES); return;
		case NiTextureTransformController::TT_SCALE_U: kScale.x = f; break;
		default: kScale.y = f; break;
		}
		pk->SetTranslate(kMove);
		pk->SetScale(kScale);
	}

	NiColor GetColor(NiMaterialProperty* pk, int iField)
	{
		return iField == NiMaterialColorController::AMB ? pk->GetAmbientColor() : iField == NiMaterialColorController::DIFF ? pk->GetDiffuseColor() :
			iField == NiMaterialColorController::SPEC ? pk->GetSpecularColor() : pk->GetEmittance();
	}

	void SetColor(NiMaterialProperty* pk, int iField, const NiColor& k)
	{
		switch (iField)
		{
		case NiMaterialColorController::AMB: pk->SetAmbientColor(k); break;
		case NiMaterialColorController::DIFF: pk->SetDiffuseColor(k); break;
		case NiMaterialColorController::SPEC: pk->SetSpecularColor(k); break;
		default: pk->SetEmittance(k); break;
		}
	}

	NiFloatInterpolator* MakeFloats(float fFrom, float fTo, float fSeconds)
	{
		NiFloatKey* pkKeys = NiNew NiLinFloatKey[2];
		pkKeys->GetKeyAt(0, sizeof(NiLinFloatKey))->SetValue(fFrom);
		pkKeys->GetKeyAt(0, sizeof(NiLinFloatKey))->SetTime(0.0f);
		pkKeys->GetKeyAt(1, sizeof(NiLinFloatKey))->SetValue(fTo);
		pkKeys->GetKeyAt(1, sizeof(NiLinFloatKey))->SetTime(fSeconds);
		NiFloatData* pkData = NiNew NiFloatData;
		pkData->ReplaceAnim(pkKeys, 2, NiFloatKey::LINKEY);
		return NiNew NiFloatInterpolator(pkData);
	}

	NiPoint3Interpolator* MakeColors(const NiColor& kFrom, const NiColor& kTo, float fSeconds)
	{
		NiPosKey* pkKeys = NiNew NiLinPosKey[2];
		pkKeys->GetKeyAt(0, sizeof(NiLinPosKey))->SetPos(NiPoint3(kFrom.r, kFrom.g, kFrom.b));
		pkKeys->GetKeyAt(0, sizeof(NiLinPosKey))->SetTime(0.0f);
		pkKeys->GetKeyAt(1, sizeof(NiLinPosKey))->SetPos(NiPoint3(kTo.r, kTo.g, kTo.b));
		pkKeys->GetKeyAt(1, sizeof(NiLinPosKey))->SetTime(fSeconds);
		NiPosData* pkData = NiNew NiPosData;
		pkData->ReplaceAnim(pkKeys, 2, NiPosKey::LINKEY);
		return NiNew NiPoint3Interpolator(pkData);
	}

	void StartLoop(NiSingleInterpController* pkController, NiInterpolator* pkInterpolator, float fSeconds)
	{
		pkController->SetInterpolator(pkInterpolator);
		pkController->SetBeginKeyTime(0.0f);
		pkController->SetEndKeyTime(fSeconds);
		pkController->SetFrequency(1.0f);
		pkController->SetPhase(0.0f);
		pkController->SetCycleType(NiTimeController::LOOP);
		pkController->SetActive(true);
	}

	// The keys of an animation, whatever they hold. A compressed curve has none.
	struct SKeys
	{
		NiFloatData* m_pkFloats = nullptr;
		NiPosData* m_pkColors = nullptr;
		unsigned int m_uiCount = 0;
		NiAnimationKey::KeyType m_eType = NiAnimationKey::NOINTERP;
		unsigned char m_ucSize = 0;
		NiFloatKey* m_pkFloatKeys = nullptr;
		NiPosKey* m_pkPosKeys = nullptr;

		explicit SKeys(NiTimeController* pkController)
		{
			NiInterpController* pkInterp = NiDynamicCast(NiInterpController, pkController);
			NiInterpolator* pkCurve = pkInterp && pkInterp->GetInterpolatorCount() ? pkInterp->GetInterpolator(0) : nullptr;
			if (NiFloatInterpolator* pk = NiDynamicCast(NiFloatInterpolator, pkCurve))
				m_pkFloats = pk->GetFloatData();
			else if (NiPoint3Interpolator* pk = NiDynamicCast(NiPoint3Interpolator, pkCurve))
				m_pkColors = pk->GetPoint3Data();
			if (m_pkFloats)
				m_pkFloatKeys = m_pkFloats->GetAnim(m_uiCount, m_eType, m_ucSize);
			else if (m_pkColors)
				m_pkPosKeys = m_pkColors->GetAnim(m_uiCount, m_eType, m_ucSize);
		}
		NiAnimationKey* At(unsigned int ui) const
		{
			return m_pkFloatKeys ? (NiAnimationKey*)m_pkFloatKeys->GetKeyAt(ui, m_ucSize) : (NiAnimationKey*)m_pkPosKeys->GetKeyAt(ui, m_ucSize);
		}
		float GetFloat(unsigned int ui) const { return m_pkFloatKeys->GetKeyAt(ui, m_ucSize)->GetValue(); }
		NiColor GetColor(unsigned int ui) const
		{
			const NiPoint3& k = m_pkPosKeys->GetKeyAt(ui, m_ucSize)->GetPos();
			return NiColor(k.x, k.y, k.z);
		}
		bool CanResize() const { return m_eType == NiAnimationKey::LINKEY; }
	};

	void SetLength(NiTimeController* pkController, float fSeconds)
	{
		const SKeys kKeys(pkController);
		const float fOld = pkController->GetEndKeyTime() - pkController->GetBeginKeyTime(), fBegin = pkController->GetBeginKeyTime();
		if (fOld > 0.0f)
			for (unsigned int ui = 0; ui < kKeys.m_uiCount; ++ui)
				kKeys.At(ui)->SetTime(fBegin + (kKeys.At(ui)->GetTime() - fBegin) * fSeconds / fOld);
		pkController->SetEndKeyTime(fBegin + fSeconds);
	}

	// Takes the keys but iRemove, and a copy of the last one a little later when bAdd is set.
	void ResizeKeys(NiTimeController* pkController, int iRemove, bool bAdd)
	{
		const SKeys kOld(pkController);
		std::vector<unsigned int> kTaken;
		for (unsigned int ui = 0; ui < kOld.m_uiCount; ++ui)
			if ((int)ui != iRemove)
				kTaken.push_back(ui);
		if (bAdd)
			kTaken.push_back(kOld.m_uiCount - 1);
		const unsigned int uiCount = (unsigned int)kTaken.size();
		const float fLast = kOld.At(kOld.m_uiCount - 1)->GetTime() + 0.5f;
		if (kOld.m_pkFloats)
		{
			NiLinFloatKey* pkNew = NiNew NiLinFloatKey[uiCount];
			for (unsigned int ui = 0; ui < uiCount; ++ui)
			{
				pkNew[ui].SetTime(bAdd && ui + 1 == uiCount ? fLast : kOld.At(kTaken[ui])->GetTime());
				pkNew[ui].SetValue(kOld.GetFloat(kTaken[ui]));
			}
			kOld.m_pkFloats->ReplaceAnim(pkNew, uiCount, NiFloatKey::LINKEY);
		}
		else
		{
			NiLinPosKey* pkNew = NiNew NiLinPosKey[uiCount];
			for (unsigned int ui = 0; ui < uiCount; ++ui)
			{
				pkNew[ui].SetTime(bAdd && ui + 1 == uiCount ? fLast : kOld.At(kTaken[ui])->GetTime());
				pkNew[ui].SetPos(kOld.m_pkPosKeys->GetKeyAt(kTaken[ui], kOld.m_ucSize)->GetPos());
			}
			kOld.m_pkColors->ReplaceAnim(pkNew, uiCount, NiPosKey::LINKEY);
		}
		if (bAdd)
			pkController->SetEndKeyTime((std::max)(pkController->GetEndKeyTime(), fLast));
	}

	void EditKey(CFields& kFields, NiTimeController* pkController, unsigned int ui, const char* pcLabel, float fScale)
	{
		const SKeys kKeys(pkController);
		if (ui >= kKeys.m_uiCount)
			return;
		if (kKeys.m_pkFloats)
			kFields.Float(pcLabel, kKeys.GetFloat(ui) * fScale, [=](float f)
				{ const SKeys k(pkController); k.m_pkFloatKeys->GetKeyAt(ui, k.m_ucSize)->SetValue(f / fScale); }, fScale > 1.0f ? 1.0f : 0.01f);
		else
			kFields.Color(pcLabel, kKeys.GetColor(ui), [=](const NiColor& kColor)
				{ const SKeys k(pkController); k.m_pkPosKeys->GetKeyAt(ui, k.m_ucSize)->SetPos(NiPoint3(kColor.r, kColor.g, kColor.b)); });
	}

	void EditKeys(CFields& kFields, NiTimeController* pkController, float fScale)
	{
		const SKeys kKeys(pkController);
		ImGui::BeginChild("cles", ImVec2(0.0f, ImGui::GetFrameHeightWithSpacing() * (std::min)(kKeys.m_uiCount + 0.5f, 10.5f)));
		for (unsigned int ui = 0; ui < kKeys.m_uiCount; ++ui)
		{
			// Between its neighbours, for the order to stay.
			const float fMin = ui ? kKeys.At(ui - 1)->GetTime() : 0.0f, fMax = ui + 1 < kKeys.m_uiCount ? kKeys.At(ui + 1)->GetTime() : 10000.0f;
			ImGui::PushID((int)ui);
			ImGui::SetNextItemWidth(ImGui::GetFontSize() * 5.0f);
			kFields.Float("##temps", kKeys.At(ui)->GetTime(), [=](float f) { SKeys(pkController).At(ui)->SetTime(f); }, 0.01f, fMin, fMax);
			ImGui::SameLine();
			ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x - ImGui::GetFontSize() * 2.0f);
			EditKey(kFields, pkController, ui, "##valeur", fScale);
			if (kKeys.CanResize() && kKeys.m_uiCount > 2)
			{
				ImGui::SameLine();
				const bool bRemove = ImGui::Button("x");
				kFields.Done(bRemove, Tr("Retirer une clé"), (int)ui, [=](int i) { ResizeKeys(pkController, i, false); });
			}
			ImGui::PopID();
		}
		ImGui::EndChild();
		if (kKeys.CanResize())
		{
			const bool bAdd = ImGui::Button(Tr("Ajouter une clé"));
			kFields.Done(bAdd, Tr("Ajouter une clé"), 0, [=](int) { ResizeKeys(pkController, -1, true); });
		}
	}

	// The images of the folder are named without it, as in the files of the game.
	template <class SETTER>
	void EditFile(CFields& kFields, const char* pcLabel, NiSourceTexture* pkTexture, SETTER pfnSet)
	{
		Preview::Draw(pkTexture, ImGui::GetFontSize() * 3.0f);
		std::string kFile = Text(pkTexture->GetFilename());
		ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x - ImGui::GetFontSize() * 8.0f);
		const bool bEdited = ImGui::InputText(pcLabel, &kFile);
		kFields.Done(bEdited, Tr("Fichier"), kFile, pfnSet);
		ImGui::SameLine();
		if (ImGui::Button(Tr("Choisir...")))
		{
			const std::string kPath = AskFile(GetActiveWindow(), false, {}, "Textures|*.dds;*.tga;*.png;*.bmp;*.jpg|Tous les fichiers|*.*", "dds");
			kFields.Done(!kPath.empty(), Tr("Fichier"), std::filesystem::path(kPath).filename().string(), pfnSet);
		}
	}

	bool AddTo(NiObject* pkParent, const char* pcClass, std::string& kError)
	{
		return NifRules::Add(pkParent, SLOT_PROPERTY, pcClass, kError) != nullptr;
	}

	// What animates this map goes with it.
	std::vector<NiTimeControllerPtr> ControllersOf(NiTexturingProperty* pkProperty, int iMap)
	{
		std::vector<NiTimeControllerPtr> kFound;
		for (NiTimeController* pk = pkProperty->GetControllers(); pk; pk = pk->GetNext())
		{
			const NiTextureTransformController* pkUv = NiDynamicCast(NiTextureTransformController, pk);
			const NiFlipController* pkFlip = NiDynamicCast(NiFlipController, pk);
			if ((pkUv && SUvAccess::Map(pkUv) == iMap) || (pkFlip && SFlipAccess::Map(pkFlip) == iMap))
				kFound.push_back(pk);
		}
		return kFound;
	}

	NiAVObject* FirstDrawn(NiAVObject* pkObject)
	{
		if (NiIsKindOf(NiRenderObject, pkObject))
			return pkObject;
		if (NiNode* pkNode = NiDynamicCast(NiNode, pkObject))
			for (unsigned int ui = 0; ui < pkNode->GetArrayCount(); ++ui)
				if (NiAVObject* pkChild = pkNode->GetAt(ui))
					if (NiAVObject* pkFound = FirstDrawn(pkChild))
						return pkFound;
		return nullptr;
	}
}

SNodeLine& CMaterials::AddInput(SNode& kNode, const char* pcTag, const char* pcName, const char* pcType, std::string kValue, SInput kInput)
{
	SNodeLine kLine;
	kLine.m_kName = pcName;
	kLine.m_kTag = pcTag;
	kLine.m_bPoint = pcType != nullptr;
	kLine.m_kType = pcType ? pcType : "";
	kLine.m_kValue = std::move(kValue);
	kLine.m_bEditable = kInput.m_pfnEdit != nullptr;
	m_kInputs[{kNode.m_kKey, pcTag}] = std::move(kInput);
	kNode.m_kLines.push_back(std::move(kLine));
	return kNode.m_kLines.back();
}

void CMaterials::Link(const std::string& kFrom, const std::string& kFromTag, const std::string& kTo, const std::string& kToTag)
{
	m_kLinks.push_back({kFrom, kFromTag, kTo, kToTag});
}

// The object that has the selected block, or the first one drawn under a node.
void CMaterials::FindObject(const CNifDocument& kDocument, int iSelected)
{
	const std::vector<SNifBlock>& kBlocks = kDocument.GetBlocks();
	m_iObject = -1;
	m_pkObject = nullptr;
	for (int i = iSelected; i >= 0 && i < (int)kBlocks.size(); i = kBlocks[i].m_iParent)
		if (NiAVObject* pkObject = NiDynamicCast(NiAVObject, kBlocks[i].m_pkObject))
		{
			NiAVObject* pkDrawn = FirstDrawn(pkObject);
			m_pkObject = pkDrawn ? pkDrawn : pkObject;
			m_iObject = kDocument.FindBlock(m_pkObject);
			return;
		}
}

void CMaterials::BuildMap(const CNifDocument& kDocument, NiTexturingProperty* pkProperty, unsigned int uiMap, const std::string& kProperty)
{
	using CMap = NiTexturingProperty::Map;
	CMap* pkMap = MapAt(pkProperty, (int)uiMap);
	SNode kNode;
	kNode.m_kKey = kProperty + "-" + std::to_string(uiMap);
	kNode.m_kTitle = Tr("Texture : ") + MapName(uiMap);
	kNode.m_uiColor = IM_COL32(45, 95, 150, 255);
	kNode.m_iColumn = 1;
	kNode.m_fImage = ImGui::GetCurrentContext() ? ImGui::GetFontSize() * 6.0f : 0.0f;
	kNode.m_pfnImage = [=](float fSize) { Preview::DrawMap(pkProperty, uiMap, fSize); };
	const std::vector<NiTimeControllerPtr> kControllers = ControllersOf(pkProperty, (int)uiMap);
	NiFlipController* pkFlip = nullptr;
	bool abAnimated[5] = {};
	bool bManaged = false;
	for (const NiTimeControllerPtr& spController : kControllers)
	{
		bManaged |= IsManaged(spController);
		if (NiFlipController* pk = NiDynamicCast(NiFlipController, spController))
			pkFlip = pk;
		else if (NiTextureTransformController* pk = NiDynamicCast(NiTextureTransformController, spController))
			abAnimated[pk->GetAffectedMember()] = true;
	}

	SInput kFile;
	kFile.m_pkTarget = pkProperty;
	kFile.m_iMap = (int)uiMap;
	NiSourceTexture* pkSource = NiDynamicCast(NiSourceTexture, pkMap->GetTexture());
	if (!pkFlip && pkSource)
	{
		kFile.m_pfnEdit = [=](CFields& kFields)
			{ EditFile(kFields, Tr("Fichier"), pkSource, [=](const std::string& k) { SetTextureFile(pkSource, k); }); };
		kFile.m_kAdd = MapName(uiMap) + Tr(" : images qui se suivent");
		kFile.m_pfnAdd = [=](CNifDocument&, std::string&)
		{
			NiFlipController* pkNew = NiNew NiFlipController;
			pkNew->SetTarget(pkProperty);
			pkNew->SetAffectedMap(pkMap);
			pkNew->AttachTexture(pkSource, 0);
			pkNew->AttachTexture(NiSourceTexture::Create(pkSource->GetFilename()), 1);
			StartLoop(pkNew, MakeFloats(0.0f, 2.0f, 1.0f), 1.0f);
			return true;
		};
	}
	AddInput(kNode, "file", Tr("Fichier"), IMAGE, pkFlip ? Tr("animé") : FileOf(pkMap->GetTexture()), kFile);
	SInput kEdges;
	kEdges.m_pfnEdit = [=](CFields& kFields)
		{ kFields.Choice(Tr("Bords"), pkMap->GetClampMode(), CLAMP_MODES, [=](int i) { pkMap->SetClampMode((NiTexturingProperty::ClampMode)i); }); };
	AddInput(kNode, "edges", Tr("Bords"), nullptr, Tr(CLAMP_MODES[pkMap->GetClampMode()]), kEdges);
	SInput kFilter;
	kFilter.m_pfnEdit = [=](CFields& kFields)
		{ kFields.Choice(Tr("Filtre"), pkMap->GetFilterMode(), FILTER_MODES, [=](int i) { pkMap->SetFilterMode((NiTexturingProperty::FilterMode)i); }); };
	AddInput(kNode, "filter", Tr("Filtre"), nullptr, Tr(FILTER_MODES[pkMap->GetFilterMode()]), kFilter);
	SInput kSet;
	kSet.m_pfnEdit = [=](CFields& kFields)
		{ kFields.Int(Tr("Jeu d'UV"), (int)pkMap->GetTextureIndex(), [=](int i) { pkMap->SetTextureIndex((unsigned int)i); }, 0, 7); };
	AddInput(kNode, "set", Tr("Jeu d'UV"), nullptr, std::to_string(pkMap->GetTextureIndex()), kSet);
	SInput kAnisotropy;
	kAnisotropy.m_pfnEdit = [=](CFields& kFields) { DrawAnisotropy(kFields, pkMap); };
	AddInput(kNode, "anisotropy", Tr("Anisotropie"), nullptr, std::to_string(pkMap->GetMaxAnisotropy()), kAnisotropy);
	SInput kOwn;
	if (uiMap == NiTexturingProperty::BUMP_INDEX)
	{
		auto* pkBump = (NiTexturingProperty::BumpMap*)pkMap;
		kOwn.m_pfnEdit = [=](CFields& kFields) { DrawBump(kFields, pkBump); };
		AddInput(kNode, "bump", Tr("Relief"), nullptr, Number(pkBump->GetBumpMat00()) + "  " + Number(pkBump->GetBumpMat11()), kOwn);
	}
	else if (uiMap == NiTexturingProperty::PARALLAX_INDEX)
	{
		auto* pkParallax = (NiTexturingProperty::ParallaxMap*)pkMap;
		kOwn.m_pfnEdit = [=](CFields& kFields) { DrawParallax(kFields, pkParallax); };
		AddInput(kNode, "parallax", Tr("Profondeur"), nullptr, Number(pkParallax->GetOffset()), kOwn);
	}
	else if (uiMap >= SHADER_MAPS)
	{
		auto* pkShader = (NiTexturingProperty::ShaderMap*)pkMap;
		kOwn.m_pfnEdit = [=](CFields& kFields) { DrawShaderMap(kFields, pkShader); };
		AddInput(kNode, "id", Tr("Identifiant"), nullptr, std::to_string(pkShader->GetID()), kOwn);
	}
	for (int i = 0; i < 5; ++i)
	{
		SInput kInput;
		kInput.m_pkTarget = pkProperty;
		kInput.m_iMap = (int)uiMap;
		kInput.m_iMember = i;
		if (!abAnimated[i])
		{
			kInput.m_pfnEdit = [=](CFields& kFields)
				{ kFields.Float(Tr(UV_NAMES[i]), GetUv(pkMap, i), [=](float f) { SetUv(pkMap, i, f); }, i == NiTextureTransformController::TT_ROTATE ? 1.0f : 0.01f); };
			kInput.m_kAdd = MapName(uiMap) + " : " + Tr(UV_NAMES[i]);
			kInput.m_pfnAdd = [=](CNifDocument&, std::string&)
			{
				const float fFrom = GetUv(pkMap, i) / (i == NiTextureTransformController::TT_ROTATE ? DEGREES : 1.0f);
				const float fTurn = i == NiTextureTransformController::TT_ROTATE ? 360.0f / DEGREES : 1.0f;
				NiTextureTransformController* pkNew = NiNew NiTextureTransformController(pkProperty, pkMap, (NiTextureTransformController::TransformMember)i);
				StartLoop(pkNew, MakeFloats(fFrom, fFrom + fTurn, 2.0f), 2.0f);
				return true;
			};
		}
		AddInput(kNode, UV_TAGS[i], Tr(UV_NAMES[i]), UV, abAnimated[i] ? Tr("animé") : Number(GetUv(pkMap, i)), kInput);
	}
	SNodeLine kOut;
	kOut.m_kName = "Texture";
	kOut.m_kTag = "out";
	kOut.m_kType = MAP;
	kOut.m_bOutput = true;
	kNode.m_kLines.push_back(kOut);

	SOutput& kOutput = m_kOutputs[kNode.m_kKey];
	kOutput.m_iMap = (int)uiMap;
	kOutput.m_iBlock = kDocument.FindBlock(pkProperty);
	kOutput.m_kRemove = Tr("Retirer la texture ") + MapName(uiMap);
	if (bManaged)
		kOutput.m_kKept = Tr(MANAGED);
	kOutput.m_pfnRemove = [=](CNifDocument&, std::string&)
	{
		for (const NiTimeControllerPtr& spController : ControllersOf(pkProperty, (int)uiMap))
			pkProperty->RemoveController(spController);
		if (uiMap >= SHADER_MAPS)
		{
			pkProperty->SetShaderMap(uiMap - SHADER_MAPS, nullptr);		// deletes it
			return true;
		}
		CMap* pkOld = pkProperty->GetMaps().GetAt(uiMap);
		pkProperty->SetMap(uiMap, nullptr);
		if (uiMap < NiTexturingProperty::DECAL_BASE)	// Gamebryo deletes the decals only
			NiDelete pkOld;
		return true;
	};
	Link(kNode.m_kKey, "out", kProperty, "map" + std::to_string(uiMap));
	m_kNodes.push_back(std::move(kNode));
}

void CMaterials::BuildTextures(const CNifDocument& kDocument, NiTexturingProperty* pkProperty, SNode& kNode)
{
	SInput kApply;
	kApply.m_pfnEdit = [=](CFields& kFields)
		{ kFields.Choice(Tr("Application"), pkProperty->GetApplyMode(), APPLY_MODES, [=](int i) { pkProperty->SetApplyMode((NiTexturingProperty::ApplyMode)i); }); };
	AddInput(kNode, "apply", Tr("Application"), nullptr, Tr(APPLY_MODES[pkProperty->GetApplyMode()]), kApply);
	const NiTexturingProperty::NiMapArray& kMaps = pkProperty->GetMaps();
	for (unsigned int ui = 0; ui < (std::max)(kMaps.GetSize(), (unsigned int)std::size(MAP_NAMES)); ++ui)
	{
		const bool bThere = ui < kMaps.GetSize() && kMaps.GetAt(ui);
		if (!bThere && ui >= std::size(MAP_NAMES))
			continue;
		SInput kInput;
		kInput.m_pkTarget = pkProperty;
		kInput.m_iMap = (int)ui;
		if (!bThere)
		{
			kInput.m_kAdd = "Texture " + MapName(ui);
			kInput.m_pfnAdd = [=](CNifDocument&, std::string&)
			{
				NiTexture* pkTexture = NiSourceTexture::Create("texture.dds");
				if (ui == NiTexturingProperty::BUMP_INDEX)
					pkProperty->SetBumpMap(NiNew NiTexturingProperty::BumpMap(pkTexture, 0));
				else if (ui == NiTexturingProperty::PARALLAX_INDEX)
					pkProperty->SetParallaxMap(NiNew NiTexturingProperty::ParallaxMap(pkTexture, 0));
				else
					pkProperty->SetMap(ui, NiNew NiTexturingProperty::Map(pkTexture, 0));
				return true;
			};
		}
		AddInput(kNode, ("map" + std::to_string(ui)).c_str(), MapName(ui).c_str(), MAP, "", kInput);
		if (bThere)
			BuildMap(kDocument, pkProperty, ui, kNode.m_kKey);
	}
	// The ones for its shader, then the first free place.
	bool bFree = false;
	for (int i = 0; i < (std::max)((int)pkProperty->GetShaderArrayCount(), MOST_SHADER_MAPS); ++i)
	{
		const int iMap = SHADER_MAPS + i;
		const bool bThere = MapAt(pkProperty, iMap) != nullptr;
		if (!bThere && bFree)
			continue;
		SInput kInput;
		kInput.m_pkTarget = pkProperty;
		kInput.m_iMap = iMap;
		if (!bThere)
		{
			bFree = true;
			kInput.m_kAdd = "Texture " + MapName(iMap);
			kInput.m_pfnAdd = [=](CNifDocument&, std::string&)
			{
				pkProperty->SetShaderMap(i, NiNew NiTexturingProperty::ShaderMap(NiSourceTexture::Create("texture.dds"), 0,
					NiTexturingProperty::WRAP_S_WRAP_T, NiTexturingProperty::FILTER_BILERP, i));
				return true;
			};
		}
		AddInput(kNode, ("map" + std::to_string(iMap)).c_str(), MapName(iMap).c_str(), MAP, "", kInput);
		if (bThere)
			BuildMap(kDocument, pkProperty, iMap, kNode.m_kKey);
	}
}

void CMaterials::BuildMaterial(NiMaterialProperty* pkProperty, SNode& kNode)
{
	bool abAnimated[4] = {}, bAlpha = false;
	for (NiTimeController* pk = pkProperty->GetControllers(); pk; pk = pk->GetNext())
	{
		if (NiMaterialColorController* pkColor = NiDynamicCast(NiMaterialColorController, pk))
			abAnimated[pkColor->GetType()] = true;
		bAlpha |= NiIsKindOf(NiAlphaController, pk);
	}
	for (int i = 0; i < 4; ++i)
	{
		SInput kInput;
		kInput.m_pkTarget = pkProperty;
		kInput.m_iMember = i;
		if (!abAnimated[i])
		{
			kInput.m_pfnEdit = [=](CFields& kFields) { kFields.Color(Tr(COLOR_NAMES[i]), GetColor(pkProperty, i), [=](const NiColor& k) { SetColor(pkProperty, i, k); }); };
			kInput.m_kAdd = std::string(Tr("Couleur animée : ")) + Tr(COLOR_NAMES[i]);
			kInput.m_pfnAdd = [=](CNifDocument&, std::string&)
			{
				NiMaterialColorController* pkNew = NiNew NiMaterialColorController;
				pkNew->SetType((NiMaterialColorController::Field)i);
				pkNew->SetTarget(pkProperty);
				StartLoop(pkNew, MakeColors(GetColor(pkProperty, i), NiColor(1.0f, 1.0f, 1.0f), 2.0f), 2.0f);
				pkNew->SetCycleType(NiTimeController::REVERSE);
				return true;
			};
		}
		AddInput(kNode, COLOR_TAGS[i], Tr(COLOR_NAMES[i]), COLOR, abAnimated[i] ? Tr("animé") : ColorText(GetColor(pkProperty, i)), kInput);
	}
	SInput kAlpha;
	kAlpha.m_pkTarget = pkProperty;
	if (!bAlpha)
	{
		kAlpha.m_pfnEdit = [=](CFields& kFields)
			{ kFields.Float(Tr("Opacité"), pkProperty->GetAlpha(), [=](float f) { pkProperty->SetAlpha(f); }, 0.005f, 0.0f, 1.0f); };
		kAlpha.m_kAdd = Tr("Opacité animée");
		kAlpha.m_pfnAdd = [=](CNifDocument&, std::string&)
		{
			NiAlphaController* pkNew = NiNew NiAlphaController;
			pkNew->SetTarget(pkProperty);
			StartLoop(pkNew, MakeFloats(pkProperty->GetAlpha(), 0.0f, 2.0f), 2.0f);
			pkNew->SetCycleType(NiTimeController::REVERSE);
			return true;
		};
	}
	AddInput(kNode, "alpha", Tr("Opacité"), OPACITY, bAlpha ? Tr("animé") : Number(pkProperty->GetAlpha()), kAlpha);
	SInput kShine;
	kShine.m_pfnEdit = [=](CFields& kFields)
		{ kFields.Float(Tr("Brillance"), pkProperty->GetShineness(), [=](float f) { pkProperty->SetShineness(f); }, 0.2f, 0.0f, 1000.0f); };
	AddInput(kNode, "shine", Tr("Brillance"), nullptr, Number(pkProperty->GetShineness()), kShine);
}

// The other properties: their main settings here, all of them in the panel.
void CMaterials::BuildSettings(NiProperty* pkProperty, SNode& kNode)
{
	const auto Bool = [&](const char* pcTag, const char* pcName, bool b, std::function<void(bool)> pfnSet)
	{
		SInput kInput;
		kInput.m_pfnEdit = [=](CFields& kFields) { kFields.Bool(pcName, b, pfnSet); };
		AddInput(kNode, pcTag, pcName, nullptr, b ? Tr("Oui") : Tr("Non"), kInput);
	};
	const auto Choice = [&]<size_t N>(const char* pcTag, const char* pcName, int iValue, const char* const (&apcNames)[N], std::function<void(int)> pfnSet)
	{
		const char* const* ppcNames = apcNames;
		SInput kInput;
		kInput.m_pfnEdit = [=](CFields& kFields) { kFields.Choice(pcName, iValue, *(const char* const (*)[N])ppcNames, pfnSet); };
		AddInput(kNode, pcTag, pcName, nullptr, iValue >= 0 && iValue < (int)N ? Tr(apcNames[iValue]) : "?", kInput);
	};
	if (auto* pk = NiDynamicCast(NiAlphaProperty, pkProperty))
	{
		Bool("blend", Tr("Mélange"), pk->GetAlphaBlending(), [=](bool b) { pk->SetAlphaBlending(b); });
		Choice("source", "Source", pk->GetSrcBlendMode(), ALPHA_MODES, [=](int i) { pk->SetSrcBlendMode((NiAlphaProperty::AlphaFunction)i); });
		Choice("destination", "Destination", pk->GetDestBlendMode(), ALPHA_MODES, [=](int i) { pk->SetDestBlendMode((NiAlphaProperty::AlphaFunction)i); });
		Bool("test", Tr("Test alpha"), pk->GetAlphaTesting(), [=](bool b) { pk->SetAlphaTesting(b); });
		SInput kLimit;
		kLimit.m_pfnEdit = [=](CFields& kFields) { kFields.Int(Tr("Seuil"), pk->GetTestRef(), [=](int i) { pk->SetTestRef((unsigned char)i); }, 0, 255); };
		AddInput(kNode, "limit", Tr("Seuil"), nullptr, std::to_string(pk->GetTestRef()), kLimit);
	}
	else if (auto* pk = NiDynamicCast(NiZBufferProperty, pkProperty))
	{
		Bool("test", "Test", pk->GetZBufferTest(), [=](bool b) { pk->SetZBufferTest(b); });
		Bool("write", Tr("Écriture"), pk->GetZBufferWrite(), [=](bool b) { pk->SetZBufferWrite(b); });
	}
	else if (auto* pk = NiDynamicCast(NiStencilProperty, pkProperty))
	{
		Choice("faces", Tr("Faces dessinées"), pk->GetDrawMode(), DRAW_MODES, [=](int i) { pk->SetDrawMode((NiStencilProperty::DrawMode)i); });
		Bool("stencil", "Stencil", pk->GetStencilOn(), [=](bool b) { pk->SetStencilOn(b); });
	}
	else if (auto* pk = NiDynamicCast(NiVertexColorProperty, pkProperty))
	{
		Choice("source", Tr("Utilisées pour"), pk->GetSourceMode(), VERTEX_SOURCES, [=](int i) { pk->SetSourceMode((NiVertexColorProperty::SourceVertexMode)i); });
		Choice("light", Tr("Éclairage"), pk->GetLightingMode(), LIGHTING_MODES, [=](int i) { pk->SetLightingMode((NiVertexColorProperty::LightingMode)i); });
	}
}

void CMaterials::BuildController(const CNifDocument& kDocument, NiTimeController* pkController, const std::string& kProperty)
{
	const int iBlock = kDocument.FindBlock(pkController);
	const bool bManaged = IsManaged(pkController);
	const SKeys kKeys(pkController);
	SNode kNode;
	kNode.m_kKey = "b" + std::to_string(iBlock);
	kNode.m_uiColor = ANIMATION_COLOR;
	const char* pcType = OTHER;
	std::string kTo = kProperty, kTag = "other";
	float fScale = 1.0f;
	NiFlipController* pkFlip = NiDynamicCast(NiFlipController, pkController);
	if (NiTextureTransformController* pk = NiDynamicCast(NiTextureTransformController, pkController))
	{
		kNode.m_kTitle = Tr(UV_NAMES[pk->GetAffectedMember()]);
		pcType = UV;
		kTo = kProperty + "-" + std::to_string(SUvAccess::Map(pk));
		kTag = UV_TAGS[pk->GetAffectedMember()];
		if (pk->GetAffectedMember() == NiTextureTransformController::TT_ROTATE)
			fScale = DEGREES;
	}
	else if (pkFlip)
	{
		kNode.m_kTitle = Tr("Images qui se suivent");
		pcType = IMAGE;
		kTo = kProperty + "-" + std::to_string(SFlipAccess::Map(pkFlip));
		kTag = "file";
	}
	else if (NiMaterialColorController* pk = NiDynamicCast(NiMaterialColorController, pkController))
	{
		kNode.m_kTitle = std::string(Tr("Couleur animée : ")) + Tr(COLOR_NAMES[pk->GetType()]);
		kNode.m_iColumn = 1;
		pcType = COLOR;
		kTag = COLOR_TAGS[pk->GetType()];
	}
	else if (NiIsKindOf(NiAlphaController, pkController))
	{
		kNode.m_kTitle = Tr("Opacité animée");
		kNode.m_iColumn = 1;
		pcType = OPACITY;
		kTag = "alpha";
	}
	else
	{
		kNode.m_kTitle = pkController->GetRTTI()->GetName();
		kNode.m_iColumn = 1;
	}

	if (pkFlip)
	{
		SInput kImages;
		kImages.m_pfnEdit = [=](CFields& kFields)
		{
			const unsigned int uiCount = pkFlip->GetTextureArraySize();
			for (unsigned int ui = 0; ui < uiCount; ++ui)
				if (NiSourceTexture* pkImage = NiDynamicCast(NiSourceTexture, pkFlip->GetTextureAt(ui)))
				{
					ImGui::PushID((int)ui);
					// A new one: Gamebryo makes one of the equal images when it reads a file.
					EditFile(kFields, std::to_string(ui + 1).c_str(), pkImage, [=](const std::string& k)
						{ NiTexture::FormatPrefs kPrefs = pkImage->GetFormatPreferences(); pkFlip->AttachTexture(NiSourceTexture::Create(k.c_str(), kPrefs), ui); });
					ImGui::PopID();
				}
			if (bManaged)
				return;
			// The curve goes from an image to the next: its last key follows their number.
			const auto SetCount = [=](unsigned int uiNew)
			{
				const SKeys k(pkFlip);
				if (k.m_pkFloatKeys && k.m_uiCount == 2)
					k.m_pkFloatKeys->GetKeyAt(1, k.m_ucSize)->SetValue(k.GetFloat(1) + (float)uiNew - (float)uiCount);
			};
			const bool bAdd = ImGui::Button(Tr("Ajouter une image"));
			kFields.Done(bAdd, Tr("Ajouter une image"), 0, [=](int)
			{
				NiSourceTexture* pkLast = NiDynamicCast(NiSourceTexture, pkFlip->GetTextureAt(uiCount - 1));
				pkFlip->AttachTexture(NiSourceTexture::Create(pkLast ? pkLast->GetFilename() : NiFixedString("texture.dds")), uiCount);
				SetCount(uiCount + 1);
			});
			ImGui::SameLine();
			ImGui::BeginDisabled(uiCount < 2);
			const bool bLess = ImGui::Button(Tr("Retirer la dernière"));
			kFields.Done(bLess, Tr("Retirer une image"), 0, [=](int)
			{
				pkFlip->DetachTexture(uiCount - 1);
				SetCount(uiCount - 1);
			});
			ImGui::EndDisabled();
		};
		AddInput(kNode, "images", "Images", nullptr, std::to_string(pkFlip->GetTextureArraySize()), kImages);
	}
	if (bManaged)
		AddInput(kNode, "managed", Tr("Jouée par"), nullptr, Tr("une séquence"), {});
	else
	{
		SInput kLength;
		kLength.m_pfnEdit = [=](CFields& kFields)
			{ kFields.Float(Tr("Durée (s)"), pkController->GetEndKeyTime() - pkController->GetBeginKeyTime(), [=](float f) { SetLength(pkController, f); }, 0.02f, 0.01f, 10000.0f); };
		AddInput(kNode, "length", Tr("Durée (s)"), nullptr, Number(pkController->GetEndKeyTime() - pkController->GetBeginKeyTime()), kLength);
		SInput kSpeed;
		kSpeed.m_pfnEdit = [=](CFields& kFields)
			{ kFields.Float(Tr("Vitesse"), pkController->GetFrequency(), [=](float f) { pkController->SetFrequency(f); }, 0.01f, 0.001f, 1000.0f); };
		AddInput(kNode, "speed", Tr("Vitesse"), nullptr, Number(pkController->GetFrequency()), kSpeed);
		SInput kCycle;
		kCycle.m_pfnEdit = [=](CFields& kFields)
			{ kFields.Choice(Tr("Répétition"), pkController->GetCycleType(), CYCLE_MODES, [=](int i) { pkController->SetCycleType((NiTimeController::CycleType)i); }); };
		AddInput(kNode, "cycle", Tr("Répétition"), nullptr, Tr(CYCLE_MODES[pkController->GetCycleType()]), kCycle);
		if (kKeys.m_uiCount)
		{
			if (!pkFlip)
				for (int i = 0; i < 2; ++i)
				{
					const unsigned int ui = i ? kKeys.m_uiCount - 1 : 0;
					const char* const pcName = i ? Tr("À") : Tr("De");
					SInput kEnd;
					kEnd.m_pfnEdit = [=](CFields& kFields) { EditKey(kFields, pkController, ui, pcName, fScale); };
					AddInput(kNode, i ? "to" : "from", pcName, nullptr, kKeys.m_pkFloats ? Number(kKeys.GetFloat(ui) * fScale) : ColorText(kKeys.GetColor(ui)), kEnd);
				}
			SInput kCurve;
			kCurve.m_pfnEdit = [=](CFields& kFields) { EditKeys(kFields, pkController, fScale); };
			AddInput(kNode, "keys", Tr("Courbe"), nullptr, std::to_string(kKeys.m_uiCount) + Tr(" clés"), kCurve);
		}
	}
	SNodeLine kOut;
	kOut.m_kName = Tr("Valeur");
	kOut.m_kTag = "out";
	kOut.m_kType = pcType;
	kOut.m_bOutput = true;
	kNode.m_kLines.push_back(kOut);

	SOutput& kOutput = m_kOutputs[kNode.m_kKey];
	kOutput.m_pkController = pkController;
	kOutput.m_iBlock = iBlock;
	kOutput.m_kRemove = Tr("Retirer « ") + kNode.m_kTitle + Tr(" »");
	if (bManaged)
		kOutput.m_kKept = Tr(MANAGED);
	kOutput.m_pfnRemove = [=](CNifDocument&, std::string&)
	{
		pkController->GetTarget()->RemoveController(pkController);
		return true;
	};
	Link(kNode.m_kKey, "out", kTo, kTag);
	m_kShown.insert(iBlock);
	m_kNodes.push_back(std::move(kNode));
}

void CMaterials::Build(const CNifDocument& kDocument)
{
	m_kNodes.clear();
	m_kLinks.clear();
	m_kInputs.clear();
	m_kOutputs.clear();
	m_kShown.clear();
	const std::vector<SNifBlock>& kBlocks = kDocument.GetBlocks();
	if (m_iObject < 0 || m_iObject >= (int)kBlocks.size())
		return;
	NiAVObject* pkObject = NiDynamicCast(NiAVObject, kBlocks[m_iObject].m_pkObject);
	if (!pkObject)
		return;
	m_kShown.insert(m_iObject);
	SNode kObject;
	kObject.m_kKey = "b" + std::to_string(m_iObject);
	kObject.m_kTitle = kBlocks[m_iObject].m_kType + "  " + kBlocks[m_iObject].m_kName;
	kObject.m_uiColor = IM_COL32(165, 62, 58, 255);
	kObject.m_iColumn = 3;
	m_kOutputs[kObject.m_kKey].m_iBlock = m_iObject;
	if (NiRenderObject* pkDrawn = NiDynamicCast(NiRenderObject, pkObject))
	{
		SInput kShader;
		kShader.m_pfnEdit = [=](CFields& kFields) { DrawShaders(kFields, pkDrawn); };
		AddInput(kObject, "shader", "Shader", nullptr, ShaderOf(pkDrawn), kShader);
	}
	for (const SKind& kKind : KINDS)
	{
		// The nearest one is used, on the object or on a node above.
		NiProperty* pkFound = nullptr;
		NiAVObject* pkHolder = pkObject;
		for (; pkHolder && !pkFound; pkHolder = pkFound ? pkHolder : pkHolder->GetParent())
		{
			NiPropertyList& kList = pkHolder->GetPropertyList();
			for (NiTListIterator kPos = kList.GetHeadPos(); kPos && !pkFound;)
			{
				NiProperty* pkProperty = kList.GetNext(kPos);
				for (const NiRTTI* pkType = pkProperty ? pkProperty->GetRTTI() : nullptr; pkType && !pkFound; pkType = pkType->GetBaseRTTI())
					if (strcmp(pkType->GetName(), kKind.m_pcClass) == 0)
						pkFound = pkProperty;
			}
			if (pkFound)
				break;
		}
		if (!pkFound && !kKind.m_bAlways)
			continue;
		SInput kInput;
		if (!pkFound)
		{
			std::string kReason;
			if (NifRules::Check(pkObject, SLOT_PROPERTY, kKind.m_pcClass, kReason) != VERDICT_REFUSED)
			{
				kInput.m_kAdd = Tr(kKind.m_pcName);
				kInput.m_pfnAdd = [pkObject, pcClass = kKind.m_pcClass](CNifDocument&, std::string& kError) { return AddTo(pkObject, pcClass, kError); };
			}
		}
		AddInput(kObject, kKind.m_pcClass, Tr(kKind.m_pcName), kKind.m_pcClass, "", kInput);
		if (!pkFound)
			continue;

		const int iBlock = kDocument.FindBlock(pkFound);
		SNode kNode;
		kNode.m_kKey = "b" + std::to_string(iBlock);
		kNode.m_kTitle = Tr(kKind.m_pcName);
		if (pkHolder != pkObject)
			kNode.m_kTitle += Tr("  (de ") + (pkHolder->GetName().Exists() ? Text(pkHolder->GetName()) : std::string(Tr("un node au-dessus"))) + ")";
		int iUsers = 0;
		for (const SNifBlock& kBlock : kBlocks)
			if (NiIsKindOf(NiAVObject, kBlock.m_pkObject))
				iUsers += (int)std::count(kBlock.m_kLinks.begin(), kBlock.m_kLinks.end(), (unsigned int)iBlock);
		if (iUsers > 1)
			kNode.m_kTitle += Tr("  (partagé par ") + std::to_string(iUsers) + ")";
		kNode.m_uiColor = kKind.m_uiColor;
		kNode.m_iColumn = 2;
		if (NiTexturingProperty* pk = NiDynamicCast(NiTexturingProperty, pkFound))
			BuildTextures(kDocument, pk, kNode);
		else if (NiMaterialProperty* pk = NiDynamicCast(NiMaterialProperty, pkFound))
			BuildMaterial(pk, kNode);
		else
			BuildSettings(pkFound, kNode);
		bool bOther = false;
		for (NiTimeController* pk = pkFound->GetControllers(); pk; pk = pk->GetNext())
		{
			BuildController(kDocument, pk, kNode.m_kKey);
			bOther |= m_kLinks.back().m_kToTag == "other";
		}
		if (bOther)
			AddInput(kNode, "other", Tr("Autres animations"), OTHER, "", {});
		SNodeLine kOut;
		kOut.m_kName = Tr(kKind.m_pcName);
		kOut.m_kTag = "out";
		kOut.m_kType = kKind.m_pcClass;
		kOut.m_bOutput = true;
		kNode.m_kLines.push_back(kOut);
		SOutput& kOutput = m_kOutputs[kNode.m_kKey];
		kOutput.m_iBlock = iBlock;
		kOutput.m_kRemove = std::string(Tr("Retirer ")) + kKind.m_pcClass;
		if (pkHolder != pkObject)
			kOutput.m_kKept = Tr("Cette propriété vient d'un node au-dessus : sélectionne ce node pour la retirer");
		else
			for (NiTimeController* pk = pkFound->GetControllers(); pk; pk = pk->GetNext())
				if (IsManaged(pk))
					kOutput.m_kKept = Tr(MANAGED);
		kOutput.m_pfnRemove = [pkObject, pkFound](CNifDocument& kDocument, std::string& kError) { return NifRules::Remove(kDocument, pkObject, pkFound, kError); };
		Link(kNode.m_kKey, "out", kObject.m_kKey, kKind.m_pcClass);
		m_kShown.insert(iBlock);
		m_kNodes.push_back(std::move(kNode));
	}
	m_kNodes.push_back(std::move(kObject));
}

std::string CMaterials::Connect(const SNodePoint& kFrom, const SNodePoint& kTo, bool bApply)
{
	const auto kOutput = m_kOutputs.find(kFrom.m_kNode);
	const auto kInput = m_kInputs.find({kTo.m_kNode, kTo.m_kTag});
	if (kOutput == m_kOutputs.end() || kInput == m_kInputs.end())
		return Tr("Ce lien ne peut pas changer");
	for (const SNodeLink& kLink : m_kLinks)
		if (kLink.m_kTo == kTo.m_kNode && kLink.m_kToTag == kTo.m_kTag)
			return kLink.m_kFrom == kFrom.m_kNode ? Tr("Déjà relié") : Tr("Cette entrée est déjà prise : retire d'abord son node");
	const SInput& kPlace = kInput->second;
	NiTimeController* pkController = kOutput->second.m_pkController;
	if (pkController)
	{
		if (IsManaged(pkController))
			return Tr(MANAGED);
		if (pkController->GetTarget() != kPlace.m_pkTarget)
			return Tr("Une animation reste dans sa propriété");
		if (NiTextureTransformController* pk = NiDynamicCast(NiTextureTransformController, pkController))
		{
			if (bApply)
			{
				pk->SetAffectedMember((NiTextureTransformController::TransformMember)kPlace.m_iMember);
				pk->SetMap(MapAt((NiTexturingProperty*)kPlace.m_pkTarget, kPlace.m_iMap));
			}
			return {};
		}
		if (NiFlipController* pk = NiDynamicCast(NiFlipController, pkController))
		{
			if (bApply)
				pk->SetAffectedMap(MapAt((NiTexturingProperty*)kPlace.m_pkTarget, kPlace.m_iMap));
			return {};
		}
		if (NiMaterialColorController* pk = NiDynamicCast(NiMaterialColorController, pkController))
		{
			if (bApply)
				pk->SetType((NiMaterialColorController::Field)kPlace.m_iMember);
			return {};
		}
		return Tr("Ce lien ne peut pas changer");
	}
	const int iOld = kOutput->second.m_iMap, iNew = kPlace.m_iMap;
	if (iOld < 0)
		return Tr("Ce lien ne peut pas changer");
	if (!IsPlainMap(iOld) || !IsPlainMap(iNew))
		return Tr("Les textures de relief, de parallaxe, de shader et les décalques restent à leur place");
	if (!kOutput->second.m_kKept.empty())
		return kOutput->second.m_kKept;
	if (bApply)
	{
		NiTexturingProperty* pkProperty = (NiTexturingProperty*)kPlace.m_pkTarget;
		const std::vector<NiTimeControllerPtr> kControllers = ControllersOf(pkProperty, iOld);
		NiTexturingProperty::Map* pkMap = pkProperty->GetMaps().GetAt(iOld);
		pkProperty->SetMap(iOld, nullptr);
		pkProperty->SetMap(iNew, pkMap);
		for (const NiTimeControllerPtr& spController : kControllers)
		{
			if (NiTextureTransformController* pk = NiDynamicCast(NiTextureTransformController, spController))
				pk->SetMap(pkMap);
			else if (NiFlipController* pk = NiDynamicCast(NiFlipController, spController))
				pk->SetAffectedMap(pkMap);
		}
	}
	return {};
}

void CMaterials::Popups(const SNodeEvents& kEvents, std::optional<SMaterialChange>& kChange)
{
	if (kEvents.m_kClicked)
	{
		m_kPopup = {kEvents.m_kClicked->m_kNode, kEvents.m_kClicked->m_kTag};
		ImGui::OpenPopup("champ");
	}
	else if (kEvents.m_kDropped && !kEvents.m_kDropped->m_bOutput)
	{
		// A link let go in the empty makes what can go there.
		const auto kInput = m_kInputs.find({kEvents.m_kDropped->m_kNode, kEvents.m_kDropped->m_kTag});
		if (kInput != m_kInputs.end() && kInput->second.m_pfnAdd)
			kChange = SMaterialChange{Tr("Ajouter : ") + kInput->second.m_kAdd, {}, kInput->second.m_pfnAdd};
		else
			Messages::Notify(LEVEL_INFO, Tr("Rien à ajouter ici"));
	}
	else if (kEvents.m_bMenu)
		ImGui::OpenPopup("ajouter");
	ImGui::SetNextWindowSize(ImVec2(ImGui::GetFontSize() * 24.0f, 0.0f));
	if (ImGui::BeginPopup("champ"))
	{
		const auto kInput = m_kInputs.find(m_kPopup);
		if (kInput == m_kInputs.end() || !kInput->second.m_pfnEdit)
			ImGui::CloseCurrentPopup();
		else
		{
			std::optional<SPropertyChange> kEdit;
			// The same place keeps the same step for Undo, though the node is built again at each change.
			CFields kFields(kEdit, &m_kPopup);
			ImGui::PushItemWidth(ImGui::GetContentRegionAvail().x * 0.6f);
			kInput->second.m_pfnEdit(kFields);
			ImGui::PopItemWidth();
			if (kEdit)
				kChange = SMaterialChange{kEdit->m_kLabel, kEdit->m_kMerge, [pfnApply = kEdit->m_pfnApply](CNifDocument&, std::string&) { pfnApply(); return true; }};
		}
		ImGui::EndPopup();
	}
	if (ImGui::BeginPopup("ajouter"))
	{
		ImGui::TextDisabled(Tr("Ajouter"));
		bool bAny = false;
		for (const SNode& kNode : m_kNodes)
			for (const SNodeLine& kLine : kNode.m_kLines)
			{
				const auto kInput = m_kInputs.find({kNode.m_kKey, kLine.m_kTag});
				if (kLine.m_bOutput || kInput == m_kInputs.end() || !kInput->second.m_pfnAdd)
					continue;
				bAny = true;
				if (ImGui::MenuItem(kInput->second.m_kAdd.c_str()))
					kChange = SMaterialChange{Tr("Ajouter : ") + kInput->second.m_kAdd, {}, kInput->second.m_pfnAdd};
			}
		if (!bAny)
			ImGui::TextUnformatted(Tr("Tout y est déjà"));
		ImGui::EndPopup();
	}
}

void CMaterials::DrawCopy(HWND hWnd, const CNifDocument& kDocument, std::optional<SMaterialChange>& kChange)
{
	const auto Copy = [&](CBytes& kClip, std::string& kError)
	{
		int iLeft = 0;
		if (!CopyMaterial(kDocument, m_iObject, kClip, iLeft, kError))
			return false;
		if (iLeft)
			Messages::Notify(LEVEL_WARNING, std::to_string(iLeft) + Tr(" animation(s) jouée(s) par une séquence du fichier n'ont pas été copiées"));
		return true;
	};
	const auto Paste = [&](const std::string& kLabel, const CBytes& kClip)
	{
		// The copies live as long as the change.
		kChange = SMaterialChange{kLabel, {}, [kClip, pkObject = m_pkObject, spKeep = std::make_shared<std::vector<CNifDocument>>()](CNifDocument&, std::string& kError)
		{
			SPasted kPasted;
			if (!PasteMaterial(MaterialTargets(pkObject), kClip, *spKeep, kPasted, kError))
				return false;
			Messages::Notify(LEVEL_SUCCESS, Tr("Matériau mis sur ") + std::to_string(kPasted.m_iObjects) + Tr(" objet(s)"));
			if (kPasted.m_iNoCoordinates)
				Messages::Notify(LEVEL_WARNING, std::to_string(kPasted.m_iNoCoordinates) + Tr(" objet(s) n'ont pas toutes les coordonnées UV que ses textures demandent"));
			if (kPasted.m_iManaged)
				Messages::Notify(LEVEL_WARNING, std::to_string(kPasted.m_iManaged) + Tr(" animation(s) d'une séquence du fichier ne trouveront plus ce qu'elles animaient"));
			return true;
		}};
	};
	std::string kError;
	if (ImGui::Button(Tr("Copier")))
	{
		SNifCopy kCopy;
		if (Copy(kCopy.m_kFile, kError) && PutInClipboard(hWnd, kCopy, CLIP_MATERIAL))
			Messages::Notify(LEVEL_INFO, Tr("Matériau copié"));
		else if (kError.empty())
			kError = Tr("Le presse-papiers est occupé par un autre programme");
	}
	ImGui::SetItemTooltip("%s", Tr("Copie tout le matériau : textures, effets, transparence et shader"));
	ImGui::SameLine();
	ImGui::BeginDisabled(!IsInClipboard(CLIP_MATERIAL));
	if (SNifCopy kCopy; ImGui::Button(Tr("Coller")) && GetFromClipboard(hWnd, kCopy, CLIP_MATERIAL))
		Paste(Tr("Coller le matériau"), kCopy.m_kFile);
	ImGui::EndDisabled();
	ImGui::SetItemTooltip("%s", Tr("Remplace tout le matériau de cet objet. Sur un node : celui de tous les maillages dessous"));
	ImGui::SameLine();
	if (ImGui::Button(Tr("Mes matériaux")))
		ImGui::OpenPopup("etagere");
	if (ImGui::BeginPopup("etagere"))
	{
		ImGui::SetNextItemWidth(ImGui::GetFontSize() * 13.0f);
		bool bKeep = ImGui::InputTextWithHint("##nom", Tr("Nom du matériau"), &m_kShelfName, ImGuiInputTextFlags_EnterReturnsTrue);
		ImGui::SameLine();
		bKeep |= ImGui::Button(Tr("Garder celui-ci"));
		if (CBytes kClip; bKeep && Copy(kClip, kError) && MaterialShelf::Keep(m_kShelfName, kClip, kError))
		{
			Messages::Notify(LEVEL_SUCCESS, m_kShelfName + Tr(" gardé"));
			m_kShelfName.clear();
		}
		ImGui::Separator();
		ImGui::TextDisabled("%s", MaterialShelf::GetNames().empty() ? Tr("Aucun matériau gardé") : Tr("Clique un matériau pour le mettre sur cet objet."));
		std::string kRemoved;
		for (const std::string& kName : MaterialShelf::GetNames())
		{
			ImGui::PushID(kName.c_str());
			if (ImGui::Button("x"))
				kRemoved = kName;
			ImGui::SetItemTooltip("%s", Tr("Le met dans la corbeille de Windows"));
			ImGui::SameLine();
			CBytes kClip;
			const bool bChosen = ImGui::Selectable(kName.c_str());
			ImGui::PopID();
			if (!bChosen)
				continue;
			if (MaterialShelf::Load(kName, kClip, kError))
				Paste(Tr("Matériau : ") + kName, kClip);
			break;		// the list may have been read again
		}
		if (!kRemoved.empty() && !MaterialShelf::Remove(hWnd, kRemoved))
			kError = Tr("Le fichier n'a pas pu être retiré.");
		ImGui::EndPopup();
	}
	if (!kError.empty())
		Messages::Notify(LEVEL_WARNING, kError);
}

std::optional<SMaterialChange> CMaterials::Draw(HWND hWnd, const CNifDocument& kDocument, int& iSelected)
{
	std::optional<SMaterialChange> kChange;
	// The large one is another window for ImGui, which keeps the place of the first.
	int iFlags = 0;
	if (m_bLarge)
	{
		ImGui::SetNextWindowPos(ImVec2(m_afLarge[0], m_afLarge[1]));
		ImGui::SetNextWindowSize(ImVec2(m_afLarge[2], m_afLarge[3]));
		iFlags = ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoCollapse;
	}
	if (m_bToFront)
		ImGui::SetNextWindowFocus();
	m_bToFront = false;
	if (!ImGui::Begin(m_bLarge ? (std::string(Tr("Matériau")) + "###grand").c_str() : Title("Matériau").c_str(), nullptr, iFlags) || !kDocument.IsOpen())
	{
		m_bFocused = false;
		ImGui::End();
		return kChange;
	}
	m_bFocused = ImGui::IsWindowFocused(ImGuiFocusedFlags_ChildWindows);
	const bool bChanged = m_uiRevision != kDocument.GetRevision() || m_iLanguage != Language();
	m_iLanguage = Language();
	const int iBefore = m_iObject;
	bool bOther = false;
	if (bChanged && m_iObject >= 0)
	{
		// The same object, unless it is gone.
		if (const int iBlock = kDocument.FindBlock(m_pkObject); iBlock >= 0)
			m_iObject = iBlock;
		else if (m_iObject >= (int)kDocument.GetBlocks().size() || !NiDynamicCast(NiAVObject, kDocument.GetBlocks()[m_iObject].m_pkObject))
			m_iObject = -1;
		m_pkObject = m_iObject < 0 ? nullptr : NiDynamicCast(NiAVObject, kDocument.GetBlocks()[m_iObject].m_pkObject);
	}
	if (bChanged)
		Build(kDocument);		// for the numbers of the blocks shown
	const void* pkSelected = iSelected >= 0 && iSelected < (int)kDocument.GetBlocks().size() ? kDocument.GetBlocks()[iSelected].m_pkObject : nullptr;
	if (m_iObject < 0 || (pkSelected != m_pkLastSelected && !m_kShown.count(iSelected)))
	{
		FindObject(kDocument, iSelected);
		bOther = m_iObject != iBefore;
	}
	m_pkLastSelected = pkSelected;
	if (bChanged || bOther)
	{
		m_uiRevision = kDocument.GetRevision();
		Build(kDocument);
		const std::vector<SNodeType> kTypes = []
		{
			std::vector<SNodeType> kTypes = {{MAP, "Texture", IM_COL32(70, 150, 255, 255)}, {IMAGE, "Image", IM_COL32(245, 110, 200, 255)},
				{UV, Tr("Mouvement des UV"), IM_COL32(150, 235, 80, 255)}, {COLOR, Tr("Couleur"), IM_COL32(250, 200, 50, 255)},
				{OPACITY, Tr("Opacité"), IM_COL32(40, 205, 190, 255)}, {OTHER, Tr("Autre animation"), IM_COL32(160, 165, 175, 255)}};
			for (const SKind& kKind : KINDS)
			{
				// Lighter than the title.
				const ImVec4 k = ImGui::ColorConvertU32ToFloat4(kKind.m_uiColor);
				kTypes.push_back({kKind.m_pcClass, Tr(kKind.m_pcName), ImGui::ColorConvertFloat4ToU32(ImVec4((std::min)(k.x * 1.4f, 1.0f), (std::min)(k.y * 1.4f, 1.0f),
					(std::min)(k.z * 1.4f, 1.0f), 1.0f))});
			}
			return kTypes;
		}();
		m_kGraph.SetTypes(kTypes);
		m_kGraph.SetTranslate([](const std::string& kText) { return std::string(Tr(kText.c_str())); });
		m_kGraph.Set(m_kNodes, m_kLinks, bOther);
	}
	if (m_kNodes.empty())
	{
		ImGui::TextDisabled(Tr("Choisis un maillage ou un node pour voir son matériau."));
		ImGui::End();
		return kChange;
	}
	if (ImGui::Button(m_bLarge ? Tr("Réduire") : Tr("Agrandir")))
	{
		m_bLarge = !m_bLarge;
		m_bToFront = true;
		if (m_bLarge)
		{
			const ImVec2 kAt = ImGui::GetWindowPos(), kSize = ImGui::GetWindowSize(), kTop = ImGui::GetMainViewport()->WorkPos;
			m_afLarge[0] = kAt.x;
			m_afLarge[1] = kTop.y;
			m_afLarge[2] = kSize.x;
			m_afLarge[3] = kAt.y + kSize.y - kTop.y;
		}
	}
	ImGui::SameLine();
	DrawCopy(hWnd, kDocument, kChange);
	ImGui::SameLine();
	if (ImGui::Button(Tr("Ranger")))
		m_kGraph.Arrange();
	ImGui::SameLine();
	ImGui::Button(Tr("Couleurs"));
	if (ImGui::BeginItemTooltip())
	{
		m_kGraph.DrawLegend();
		ImGui::EndTooltip();
	}
	ImGui::SameLine();
	ImGui::TextDisabled(Tr("Clic : modifier.  Tire un point dans le vide ou clic droit : ajouter.  Suppr ou Alt+clic sur un lien : retirer.  Molette : zoom."));

	const SNodeEvents kEvents = m_kGraph.Draw([this](const SNodePoint& kFrom, const SNodePoint& kTo) { return Connect(kFrom, kTo, false); },
		[&](const SNodeEvents& k) { Popups(k, kChange); });
	if (kEvents.m_kLinked)
		kChange = SMaterialChange{Tr("Relier"), {}, [this, kEnds = *kEvents.m_kLinked](CNifDocument&, std::string& kError)
		{
			kError = Connect(kEnds.first, kEnds.second, true);
			return kError.empty();
		}};
	// A node is there for its link: without it, it goes away too.
	const std::string kRemoved = kEvents.m_kUnlinked ? kEvents.m_kUnlinked->m_kFrom : kEvents.m_kRemoved;
	if (!kRemoved.empty())
		if (const auto kOutput = m_kOutputs.find(kRemoved); kOutput != m_kOutputs.end() && kOutput->second.m_pfnRemove)
		{
			if (!kOutput->second.m_kKept.empty())
				Messages::Notify(LEVEL_WARNING, kOutput->second.m_kKept);
			else
				kChange = SMaterialChange{kOutput->second.m_kRemove, {}, kOutput->second.m_pfnRemove};
		}
	// The panel and the tree follow the node chosen.
	if (m_kGraph.GetSelected() != m_kLastNode)
	{
		m_kLastNode = m_kGraph.GetSelected();
		if (const auto kOutput = m_kOutputs.find(m_kLastNode); kOutput != m_kOutputs.end() && kOutput->second.m_iBlock >= 0)
			iSelected = kOutput->second.m_iBlock;
	}
	ImGui::End();
	return kChange;
}

int CMaterials::Test(CNifDocument& kDocument, const std::function<void(const std::string&)>& pfnFail)
{
	const CBytes kFirst = kDocument.GetBytes();
	int iDone = 0;
	const auto Seen = [&]
	{
		Build(kDocument);
		std::string kText;
		for (const SNode& kNode : m_kNodes)
		{
			// Without the numbers of the blocks: equal textures become one when a file is read.
			kText += "\n[" + kNode.m_kTitle;
			for (const SNodeLine& kLine : kNode.m_kLines)
				kText += "\n" + kLine.m_kName + "=" + kLine.m_kValue;
		}
		for (const SNodeLink& kLink : m_kLinks)
			kText += "\n>" + kLink.m_kToTag;
		return kText;
	};
	const auto Do = [&](const std::string& kLabel, const std::function<bool(CNifDocument&, std::string&)>& pfnApply)
	{
		std::string kError;
		const std::string kBefore = Seen();
		if (!kDocument.Change(kLabel, [&](std::string& kWhy) { return pfnApply(kDocument, kWhy); }, kError))
		{
			pfnFail("material: " + kLabel + ": " + kError);
			return false;
		}
		++iDone;
		// The object may have another number now; the redo gives it the same again.
		m_iObject = kDocument.FindBlock(m_pkObject);
		const std::string kAfter = Seen();
		if (kAfter == kBefore)
			pfnFail("material: " + kLabel + ": nothing changed");
		const int iObject = m_iObject;
		if (!kDocument.Undo() || !kDocument.Redo())
			pfnFail("material: " + kLabel + ": undo");
		m_iObject = iObject;
		m_pkObject = iObject < 0 ? nullptr : NiDynamicCast(NiAVObject, kDocument.GetBlocks()[iObject].m_pkObject);
		if (const std::string kBack = m_pkObject ? Seen() : std::string(); kBack != kAfter)
		{
			size_t uiAt = 0;
			while (uiAt < kBack.size() && uiAt < kAfter.size() && kBack[uiAt] == kAfter[uiAt])
				++uiAt;
			uiAt = uiAt > 40 ? uiAt - 40 : 0;
			pfnFail("material: " + kLabel + ": read back differently, " + (uiAt < kBack.size() ? kBack.substr(uiAt, 80) : "") + " | " +
				(uiAt < kAfter.size() ? kAfter.substr(uiAt, 80) : ""));
		}
		return m_pkObject != nullptr;
	};
	int iObjects = 0;		// some have hundreds
	for (int iBlock = 0; iBlock < (int)kDocument.GetBlocks().size() && iObjects < 4; ++iBlock)
	{
		m_pkObject = NiDynamicCast(NiRenderObject, kDocument.GetBlocks()[iBlock].m_pkObject);
		if (!m_pkObject)
			continue;
		++iObjects;
		m_iObject = iBlock;
		Build(kDocument);
		// A shader that only the game has keeps its name.
		const auto Drawn = [&] { return (NiRenderObject*)m_pkObject; };
		const std::string kShader = ShaderOf(Drawn());
		if (Do("shader", [&](CNifDocument&, std::string&) { UseShader(Drawn(), "OnlyInTheGame"); return true; }))
		{
			if (ShaderOf(Drawn()) != "OnlyInTheGame")
				pfnFail("material: shader: " + ShaderOf(Drawn()));
			if (Do("remove shader", [&](CNifDocument&, std::string&) { RemoveShader(Drawn(), Drawn()->GetMaterialCount() - 1); return true; }) &&
				ShaderOf(Drawn()) != kShader)
				pfnFail("material: shader back: " + ShaderOf(Drawn()) + " for " + kShader);
		}
		if (!m_pkObject)
			break;
		// All that can be added, the animations of the added textures included.
		for (int iStep = 0; iStep < 200; ++iStep)
		{
			std::string kLabel;
			std::function<bool(CNifDocument&, std::string&)> pfnAdd;
			for (const auto& [kPlace, kInput] : m_kInputs)
				if (!pfnAdd && kInput.m_pfnAdd)
				{
					kLabel = "add " + kInput.m_kAdd;
					pfnAdd = kInput.m_pfnAdd;
				}
			if (!pfnAdd || !Do(kLabel, pfnAdd))
				break;
		}
		// The whole material goes away, comes back by a copy, and goes to all the meshes.
		CBytes kClip, kAgain;
		std::string kWhy;
		int iLeft = 0;
		SPasted kPasted;
		std::vector<CNifDocument> kKeep;
		const auto Paste = [&](const std::vector<NiAVObject*>& kTargets)
		{ return [&, kTargets](CNifDocument&, std::string& kError) { return PasteMaterial(kTargets, kClip, kKeep, kPasted, kError); }; };
		if (!CopyMaterial(kDocument, m_iObject, kClip, iLeft, kWhy))
			pfnFail("material: copy: " + kWhy);
		else if (!iLeft)
		{
			const CBytes kBefore = kDocument.GetBytes();
			if (Do("clear", [&](CNifDocument&, std::string&) { m_pkObject->DetachAllProperties(); return true; }) && Do("paste", Paste({m_pkObject})) &&
				(!CopyMaterial(kDocument, m_iObject, kAgain, iLeft, kWhy) || *kAgain != *kClip))
				pfnFail("material: copy: the copy of the copy is different, " + std::to_string(kClip->size()) + " " + std::to_string(kAgain ? kAgain->size() : 0) + kWhy);
			if (NiAVObject* pkRoot = NiDynamicCast(NiAVObject, kDocument.GetRoots()[0]); pkRoot &&
				!kDocument.Change("paste all", [&](std::string& kError) { return Paste(MaterialTargets(pkRoot))(kDocument, kError); }, kWhy))
				pfnFail("material: paste all: " + kWhy);
			while (kDocument.GetBytes() != kBefore && kDocument.Undo())
				;
			m_pkObject = NiDynamicCast(NiRenderObject, kDocument.GetBlocks()[iBlock].m_pkObject);
			if (!m_pkObject)
				break;
			m_iObject = iBlock;
			Build(kDocument);
		}
		// Every other node goes away, then the ones left move to the places made free.
		for (int iPass = 0; iPass < 2; ++iPass)
		{
			for (int iStep = 0; iStep < 200; ++iStep)
			{
				std::string kLabel;
				std::function<bool(CNifDocument&, std::string&)> pfnRemove;
				int i = 0;
				for (const auto& [kNode, kOutput] : m_kOutputs)
					if (!pfnRemove && kOutput.m_pfnRemove && kOutput.m_kKept.empty() && (iPass || kOutput.m_pkController) && i++ >= (iPass ? 0 : 8))
					{
						kLabel = kOutput.m_kRemove;
						pfnRemove = kOutput.m_pfnRemove;
					}
				if (!pfnRemove || !Do(kLabel, pfnRemove))
					break;
			}
			for (int iStep = 0; iStep < 12 && !iPass; ++iStep)
			{
				std::optional<std::pair<SNodePoint, SNodePoint>> kEnds;
				int iSkip = iStep;
				for (const SNode& kFrom : m_kNodes)
					for (const SNode& kTo : m_kNodes)
						for (const SNodeLine& kLine : kTo.m_kLines)
							if (!kEnds && &kFrom != &kTo && !kLine.m_bOutput && kLine.m_bPoint && !kFrom.m_kLines.empty() && kFrom.m_kLines.back().m_bOutput &&
								kFrom.m_kLines.back().m_kType == kLine.m_kType)
							{
								const SNodePoint kA{kFrom.m_kKey, "out", true}, kB{kTo.m_kKey, kLine.m_kTag, false};
								if (Connect(kA, kB, false).empty() && iSkip-- == 0)
									kEnds = {kA, kB};
							}
				if (!kEnds || !Do("link " + kEnds->first.m_kNode + " to " + kEnds->second.m_kTag, [&](CNifDocument&, std::string& kError)
					{ kError = Connect(kEnds->first, kEnds->second, true); return kError.empty(); }))
					break;
			}
		}
		while (kDocument.GetBytes() != kFirst && kDocument.Undo())
			;
		if (*kDocument.GetBytes() != *kFirst)
		{
			// The steps kept for Undo are limited.
			break;
		}
	}
	while (kDocument.Undo())
		;
	return iDone;
}
