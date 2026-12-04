/*
 * DLGResource.cpp
 *
 *  Created on: 04/ott/2013
 *      Author: stefano
 */

#include "DLGResource.h"

#include "ResManager.h"
#include <jgame/Stream.h>

using namespace jgame;

#define DLG_SIGNATURE "DLG "
#define DLG_VERSION_1 "V1.0"

// Longest trigger/action text read; real files stay well under it.
static const uint32 kMaxTextLength = 4096;


/* static */
Resource*
DLGResource::Create(const res_ref& name)
{
	return new DLGResource(name);
}


DLGResource::DLGResource(const res_ref& name)
	:
	Resource(name, RES_DLG)
{
}


DLGResource::~DLGResource()
{
}


dlg_state
DLGResource::GetStateAt(int32 index)
{
	if ((uint32)index == fNumStates)
		throw std::out_of_range("DLGResource::GetStateAt() out of range");

	dlg_state state;
	_GetStateAt(index, state);

	return state;
}


std::vector<int32>
DLGResource::InitialStates()
{
	// Same table GemRB builds (Dialog::Order): state trigger index -> state.
	std::vector<int32> order(fNumStates, -1);
	for (uint32 i = 0; i < fNumStates; i++) {
		dlg_state state;
		_GetStateAt(i, state);
		if (state.trigger >= 0 && (uint32)state.trigger < fNumStates)
			order[state.trigger] = (int32)i;
	}

	std::vector<int32> states;
	for (int32 state : order) {
		if (state >= 0)
			states.push_back(state);
	}
	return states;
}


transition_entry
DLGResource::GetTransition(int32 index)
{
	if (index < 0 || (uint32)index >= fNumTransitions) {
		std::cerr << "DLGResource::GetTransition(): out of range" << std::endl;
		// Safe sentinel: no player text/actions/trigger, and END set so
		// HasNextState() is false - the dialog just ends here instead of
		// reading an arbitrary offset and jumping to a bogus next state.
		transition_entry entry = {};
		entry.flags = DLG_TRANSITION_END;
		return entry;
	}

	transition_entry entry;
	fData->ReadAt(fTransitionsTableOffset + index * sizeof(transition_entry), entry);
	return entry;
}


/* virtual */
bool
DLGResource::Load(Archive* archive, uint32 key)
{
	if (!Resource::Load(archive, key))
		return false;

	if (!CheckSignature(DLG_SIGNATURE) ||
		!CheckVersion(DLG_VERSION_1))
		return false;

	fData->ReadAt(0x0008, fNumStates);
	fData->ReadAt(0x000c, fStateTableOffset);
	fData->ReadAt(0x0010, fNumTransitions);
	fData->ReadAt(0x0014, fTransitionsTableOffset);
	fData->ReadAt(0x0018, fStateTriggersTableOffset);
	fData->ReadAt(0x001c, fStateTriggersNum);
	fData->ReadAt(0x0020, fTransitionTriggersTableOffset);
	fData->ReadAt(0x0024, fTransitionTriggersNum);
	fData->ReadAt(0x0028, fActionsTableOffset);
	fData->ReadAt(0x002c, fActionsNum);

	return true;
}


// Shared by GetStateTrigger()/GetTransitionTrigger(): both are a
// (offset, length) lookup table of the same physical shape, just at a
// different table offset/count - one entry per state trigger, one per
// transition (response) trigger.
std::string
DLGResource::_GetTriggerText(uint32 tableOffset, uint32 count, int index)
{
	if ((size_t)index >= count) {
		std::cerr << "DLGResource::_GetTriggerText(): out of range" << std::endl;
		return "";
	}

	const off_t pos = fData->Position();
	fData->Seek(tableOffset + index * (2 * sizeof(uint32)), SEEK_SET);
	uint32 offset;
	fData->Read(&offset, sizeof(offset));
	uint32 length;
	fData->Read(&length, sizeof(length));
	fData->Seek(pos, SEEK_SET);

	if (length >= kMaxTextLength) {
		std::cerr << "trigger length too big (" << std::dec << length << ")" << std::endl;
		return "";
	}

	// IESDP: state/transition trigger strings in the DLG file are NOT
	// zero-terminated - `length` is the exact string length, with no
	// trailing NUL to account for.
	std::string text(length, '\0');
	if (length > 0)
		fData->ReadAt(offset, &text[0], length);
	return text;
}


std::string
DLGResource::GetStateTrigger(int triggerIndex)
{
	return _GetTriggerText(fStateTriggersTableOffset, fStateTriggersNum, triggerIndex);
}


std::string
DLGResource::GetTransitionTrigger(int triggerIndex)
{
	return _GetTriggerText(fTransitionTriggersTableOffset, fTransitionTriggersNum, triggerIndex);
}


std::string
DLGResource::GetAction(int32 index)
{
	if ((size_t)index >= fActionsNum) {
		std::cerr << "DLGResource::GetAction() out of range" << std::endl;
		return "";
	}

	const off_t pos = fData->Position();
	fData->Seek(fActionsTableOffset + index * (2 * sizeof(uint32)), SEEK_SET);
	uint32 offset;
	fData->Read(&offset, sizeof(offset));
	uint32 length;
	fData->Read(&length, sizeof(length));
	fData->Seek(pos, SEEK_SET);

	if (length >= kMaxTextLength) {
		std::cerr << "action string length too big (" << std::dec << length << ")" << std::endl;
		return "";
	}

	// See above
	std::string text(length, '\0');
	if (length > 0)
		fData->ReadAt(offset, &text[0], length);
	return text;
}


void
DLGResource::_GetStateAt(int index, dlg_state& dlgState)
{
	fData->ReadAt(fStateTableOffset + index * sizeof(dlg_state), dlgState);
}


// transition_entry
bool
transition_entry::HasPlayerText() const
{
	return flags & DLG_TRANSITION_HAS_TEXT;
}


bool
transition_entry::HasActions() const
{
	return flags & DLG_TRANSITION_HAS_ACTION;
}


bool
transition_entry::HasNextState() const
{
	return (flags & DLG_TRANSITION_END) == 0;
}


bool
transition_entry::HasTrigger() const
{
	return flags & DLG_TRANSITION_HAS_TRIGGER;
}
