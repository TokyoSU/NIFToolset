#pragma once
// Which block may go where: the slots of an object, the classes a slot takes, and why a class is refused.
#include "NifDocument.h"

enum ESlot
{
	SLOT_CHILD,
	SLOT_PROPERTY,
	SLOT_EXTRA_DATA,
	SLOT_CONTROLLER,
	SLOT_EFFECT,
	SLOT_MODIFIER,
	SLOT_COLLISION,
	SLOT_ROOT,
	SLOT_COUNT,
	SLOT_NONE = SLOT_COUNT,
};
const char* SlotName(ESlot eSlot);

enum EVerdict
{
	VERDICT_GOOD,
	VERDICT_WARNING,
	VERDICT_REFUSED,
};

struct SChoice
{
	std::string m_kClass;
	EVerdict m_eVerdict = VERDICT_GOOD;
	std::string m_kReason;
};

namespace NifRules
{
	// Once, after the parts of Gamebryo are started.
	void Init();
	// Every class the slot could take by its type, the refused ones included. Empty: the object has no such slot.
	std::vector<SChoice> GetChoices(NiObject* pkParent, ESlot eSlot);
	bool HasSlot(NiObject* pkParent, ESlot eSlot);
	EVerdict Check(NiObject* pkParent, ESlot eSlot, const std::string& kClass, std::string& kReason);
	// To call in CNifDocument::Change.
	NiObject* Add(NiObject* pkParent, ESlot eSlot, const std::string& kClass, std::string& kError);

	// The same for a block of the file. A child is moved, a property or an extra data is shared.
	EVerdict CheckLink(NiObject* pkParent, ESlot eSlot, NiObject* pkBlock, std::string& kReason);
	bool Link(NiObject* pkParent, ESlot eSlot, NiObject* pkBlock, std::string& kError);

	// By which slot pkParent holds pkBlock; SLOT_NONE when the link cannot be cut by itself.
	ESlot FindSlot(NiObject* pkParent, NiObject* pkBlock);
	bool Remove(CNifDocument& kDocument, NiObject* pkParent, NiObject* pkBlock, std::string& kError);
}
