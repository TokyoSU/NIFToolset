#include "NifClipboard.h"
#include "Lang.h"
#include <NiDynamicEffect.h>
#include <NiMesh.h>
#include <NiNode.h>
#include <NiProperty.h>
#include <NiSkinningMeshModifier.h>
#include <NiTimeController.h>
#include <set>

namespace
{
	UINT Format(EClip eClip)
	{
		static const UINT s_auiFormats[] = {RegisterClipboardFormatA("NIFToolset block"), RegisterClipboardFormatA("NIFToolset material")};
		return s_auiFormats[eClip];
	}

	bool IsUnder(const NiAVObject* pkObject, const NiObject* pkTop)
	{
		for (; pkObject; pkObject = pkObject->GetParent())
			if (pkObject == pkTop)
				return true;
		return false;
	}

	// The slot a copied block goes to, whatever its parent; SLOT_NONE for one that is a part of its parent.
	ESlot SlotOf(const CNifDocument& kDocument, int iBlock)
	{
		const SNifBlock& kBlock = kDocument.GetBlocks()[iBlock];
		if (NiIsKindOf(NiDynamicEffect, kBlock.m_pkObject))
			return SLOT_EFFECT;
		if (NiIsKindOf(NiAVObject, kBlock.m_pkObject))
			return SLOT_CHILD;
		if (kBlock.m_iParent < 0)
			return SLOT_NONE;
		const ESlot eSlot = NifRules::FindSlot(kDocument.GetBlocks()[kBlock.m_iParent].m_pkObject, kBlock.m_pkObject);
		return eSlot == SLOT_PROPERTY || eSlot == SLOT_EXTRA_DATA || eSlot == SLOT_CONTROLLER || eSlot == SLOT_COLLISION ? eSlot : SLOT_NONE;
	}

	// The objects of the scene that the block and what comes with it point to without having them: the bones of a skin, the
	// nodes a light lights.
	struct SOutside
	{
		std::set<NiAVObject*> m_kNodes;
		std::vector<NiSkinningMeshModifier*> m_kSkins;
		std::vector<NiDynamicEffect*> m_kEffects;
		std::string m_kOther;		// the class of a block that points outside, and cannot be helped
	};

	SOutside FindOutside(const CNifDocument& kDocument, unsigned int uiBlock)
	{
		const std::vector<SNifBlock>& kBlocks = kDocument.GetBlocks();
		SOutside kOutside;
		std::set<unsigned int> kSeen = {uiBlock};
		std::vector<unsigned int> kStack = {uiBlock};
		while (!kStack.empty())
		{
			const unsigned int uiNow = kStack.back();
			kStack.pop_back();
			NiObject* pkNow = kBlocks[uiNow].m_pkObject;
			NiSkinningMeshModifier* pkSkin = NiDynamicCast(NiSkinningMeshModifier, pkNow);
			NiDynamicEffect* pkEffect = NiDynamicCast(NiDynamicEffect, pkNow);
			bool bOut = false;
			for (const unsigned int uiLink : kBlocks[uiNow].m_kLinks)
			{
				if (uiLink >= kBlocks.size())
					continue;
				NiAVObject* pkObject = NiDynamicCast(NiAVObject, kBlocks[uiLink].m_pkObject);
				if (pkObject && !IsUnder(pkObject, kBlocks[uiBlock].m_pkObject))
				{
					// A controller gets its new target when it is pasted.
					if (uiNow == uiBlock && NiIsKindOf(NiTimeController, pkNow) && (int)uiLink == kBlocks[uiNow].m_iParent)
						continue;
					bOut = true;
					if (pkSkin)
						kOutside.m_kNodes.insert(pkObject);
					else if (!pkEffect)
						kOutside.m_kOther = kBlocks[uiNow].m_kType;
				}
				else if (uiNow == uiBlock && NiIsKindOf(NiTimeController, pkNow) && (int)uiLink == kBlocks[uiNow].m_iParent)
					continue;
				else if (kSeen.insert(uiLink).second)
					kStack.push_back(uiLink);
			}
			if (bOut && pkSkin)
				kOutside.m_kSkins.push_back(pkSkin);
			if (bOut && pkEffect)
				kOutside.m_kEffects.push_back(pkEffect);
		}
		return kOutside;
	}

	std::string NameOf(const NiAVObject* pkObject)
	{
		return pkObject->GetName().Exists() ? (const char*)pkObject->GetName() : "";
	}

	// An object has only one property of a type, and one collision: the new one takes its place.
	void MakeRoom(NiObject* pkParent, ESlot eSlot, NiObject* pkNew)
	{
		if (eSlot == SLOT_PROPERTY)
		{
			NiAVObject* pkHolder = NiVerifyStaticCast(NiAVObject, pkParent);
			if (NiProperty* pkOld = pkHolder->GetProperty(NiVerifyStaticCast(NiProperty, pkNew)->Type()))
				pkHolder->DetachProperty(pkOld);
		}
		else if (eSlot == SLOT_COLLISION)
			NiVerifyStaticCast(NiAVObject, pkParent)->SetCollisionObject(nullptr);
	}

	// Without the update of Gamebryo, which would play the animations in the document.
	NiTransform WorldOf(const NiAVObject* pkObject)
	{
		NiTransform kWorld;
		kWorld.MakeIdentity();
		for (; pkObject; pkObject = pkObject->GetParent())
			kWorld = pkObject->GetLocalTransform() * kWorld;
		return kWorld;
	}

	NiAVObject* FindByName(NiAVObject* pkObject, const std::string& kName)
	{
		if (NameOf(pkObject) == kName)
			return pkObject;
		if (NiNode* pkNode = NiDynamicCast(NiNode, pkObject))
			for (unsigned int ui = 0; ui < pkNode->GetArrayCount(); ++ui)
				if (NiAVObject* pkChild = pkNode->GetAt(ui))
					if (NiAVObject* pkFound = FindByName(pkChild, kName))
						return pkFound;
		return nullptr;
	}
}

bool CopyBlock(const CNifDocument& kDocument, int iBlock, SNifCopy& kCopy, std::string& kError)
{
	if (iBlock < 0 || iBlock >= (int)kDocument.GetBlocks().size())
	{
		kError = Tr("Aucun bloc choisi.");
		return false;
	}
	if (SlotOf(kDocument, iBlock) == SLOT_NONE)
	{
		kError = kDocument.GetBlocks()[iBlock].m_kType + Tr(" ne va pas sans son parent : copie plutôt le parent.");
		return false;
	}
	const SOutside kOutside = FindOutside(kDocument, (unsigned int)iBlock);
	if (!kOutside.m_kOther.empty())
	{
		kError = std::string(Tr("Un ")) + kOutside.m_kOther + Tr(" de ce bloc se sert d'un objet qui est ailleurs dans la scène : copie un node plus haut, qui a les deux.");
		return false;
	}
	kCopy.m_kFile = kDocument.GetBytes();
	kCopy.m_uiBlock = (unsigned int)iBlock;
	return true;
}

int PasteBlock(CNifDocument& kDocument, int iTarget, const SNifCopy& kCopy, const std::string& kUndo, std::string& kError)
{
	CNifDocument kFrom;		// lives longer than the change, for what the pasted block still points to
	if (!kCopy.m_kFile || !kFrom.OpenBytes(kCopy.m_kFile, kError) || kCopy.m_uiBlock >= kFrom.GetBlocks().size())
	{
		if (kError.empty())
			kError = Tr("Ce qui a été copié n'est plus lisible.");
		return -1;
	}
	const SNifBlock& kBlock = kFrom.GetBlocks()[kCopy.m_uiBlock];
	const NiObjectPtr spBlock = kBlock.m_pkObject;
	const ESlot eSlot = SlotOf(kFrom, (int)kCopy.m_uiBlock);
	// It must be free to try its new targets.
	if (eSlot == SLOT_CONTROLLER && !NifRules::Remove(kFrom, kFrom.GetBlocks()[kBlock.m_iParent].m_pkObject, spBlock, kError))
		return -1;
	// The nearest that has the slot, from the target up.
	const std::vector<SNifBlock>& kBlocks = kDocument.GetBlocks();
	NiObject* pkParent = nullptr;
	for (int i = iTarget; i >= 0 && i < (int)kBlocks.size() && !pkParent; i = kBlocks[i].m_iParent)
		if (NifRules::HasSlot(kBlocks[i].m_pkObject, eSlot))
		{
			// A controller goes to what it can animate, a mesh or one of its properties.
			if (eSlot != SLOT_CONTROLLER || NifRules::Accepts(NiVerifyStaticCast(NiTimeController, (NiObject*)spBlock), kBlocks[i].m_pkObject))
				pkParent = kBlocks[i].m_pkObject;
			else if (kError.empty())
				kError = std::string(Tr("Ce contrôleur ne peut pas animer un ")) + kBlocks[i].m_kType + ".";
		}
	if (!pkParent && eSlot == SLOT_CHILD)
		for (const NiObjectPtr& spRoot : kDocument.GetRoots())
			if (!pkParent && NiIsKindOf(NiNode, spRoot))
				pkParent = spRoot;
	if (!pkParent)
	{
		if (kError.empty())
			kError = std::string(Tr("Choisis d'abord un bloc qui peut recevoir un ")) + kBlock.m_kType + ".";
		return -1;
	}
	kError.clear();

	// What it needs from the scene, by the names in the file it goes to.
	const SOutside kOutside = FindOutside(kFrom, kCopy.m_uiBlock);
	std::map<NiAVObject*, NiAVObject*> kFound;
	NiAVObject* pkTop = NiDynamicCast(NiAVObject, pkParent);
	while (pkTop && pkTop->GetParent())
		pkTop = pkTop->GetParent();
	std::string kMissing;
	for (NiAVObject* pkNode : kOutside.m_kNodes)
	{
		NiAVObject* pkHere = pkTop ? FindByName(pkTop, NameOf(pkNode)) : nullptr;
		// The root of a scene has often another name.
		if (!pkHere && !pkNode->GetParent())
			pkHere = pkTop;
		if (pkHere)
			kFound[pkNode] = pkHere;
		else
			kMissing += (kMissing.empty() ? "" : ", ") + NameOf(pkNode);
	}
	if (!kMissing.empty() || !kOutside.m_kOther.empty())
	{
		kError = kMissing.empty() ? Tr("Ce qui a été copié n'est plus lisible.") : Tr("Ces os ne sont pas dans ce fichier : ") + kMissing;
		return -1;
	}

	if (!kDocument.Change(kUndo, [&](std::string& kWhy)
	{
		for (NiSkinningMeshModifier* pkSkin : kOutside.m_kSkins)
		{
			for (NiUInt32 ui = 0; ui < pkSkin->GetBoneCount(); ++ui)
				if (const auto it = kFound.find(pkSkin->GetBones()[ui]); it != kFound.end())
					pkSkin->GetBones()[ui] = it->second;
			if (const auto it = kFound.find(pkSkin->GetRootBoneParent()); it != kFound.end())
				pkSkin->SetRootBoneParent(it->second);
		}
		for (NiDynamicEffect* pkEffect : kOutside.m_kEffects)
		{
			std::vector<NiNode*> kFar;
			const NiNodeList& kLit = pkEffect->GetAffectedNodeList();
			for (NiTListIterator kPos = kLit.GetHeadPos(); kPos;)
				if (NiNode* pkNode = kLit.GetNext(kPos); pkNode && !IsUnder(pkNode, spBlock))
					kFar.push_back(pkNode);
			for (NiNode* pkNode : kFar)
				pkNode->DetachEffect(pkEffect);
		}
		// Out of its old place, without what NifRules::Remove does for a block that disappears.
		if (NiAVObject* pkObject = NiDynamicCast(NiAVObject, spBlock))
		{
			if (NiNode* pkOld = pkObject->GetParent())
				pkOld->DetachChild(pkObject);
		}
		else if (eSlot != SLOT_CONTROLLER && !NifRules::Remove(kFrom, kFrom.GetBlocks()[kBlock.m_iParent].m_pkObject, spBlock, kWhy))
			return false;
		MakeRoom(pkParent, eSlot, spBlock);
		return NifRules::Attach(pkParent, eSlot, spBlock, kWhy);
	}, kError))
		return -1;
	return kDocument.FindBlock(spBlock);
}

bool MoveBlock(CNifDocument& kDocument, int iBlock, int iTarget, const std::string& kUndo, std::string& kError)
{
	const std::vector<SNifBlock>& kBlocks = kDocument.GetBlocks();
	if (iBlock < 0 || iTarget < 0 || iBlock >= (int)kBlocks.size() || iTarget >= (int)kBlocks.size() || kBlocks[iBlock].m_iParent < 0)
	{
		kError = Tr("La racine ne peut pas être déplacée.");
		return false;
	}
	const NiObjectPtr spBlock = kBlocks[iBlock].m_pkObject;
	NiObject* pkOld = kBlocks[kBlocks[iBlock].m_iParent].m_pkObject;
	NiObject* pkNew = kBlocks[iTarget].m_pkObject;
	const std::string kType = kBlocks[iBlock].m_kType, kTarget = kBlocks[iTarget].m_kType;
	ESlot eSlot = NifRules::FindSlot(pkOld, spBlock);
	NiAVObject* pkObject = NiDynamicCast(NiAVObject, spBlock);
	if (pkNew == pkOld)
		return true;
	if (eSlot == SLOT_EFFECT && pkObject->GetParent())
	{
		eSlot = SLOT_CHILD;
		pkOld = pkObject->GetParent();
	}
	if (eSlot != SLOT_CHILD && eSlot != SLOT_PROPERTY && eSlot != SLOT_EXTRA_DATA && eSlot != SLOT_CONTROLLER && eSlot != SLOT_COLLISION)
	{
		kError = kType + Tr(" ne va pas sans son parent : copie plutôt le parent.");
		return false;
	}
	if (!NifRules::HasSlot(pkNew, eSlot))
	{
		kError = kTarget + Tr(" ne peut pas recevoir un ") + kType + ".";
		return false;
	}
	if (pkObject && IsUnder(NiDynamicCast(NiAVObject, pkNew), pkObject))
	{
		kError = Tr("Un node ne peut pas aller sous lui-même.");
		return false;
	}
	return kDocument.Change(kUndo, [&](std::string& kWhy)
	{
		if (eSlot == SLOT_CHILD)
		{
			// Not by NifRules: the lights go on lighting what they did.
			NiTransform kInverse;
			WorldOf(NiVerifyStaticCast(NiAVObject, pkNew)).Invert(kInverse);
			const NiTransform kPlace = kInverse * WorldOf(pkObject);
			NiVerifyStaticCast(NiNode, pkOld)->DetachChild(pkObject);
			NiVerifyStaticCast(NiNode, pkNew)->AttachChild(pkObject, true);
			pkObject->SetTranslate(kPlace.m_Translate);
			pkObject->SetRotate(kPlace.m_Rotate);
			pkObject->SetScale(kPlace.m_fScale);
			return true;
		}
		if (!NifRules::Remove(kDocument, pkOld, spBlock, kWhy))
			return false;
		if (eSlot == SLOT_CONTROLLER && !NifRules::Accepts(NiVerifyStaticCast(NiTimeController, (NiObject*)spBlock), pkNew))
		{
			kWhy = std::string(Tr("Ce contrôleur ne peut pas animer un ")) + kTarget + ".";
			return false;
		}
		MakeRoom(pkNew, eSlot, spBlock);
		return NifRules::Attach(pkNew, eSlot, spBlock, kWhy);
	}, kError);
}

bool PutInClipboard(HWND hWnd, const SNifCopy& kCopy, EClip eClip)
{
	const HGLOBAL hMemory = GlobalAlloc(GMEM_MOVEABLE, sizeof(unsigned int) + kCopy.m_kFile->size());
	char* pcMemory = hMemory ? (char*)GlobalLock(hMemory) : nullptr;
	if (!pcMemory)
		return false;
	memcpy(pcMemory, &kCopy.m_uiBlock, sizeof(unsigned int));
	memcpy(pcMemory + sizeof(unsigned int), kCopy.m_kFile->data(), kCopy.m_kFile->size());
	GlobalUnlock(hMemory);
	bool bPut = false;
	if (OpenClipboard(hWnd))
	{
		EmptyClipboard();
		bPut = SetClipboardData(Format(eClip), hMemory) != nullptr;
		CloseClipboard();
	}
	if (!bPut)
		GlobalFree(hMemory);
	return bPut;
}

bool IsInClipboard(EClip eClip)
{
	return IsClipboardFormatAvailable(Format(eClip));
}

bool GetFromClipboard(HWND hWnd, SNifCopy& kCopy, EClip eClip)
{
	if (!OpenClipboard(hWnd))
		return false;
	const HANDLE hMemory = GetClipboardData(Format(eClip));
	const char* pcMemory = hMemory ? (const char*)GlobalLock(hMemory) : nullptr;
	const size_t uiSize = pcMemory ? GlobalSize(hMemory) : 0;
	const bool bGood = uiSize > sizeof(unsigned int);
	if (bGood)
	{
		memcpy(&kCopy.m_uiBlock, pcMemory, sizeof(unsigned int));
		kCopy.m_kFile = std::make_shared<const std::vector<char>>(pcMemory + sizeof(unsigned int), pcMemory + uiSize);
	}
	if (pcMemory)
		GlobalUnlock(hMemory);
	CloseClipboard();
	return bGood;
}
