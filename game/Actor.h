#ifndef __ACTOR_H
#define __ACTOR_H

#include <jgame/Bitmap.h>
#include "IETypes.h"
#include "Object.h"
#include "PCStats.h"
#include "ITMResource.h"
#include "SPLResource.h"

#include <string>
#include <vector>

using namespace jgame;

const static uint32 kNumAnimations = 8;
const static uint32 kNumActions = 2;

struct CREColors;

// Weapon handedness/ranged category, used by the "Character" avatar-naming
// scheme (docs/iesdp-gh-pages/appendices/avatarnaming.htm): Action='A'
// detail digit 1 (1H) / 2 (2H) for a melee weapon, or Action='S' with an
// empty ("bow") / "x" ("crossbow") suffix for a ranged one. Unarmed (no
// weapon equipped) is one-handed melee - every field stays false.
struct WeaponAnimationType {
	bool isTwoHanded = false;
	bool isRanged = false;
	bool isCrossbow = false;
};

// What one attack with the weapon in hand looks like: the ability that
// rolls to hit/damage, whether it is fired from a distance and, if so,
// which inventory slot pays for each shot. See Actor::AttackProfile().
struct attack_profile {
	itm_ability ability;
	bool ranged = false;
	// Feet a ranged attack reaches (0 for melee).
	uint16 rangeFeet = 0;
	// CRE slot whose quantity drops by one per shot (the ammunition, or
	// the thrown weapon itself); -1 when nothing is spent.
	int32 spentSlot = -1;
	// Effects the hit carries besides its damage (a poisoned dagger,
	// flaming arrows): the weapon's own plus, for a launcher, its ammo's.
	std::vector<spl_effect> onHitEffects;
};

class Animation;
class AnimationFactory;
class AreaRoom;
namespace jgame { class Bitmap; }
class BCSResource;
class CREResource;
class ITMResource;
class Path;
class Region;
class Script;
class TileCell;
class TWODAResource;
class Actor : public Object {
public:
	Actor(IE::actor& actor);
	Actor(IE::actor& actor, CREResource* cre);
	Actor(const char* creName, IE::point position, int face);

	std::string LongName() const;
	// Overwrites the display name (fActor->name) - used by character
	// creation, where the scripting/lookup name stays "PLAYER1" but the
	// name shown above the sprite and in the UI is the player's choice.
	void SetLongName(const char* name);

	virtual void Print() const;

	CREResource *CRE() const;

	// The ARE actor struct this Actor aliases (fActor) - exposed
	// read-only so ARAResource can recognize which of its own table
	// entries a given Actor came from (ARAResource::IndexOfActorEntry())
	// without handing out write access to the struct itself. Not
	// necessarily one of that area's own entries - an actor spawned at
	// runtime (CreateCreature* etc.) owns a standalone struct instead
	// (fOwnsActor), never part of any ARE's own actor table to begin
	// with; IndexOfActorEntry() bounds-checks and returns -1 for those.
	const IE::actor* AreaActorEntry() const;

	const ::Bitmap* Bitmap() const;
	IE::rect Frame() const;

	// Always an IE::ORIENTATION_EXT_* (16-way) value, in every game - the
	// real engine (confirmed against GemRB) never quantizes an actor's
	// own facing to 8 values; only individual animation cycle banks do,
	// each in their own way (see animations/AnimationFactory.cpp).
	int Orientation() const;
	void SetOrientation(int o);
	void SetOrientation(const IE::point& toPoint);

	IE::point Position() const;
	// Moves the actor instantly. `triggerTravel` false is for placing a party
	// member on arrival in an area: standing inside a travel region then
	// doesn't take the party through it (only walking in does).
	void SetPosition(const IE::point& position, bool triggerTravel = true);

	IE::point Destination() const;
	void SetDestination(const IE::point &dest, bool ignoreSearchMap = false);
	void ClearDestination();

	// SETHOMELOCATION(P:Point*) - not consumed by anything yet (no
	// "return home" AI behavior exists in this engine), stored for
	// whenever that's added.
	IE::point HomeLocation() const;
	void SetHomeLocation(const IE::point& position);

	void Draw(AreaRoom* room) const;

	IE::point RestrictionDistance() const;
	virtual IE::point NearestPoint(const IE::point& start) const;

	bool IsWalking() const;

	void SetRegion(Region* region);
	Region* CurrentRegion() const;

	bool Spawned() const;

	bool InParty() const;
	// A party member or a global NPC (NPCRoster::Contains()): kept by the Game
	// itself, not by the area it happens to stand in.
	bool IsPersistent() const;

	// The area this actor stands in - kept up to date while it is placed
	// in a room, and remembered when that room goes away. Only meaningful
	// for a persistent actor, whose area may not be loaded.
	res_ref AreaName() const;
	void SetAreaName(const res_ref& name);

	// Recomputes the sprite colors from the CRE's current color bytes - after
	// the CRE's data was replaced (loading a save).
	void RefreshColors();
	bool HasColors() const { return fColors != NULL; }

	std::string ArmorAnimation() const;
	std::string WeaponAnimation() const;
	WeaponAnimationType EquippedWeaponAnimationType() const;

	// The paperdoll (PLT) resref for this actor's inventory screen - see
	// AnimationFactory::PaperdollName(). Empty if this actor has no
	// animation factory (shouldn't normally happen for a fully
	// initialized Actor).
	std::string PaperdollName() const;
	// Size letter of its paperdoll overlays, see AnimationFactory::PaperdollSizeCode().
	std::string PaperdollSizeCode() const;

	// CRE item slot of the weapon in hand - one of the four weapon
	// quickslots, chosen by the CRE's "selected weapon" word (a launcher
	// is selected through its ammunition, as the real games store it) -
	// or -1 when fighting bare-handed (fists selected or slot empty).
	int32 ActiveWeaponSlot() const;
	// Selects weapon quickslot `index` (0-3), or -1 for fists.
	bool SelectWeapon(int32 index);
	// The attack this actor makes right now: from the active weapon, or a
	// small fists profile. A launcher without ammunition falls back to
	// fists, as an empty quiver does in the real games.
	attack_profile AttackProfile() const;
	// STRMOD.2DA modifier for this creature's strength: column 0 to-hit,
	// 1 damage, 2 open doors, 3 weight allowance - with the exceptional
	// strength (18/xx) row added on top, as GemRB reads the two tables.
	static int32 StrengthBonus(CREResource* cre, int column);
	// DEXMOD.2DA's AC column: added to the AC, so negative is better.
	static int32 DexterityArmorClass(CREResource* cre);

	// Queues the SPELL action for a spell this creature has memorized
	// (resref like "SPWI304") at `target`, replacing what it was doing.
	void CastSpell(const res_ref& spell, Actor* target);
	// The three quick spell slots of the action bar (an empty resref means
	// unassigned) - saved with the party in the GAM.
	static const uint32 kNumQuickSpells = 3;
	res_ref QuickSpell(uint32 index) const;
	void SetQuickSpell(uint32 index, const res_ref& spell);
	// Queues USEITEMSLOT for the item in `slot` at `target`.
	void UseItem(uint32 slot, Actor* target);

	// Spends one unit of `slot`'s quantity (removing the item when it runs
	// out). Used for arrows/bolts/bullets and thrown weapons.
	void ConsumeFromSlot(uint32 slot);

	// Resolves the item in the active weapon slot (see ActiveWeaponSlot()).
	// Returns NULL when fighting bare-handed (caller should fall back to
	// fists). Like any other resource fetched via
	// ResourceManager, the caller must gResManager->ReleaseResource() it.
	ITMResource* EquippedWeapon() const;

	// Adds a new item (by resref) to this actor's inventory, in the first
	// free general-inventory slot (15-34, per SLOTS.IDS). Returns false
	// (logging why) if the item resource doesn't exist, or if the CRE's
	// on-disk Items table/inventory slots have no free entry - this
	// engine doesn't grow a CRE's item table, so this only works while
	// the creature has spare capacity (most placed creatures do).
	// Special case: MISC07 ("Gold Pieces", the fixed resref both BG1 and
	// BG2 use for a gold stack sitting on the ground/in a container -
	// see Core::AddPartyGold()'s own comment) never touches a slot at
	// all - it credits the shared party gold pool instead, same as the
	// real games.
	bool AddItem(const res_ref& itemName, uint16 quantity = 1);
	// Same, but keeps the whole item as it is (charges, identified flag...)
	// - for moving an existing item between inventories/containers.
	bool AddItem(const IE::item& item);
	// Marks the item in `slot` as identified. False if the slot is empty.
	bool IdentifyItemInSlot(uint32 slot);

	// Removes one item (by resref, wherever it currently sits - equipped
	// or not) from this actor's inventory. Returns false if not found.
	bool RemoveItem(const res_ref& itemName);

	// Removes whatever occupies the given CRE item slot, handing back its
	// full IE::item (name + quantities) in `out`. Returns false for an
	// empty/invalid slot. Used to drop an item onto the area floor.
	bool TakeItemFromSlot(uint32 slot, IE::item& out);

	// Removes every item in every inventory slot (equipped or not) - no
	// "item lying on the ground" object type exists in this engine, so
	// (unlike the real DropInventory()) nothing is placed anywhere; this
	// is really a destroy-everything operation. Used by both DROPINVENTORY
	// and DESTROYALLEQUIPMENT, which are equivalent under this
	// simplification.
	void ClearInventory();

	// Moves every item in every inventory slot (equipped or not) to
	// target's inventory. An item target has no room for (Items table or
	// general slots full) is skipped and stays with this actor instead of
	// stopping the whole transfer.
	void GiveAllItemsTo(Actor* target);

	// Moves an already-owned item (by resref) into its default slot for
	// its ITM type (weapon -> "weapon 1", armor -> armor slot, etc - see
	// the .cpp for the full mapping). Returns false if the actor doesn't
	// have the item, or its default slot is already occupied.
	bool EquipItem(const res_ref& itemName);

	// Moves whatever is in `slot` back to a free general-inventory slot.
	// Returns false if the slot is empty, or there's no free slot to
	// move it to.
	bool UnequipSlot(uint32 slot);

	// Moves the item in `fromSlot` into `toSlot` (both are CRE item-array
	// indices, see CreResource.h's kSlot* constants). If `toSlot` already
	// holds an item the two are swapped. Fails (returns false, leaving
	// both slots untouched) if `fromSlot` is empty, or if either item's
	// ITM type isn't allowed in the slot it would end up in (e.g. armor
	// into a weapon slot). Recomputes appearance when an equipment slot
	// is involved. This is the low-level move behind the inventory GUI's
	// drag/drop; unlike EquipItem() it takes an explicit destination and
	// can swap.
	bool MoveItemToSlot(uint32 fromSlot, uint32 toSlot);

	bool IsEqual(const Actor* object) const;

	bool IsEnemyOf(const Actor* object) const;
	bool IsName(const char* name) const;
	bool IsClass(int c) const;
	bool IsRace(int race) const;
	bool IsGender(int gender) const;
	bool IsGeneral(int general) const;
	bool IsSpecific(int specific) const;
	bool IsAlignment(int alignment) const;
	bool IsEnemyAlly(int ea) const;
	void SetEnemyAlly(int ea);
	bool IsState(int state) const;

	// Subtracts amount from the current hit points (clamped at 0). If this
	// brings HP to 0 and the actor isn't already dead, also transitions it
	// to STATE_DEAD (animation + death variable) - see the .cpp for
	// details. Used by both melee (AttackTarget()) and spell damage
	// (SpellEffect.cpp's opcode #12 handler), so death handling only
	// lives in one place. `killer`, if the blow kills and it is a party member,
	// gets the kill in its statistics.
	void ApplyDamage(int32 amount, Actor* killer = nullptr);

	// What the Information window shows (only a party member has any).
	PCStats& Stats() { return fStats; }
	const PCStats& Stats() const { return fStats; }

	// Adds `amount` to this creature's total XP (CRE()->Experience()); when
	// that first makes a level-up possible the message log says so.
	void GainExperience(uint32 amount);
	// Whether the experience reaches a level above the current one in some
	// class (XPLEVEL.2DA), and the level-up itself (the Record screen's Level
	// Up button): see the .cpp for what it changes. LevelUp() returns false if
	// there was nothing to gain.
	bool CanLevelUp() const;
	bool LevelUp();

	bool MatchNode(object_params* node) const;

	Actor* ResolveIdentifier(const int identifier) const;

	// Resolves one to-hit + damage attack against target right now (see
	// the .cpp for the formula). Callers are responsible for their own
	// round pacing - see AttackCooldown()/SetAttackCooldown() below,
	// used by RunActionAttack() (scripting/Actions.cpp) so this doesn't
	// fire every single engine tick.
	void AttackTarget(Actor* object);

	// Armor class against a weapon damage type (ITM offset 0x1c; 0 = none in
	// particular): the CRE's AC and modifiers plus dexterity and what the worn
	// items give. Lower is better; weapons in hand aren't counted.
	int16 ArmorClass(uint16 damageType = 0) const;

	// The d20 roll this actor needs to hit target with the weapon in hand.
	int32 ToHitRoll(Actor* target) const;

	// Ticks remaining before this actor's next attack is allowed to
	// resolve; sender-side round pacing lives in the caller (see
	// RunActionAttack()), not in AttackTarget() itself.
	int32 AttackCooldown() const;
	void SetAttackCooldown(int32 ticks);

	void IncrementNumTimesTalkedTo();
	void SetNumTimesTalkedTo(uint32 num);
	uint32 NumTimesTalkedTo() const;

	// What a click on an Actor should do when the player picked it
	// explicitly (the action bar's Talk/Attack modes) rather than leaving
	// it to the target's allegiance (CLICK_DEFAULT: talk to friends,
	// attack enemies).
	enum ClickIntent { CLICK_DEFAULT, CLICK_TALK, CLICK_ATTACK, CLICK_DEFEND };
	virtual void ClickedOn(Object* target, ClickIntent intent = CLICK_DEFAULT);

	void Shout(int number);

	void SetFlying(bool fly);
	bool IsFlying() const;

	void Select(bool select);
	bool IsSelected() const;

	bool CanSee(Object* target);

	bool IsReachable(const IE::point& pt) const;

	virtual void Update(bool scripts);

	int AnimationAction() const;
	void SetAnimationAction(int action);

	void UpdateAnimation(bool ignoreBlocks);
	// Forces the world sprite to be rebuilt on the next UpdateAnimation()
	// - call after something that changes the actor's look but not its
	// orientation/action (e.g. equipping armor or a weapon).
	void InvalidateAnimation();
	bool MoveToNextPointInPath(bool ignoreBlocks);

	void SetText(const std::string& string);
	std::string Text() const;

	bool EvaluateDialogTriggers(std::vector<trigger_params*>& triggers);

	static bool PointPassableTrue(const IE::point& point) { return true; };

private:
	virtual ~Actor();

	void _ClearItemSlot(uint32 slot);
	int32 _ToHitRoll(const attack_profile& profile, Actor* target) const;

	IE::actor *fActor;
	AnimationFactory* fAnimationFactory;
	Animation* fCurrentAnimation;
	// Equipped weapon's overlay, drawn on top of fCurrentAnimation at the
	// same position - NULL whenever the current action doesn't show one
	// (see AnimationFactory::WeaponOverlayFor()). Rebuilt/advanced in
	// lockstep with fCurrentAnimation in UpdateAnimation().
	Animation* fWeaponAnimation;
	int fAnimationAction;
	int fNextAnimationAction;
	bool fAnimationValid;
	bool fAnimationAutoSwitchOnEnd;

	CREResource *fCRE;
	bool fOwnsActor;

	CREColors* fColors;

	bool fFlying;
	bool fSelected;

	bool fAttacking;
	int32 fAttackCooldown;
	res_ref fQuickSpells[kNumQuickSpells];

	Path* fPath;
	int fSpeed;

	Region* fRegion;
	bool fLevelUpAnnounced;

	// Debounces Actor::_UpdateRegions()'s own worldmap-exit check the
	// same way fRegion above debounces travel Regions: without it,
	// simply standing on a "worldmap exit" search-map cell (not just
	// freshly walking onto one) re-fires every tick.
	bool fOnWorldmapExit;

	res_ref fAreaName;

	std::string fText;

	int fSelectedRadius;
	int fSelectedRadiusStep;

	IE::point fHomeLocation = { 0, 0 };

	void _Init();
	void _HandleScripts();
	void _SetPositionPrivate(const IE::point& point, bool triggerTravel = true);

	::Script* _ExtractScript(const res_ref& scriptName);
	void _SetOrientation(const IE::point& nextPoint);
	void _DrawActorText(AreaRoom* room) const;
	void _DrawActorName(AreaRoom* room) const;
	// The rendered "Long name (RESREF)" label, rebuilt only when the name it
	// was built from changes instead of on every frame.
	mutable ::Bitmap* fNameBitmap = NULL;
	mutable uint32 fNameBitmapStrRef = 0;
	mutable std::string fNameBitmapName;
	mutable std::string fNameBitmapLongName;
	void _DrawActorPath(AreaRoom* room) const;
	void _DrawCircle(AreaRoom* room) const;
	PCStats fStats;
	void _HandleColors();
	uint8 _GetRandomColor(TWODAResource* resource, uint8 index) const;

	void _UpdateRegions(bool triggerTravel = true);

};

struct ZOrderSorter {
	bool operator()(Actor* const& actor1, Actor* const& actor2) const {
		return actor1->Position().y < actor2->Position().y;
	}
};

#endif //__ACTOR_H
