#pragma once
// The whole material of an object, for another one: its properties with what animates them, and its shaders. It is kept as a
// small .nif with a single mesh without triangles, that has only the material.
#include "NifDocument.h"
#include <string>
#include <vector>
#include <windows.h>

class NiTimeController;

// Played by a sequence, that finds it by the name of its object.
bool IsManaged(NiTimeController* pkController);

// iType: only the property of this type (NiProperty::ALPHA...), without the shaders. The properties of the nodes above count
// too, for the object is drawn with them. iLeft: the animations played by a sequence, which cannot follow.
bool CopyMaterial(const CNifDocument& kDocument, int iBlock, CBytes& kClip, int& iLeft, std::string& kError, int iType = -1);
// Those that would get it: the object, or all the meshes under a node, or the node when it has none.
std::vector<NiAVObject*> MaterialTargets(NiAVObject* pkObject);

struct SPasted
{
	int m_iObjects = 0;
	int m_iNoCoordinates = 0;	// objects without the UV set that a texture asks for
	int m_iManaged = 0;			// animations of a sequence that will not find what they moved
};
// To call in CNifDocument::Change. Each object has its own copy. kKeep must live until the end of the change.
bool PasteMaterial(const std::vector<NiAVObject*>& kTargets, const CBytes& kClip, std::vector<CNifDocument>& kKeep, SPasted& kPasted,
	std::string& kError, bool bOneProperty = false);

// The materials kept by the user, a .nif each in a folder beside the program.
namespace MaterialShelf
{
	void SetFolder(const std::string& kFolder);
	const std::vector<std::string>& GetNames();
	bool Keep(const std::string& kName, const CBytes& kClip, std::string& kError);
	bool Load(const std::string& kName, CBytes& kClip, std::string& kError);
	// To the recycle bin of Windows.
	bool Remove(HWND hWnd, const std::string& kName);
}
