/*
 * Object.h
 *
 *  Created on: 12/lug/2012
 *      Author: stefano
 */

#ifndef __OBJECT_H
#define __OBJECT_H

#include "ActionState.h"
#include "IETypes.h"
#include <jgame/Polygon.h>
#include <jgame/Referenceable.h>
#include <jgame/SupportDefs.h>
#include "Variables.h"

#include <array>
#include <list>
#include <string>
#include <vector>

using namespace jgame;

class Object;

enum SCRIPT_LEVEL {
	SCRIPT_LEVEL_OVERRIDE = 0,
	SCRIPT_LEVEL_AREA = 1,
	SCRIPT_LEVEL_SPECIFICS = 2,
	SCRIPT_LEVEL_CLASS = 3,
	SCRIPT_LEVEL_RACE= 4,
	SCRIPT_LEVEL_GENERAL = 5,
	SCRIPT_LEVEL_DEFAULT = 6,
	SCRIPT_LEVEL_COUNT
};

struct trigger_entry {
	trigger_entry(const std::string& trigName);
	trigger_entry(const std::string& trigName, Object* targetObject);
	trigger_entry(const std::string& trigName, Object* targetObject, int32 param);
	std::string trigger_name;
	uint16 target_id;
	uint32 round;
	// Optional integer payload (e.g. the SHOUT number behind a "heard"
	// entry, so Heard() can match a specific value). 0 when unused.
	int32 parameter;
};


class Outline {
public:
	enum type {
		OUTLINE_RECT = 0,
		OUTLINE_POLY = 1
	};
	Outline(const IE::rect& rect, GFX::Color color);
	Outline(const ::Polygon& polygon, GFX::Color color);
	GFX::Color Color() const;
	int Type() const;
	IE::rect Rect() const;
	::Polygon Polygon() const;
private:
	GFX::Color fColor;
	int fType;
	IE::rect fRect;
	::Polygon fPolygon;
};


struct object_params;
struct trigger_params;
struct action_params;
class Actor;
class AreaRoom;
class Region;
class Script;
class SpellEffect;
class TileCell;
class Object : public AutoDeletingReferenceable {
public:
	enum object_type {
		ACTOR,
		AREA,
		CONTAINER,
		DOOR,
		REGION
	};

	Object(const char* name, object_type objectType, const char* scriptName = NULL);

	virtual void Print() const;

	const char* Name() const;
	void SetName(const char* name);

	object_type Type() const;

	uint16 GlobalID() const;
	void SetGlobalID(uint16 id);

	void SetArea(AreaRoom* area);
	AreaRoom* Area() const;

	bool IsNew() const;

	virtual IE::rect Frame() const = 0;
	virtual ::Outline Outline() const;

	int32 GetVariable(const char* name) const;
	void SetVariable(const char* name, int32 value);

	void Clicked(Object* clicker);

	void EnteredRegion(Region* region);
	void ExitedRegion(Region* region);

	bool IsVisible() const;
	bool IsInsideVisibleArea() const;

	virtual void Update(bool scripts);

	void SetActive(bool active);
	bool IsActive() const;

	void AddAction(action_params* params);
	void ExecuteActions();
	const action_params* CurrentAction() const;
	const action_state* CurrentActionState() const;
	void ClearCurrentAction();

	bool IsActionListEmpty() const;

	// Script passes this object has had (one per staggered 16-tick slot,
	// whether or not its scripts actually ran) and how many of the
	// most recent ones were skipped - what Delay() paces itself with.
	uint32 ScriptTicks() const;
	uint32 IdleTicks() const;
	action_params* PopNextAction();
	void ClearActionList();

	void AddTrigger(const trigger_entry& entry);
	bool HasTrigger(const std::string& trigName) const;
	// Matches a trigger by name and (full object match against the
	// node's O:Object* param). When parameter is non-NULL the entry's
	// integer payload (trigger_entry::parameter) must equal *parameter
	// too - used by Heard() to match a specific SHOUT number.
	bool HasTrigger(const std::string& trigName, trigger_params* triggerNode,
					const int32* parameter = NULL) const;
	Object* FindTrigger(const std::string& trigName) const;
	Object* LastTrigger() const;

	void PrintTriggers() const;
	void RemoveExpiredTriggers();
	void ClearTriggers();

	void SetInterruptable(const bool interrupt);
	bool IsInterruptable() const;

	void AddScript(::Script* script, SCRIPT_LEVEL level);
	::Script* ScriptAt(SCRIPT_LEVEL level) const;
	void RemoveScript(SCRIPT_LEVEL level);
	void ClearScripts();

	void Disable();

	void AddSpellEffect(SpellEffect* effect);

	void SetWaitTime(int32 time);

	virtual IE::point NearestPoint(const IE::point& start) const;

	void DestroySelf();
	bool ToBeDestroyed() const;

	static void SetDebug(bool debug);

protected:
	virtual ~Object();

private:
	void _UpdateTileCell();
	void _HandleScripting(int32 maxLevel);
	void _ExecuteScripts(int32 maxLevel);
	void _ExecuteAction();
	void _ApplySpellEffects();

	std::string fName;
	object_type fType;
	uint16 fGlobalID;

	int32 fTicks;
	int32 fTicksIdle;
	uint32 fScriptTicks;

	bool fVisible;
	bool fActive;
	bool fIsInterruptable;

	std::array< ::Script*, SCRIPT_LEVEL_COUNT> fScripts;
	int32 fWaitTime;

	action_params* fCurrentActionParams;
	action_state fActionState;
	std::list<action_params*> fActions;
	std::list<trigger_entry> fTriggers;
	Object* fLastTrigger;

	::Variables fVariables;

	std::list<SpellEffect*> fSpellEffects;

	AreaRoom* fArea;
	Region* fRegion;

	bool fDisabled;
	bool fToDestroy;

	static bool sDebug;
};

#endif // __OBJECT_H
