#include "NifRules.h"
#include "Guard.h"
#include <NiCamera.h>
#include <NiLight.h>
#include <NiMesh.h>
#include <NiMeshModifier.h>
#include <NiNode.h>
#include <NiTimeController.h>
#include <algorithm>
#include <map>
#include <set>

namespace
{
	// The class name -> its bases, from the nearest.
	std::map<std::string, std::vector<std::string>> g_kClasses;

	bool Is(const std::string& kClass, const char* pcBase)
	{
		const auto kFound = g_kClasses.find(kClass);
		return kFound != g_kClasses.end() &&
			(kClass == pcBase || std::find(kFound->second.begin(), kFound->second.end(), pcBase) != kFound->second.end());
	}

	// TargetIsRequiredType is protected.
	struct SControllerAccess : NiTimeController
	{
		static bool Accepts(const NiTimeController* pkController)
		{
			return (pkController->*(&SControllerAccess::TargetIsRequiredType))();
		}
	};

	bool ControllerAccepts(NiTimeController* pkController, NiObjectNET* pkTarget)
	{
		std::string kError;
		bool bAccepts = false;
		// The target alone, without the work of SetTarget on an object it does not expect.
		return Guard([&]
		{
			pkController->NiTimeController::SetTarget(pkTarget);
			bAccepts = SControllerAccess::Accepts(pkController);
			pkController->NiTimeController::SetTarget(nullptr);
		}, kError) && bAccepts;
	}

	const char* BaseOf(ESlot eSlot)
	{
		switch (eSlot)
		{
		case SLOT_CHILD:
		case SLOT_ROOT: return "NiAVObject";
		case SLOT_PROPERTY: return "NiProperty";
		case SLOT_EXTRA_DATA: return "NiExtraData";
		case SLOT_CONTROLLER: return "NiTimeController";
		case SLOT_EFFECT: return "NiDynamicEffect";
		case SLOT_MODIFIER: return "NiMeshModifier";
		case SLOT_COLLISION: return "NiCollisionObject";
		default: return "";
		}
	}

	// Written without what they point to, they make a file that cannot be read, or are not written at all.
	const std::set<std::string> NEVER_EMPTY = {"NiControllerManager", "NiGeomMorpherController", "NiSkinningLODController", "NiWall"};

	std::string FreeName(NiObjectNET* pkObject, const std::string& kBase)
	{
		std::string kName = kBase;
		for (int i = 2; pkObject->GetExtraData(kName.c_str()); ++i)
			kName = kBase + " " + std::to_string(i);
		return kName;
	}
}

const char* SlotName(ESlot eSlot)
{
	static const char* const s_apcNames[] = {"Enfant", "Propriété", "Extra data", "Contrôleur", "Effet (lumière)",
		"Modificateur de mesh", "Collision", "Racine", ""};
	return s_apcNames[eSlot];
}

void NifRules::Init()
{
	for (const std::string& kName : CNifStream::GetClassNames())
	{
		if (kName == "NiDataStream")	// asks for its usage and its access
			continue;
		std::string kError;
		std::vector<std::string> kBases;
		const bool bMade = Guard([&]
		{
			NiObjectPtr spObject = CNifStream::CreateByName(kName.c_str());
			if (!spObject)
				return;
			for (const NiRTTI* pkType = spObject->GetRTTI(); pkType; pkType = pkType->GetBaseRTTI())
				if (kName != pkType->GetName())
					kBases.push_back(pkType->GetName());
		}, kError);
		if (bMade && !kBases.empty())
			g_kClasses[kName] = kBases;
	}
}

bool NifRules::HasSlot(NiObject* pkParent, ESlot eSlot)
{
	switch (eSlot)
	{
	case SLOT_CHILD:
	case SLOT_EFFECT: return NiIsKindOf(NiNode, pkParent);
	case SLOT_PROPERTY:
	case SLOT_COLLISION: return NiIsKindOf(NiAVObject, pkParent);
	case SLOT_EXTRA_DATA:
	case SLOT_CONTROLLER: return NiIsKindOf(NiObjectNET, pkParent);
	case SLOT_MODIFIER: return NiIsKindOf(NiMesh, pkParent);
	default: return false;
	}
}

EVerdict NifRules::Check(NiObject* pkParent, ESlot eSlot, const std::string& kClass, std::string& kReason)
{
	kReason.clear();
	if (!HasSlot(pkParent, eSlot) || !Is(kClass, BaseOf(eSlot)))
	{
		kReason = "Ce bloc n'est pas du type attendu ici.";
		return VERDICT_REFUSED;
	}
	if (NEVER_EMPTY.count(kClass))
	{
		kReason = "Ce bloc ne peut pas exister vide : il vient avec un import.";
		return VERDICT_REFUSED;
	}
	switch (eSlot)
	{
	case SLOT_CHILD:
		if (Is(kClass, "NiGeometry") || kClass == "NiScreenPolygon")
		{
			kReason = "Ancien type : NIFToolset le convertit en NiMesh à la lecture.";
			return VERDICT_REFUSED;
		}
		if (Is(kClass, "NiRenderObject"))
		{
			kReason = "Il serait vide : une géométrie ou des particules viennent d'un import.";
			return VERDICT_REFUSED;
		}
		if (Is(kClass, "NiLight"))
		{
			kReason = "N'éclaire rien ainsi : ajoute-la plutôt comme effet.";
			return VERDICT_WARNING;
		}
		break;
	case SLOT_PROPERTY:
	{
		NiObjectPtr spObject = CNifStream::CreateByName(kClass.c_str());
		const int iType = NiVerifyStaticCast(NiProperty, (NiObject*)spObject)->Type();
		NiAVObject* pkObject = NiVerifyStaticCast(NiAVObject, pkParent);
		if (NiProperty* pkOther = pkObject->GetProperty(iType))
		{
			kReason = std::string("L'objet a déjà un ") + pkOther->GetRTTI()->GetName() + " : un seul de chaque type est permis.";
			return VERDICT_REFUSED;
		}
		if (NiIsKindOf(NiDynamicEffect, pkObject) || NiIsKindOf(NiCamera, pkObject))
		{
			kReason = "Une lumière ou une caméra n'est pas dessinée : la propriété n'aurait aucun effet.";
			return VERDICT_WARNING;
		}
		for (NiNode* pkNode = pkObject->GetParent(); pkNode; pkNode = pkNode->GetParent())
			if (pkNode->GetProperty(iType))
			{
				kReason = std::string("Remplacera ici celle de « ") + (pkNode->GetName().Exists() ? (const char*)pkNode->GetName() : "?") + " ».";
				return VERDICT_WARNING;
			}
		break;
	}
	case SLOT_CONTROLLER:
	{
		NiObjectPtr spObject = CNifStream::CreateByName(kClass.c_str());
		if (!ControllerAccepts(NiVerifyStaticCast(NiTimeController, (NiObject*)spObject), NiVerifyStaticCast(NiObjectNET, pkParent)))
		{
			kReason = std::string("Ce contrôleur ne peut pas animer un ") + pkParent->GetRTTI()->GetName() + ".";
			return VERDICT_REFUSED;
		}
		if (Is(kClass, "NiInterpController"))
		{
			kReason = "Sans courbe d'animation, il ne fera rien.";
			return VERDICT_WARNING;
		}
		break;
	}
	case SLOT_MODIFIER:
	{
		NiMesh* pkMesh = NiVerifyStaticCast(NiMesh, pkParent);
		NiObjectPtr spObject = CNifStream::CreateByName(kClass.c_str());
		if (pkMesh->GetModifierByType(spObject->GetRTTI()))
		{
			kReason = "Le mesh a déjà ce modificateur.";
			return VERDICT_REFUSED;
		}
		std::string kError;
		bool bMet = false;
		if (!Guard([&] { bMet = NiVerifyStaticCast(NiMeshModifier, (NiObject*)spObject)->AreRequirementsMet(pkMesh, NiSystemDesc::RENDERER_DX9); },
			kError) || !bMet)
		{
			kReason = "Le mesh n'a pas les données que ce modificateur demande (os, morphs, particules...).";
			return VERDICT_REFUSED;
		}
		break;
	}
	case SLOT_COLLISION:
		if (NiVerifyStaticCast(NiAVObject, pkParent)->GetCollisionObject())
		{
			kReason = "L'objet a déjà une collision.";
			return VERDICT_REFUSED;
		}
		break;
	default:
		break;
	}
	return VERDICT_GOOD;
}

std::vector<SChoice> NifRules::GetChoices(NiObject* pkParent, ESlot eSlot)
{
	std::vector<SChoice> kChoices;
	if (!HasSlot(pkParent, eSlot))
		return kChoices;
	for (const auto& [kClass, kBases] : g_kClasses)
	{
		if (!Is(kClass, BaseOf(eSlot)))
			continue;
		SChoice kChoice;
		kChoice.m_kClass = kClass;
		kChoice.m_eVerdict = Check(pkParent, eSlot, kClass, kChoice.m_kReason);
		kChoices.push_back(kChoice);
	}
	std::stable_sort(kChoices.begin(), kChoices.end(),
		[](const SChoice& kA, const SChoice& kB) { return kA.m_eVerdict < kB.m_eVerdict; });
	return kChoices;
}

NiObject* NifRules::Add(NiObject* pkParent, ESlot eSlot, const std::string& kClass, std::string& kError)
{
	if (Check(pkParent, eSlot, kClass, kError) == VERDICT_REFUSED)
		return nullptr;
	kError.clear();
	NiObjectPtr spObject = CNifStream::CreateByName(kClass.c_str());
	NiObject* pkNew = spObject;
	if (!pkNew)
	{
		kError = "NIFToolset n'a pas pu créer un " + kClass + ".";
		return nullptr;
	}
	if (NiAVObject* pkObject = NiDynamicCast(NiAVObject, pkNew))
		pkObject->SetName(kClass.c_str());
	switch (eSlot)
	{
	case SLOT_CHILD:
		NiVerifyStaticCast(NiNode, pkParent)->AttachChild(NiVerifyStaticCast(NiAVObject, pkNew), true);
		break;
	case SLOT_PROPERTY:
		NiVerifyStaticCast(NiAVObject, pkParent)->AttachProperty(NiVerifyStaticCast(NiProperty, pkNew));
		break;
	case SLOT_EXTRA_DATA:
	{
		NiObjectNET* pkObject = NiVerifyStaticCast(NiObjectNET, pkParent);
		if (!pkObject->AddExtraData(FreeName(pkObject, kClass.substr(2)).c_str(), NiVerifyStaticCast(NiExtraData, pkNew)))
		{
			kError = "Gamebryo a refusé cette extra data.";
			return nullptr;
		}
		break;
	}
	case SLOT_CONTROLLER:
		NiVerifyStaticCast(NiTimeController, pkNew)->SetTarget(NiVerifyStaticCast(NiObjectNET, pkParent));
		break;
	case SLOT_EFFECT:
	{
		// It lights the node and lives in the scene under it, to be found and moved.
		NiNode* pkNode = NiVerifyStaticCast(NiNode, pkParent);
		pkNode->AttachChild(NiVerifyStaticCast(NiAVObject, pkNew), true);
		pkNode->AttachEffect(NiVerifyStaticCast(NiDynamicEffect, pkNew));
		break;
	}
	case SLOT_MODIFIER:
		if (!NiVerifyStaticCast(NiMesh, pkParent)->AddModifier(NiVerifyStaticCast(NiMeshModifier, pkNew)))
		{
			kError = "Le mesh a refusé ce modificateur.";
			return nullptr;
		}
		break;
	case SLOT_COLLISION:
		NiVerifyStaticCast(NiAVObject, pkParent)->SetCollisionObject(NiVerifyStaticCast(NiCollisionObject, pkNew));
		break;
	default:
		kError = "Rien ne peut être ajouté ici.";
		return nullptr;
	}
	return pkNew;
}

EVerdict NifRules::CheckLink(NiObject* pkParent, ESlot eSlot, NiObject* pkBlock, std::string& kReason)
{
	kReason.clear();
	auto pfnRefuse = [&](const std::string& kWhy)
	{
		kReason = kWhy;
		return VERDICT_REFUSED;
	};
	bool bType = false;
	for (const NiRTTI* pkType = pkBlock->GetRTTI(); pkType; pkType = pkType->GetBaseRTTI())
		bType |= !strcmp(pkType->GetName(), BaseOf(eSlot));
	if (!HasSlot(pkParent, eSlot) || !bType)
		return pfnRefuse(std::string("Un ") + pkBlock->GetRTTI()->GetName() + " ne va pas ici.");
	if (pkParent == pkBlock)
		return pfnRefuse("Un bloc ne peut pas se contenir.");
	if (FindSlot(pkParent, pkBlock) == eSlot)
		return pfnRefuse("Ce lien existe déjà.");
	switch (eSlot)
	{
	case SLOT_CHILD:
		for (NiAVObject* pkAbove = NiVerifyStaticCast(NiAVObject, pkParent); pkAbove; pkAbove = pkAbove->GetParent())
			if (pkAbove == pkBlock)
				return pfnRefuse("Ce bloc est au-dessus : il ne peut pas devenir son propre descendant.");
		if (!NiVerifyStaticCast(NiAVObject, pkBlock)->GetParent())
			return pfnRefuse("C'est une racine du fichier.");
		kReason = "Déplacer ici. La position reste relative au parent.";
		return VERDICT_WARNING;
	case SLOT_PROPERTY:
		if (NiProperty* pkOther = NiVerifyStaticCast(NiAVObject, pkParent)->GetProperty(NiVerifyStaticCast(NiProperty, pkBlock)->Type()))
			return pfnRefuse(std::string("L'objet a déjà un ") + pkOther->GetRTTI()->GetName() + " : un seul de chaque type est permis.");
		kReason = "Partager cette propriété entre les deux objets.";
		return VERDICT_GOOD;
	case SLOT_EXTRA_DATA:
		if (NiVerifyStaticCast(NiObjectNET, pkParent)->GetExtraData(NiVerifyStaticCast(NiExtraData, pkBlock)->GetName()))
			return pfnRefuse("L'objet a déjà une extra data de ce nom.");
		kReason = "Partager cette extra data.";
		return VERDICT_GOOD;
	case SLOT_EFFECT:
		kReason = "Cette lumière éclairera ce node et ses enfants.";
		return VERDICT_GOOD;
	case SLOT_CONTROLLER:
		return pfnRefuse("Un contrôleur n'anime qu'un seul objet : ajoutes-en un nouveau.");
	case SLOT_MODIFIER:
		return pfnRefuse("Un modificateur n'appartient qu'à un seul mesh.");
	case SLOT_COLLISION:
		return pfnRefuse("Une collision n'appartient qu'à un seul objet.");
	default:
		return pfnRefuse("Rien ne peut être relié ici.");
	}
}

bool NifRules::Link(NiObject* pkParent, ESlot eSlot, NiObject* pkBlock, std::string& kError)
{
	if (CheckLink(pkParent, eSlot, pkBlock, kError) == VERDICT_REFUSED)
		return false;
	kError.clear();
	const NiObjectPtr spKeep = pkBlock;
	switch (eSlot)
	{
	case SLOT_CHILD:
	{
		NiAVObject* pkObject = NiVerifyStaticCast(NiAVObject, pkBlock);
		pkObject->GetParent()->DetachChild(pkObject);
		NiVerifyStaticCast(NiNode, pkParent)->AttachChild(pkObject, true);
		return true;
	}
	case SLOT_PROPERTY:
		NiVerifyStaticCast(NiAVObject, pkParent)->AttachProperty(NiVerifyStaticCast(NiProperty, pkBlock));
		return true;
	case SLOT_EXTRA_DATA:
		return NiVerifyStaticCast(NiObjectNET, pkParent)->AddExtraData(NiVerifyStaticCast(NiExtraData, pkBlock));
	case SLOT_EFFECT:
		return NiVerifyStaticCast(NiNode, pkParent)->AttachEffect(NiVerifyStaticCast(NiDynamicEffect, pkBlock));
	default:
		return false;
	}
}

ESlot NifRules::FindSlot(NiObject* pkParent, NiObject* pkBlock)
{
	if (!pkParent)
		return SLOT_ROOT;
	if (NiAVObject* pkObject = NiDynamicCast(NiAVObject, pkBlock))
	{
		if (NiNode* pkNode = NiDynamicCast(NiNode, pkParent))
		{
			if (pkObject->GetParent() == pkNode)
				return SLOT_CHILD;
			NiDynamicEffect* pkEffect = NiDynamicCast(NiDynamicEffect, pkObject);
			if (pkEffect && pkNode->GetEffectList().FindPos(pkEffect))
				return SLOT_EFFECT;
		}
		return SLOT_NONE;
	}
	if (NiAVObject* pkObject = NiDynamicCast(NiAVObject, pkParent))
	{
		NiProperty* pkProperty = NiDynamicCast(NiProperty, pkBlock);
		if (pkProperty && pkObject->GetProperty(pkProperty->Type()) == pkProperty)
			return SLOT_PROPERTY;
		if (pkObject->GetCollisionObject() == pkBlock)
			return SLOT_COLLISION;
	}
	if (NiObjectNET* pkObject = NiDynamicCast(NiObjectNET, pkParent))
	{
		for (unsigned short us = 0; us < pkObject->GetExtraDataSize(); ++us)
			if (pkObject->GetExtraDataAt(us) == pkBlock)
				return SLOT_EXTRA_DATA;
		for (NiTimeController* pkController = pkObject->GetControllers(); pkController; pkController = pkController->GetNext())
			if (pkController == pkBlock)
				return SLOT_CONTROLLER;
	}
	if (NiMesh* pkMesh = NiDynamicCast(NiMesh, pkParent))
		for (unsigned int ui = 0; ui < pkMesh->GetModifierCount(); ++ui)
			if (pkMesh->GetModifierAt(ui) == pkBlock)
				return SLOT_MODIFIER;
	return SLOT_NONE;
}

bool NifRules::Remove(CNifDocument& kDocument, NiObject* pkParent, NiObject* pkBlock, std::string& kError)
{
	const NiObjectPtr spKeep = pkBlock;
	switch (FindSlot(pkParent, pkBlock))
	{
	case SLOT_ROOT:
	{
		std::vector<NiObjectPtr>& kRoots = kDocument.GetRoots();
		if (kRoots.size() < 2)
		{
			kError = "C'est la seule racine du fichier.";
			return false;
		}
		kRoots.erase(std::remove(kRoots.begin(), kRoots.end(), spKeep), kRoots.end());
		return true;
	}
	case SLOT_CHILD:
	{
		// The nodes that a removed light lit must forget it, or it would stay in the file.
		std::vector<NiAVObject*> kStack = {NiVerifyStaticCast(NiAVObject, pkBlock)};
		while (!kStack.empty())
		{
			NiAVObject* pkObject = kStack.back();
			kStack.pop_back();
			if (NiDynamicEffect* pkEffect = NiDynamicCast(NiDynamicEffect, pkObject))
				pkEffect->DetachAllAffectedNodes();
			if (NiNode* pkNode = NiDynamicCast(NiNode, pkObject))
				for (unsigned int ui = 0; ui < pkNode->GetArrayCount(); ++ui)
					if (NiAVObject* pkChild = pkNode->GetAt(ui))
						kStack.push_back(pkChild);
		}
		NiVerifyStaticCast(NiNode, pkParent)->DetachChild(NiVerifyStaticCast(NiAVObject, pkBlock));
		return true;
	}
	case SLOT_EFFECT:
		return NiVerifyStaticCast(NiNode, pkParent)->DetachEffect(NiVerifyStaticCast(NiDynamicEffect, pkBlock));
	case SLOT_PROPERTY:
		NiVerifyStaticCast(NiAVObject, pkParent)->DetachProperty(NiVerifyStaticCast(NiProperty, pkBlock));
		return true;
	case SLOT_COLLISION:
		NiVerifyStaticCast(NiAVObject, pkParent)->SetCollisionObject(nullptr);
		return true;
	case SLOT_EXTRA_DATA:
	{
		NiObjectNET* pkObject = NiVerifyStaticCast(NiObjectNET, pkParent);
		for (unsigned short us = 0; us < pkObject->GetExtraDataSize(); ++us)
			if (pkObject->GetExtraDataAt(us) == pkBlock)
				return pkObject->RemoveExtraDataAt(us);
		return false;
	}
	case SLOT_CONTROLLER:
		NiVerifyStaticCast(NiObjectNET, pkParent)->RemoveController(NiVerifyStaticCast(NiTimeController, pkBlock));
		return true;
	case SLOT_MODIFIER:
		return NiVerifyStaticCast(NiMesh, pkParent)->RemoveModifier(NiVerifyStaticCast(NiMeshModifier, pkBlock));
	default:
		kError = std::string("Le ") + pkParent->GetRTTI()->GetName() + " a besoin de ce bloc : retire plutôt le parent.";
		return false;
	}
}
