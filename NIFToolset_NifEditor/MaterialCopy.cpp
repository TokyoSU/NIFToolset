#include "MaterialCopy.h"
#include "Lang.h"
#include <NiCommonSemantics.h>
#include <NiInterpController.h>
#include <NiMaterialInstance.h>
#include <NiMesh.h>
#include <NiNode.h>
#include <NiShaderConstantMap.h>
#include <NiTexturingProperty.h>
#include <algorithm>
#include <filesystem>
#include <shellapi.h>

namespace
{
	namespace fs = std::filesystem;

	std::string g_kFolder;
	std::vector<std::string> g_kNames;
	bool g_bRead = false;

	void ReplaceProperty(NiAVObject* pkObject, NiProperty* pkNew, int iType, int& iManaged)
	{
		if (NiProperty* pkOld = pkObject->GetProperty(iType))
		{
			for (NiTimeController* pk = pkOld->GetControllers(); pk; pk = pk->GetNext())
				iManaged += IsManaged(pk);
			pkObject->DetachProperty(pkOld);
		}
		if (pkNew)
			pkObject->AttachProperty(pkNew);
	}

	void MoveShaders(NiRenderObject* pkFrom, NiRenderObject* pkTo)
	{
		const NiExtraDataPtr spConstants = NiShaderConstantMap::GetSCMExtraData(pkFrom);
		// None is active meanwhile: Gamebryo loses the active one when it was the last of the list.
		pkTo->SetActiveMaterial((const NiMaterial*)nullptr);
		while (pkTo->GetMaterialCount())
		{
			const NiMaterialPtr spOld = pkTo->GetMaterialInstance(0)->GetMaterial();
			pkTo->RemoveMaterial(spOld);
		}
		for (unsigned int ui = 0; ui < pkFrom->GetMaterialCount(); ++ui)
		{
			const NiMaterialInstance* pkInstance = pkFrom->GetMaterialInstance(ui);
			pkTo->ApplyMaterial(pkInstance->GetMaterial(), pkInstance->GetMaterialExtraData());
		}
		if (pkFrom->GetActiveMaterial())
			pkTo->SetActiveMaterial(pkFrom->GetActiveMaterial());
		if (!spConstants)
			return;
		NiShaderConstantMap::RemoveSCMExtraData(pkFrom);
		if (NiShaderConstantMap::GetSCMExtraData(pkTo))
			NiShaderConstantMap::RemoveSCMExtraData(pkTo);
		NiShaderConstantMap::SetSCMExtraData(pkTo, (NiSCMExtraData*)(NiExtraData*)spConstants);
	}

	bool HasCoordinates(NiAVObject* pkObject)
	{
		NiMesh* pkMesh = NiDynamicCast(NiMesh, pkObject);
		const NiTexturingProperty* pkTextures = (NiTexturingProperty*)pkObject->GetProperty(NiProperty::TEXTURING);
		if (!pkMesh || !pkTextures)
			return true;
		const unsigned int uiSets = pkMesh->GetSemanticCount(NiCommonSemantics::TEXCOORD());
		const NiTexturingProperty::NiMapArray& kMaps = pkTextures->GetMaps();
		for (unsigned int ui = 0; ui < kMaps.GetSize(); ++ui)
			if (kMaps.GetAt(ui) && kMaps.GetAt(ui)->GetTexture() && kMaps.GetAt(ui)->GetTextureIndex() >= uiSets)
				return false;
		return true;
	}

	std::string PathOf(const std::string& kName)
	{
		return (fs::path(g_kFolder) / (kName + ".nif")).string();
	}
}

bool IsManaged(NiTimeController* pkController)
{
	NiInterpController* pkInterp = NiDynamicCast(NiInterpController, pkController);
	return pkInterp && pkInterp->GetManagerControlled();
}

bool CopyMaterial(const CNifDocument& kDocument, int iBlock, CBytes& kClip, int& iLeft, std::string& kError, int iType)
{
	iLeft = 0;
	CNifDocument kFrom, kTo;
	NiAVObject* pkFrom = nullptr;
	if (iBlock >= 0 && iBlock < (int)kDocument.GetBlocks().size() && kFrom.OpenBytes(kDocument.GetBytes(), kError) && iBlock < (int)kFrom.GetBlocks().size())
		pkFrom = NiDynamicCast(NiAVObject, kFrom.GetBlocks()[iBlock].m_pkObject);
	if (!pkFrom)
	{
		if (kError.empty())
			kError = Tr("Aucun bloc choisi.");
		return false;
	}
	kTo.New();
	if (!kTo.Change("copy", [&](std::string&)
	{
		NiMesh* pkTo = NiNew NiMesh;
		pkTo->SetName("Material");
		NiVerifyStaticCast(NiNode, (NiObject*)kTo.GetRoots()[0])->AttachChild(pkTo, true);
		for (int i = 0; i < NiProperty::MAX_TYPES; ++i)
		{
			if (iType >= 0 && i != iType)
				continue;
			NiPropertyPtr spProperty;
			for (NiAVObject* pk = pkFrom; pk && !spProperty; pk = pk->GetParent())
				if ((spProperty = pk->GetProperty(i)))
					pk->DetachProperty(spProperty);
			if (!spProperty)
				continue;
			for (NiTimeControllerPtr spController = spProperty->GetControllers(); spController;)
			{
				const NiTimeControllerPtr spNext = spController->GetNext();
				if (IsManaged(spController))
				{
					spProperty->RemoveController(spController);
					++iLeft;
				}
				spController = spNext;
			}
			pkTo->AttachProperty(spProperty);
		}
		if (NiRenderObject* pkDrawn = NiDynamicCast(NiRenderObject, pkFrom); pkDrawn && iType < 0)
			MoveShaders(pkDrawn, pkTo);
		return true;
	}, kError))
		return false;
	kClip = kTo.GetBytes();
	return true;
}

std::vector<NiAVObject*> MaterialTargets(NiAVObject* pkObject)
{
	std::vector<NiAVObject*> kTargets, kStack = {pkObject};
	while (!kStack.empty())
	{
		NiAVObject* pkNow = kStack.back();
		kStack.pop_back();
		if (NiIsKindOf(NiRenderObject, pkNow))
			kTargets.push_back(pkNow);
		if (NiNode* pkNode = NiDynamicCast(NiNode, pkNow))
			for (unsigned int ui = 0; ui < pkNode->GetArrayCount(); ++ui)
				if (NiAVObject* pkChild = pkNode->GetAt(ui))
					kStack.push_back(pkChild);
	}
	if (kTargets.empty() && pkObject)
		kTargets.push_back(pkObject);
	return kTargets;
}

bool PasteMaterial(const std::vector<NiAVObject*>& kTargets, const CBytes& kClip, std::vector<CNifDocument>& kKeep, SPasted& kPasted,
	std::string& kError, bool bOneProperty)
{
	for (NiAVObject* pkTarget : kTargets)
	{
		CNifDocument& kFrom = kKeep.emplace_back();
		NiMesh* pkFrom = nullptr;
		if (kClip && kFrom.OpenBytes(kClip, kError))
			for (const SNifBlock& kBlock : kFrom.GetBlocks())
				if (!pkFrom)
					pkFrom = NiDynamicCast(NiMesh, kBlock.m_pkObject);
		if (!pkFrom)
		{
			if (kError.empty())
				kError = Tr("Ce qui a été copié n'est plus lisible.");
			return false;
		}
		for (int i = 0; i < NiProperty::MAX_TYPES; ++i)
		{
			const NiPropertyPtr spNew = pkFrom->GetProperty(i);
			if (spNew)
				pkFrom->DetachProperty(spNew);
			if (spNew || !bOneProperty)
				ReplaceProperty(pkTarget, spNew, i, kPasted.m_iManaged);
		}
		if (NiRenderObject* pkDrawn = NiDynamicCast(NiRenderObject, pkTarget); pkDrawn && !bOneProperty)
			MoveShaders(pkFrom, pkDrawn);
		++kPasted.m_iObjects;
		kPasted.m_iNoCoordinates += !HasCoordinates(pkTarget);
	}
	return true;
}

void MaterialShelf::SetFolder(const std::string& kFolder)
{
	g_kFolder = kFolder;
	g_bRead = false;
}

const std::vector<std::string>& MaterialShelf::GetNames()
{
	if (g_bRead)
		return g_kNames;
	g_bRead = true;
	g_kNames.clear();
	std::error_code kCode;
	for (fs::directory_iterator it(g_kFolder, kCode); !kCode && it != fs::directory_iterator(); it.increment(kCode))
		try
		{
			if (!_stricmp(it->path().extension().string().c_str(), ".nif"))
				g_kNames.push_back(it->path().stem().string());
		}
		catch (const std::exception&)
		{
		}
	std::sort(g_kNames.begin(), g_kNames.end(), [](const std::string& kA, const std::string& kB) { return _stricmp(kA.c_str(), kB.c_str()) < 0; });
	return g_kNames;
}

bool MaterialShelf::Keep(const std::string& kName, const CBytes& kClip, std::string& kError)
{
	std::error_code kCode;
	if (kName.empty() || kName.find_first_of("\\/:*?\"<>|") != std::string::npos || kName.back() == '.' || kName.back() == ' ')
		kError = Tr("Ce nom ne peut pas être celui d'un fichier.");
	else if (fs::exists(PathOf(kName), kCode))
		kError = Tr("Ce nom est déjà pris.");
	else if (fs::create_directories(g_kFolder, kCode); !WriteBytes(PathOf(kName), *kClip))
		kError = Tr("Le fichier n'a pas pu être écrit (dossier protégé, disque plein ou fichier utilisé).");
	g_bRead = false;
	return kError.empty();
}

bool MaterialShelf::Load(const std::string& kName, CBytes& kClip, std::string& kError)
{
	const auto spBytes = std::make_shared<std::vector<char>>();
	if (!ReadBytes(PathOf(kName), *spBytes))
	{
		kError = Tr("Le fichier ne peut pas être ouvert.");
		g_bRead = false;
		return false;
	}
	kClip = spBytes;
	return true;
}

bool MaterialShelf::Remove(HWND hWnd, const std::string& kName)
{
	std::string kPath = fs::path(PathOf(kName)).make_preferred().string();
	kPath.push_back('\0');		// a list, ended by an empty name
	SHFILEOPSTRUCTA kWork = {hWnd, FO_DELETE, kPath.c_str(), nullptr, FOF_ALLOWUNDO | FOF_NOCONFIRMATION | FOF_SILENT | FOF_NOERRORUI};
	g_bRead = false;
	return !SHFileOperationA(&kWork);
}
