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
	// The names of the classes of a slot, whatever the object.
	std::vector<std::string> GetClasses(ESlot eSlot);
	bool HasSlot(NiObject* pkParent, ESlot eSlot);
	EVerdict Check(NiObject* pkParent, ESlot eSlot, const std::string& kClass, std::string& kReason);
	// To call in CNifDocument::Change.
	NiObject* Add(NiObject* pkParent, ESlot eSlot, const std::string& kClass, std::string& kError);

	// For a controller that is ready, but without a target: some look for their own settings in it, as the name of an emitter.
	bool Accepts(NiTimeController* pkController, NiObject* pkTarget);
	// Puts an object in a slot that takes it.
	bool Attach(NiObject* pkParent, ESlot eSlot, NiObject* pkNew, std::string& kError);
	// By which slot pkParent holds pkBlock; SLOT_NONE when the link cannot be cut by itself.
	ESlot FindSlot(NiObject* pkParent, NiObject* pkBlock);
	bool Remove(CNifDocument& kDocument, NiObject* pkParent, NiObject* pkBlock, std::string& kError);
}
