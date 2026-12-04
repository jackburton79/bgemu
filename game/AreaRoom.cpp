#include "AreaRoom.h"

#include "Actor.h"
#include "Animation.h"
#include "AreaResource.h"
#include "BackMap.h"
#include "BamResource.h"
#include "BCSResource.h"
#include "BmpResource.h"
#include <jgame/Bitmap.h>
#include "Container.h"
#include "Control.h"
#include "Core.h"
#include "CreResource.h"
#include "Door.h"
#include "Effect.h"
#include "ActionBar.h"
#include "Game.h"
#include "NPCRoster.h"
#include "SavedGame.h"
#include "GameTimer.h"
#include "Graphics.h"
#include <jgame/Keyboard.h>
#include <jgame/GraphicsEngine.h>
#include "GUI.h"
#include "ITMResource.h"
#include "Label.h"
#include <jgame/Log.h>
#include "MOSResource.h"
#include "Party.h"
#include "PathFind.h"
#include <jgame/Polygon.h>
#include "Region.h"
#include "ResManager.h"
#include "SearchMap.h"
#include "Script.h"
#include "TextArea.h"
#include "TextSupport.h"
#include "TileCell.h"
#include "TisResource.h"
#include "WedResource.h"
#include "WMAPResource.h"

#include <algorithm>
#include <assert.h>
#include <cmath>
#include <filesystem>
#include <iostream>
#include <limits.h>
#include <map>
#include <sstream>
#include <stdexcept>

using namespace jgame;


// Where AreaRoom checkpoints an area's own ARE data (see
// ARAResource::WriteToFile()'s own comment) every time it's left: under
// SavedGame::Directory(), next to the saves. A single directory for
// the session's entire lifetime, regardless of which save (if any) is
// currently loaded - matching real IE's own single cache directory:
// a save's own .SAV archive is extracted into that cache wholesale
// on load and re-archived from it on save, rather than the cache itself
// ever being redirected to somewhere save-specific.
// Game::Save()/Load() copy this directory's contents
// to/from a specific save's own ".arecache" directory (see their own
// comments) instead - AreaRoom itself always reads/writes here.
static std::string
_AreaCheckpointPath(const char* areaName)
{
	std::string path = AreaRoom::AreaCheckpointDir();
	path.append("/").append(areaName).append(".ARE");
	return path;
}


/* static */
std::string
AreaRoom::AreaCheckpointDir()
{
	return Game::Get()->Saves().Directory() + "/current/arecache";
}


/* static */
void
AreaRoom::ClearAreaCheckpoints()
{
	std::error_code error;
	std::filesystem::remove_all(AreaCheckpointDir(), error);
}


// Small per-member spawn offsets (not a real formation scatter, just enough
// to land each member of a group on its own search-map cell instead of
// stacking on one) - shared by the entrance-placement loop below and by
// _SpreadPoint(), used for a multi-selection group command (see its own
// comment for why stacking is a real problem, not just cosmetic).
static const IE::point kSpawnOffsets[] = {
	{ 0, 0 }, { 16, 12 }, { -16, -12 }, { 16, -12 }, { -16, 12 }, { 32, 0 }
};
static const size_t kSpawnOffsetCount = sizeof(kSpawnOffsets) / sizeof(kSpawnOffsets[0]);


// A point near `origin` for the `index`-th member of a group command
// (MOVETOPOINT from a multi-selection click) - tries kSpawnOffsets[index],
// falls back to `origin` itself if the index is out of the table's range or
// the offset cell isn't passable. Not a real formation (no shape, no facing,
// no follow-the-leader while walking) - just enough of one that a handful of
// members each queuing their own MOVETOPOINT for the same click don't all
// path onto the identical cell (see the entrance-placement loop above this
// same table for the SEGV that stacking caused there).
static IE::point
_SpreadPoint(const IE::point& origin, uint32 index, ::SearchMap* searchMap)
{
	if (index == 0 || index >= kSpawnOffsetCount)
		return origin;
	IE::point offsetPoint = {
		int16(origin.x + kSpawnOffsets[index].x),
		int16(origin.y + kSpawnOffsets[index].y)
	};
	if (searchMap != NULL && searchMap->IsPointPassable(offsetPoint.x, offsetPoint.y))
		return offsetPoint;
	return origin;
}


AreaRoom::AreaRoom(const res_ref& areaName, const char* longName,
					const char* entranceName)
	:
	fWed(NULL),
	fArea(NULL),
	fBackMap(NULL),
	fBlitMask(NULL),
	fHeightMap(NULL),
	fLightMap(NULL),
	fSearchMap(NULL),
	fMouseOverObject(NULL),
	fDrawSearchMap(0),
	fDrawOverlays(true),
	fDrawPolygons(false),
	fDrawAnimations(true),
	fShowingConsole(false)
{
	SetName(areaName.CString());
	fLongName = longName;

	std::cout << "Room::Load(" << areaName.CString() << ")" << std::endl;

	// Revisiting an area left earlier this session: reuse its own
	// ARAResource (kept alive, not released, by _UnloadArea() below)
	// instead of a fresh parse - see Game::AreaCache's own comment for
	// why (door/actor-placement state living directly in that resource
	// would otherwise reset to the file's static defaults every time).
	Game::AreaCache::CachedArea& cache =
		Game::Get()->GetAreaCache()->areas[areaName];
	// Captured before cache.area is (maybe) consumed below - controls
	// which branch _LoadActors() takes (restore cached Actor* objects
	// verbatim, vs. parse fresh ones from fArea) - true only for this
	// in-memory hit, never for the on-disk-checkpoint case just below:
	// a checkpoint file only carries the ARE's own raw actor/door table
	// bytes (see ARAResource::WriteToFile()), not live C++ Actor objects
	// (their own HP/inventory/etc.) - so that case still needs a fresh
	// ARAResource::GetActorAt() parse, just one that now reads back
	// whatever was checkpointed instead of the pristine on-disk default.
	const bool revisited = (cache.area != NULL);
	if (revisited) {
		fArea = cache.area;
		cache.area = NULL;
	} else {
		// No in-memory hit (first load this process run, or after a
		// restart) - try this area's own on-disk checkpoint (written by
		// _UnloadArea() below every time it was previously left, see
		// ARAResource::WriteToFile()'s own comment) before falling back
		// to the pristine KEY/BIF resource.
		ARAResource* checkpoint = new ARAResource(areaName);
		checkpoint->Acquire();
		if (checkpoint->LoadFromFile(_AreaCheckpointPath(Name()).c_str())) {
			fArea = checkpoint;
		} else {
			// ARAResource's destructor is private (Referenceable-managed,
			// like every other Resource) and only ResourceManager is a
			// friend of it - Release() alone (Resource doesn't auto-
			// delete on its own, see Resource : public Referenceable)
			// would just leak it. Safe to route through
			// ReleaseResource() even though this one was never
			// registered via GetResource() - it just won't find
			// anything to also erase from the resource cache.
			gResManager->ReleaseResource(checkpoint);
			fArea = gResManager->GetARA(Name());
		}
	}
	if (fArea == NULL)
		throw std::runtime_error("CANNOT LOAD AREA");

	_InitWed();

	try {
		_SetupGUI();
	} catch (...) {
		// TODO: Delete other loaded stuff
		gResManager->ReleaseResource(fArea);
		fArea = NULL;
		throw;
	}

	Core::Get()->RegisterObject(this);

	_InitVariables();
	_InitAnimations();
	_InitRegions();
	_LoadActors(revisited);
	_InitDoors();
	_InitContainers();
	_InitBlitMask();

	// Loose items dropped on this area's floor on an earlier visit this
	// session (see Game::AreaCache / _UnloadArea()).
	fGroundPiles = std::move(cache.groundPiles);
	cache.groundPiles.clear();

	IE::point point = { 0, 0 };
	IE::entrance entrance;
	if (_GetEntrance(entranceName, entrance)) {
		point.x = entrance.x;
		point.y = entrance.y;
	}

	SetAreaOffsetCenter(point);

	// Every party member needs a real position in this area, not just
	// the lead - a member left at whatever position it had in the
	// *previous* area (only ActorAt(0) was ever repositioned here) can
	// easily land outside this area's own bounds, which
	// GraphicsEngine::BlitBitmapWithMask() doesn't defend against (no
	// clamping against the mask bitmap's own dimensions) - a real,
	// reproduced SEGV in AreaRoom::_DrawActors() right after entering a
	// new area via a script-driven area change (LEAVEAREALUA), where a
	// non-lead party member (e.g. Imoen) still had a stale position from
	// the area just left.
	//
	// Small per-member spawn offsets (not a real formation scatter, just
	// enough to land each member on its own search-map cell): the leader
	// keeps the exact entrance point, everyone else tries a nearby offset
	// and only falls back to the shared point if that offset isn't
	// passable. Landing every member on the *identical* cell (the
	// original, simpler version of this fix) left them stacked on one
	// shared, single search-map cell - since SearchMap::SetPoint()/
	// ClearPoint() track "blocked" per cell, not per occupant, an actor
	// leaving that cell clears it out from under whichever other member
	// is still standing there, and in a tight passage (e.g. AR0810's own
	// entry corridor, right past Door0810) that stacking left the
	// trailing member with no free adjacent cell to path through at all
	// - reported by the user as movement blocked right after arriving.
	Party* party = Game::Get()->Party();
	Game::TempState* tempState = Game::Get()->GetTempState();
	for (uint16 a = 0; a < party->CountActors(); a++) {
		Actor* member = party->ActorAt(a);
		if (member == NULL)
			continue;

		// A member that asked for a spot (LEAVEAREALUA's point and face)
		// gets exactly that one, not an entrance spawn.
		auto placement = tempState->partyPlacements.find(member->GlobalID());
		if (placement != tempState->partyPlacements.end()) {
			// Real scripts give every member the same point: spread
			// those that would stack, as the entrance spawn below does.
			IE::point spot = placement->second.position;
			for (uint16 b = 0; b < a && a < kSpawnOffsetCount; b++) {
				if (party->ActorAt(b)->Position() != spot)
					continue;
				IE::point offsetPoint = {
					int16(spot.x + kSpawnOffsets[a].x),
					int16(spot.y + kSpawnOffsets[a].y)
				};
				if (fSearchMap != NULL
						&& fSearchMap->IsPointPassable(offsetPoint.x, offsetPoint.y))
					spot = offsetPoint;
				break;
			}
			member->SetPosition(spot, false);
			if (placement->second.orientation >= 0)
				member->SetOrientation(placement->second.orientation);
			if (a == 0)
				SetAreaOffsetCenter(spot);
			continue;
		}

		IE::point memberPoint = point;
		if (a > 0 && a < kSpawnOffsetCount) {
			IE::point offsetPoint = {
				int16(point.x + kSpawnOffsets[a].x),
				int16(point.y + kSpawnOffsets[a].y)
			};
			if (fSearchMap != NULL
					&& fSearchMap->IsPointPassable(offsetPoint.x, offsetPoint.y))
				memberPoint = offsetPoint;
		}
		member->SetPosition(memberPoint, false);
	}

	tempState->partyPlacements.clear();

	Actor* player = party->ActorAt(0);
	if (player != NULL)
		SelectActor(player);

	::Script* roomScript = Core::Get()->ExtractScript(fArea->ScriptName());
	AddScript(roomScript, SCRIPT_LEVEL_DEFAULT);
}


AreaRoom::~AreaRoom()
{
	_UnloadArea();
}


// See this method's own declaration comment (AreaRoom.h) - shared by the
// constructor and Resume().
void
AreaRoom::_SetupGUI()
{
	GraphicsEngine::Get()->SetWindowCaption(Name());

	GUI* gui = GUI::Get();
	gui->Clear();

	if (!gui->Load("GUIW"))
		throw std::runtime_error("CANNOT LOAD GUIW");

	gui->ShowWindow(uint16(-1));
	::Window* window = gui->GetWindow(uint16(-1));

	GUI::Get()->Show();
	if (!Core::Get()->CutsceneMode())
		GUI::Get()->ShowHUD();

	if (window != NULL) {
		fSavedControl = window->ReplaceControl((uint32)-1, this);
		Label* label = dynamic_cast<Label*>(window->GetControlByID(268435459));
		if (label != NULL)
			label->SetText(fLongName);
	}

	// The HUD (just rebuilt by gui->Load("GUIW") above) needs its
	// portrait bar filled from the party.
	Game::Get()->RefreshHUDPortraits();

	GUI::Get()->ShowWindow(999);
}


/* virtual */
void
AreaRoom::Resume()
{
	_SetupGUI();
}


WEDResource*
AreaRoom::WED() const
{
	return fWed;
}


ARAResource*
AreaRoom::AREA() const
{
	return fArea;
}


void
AreaRoom::ReloadArea()
{
	if (fWed != NULL) {
		gResManager->ReleaseResource(fWed);
		fWed = NULL;
	}

	_InitWed();
}


GFX::rect
AreaRoom::AreaRect() const
{
	// Complete map rect, starting at 0, 0
	GFX::rect rect;
	rect.x = rect.y = 0;
	rect.w = fBackMap->Width() * TILE_WIDTH;
	rect.h = fBackMap->Height() * TILE_HEIGHT;

	return rect;
}


::BackMap*
AreaRoom::BackMap() const
{
	return fBackMap;
}


::SearchMap*
AreaRoom::SearchMap() const
{
	return fSearchMap;
}


/* virtual */
void
AreaRoom::Update(bool runScripts)
{
	Object::Update(runScripts);

	// TODO: other objects
	ActorsList::iterator i;
	for (auto& actor : fActors) {
		actor->Update(runScripts);
	}

	_CleanDestroyedObjects();
}


/* virtual */
void
AreaRoom::Draw()
{
	GraphicsEngine* gfx = GraphicsEngine::Get();

	GFX::rect mapRect = rect_to_gfx_rect(VisibleMapArea());

	bool paused = Core::Get()->IsPaused();
	assert(fBackMap != NULL);
	fBackMap->Update(mapRect, fDrawOverlays);

	if (fDrawAnimations) {
		Timer* timer = Timer::Get("ANIMATIONS");
		bool advance = timer != NULL && timer->Expired() && !paused;
		_DrawAnimations(advance);
	}

	_DrawActors();
	_DrawGroundPiles();
	_DrawEffects();

	if (fDrawPolygons)
		_DrawPolygons(mapRect);

	if (fMouseOverObject.Target() != NULL) {
		::Outline outline = fMouseOverObject.Target()->Outline();
		GFX::Color rgbColor = outline.Color();
		uint32 color = fBackMap->Image()->MapRGBColor(rgbColor.r, rgbColor.g, rgbColor.b);
		fBackMap->Image()->Lock();
		if (outline.Type() == Outline::OUTLINE_RECT) {
			GFX::rect rect = rect_to_gfx_rect(outline.Rect());
			ConvertFromArea(rect);
			fBackMap->Image()->StrokeRect(rect, color);
		} else {
			::Polygon polygon = outline.Polygon();
			fBackMap->Image()->StrokePolygon(polygon, color,
											-mapRect.x, -mapRect.y);
		}
		fBackMap->Image()->Unlock();
	}

	// One destination marker per selected, currently-walking member (not
	// just the primary) - the most direct on-screen proof a multi-select
	// group move actually sent everyone somewhere, not just SelectedActor().
	for (const Reference<Actor>& selected : fSelectedActors) {
		Actor* actor = selected.Target();
		if (actor == NULL || !actor->IsWalking())
			continue;
		IE::point mapOffset = { mapRect.x, mapRect.y };
		IE::point destination = actor->Destination() - mapOffset;

		fBackMap->Image()->Lock();
		uint32 color = fBackMap->Image()->MapRGBColor(0, 255, 0);
		fBackMap->Image()->StrokeCircle(destination.x, destination.y, 10, color);
		fBackMap->Image()->Unlock();
	}

	GFX::rect screenArea = Control::Frame();
	gfx->BlitToScreen(fBackMap->Image(), NULL, &screenArea);

	_DrawSearchMap(mapRect);

	// The drag-select rectangle in progress (MouseDown()/MouseMoved()'s own
	// comment on the coordinate space) - drawn straight onto the screen,
	// same convention _DrawSearchMap() already uses for its own overlay.
	if (fDragging) {
		GFX::rect box(std::min(fDragOrigin.x, fDragCurrent.x),
			std::min(fDragOrigin.y, fDragCurrent.y),
			(uint16)std::abs(fDragCurrent.x - fDragOrigin.x),
			(uint16)std::abs(fDragCurrent.y - fDragOrigin.y));
		Bitmap* screen = gfx->ScreenBitmap();
		screen->StrokeRect(box, screen->MapRGBColor(0, 255, 0));
	}
}


void
AreaRoom::MouseDown(IE::point point)
{
	// A target-mode click (Talk/Attack/Defend/Cast/Use armed from the
	// action bar) always fires right away - there's nothing to drag-select
	// while picking a target.
	if (Game::Get()->Bar().CurrentTargetMode() != ActionBar::TARGET_NONE) {
		IE::point areaPoint = point;
		ConvertFromScreen(areaPoint);
		ConvertToArea(areaPoint);
		_HandleClickAt(areaPoint);
		// The MouseUp() that follows this same click (no capture set, so
		// it still reaches us via a fresh hit-test) must not dispatch a
		// second click for it - see fAwaitingMouseUp's own comment.
		fAwaitingMouseUp = false;
		return;
	}

	// Deferred to MouseUp() (see its own comment) so a plain click and a
	// drag-select can be told apart. `point` stays in the control-local
	// space Control::ConvertFromScreen() produces (not converted to area
	// coordinates yet) - the same space Draw() uses for its own screen
	// overlays, so the in-progress selection box can be drawn directly
	// from fDragOrigin/fDragCurrent without any further conversion.
	// Captured so MouseMoved()/MouseUp() keep reaching this room even if
	// the drag briefly leaves its frame (same pattern Scrollbar's own
	// thumb-drag already uses).
	ConvertFromScreen(point);
	fDragOrigin = point;
	fDragCurrent = point;
	fDragging = false;
	fDragAdditive = Keyboard::IsShiftPressed();
	fAwaitingMouseUp = true;
	if (fWindow != NULL)
		fWindow->SetMouseCapture(this);
}


void
AreaRoom::MouseUp(IE::point point)
{
	if (fWindow != NULL)
		fWindow->SetMouseCapture(NULL);

	if (!fAwaitingMouseUp)
		return;
	fAwaitingMouseUp = false;

	if (fDragging) {
		ConvertFromScreen(point);
		fDragCurrent = point;

		IE::point areaStart = fDragOrigin;
		IE::point areaEnd = fDragCurrent;
		ConvertToArea(areaStart);
		ConvertToArea(areaEnd);
		_FinishDragSelect(areaStart, areaEnd, fDragAdditive);
		fDragging = false;
		return;
	}

	fDragging = false;
	ConvertFromScreen(point);
	ConvertToArea(point);
	_HandleClickAt(point);
}


void
AreaRoom::ClickAt(IE::point areaPoint)
{
	_HandleClickAt(areaPoint);
}


void
AreaRoom::DragSelectAt(IE::point areaStart, IE::point areaEnd, bool additive)
{
	_FinishDragSelect(areaStart, areaEnd, additive);
}


// Defend picks a friend to stand by; Talk and Attack take anyone.
static bool
_IsValidTarget(Actor* actor, ActionBar::TargetMode mode)
{
	if (mode != ActionBar::TARGET_DEFEND)
		return true;
	return actor->CRE()->EnemyAlly() < IDTable::EnemyAllyValue("EVILCUTOFF");
}


void
AreaRoom::_HandleClickAt(IE::point point)
{
	// Talk/Attack/Defend picked on the action bar: this click chooses whom
	// (a living creature other than the one acting) - or, anywhere else,
	// just cancels the mode.
	const ActionBar::TargetMode mode = Game::Get()->Bar().CurrentTargetMode();
	if (mode != ActionBar::TARGET_NONE) {
		Game::Get()->Bar().SetTargetMode(ActionBar::TARGET_NONE);
		int32 unused = -1;
		Actor* actor = dynamic_cast<Actor*>(_ObjectAtPoint(point, unused));
		if (mode == ActionBar::TARGET_CAST || mode == ActionBar::TARGET_USE_ITEM) {
			if (actor != NULL)
				Game::Get()->Bar().CastSpellAt(actor);
			return;
		}
		if (actor != NULL && !actor->IsState(STATE_DEAD) && _IsValidTarget(actor, mode)) {
			Actor::ClickIntent intent = Actor::CLICK_ATTACK;
			if (mode == ActionBar::TARGET_TALK)
				intent = Actor::CLICK_TALK;
			else if (mode == ActionBar::TARGET_DEFEND)
				intent = Actor::CLICK_DEFEND;

			if (mode == ActionBar::TARGET_TALK) {
				// Only one party member can hold a conversation at a time
				// (Game::InitiateDialog() asserts as much) - the primary
				// selected member speaks, same as a plain click on a
				// friendly NPC below.
				Actor* primary = SelectedActor();
				if (primary != NULL && primary != actor) {
					primary->ClearActionList();
					primary->ClickedOn(actor, intent);
				}
			} else {
				ActorsList selected;
				GetSelectedActors(selected);
				for (Actor* member : selected) {
					if (member == actor)
						continue;
					member->ClearActionList();
					member->ClickedOn(actor, intent);
				}
			}
		}
		return;
	}

	// Same detection MouseMoved() uses for the hover cursor/outline, so
	// what you see under the cursor is always what you click - no
	// separate, possibly-disagreeing lookup per object type here.
	int32 cursor = -1;
	Object* target = _ObjectAtPoint(point, cursor);

	// Clicking a party member's own avatar selects them (replacing the
	// selection), same as clicking their HUD portrait - shift-click
	// instead adds/removes just that one. Neither touches anyone's
	// current action queue, unlike every other click below (a new
	// command always supersedes whatever the actor(s) were doing).
	if (Actor* clickedMember = dynamic_cast<Actor*>(target)) {
		if (clickedMember->InParty()) {
			if (Keyboard::IsShiftPressed())
				ToggleSelected(clickedMember);
			else
				SelectActor(clickedMember);
			return;
		}
	}

	ActorsList selected;
	GetSelectedActors(selected);
	for (Actor* member : selected)
		member->ClearActionList();

	if (Region* region = dynamic_cast<Region*>(target)) {
		// Regions aren't dispatched through Object::ClickedOn() below -
		// travel/info are area-level concerns (change area, show a
		// message), not something the clicked-on object itself does.
		for (Actor* member : selected)
			member->ClickedOn(region);
		if (region->Type() == IE::REGION_TYPE_TRAVEL) {
			// Walk there instead of transitioning instantly - clicking
			// anywhere in the region's (often generously sized) polygon
			// used to change area on the spot, letting the party leave
			// through an exit whose door was still shut just by clicking
			// a bit to the side of the door itself. The actual area
			// change now only happens once a party member's position
			// genuinely enters the region polygon while walking (see
			// Actor::_UpdateRegions()), so anything actually blocking the
			// way there (a closed door, ...) naturally prevents it.
			_QueueMoveToPoint(point);
		} else if (region->Type() == IE::REGION_TYPE_INFO) {
			int32 strRef = region->InfoTextRef();
			std::string text = IDTable::GetDialog(strRef);
			// TODO: This shows the message at the correct point, but
			// scrolling the view scrolls also the text message
			// We could reuse the Actor's text (but we would need to move it to Object instead)
			if (strRef >= 0)
				GUI::Get()->DisplayMessage(region, text);
		}
		return;
	}

	if (target != NULL) {
		// Actor::ClickedOn() already dispatches on the clicked object's
		// own type (Door: walk up + open, Actor: dialog or attack,
		// Container: walk up + auto-loot). A friendly, living creature
		// starts a conversation (its own CLICK_DEFAULT rule) - only one
		// party member can hold one at a time (Game::InitiateDialog()
		// asserts as much), so only the primary selected member walks up
		// to it; a hostile creature, a corpse, or a door/container is
		// safe for the whole selection (attack, loot, or open - none of
		// those opens a second dialog).
		Actor* targetActor = dynamic_cast<Actor*>(target);
		const bool startsDialog = targetActor != NULL && !targetActor->IsState(STATE_DEAD)
			&& targetActor->CRE()->EnemyAlly() < IDTable::EnemyAllyValue("EVILCUTOFF");
		if (startsDialog) {
			Actor* primary = SelectedActor();
			if (primary != NULL && primary != target)
				primary->ClickedOn(target);
		} else {
			for (Actor* member : selected) {
				if (member != target)
					member->ClickedOn(target);
			}
		}
		return;
	}

	// A loose pile dropped on the floor: the selected party member loots
	// it. No walk-to-pile yet (declared simplification) - pickup is
	// immediate on click.
	int32 pileIndex = GroundPileAtPoint(point);
	if (pileIndex >= 0) {
		if (Actor* primary = SelectedActor())
			PickUpGroundPile((size_t)pileIndex, primary);
		return;
	}

	_QueueMoveToPoint(point);
}


void
AreaRoom::_QueueMoveToPoint(IE::point point)
{
	ActorsList selected;
	GetSelectedActors(selected);
	for (uint32 i = 0; i < selected.size(); i++) {
		Actor* member = selected[i];
		action_params* params = new action_params;
		strcpy(params->Second()->name, member->Name());
		params->where = _SpreadPoint(point, i, fSearchMap);
		params->id = 23; // MOVETOPOINT
		member->AddAction(params);
		params->Release();
	}
}


// The cursor to show over `hovered` while the action bar's `mode` waits for
// a click: the mode's own cursor over a creature it can act on, "no way"
// anywhere else.
static int32
_TargetModeCursor(ActionBar::TargetMode mode, Actor* hovered, Actor* selected)
{
	if (hovered == NULL)
		return IE::CURSOR_NOWAY;

	switch (mode) {
		case ActionBar::TARGET_CAST:
		case ActionBar::TARGET_USE_ITEM:
			// Spells and items may be aimed at anyone, the caster included.
			return IE::CURSOR_CAST;

		case ActionBar::TARGET_TALK:
		case ActionBar::TARGET_ATTACK:
		case ActionBar::TARGET_DEFEND:
			if (hovered->IsState(STATE_DEAD) || hovered == selected
					|| !_IsValidTarget(hovered, mode))
				return IE::CURSOR_NOWAY;
			if (mode == ActionBar::TARGET_TALK)
				return IE::CURSOR_TALK;
			if (mode == ActionBar::TARGET_DEFEND)
				return IE::CURSOR_DEFEND;
			return IE::CURSOR_ATTACK;

		case ActionBar::TARGET_NONE:
			break;
	}
	return IE::CURSOR_NOWAY;
}


void
AreaRoom::MouseMoved(IE::point point, uint32 transit)
{
	if (fWindow != NULL && fWindow->HasMouseCapture()) {
		// A drag-select in progress (see MouseDown()'s own comment): only
		// actually "start" dragging once the pointer has moved a few
		// pixels, so a plain click (press, tiny jitter, release) still
		// reaches _HandleClickAt() in MouseUp() as a normal click instead
		// of always selecting an empty/near-empty rectangle.
		ConvertFromScreen(point);
		fDragCurrent = point;
		static const int32 kDragThreshold = 4;
		if (!fDragging
				&& (std::abs(point.x - fDragOrigin.x) > kDragThreshold
					|| std::abs(point.y - fDragOrigin.y) > kDragThreshold))
			fDragging = true;
		return;
	}

	ConvertFromScreen(point);
	ConvertToArea(point);

	if (fWed != NULL) {
		int32 cursor = -1;
		fMouseOverObject = _ObjectAtPoint(point, cursor);
		// No concrete object claimed the cursor - check for a wilderness
		// map-edge "Worldmap exit" cell underneath (see SearchMap::
		// IsWorldmapExit()'s own comment; unlike travel Regions, there's
		// no Object here to have already matched in _ObjectAtPoint()).
		if (cursor == -1 && fSearchMap != NULL
				&& fSearchMap->IsWorldmapExit(point.x, point.y))
			cursor = IE::CURSOR_TRAVEL;
		const ActionBar::TargetMode mode = Game::Get()->Bar().CurrentTargetMode();
		if (mode != ActionBar::TARGET_NONE) {
			Actor* hovered = dynamic_cast<Actor*>(fMouseOverObject.Target());
			GUI::Get()->SetCursor(_TargetModeCursor(mode, hovered, SelectedActor()));
		} else if (cursor != -1) {
			GUI::Get()->SetCursor(cursor);
		} else {
			GUI::Get()->SetCursor(IE::CURSOR_WALKTO);
		}
	}
}


void
AreaRoom::SelectActor(Actor* actor)
{
	// Only a party member is ever player-selectable, same as every other
	// entry point into the selection (AddToSelection(), ToggleSelected());
	// leaves the current selection alone rather than clearing it, since a
	// caller passing e.g. an NPC's name is a mistake, not a request to
	// deselect everyone.
	if (actor != NULL && !actor->InParty())
		return;
	if (actor == NULL && fSelectedActors.empty())
		return;
	if (fSelectedActors.size() == 1 && fSelectedActors[0].Target() == actor)
		return;

	for (const Reference<Actor>& selected : fSelectedActors)
		selected.Target()->Select(false);
	fSelectedActors.clear();

	if (actor != NULL) {
		actor->Select(true);
		fSelectedActors.emplace_back(actor);
	}
}


void
AreaRoom::AddToSelection(const ActorsList& actors)
{
	for (Actor* actor : actors) {
		if (actor == NULL || !actor->InParty())
			continue;
		bool alreadySelected = std::any_of(fSelectedActors.begin(), fSelectedActors.end(),
			[actor] (const Reference<Actor>& selected) { return selected.Target() == actor; });
		if (!alreadySelected) {
			actor->Select(true);
			fSelectedActors.emplace_back(actor);
		}
	}
}


void
AreaRoom::SetSelectedActors(const ActorsList& actors)
{
	for (auto i = fSelectedActors.begin(); i != fSelectedActors.end();) {
		Actor* selected = i->Target();
		if (std::find(actors.begin(), actors.end(), selected) == actors.end()) {
			selected->Select(false);
			i = fSelectedActors.erase(i);
		} else {
			i++;
		}
	}
	AddToSelection(actors);
}


void
AreaRoom::ToggleSelected(Actor* actor)
{
	if (actor == NULL || !actor->InParty())
		return;

	auto i = std::find_if(fSelectedActors.begin(), fSelectedActors.end(),
		[actor] (const Reference<Actor>& selected) { return selected.Target() == actor; });
	if (i != fSelectedActors.end()) {
		actor->Select(false);
		fSelectedActors.erase(i);
	} else {
		actor->Select(true);
		fSelectedActors.emplace_back(actor);
	}
}


Actor*
AreaRoom::SelectedActor() const
{
	return fSelectedActors.empty() ? NULL : fSelectedActors.front().Target();
}


void
AreaRoom::GetSelectedActors(ActorsList& actors) const
{
	actors.clear();
	for (const Reference<Actor>& selected : fSelectedActors)
		actors.push_back(selected.Target());
}


uint32
AreaRoom::CountSelectedActors() const
{
	return (uint32)fSelectedActors.size();
}


void
AreaRoom::_FinishDragSelect(const IE::point& areaStart, const IE::point& areaEnd, bool additive)
{
	const int16 left = std::min(areaStart.x, areaEnd.x);
	const int16 top = std::min(areaStart.y, areaEnd.y);
	const int16 right = std::max(areaStart.x, areaEnd.x);
	const int16 bottom = std::max(areaStart.y, areaEnd.y);

	// Only party members are ever player-selectable, same as a plain
	// click on one (AreaRoom::_HandleClickAt()).
	ActorsList inRect;
	for (Actor* actor : fActors) {
		if (!actor->InParty())
			continue;
		IE::point position = actor->Position();
		if (position.x >= left && position.x <= right
				&& position.y >= top && position.y <= bottom)
			inRect.push_back(actor);
	}

	if (additive)
		AddToSelection(inRect);
	else
		SetSelectedActors(inRect);
}


// Takes into account the view offset
void
AreaRoom::DrawBitmap(const Bitmap* bitmap, const IE::point& centerPoint, bool mask)
{
	if (bitmap == NULL)
		return;

	IE::point leftTop = offset_point(centerPoint,
							-(bitmap->Frame().x + bitmap->Frame().w / 2),
							-(bitmap->Frame().y + bitmap->Frame().h / 2));

	GFX::rect rect(leftTop.x, leftTop.y, bitmap->Width(), bitmap->Height());
	GFX::rect areaRect = rect_to_gfx_rect(VisibleMapArea());
	if (rect.Intersects(areaRect)) {
		GFX::rect offsetRect = rect;
		ConvertFromArea(offsetRect);
		if (mask)
			GraphicsEngine::BlitBitmapWithMask(bitmap, NULL,
					fBackMap->Image(), &offsetRect, fBlitMask, &rect);
		else
			GraphicsEngine::BlitBitmap(bitmap, NULL, fBackMap->Image(), &offsetRect);
	}
}


static void _DetachFromCurrentRegion(Actor* actor);


void
AreaRoom::AddObject(Object* object)
{
	object->SetArea(this);
	Core::Get()->RegisterObject(object);

	// TODO: Other objects
	switch (object->Type()) {
		case Object::ACTOR:
		{
			Actor* actor = dynamic_cast<Actor*>(object);
			actor->SetAreaName(res_ref(Name()));
			fActors.push_back(actor);
			break;
		}
		case Object::REGION:
			fRegions.push_back(dynamic_cast<Region*>(object));
			break;
		case Object::CONTAINER:
			fContainers.push_back(dynamic_cast<Container*>(object));
			break;
		case Object::DOOR:
			fDoors.push_back(dynamic_cast<Door*>(object));
			break;
		default:
			break;
	}
}


void
AreaRoom::RemoveObject(Object* object)
{
	// Only the case MoveBetweenAreasEffect (see scripting/Actions.cpp)
	// actually needs: pulling a live Actor out of fActors before handing
	// it to Game::TempState for another AreaRoom to pick up, so it isn't
	// also released a second time by this room's own _UnloadArea() (that
	// unconditionally Release()s everything still in fActors when this
	// room goes away).
	switch (object->Type()) {
		case Object::ACTOR:
		{
			Actor* actor = dynamic_cast<Actor*>(object);
			auto pos = std::find(fActors.begin(), fActors.end(), actor);
			if (pos != fActors.end()) {
				fActors.erase(pos);
				// Nobody stands here or in one of its regions any more.
				if (fSearchMap != NULL)
					fSearchMap->ClearPoint(actor->Position().x, actor->Position().y);
				_DetachFromCurrentRegion(actor);
			}
			break;
		}
		default:
			// TODO: Other objects
			break;
	}
}


void
AreaRoom::ForgetPlacedActor(Actor* actor)
{
	const int32 index = fArea->IndexOfActorEntry(actor->AreaActorEntry());
	if (index >= 0)
		fArea->RemoveActorEntry((uint16)index);
}


void
AreaRoom::AddAnimation(Animation* animation)
{
	fAnimations.push_back(animation);
}


void
AreaRoom::RemoveAnimation(Animation* animation)
{
	// TODO: Implement
}


void
AreaRoom::AddEffect(Effect* effect)
{
	fEffects.push_back(effect);
}


int32
AreaRoom::GetActorsList(ActorsList& list) const
{
	list = fActors;
	return list.size();
}


int32
AreaRoom::ActorsCount() const
{
	return fActors.size();
}


Actor*
AreaRoom::ActorAt(int32 index) const
{
	return fActors[index];
}


void
AreaRoom::RemoveEffect(Effect* effect)
{
}


// Real IE map data can reuse the same name across different object
// types.
// When that happens the search order below decides which object
// a name-only lookup actually resolves to, so it isn't arbitrary:
// it mirrors GemRB's own GetActorObject()/Matching.cpp
// (the reference reimplementation of the real engine's object resolution):
// Door, then Container, then InfoPoint/Region
Object*
AreaRoom::GetObject(const char* name) const
{
	for (const auto& door : fDoors) {
		if (!strcasecmp(name, door->Name()))
			return door;
	}

	for (const auto& container : fContainers) {
		if (!strcasecmp(name, container->Name()))
			return container;
	}

	for (const auto& region : fRegions) {
		if (!strcasecmp(name, region->Name()))
			return region;
	}

	for (const auto &actor : fActors) {
		if (!strcasecmp(name, actor->Name()))
			return actor;

		// A script's object Name() text commonly refers to a creature's
		// Death Variable instead of its resref - real content leans on this
		CREResource* cre = actor->CRE();
		if (cre != NULL && !cre->DeathVariable().empty()
				&& !strcasecmp(name, cre->DeathVariable().c_str())) {
			return actor;
		}
	}

	return nullptr;
}


Object*
AreaRoom::GetObject(uint16 globalEnum) const
{
	// TODO: containers, doors, other objects
	for (const auto& object : fActors) {
		if (object != nullptr && object->GlobalID() == globalEnum)
			return object;
	}

	return NULL;
}


Actor*
AreaRoom::GetObjectFromNode(object_params* node) const
{
	// TODO: Simplify, merge code.

	for (const auto& actor : fActors) {
		if (actor->MatchNode(node)) {
			//std::cout << "returned " << (*i)->Name() << std::endl;
			//(*i)->Print();
			return actor;
		}
	}

	return NULL;
}


Actor*
AreaRoom::GetObject(const Region* region) const
{
	// TODO: Only returns the first object!
	// TODO: containers, doors, other objects
	for (const auto &actor : fActors) {
		if (region->Contains(actor->Position()))
			return actor;
	}

	return NULL;
}


Actor*
AreaRoom::GetNearestEnemyOf(const Actor* object) const
{
	int minDistance = INT_MAX;
	Actor* nearest = NULL;
	for (const auto& actor : fActors) {
		if (actor != object && actor->IsEnemyOf(object)) {
			int distance = Distance(object, actor);
			if (distance < minDistance) {
				minDistance = distance;
				nearest = actor;
			}
		}
	}

	return nearest;
}


Actor*
AreaRoom::GetNearestEnemyOfType(const Actor* object, int ieClass) const
{
	int minDistance = INT_MAX;
	Actor* nearest = NULL;
	for (const auto& actor : fActors) {
		if (actor != object && actor->IsEnemyOf(object) && actor->IsClass(ieClass)) {
			int distance = Distance(object, actor);
			if (distance < minDistance) {
				minDistance = distance;
				nearest = actor;
			}
		}
	}
	if (nearest != NULL) {
		std::cout << "Nearest Enemy of " << object->Name();
		std::cout << " (type " << ieClass << ")";
		std::cout << " is " << nearest->Name() << std::endl;
	}

	return nearest;
}


struct TileCompare {
	bool operator() (const TileCell*& lhs, const TileCell*& rhs) const
	{
		return lhs->ID() < rhs->ID();
	}
};


uint32
AreaRoom::GetTileCellsForRegion(std::vector<TileCell*>& cells,
											Region* region)
{
	// TODO: Improve
	std::map<uint16, TileCell* > tileCellsSet;
	IE::rect regionFrame = region->Frame();
	for (int16 x = regionFrame.x_min; x < regionFrame.x_max; x++) {
		for (int16 y = regionFrame.y_min; y < regionFrame.y_max; y++) {
			IE::point point = {x, y};
			TileCell* cell = fBackMap->TileAtPoint(point);
			tileCellsSet[cell->ID()] = cell;
		}
	}
	for (auto tileCellSet : tileCellsSet) {
		cells.push_back(tileCellSet.second);
	}
	return cells.size();
}


int
AreaRoom::Distance(const Object* a, const Object* b) const
{
	const Actor* actor = dynamic_cast<const Actor*>(a);
	if (actor == NULL) {
		std::cerr << "Distance: requested for non-actor object!" << std::endl;
		return 0;
	}

	const IE::point positionA = actor->Position();
	const IE::point positionB = b->NearestPoint(positionA);

	IE::point invalidPoint = { -1, -1 };
	if (positionA == invalidPoint && positionB == invalidPoint)
		return 100; // TODO: ???

	return point_distance(positionA, positionB);
}


const std::vector<Door*>&
AreaRoom::Doors() const
{
	return fDoors;
}


const std::vector<Region*>&
AreaRoom::Regions() const
{
	return fRegions;
}


const std::vector<Container*>&
AreaRoom::Containers() const
{
	return fContainers;
}


// Icons of ground piles are small; a pile within this many pixels of a
// drop point (or click) counts as "the same spot".
static const int kGroundPileMergeRadius = 24;


void
AreaRoom::AddGroundItem(const IE::item& item, const IE::point& position)
{
	for (auto& pile : fGroundPiles) {
		if (std::abs(pile.position.x - position.x) <= kGroundPileMergeRadius
			&& std::abs(pile.position.y - position.y) <= kGroundPileMergeRadius) {
			pile.items.push_back(item);
			return;
		}
	}
	IE::ground_pile pile;
	pile.position = position;
	pile.items.push_back(item);
	fGroundPiles.push_back(std::move(pile));
}


const std::vector<IE::ground_pile>&
AreaRoom::GroundPiles() const
{
	return fGroundPiles;
}


void
AreaRoom::SetGroundPiles(std::vector<IE::ground_pile> piles)
{
	fGroundPiles = std::move(piles);
}


void
AreaRoom::PickUpGroundPile(size_t index, Actor* taker)
{
	if (index >= fGroundPiles.size() || taker == NULL || taker->CRE() == NULL)
		return;

	std::vector<IE::item>& items = fGroundPiles[index].items;
	for (auto it = items.begin(); it != items.end(); ) {
		if (taker->AddItem(it->name, it->quantity1 > 0 ? it->quantity1 : 1))
			it = items.erase(it);
		else
			++it; // no room - leave it on the ground
	}

	if (items.empty())
		fGroundPiles.erase(fGroundPiles.begin() + index);
}


int32
AreaRoom::GroundPileAtPoint(const IE::point& areaPoint) const
{
	for (size_t i = 0; i < fGroundPiles.size(); i++) {
		const IE::point& p = fGroundPiles[i].position;
		if (std::abs(p.x - areaPoint.x) <= kGroundPileMergeRadius
			&& std::abs(p.y - areaPoint.y) <= kGroundPileMergeRadius)
			return (int32)i;
	}
	return -1;
}


void
AreaRoom::_DrawGroundPiles()
{
	if (fGroundPiles.empty())
		return;

	for (const auto& pile : fGroundPiles) {
		if (pile.items.empty())
			continue;
		// Draw the top item's ground icon (its inventory icon as a
		// fallback - some items have no dedicated ground graphic).
		ITMResource* itm = gResManager->GetITM(pile.items.back().name);
		if (itm == NULL)
			continue;
		res_ref iconRef = itm->GroundIcon();
		if (iconRef.name[0] == '\0')
			iconRef = itm->InventoryIcon();
		BAMResource* bam = gResManager->GetBAM(iconRef);
		if (bam != NULL) {
			Bitmap* frame = bam->FrameForCycle(0, 0);
			if (frame != NULL) {
				DrawBitmap(frame, pile.position, false);
				frame->Release();
			}
			gResManager->ReleaseResource(bam);
		}
		gResManager->ReleaseResource(itm);
	}
}


uint8
AreaRoom::PointHeight(const IE::point& point) const
{
	if (fHeightMap == NULL)
		return 8;

	int32 x = point.x / fMapHorizontalRatio;
	int32 y = point.y / fMapVerticalRatio;

	return std::min((uint8)fHeightMap->GetPixel(x, y), (uint8)15);
}


uint8
AreaRoom::PointLight(const IE::point& point) const
{
	if (fLightMap == NULL)
		return 8;

	int32 x = point.x / fMapHorizontalRatio;
	int32 y = point.y / fMapVerticalRatio;

	return (uint8)fLightMap->GetPixel(x, y);
}


uint8
AreaRoom::PointSearch(const IE::point& point) const
{
	if (fSearchMap == NULL)
		return 1;

	return 0;
}


/* static */
bool
AreaRoom::IsPointPassable(const IE::point& point)
{
	AreaRoom* room = dynamic_cast<AreaRoom*>(Core::Get()->CurrentRoom());
	if (room == NULL)
		return true;

	return room->fSearchMap->IsPointPassable(point.x, point.y);
}


/* static */
bool
AreaRoom::PointDoesNotBlockLight(const IE::point& point)
{
	AreaRoom* room = dynamic_cast<AreaRoom*>(Core::Get()->CurrentRoom());
	if (room == NULL)
		return true;

	return !room->fSearchMap->BlocksLight(point.x, point.y);
}


bool
AreaRoom::HasLineOfSight(const IE::point& from, const IE::point& to) const
{
	// PathFinder::_WalkLine() (what HasLineOfSight() itself calls) steps
	// pixel by pixel regardless of the constructor's step argument - it's
	// only relevant to GeneratePath()'s own A* search, unused here.
	PathFinder finder(PathFinder::kStep, PointDoesNotBlockLight);
	return finder.HasLineOfSight(from, to);
}


void
AreaRoom::ToggleOverlays()
{
	fDrawOverlays = !fDrawOverlays;
}


void
AreaRoom::TogglePolygons()
{
	fDrawPolygons = !fDrawPolygons;
}


void
AreaRoom::ToggleAnimations()
{
	fDrawAnimations = !fDrawAnimations;
}


void
AreaRoom::ToggleSearchMap()
{
	if (++fDrawSearchMap > 2)
		fDrawSearchMap = 0;

	if (fSearchMap == NULL)
		return;

	if (fDrawSearchMap == 1)
		fSearchMap->Image()->SetAlpha(255, false);
	else if (fDrawSearchMap == 2)
		fSearchMap->Image()->SetAlpha(127, true);
}


bool
AreaRoom::CanRest() const
{
	return fCanRest;
}


void
AreaRoom::SetCanRest(bool canRest)
{
	fCanRest = canRest;
}


void
AreaRoom::_InitBackMap(const GFX::rect& area)
{
	if (fBackMap != NULL)
		delete fBackMap;

	assert(fWed != NULL);
	fBackMap = new ::BackMap(fWed);
}


void
AreaRoom::_InitWed()
{
	assert(fWed == NULL);

	std::string nightName = fArea->WedName().CString();
	nightName.append("N");

	if (!GameTimer::IsDayTime() && gResManager->ResourceExists(nightName.c_str(), RES_WED))
		fWed = gResManager->GetWED(nightName.c_str());
	else
		fWed = gResManager->GetWED(fArea->WedName().CString());

	_InitBackMap(Control::Frame());
	_InitHeightMap();
	_InitLightMap();
	_InitSearchMap();
}


void
AreaRoom::_InitBlitMask()
{
	std::cout << "Initializing blit mask...";
	std::flush(std::cout);

	if (fBlitMask != NULL) {
		fBlitMask->Release();
		fBlitMask = NULL;
	}

	fBlitMask = new Bitmap(AreaRect().w, AreaRect().h, 8);

	fBlitMask->Lock();
	for (uint32 p = 0; p < fWed->CountPolygons(); p++) {
		const Polygon* poly = fWed->PolygonAt(p);
		if (poly == NULL)
			continue;
		uint32 mask = GraphicsEngine::MASK_COMPLETELY;
		if (poly->Flags() & IE::POLY_SHADE_WALL)
			mask = GraphicsEngine::MASK_SHADE;
		if (poly->CountPoints() > 0) {
			fBlitMask->FillPolygon(*poly, mask);
		}
	}
	fBlitMask->Unlock();

	std::cout << "Done!" << std::endl;
}


void
AreaRoom::_InitHeightMap()
{
	std::cout << Log::Normal;
	std::cout << "Initializing height map...";
	std::flush(std::cout);

	if (fHeightMap != NULL) {
		fHeightMap->Release();
		fHeightMap = NULL;
	}

	std::string heightMapName = fArea->WedName().CString();
	heightMapName += "HT";
	BMPResource* resource = gResManager->GetBMP(heightMapName.c_str());
	if (resource != NULL) {
		fHeightMap = resource->Image();
		gResManager->ReleaseResource(resource);
	}

	std::cout << Log::Green << "Done!" << std::endl;
}


void
AreaRoom::_InitLightMap()
{
	std::cout << Log::Normal;
	std::cout << "Initializing light map...";
	std::flush(std::cout);

	if (fLightMap != NULL) {
		fLightMap->Release();
		fLightMap = NULL;
	}

	std::string lightMapName = fArea->WedName().CString();
	lightMapName += "LM";
	BMPResource* resource = gResManager->GetBMP(lightMapName.c_str());
	if (resource != NULL) {
		fLightMap = resource->Image();
		gResManager->ReleaseResource(resource);
	}

	std::cout << Log::Green << "Done!" << std::endl;
}


void
AreaRoom::_InitSearchMap()
{
	std::cout << Log::Normal;
	std::cout << "Initializing search map...";
	std::flush(std::cout);

	// Also runs again from ReloadArea() (day/night WED swap).
	delete fSearchMap;
	fSearchMap = NULL;

	std::string searchMapName = fArea->WedName().CString();
	searchMapName += "SR";
	fSearchMap = new ::SearchMap(searchMapName);
	fMapHorizontalRatio = ceilf(float(AreaRect().w) / float(fSearchMap->Width()));
	fMapVerticalRatio = ceilf(float(AreaRect().h) / float(fSearchMap->Height()));

	std::cout << Log::Green << "Done!" << Log::Normal << std::endl;
}


void
AreaRoom::_DrawAnimations(bool advanceFrame)
{
	for (const auto& animation : fAnimations) {
		try {
			if (animation->IsShown()) {
				const Bitmap* frame = animation->Bitmap();
				if (advanceFrame)
					animation->NextFrame();
				DrawBitmap(frame, animation->Position(), false);
			}
		} catch (std::exception& e) {
			std::cerr << Log::Red << e.what() << Log::Normal << std::endl;
			continue;
		}
	}
}


static bool
Finished(Effect* effect)
{
	return effect->Finished();
}


void
AreaRoom::_DrawEffects()
{
	EffectsList::const_iterator i;
	for (i = fEffects.begin(); i != fEffects.end(); i++) {
		try {
			Effect* effect = *i;
			const Bitmap* frame = effect->Bitmap();
			DrawBitmap(frame, effect->Position(), false);
			if (!Core::Get()->IsPaused()) {
				effect->AdvanceFrame();
			}
		} catch (std::exception& e) {
			std::cerr << Log::Red << e.what() << Log::Normal << std::endl;
			continue;
		}
	}

	// Remove completed effects
	EffectsList::iterator it = std::remove_if(fEffects.begin(), fEffects.end(), Finished);
	fEffects.erase(it, fEffects.end());
}


void
AreaRoom::_DrawActors()
{
	ActorsList visibleActors;
	for (auto actor : fActors) {
		if (_IsVisibleOnScreen(actor))
			visibleActors.push_back(actor);
	}

	// Sort visible actors by z-order
	std::sort(visibleActors.begin(), visibleActors.end(), ZOrderSorter());
	for (auto visibleActor : visibleActors) {
		try {
			visibleActor->Draw(this);
		} catch (std::exception& ex) {
			// TODO: too much spam
			//std::cerr << Log::Red << ex.what() << Log::Normal << std::endl;
			continue;
		}
	}
}


void
AreaRoom::_DrawPolygons(const GFX::rect& mapRect)
{
	fBackMap->Image()->Lock();
	for (uint32 p = 0; p < fWed->CountPolygons(); p++) {
		const Polygon* poly = fWed->PolygonAt(p);
		if (poly != NULL && poly->CountPoints() > 0) {
			if (poly->Frame().Intersects(mapRect)) {
				uint32 color = 0;
				if (poly->Flags() & IE::POLY_SHADE_WALL)
					color = 200;
				else if (poly->Flags() & IE::POLY_HOVERING)
					color = 500;
				else if (poly->Flags() & IE::POLY_COVER_ANIMATIONS)
					color = 1000;

				fBackMap->Image()->FillPolygon(*poly, color, -AreaOffset().x,
												-AreaOffset().y);
				fBackMap->Image()->StrokePolygon(*poly, color, -AreaOffset().x,
													-AreaOffset().y);
			}
		}
	}
	fBackMap->Image()->Unlock();
}


void
AreaRoom::_DrawSearchMap(const GFX::rect& visibleArea)
{
	if (fSearchMap != NULL && fDrawSearchMap > 0) {
		GFX::rect viewPort = Control::Frame();
		GFX::point destPoint = {80, int16(viewPort.h - fSearchMap->Height() - 80)};
		GraphicsEngine::Get()->BlitToScreen(fSearchMap->Image(), destPoint);
		GFX::rect scaledRect = visibleArea;
		scaledRect.x /= fMapHorizontalRatio;
		scaledRect.y /= fMapVerticalRatio;
		scaledRect.w /= fMapHorizontalRatio;
		scaledRect.h /= fMapVerticalRatio;
		scaledRect.OffsetBy(destPoint.x, destPoint.y);
		GraphicsEngine::Get()->ScreenBitmap()->StrokeRect(scaledRect, 200);

		if (Actor* primary = SelectedActor()) {
			IE::point actorPosition = primary->Position();
			actorPosition.x /= fMapHorizontalRatio;
			actorPosition.y /= fMapVerticalRatio;
			GFX::rect r (actorPosition.x, actorPosition.y, 5, 5 );
			r.OffsetBy(destPoint.x, destPoint.y);
			GraphicsEngine::Get()->ScreenBitmap()->StrokeRect(r, 2000);
		}
	}
}


Region*
AreaRoom::RegionAtPoint(const IE::point& point) const
{
	for (auto region : fRegions) {
		GFX::rect rect = rect_to_gfx_rect(region->Frame());
		if (rect.Contains(point.x, point.y))
			return region;
	}
	return NULL;
}


void
AreaRoom::ClearAllActions(Object* keep)
{
	// The Infinity Engine's ClearAllActions() clears every *other* actor's
	// queue, never the caller's own. Cutscene blocks rely on this: a beat
	// routinely queues ClearAllActions() onto its driving actor *ahead of*
	// that same actor's remaining actions (BG1's Candlekeep departure,
	// CH1CUT01, queues MoveToPoint -> ClearAllActions -> DayNight ->
	// LeaveAreaLUA all onto Player1). Clearing the caller too would drop
	// the LeaveAreaLUA and strand the protagonist in the old area.
	for (auto actor : fActors) {
		if (actor != keep)
			actor->ClearActionList();
	}
}


Container*
AreaRoom::_ContainerAtPoint(const IE::point& point) const
{
	for (const auto container : fContainers) {
		if (container->Polygon().Contains(point.x, point.y))
			return container;
	}
	return NULL;
}


Actor*
AreaRoom::_ActorAtPoint(const IE::point& point) const
{
	for (const auto actor : fActors) {
		if (rect_contains(actor->Frame(), point))
			return actor;
	}
	return nullptr;
}



// Whatever's under `point`, in priority order (first match wins - unlike
// the old version, a later check never silently overrides an earlier
// one): door, actor, container, then region. Regions go last since
// they're often large, invisible trigger areas (e.g. a travel strip
// spanning a whole corridor) that other, more concrete objects can sit
// on top of - a region should never steal a click/hover from an actor
// or container standing in it.
Object*
AreaRoom::_ObjectAtPoint(const IE::point& point, int32& cursorIndex) const
{
	cursorIndex = -1;

	::TileCell* cell = fBackMap->TileAtPoint(point);
	if (cell == NULL)
		return NULL;

	if (Door* door = cell->Door()) {
		if (rect_contains(door->Frame(), point))
			return door;
	}

	if (Actor* actor = _ActorAtPoint(point)) {
		if (actor->IsState(STATE_DEAD))
			cursorIndex = IE::CURSOR_PICKUP;
		else if (actor->CRE()->EnemyAlly() < IDTable::EnemyAllyValue("EVILCUTOFF"))
			cursorIndex = IE::CURSOR_TALK;
		else
			cursorIndex = IE::CURSOR_ATTACK;
		return actor;
	}

	if (Container* container = _ContainerAtPoint(point)) {
		cursorIndex = IE::CURSOR_PICKUP;
		return container;
	}

	if (Region* region = RegionAtPoint(point)) {
		cursorIndex = region->CursorIndex();
		return region;
	}

	return NULL;
}


void
AreaRoom::_InitVariables()
{
	std::cout << "Initializing Variables...";
	std::flush(std::cout);

	uint32 numVars = fArea->CountVariables();
	for (uint32 n = 0; n < numVars; n++) {
		IE::variable var = fArea->VariableAt(n);
		fAreaVariables.Set(var.name, var.value);
	}
	std::cout << "Done!" << std::endl;
}


Variables&
AreaRoom::AreaVars()
{
	return fAreaVariables;
}


void
AreaRoom::_InitAnimations()
{
	std::cout << "Initializing Animations...";
	std::flush(std::cout);
	for (uint32 i = 0; i < fArea->CountAnimations(); i++)
		fAnimations.push_back(new Animation(fArea->AnimationAt(i)));
	std::cout << "Done!" << std::endl;
}


void
AreaRoom::_InitRegions()
{
	std::cout << "Initializing Regions...";
	std::flush(std::cout);

	for (uint16 regionIndex = 0; regionIndex < fArea->CountRegions(); regionIndex++) {
		Region* region = fArea->GetRegionAt(regionIndex);
		AddObject(region);
		std::vector<TileCell*> cells;
		GetTileCellsForRegion(cells, region);
		for (auto cell : cells) {
			cell->AddRegion(region);
		}

		// TODO: associate room to tile cells
	}
	std::cout << "Done!" << std::endl;
}


void
AreaRoom::_LoadActors(bool revisited)
{
	std::cout << "AreaRoom: Loading Actors..." << std::endl;

	// TODO: Check if it's okay
	std::cout << "- Loading party actors:" ;
	std::flush(std::cout);
	Party* party = Game::Get()->Party();
	for (uint16 a = 0; a < party->CountActors(); a++) {
		Actor* actor = party->ActorAt(a);
		actor->Acquire();
		AddObject(actor);
		std::cout << " + ";
		std::flush(std::cout);
	}
	std::cout << Log::Normal << std::endl;

	Game::TempState* tempState = Game::Get()->GetTempState();
	if (tempState != NULL) {
		auto pending = tempState->actors.find(Name());
		if (pending != tempState->actors.end()) {
			std::cout << "- Loading actors from previous room:" ;
			std::cout << std::endl;
			for (const Game::TempState::PendingActor& entry : pending->second) {
				Actor* actor = entry.actor;
				AddObject(actor);
				actor->SetPosition(entry.position);
				actor->SetOrientation(entry.orientation);
				actor->Release();
				std::cout << "\t + ";
				std::cout << actor->LongName() << "(" << actor->Name() << ")";
				std::cout << "(id: " << actor->GlobalID() << ")";
				std::cout << std::endl;
				std::flush(std::cout);
			}
			tempState->actors.erase(pending);
			std::cout << std::endl;
		}
	}

	std::cout << "- Loading other actors:" ;
	std::cout << std::endl;
	if (revisited) {
		// Restore exactly who was left here, with their own carried-over
		// state (position, HP, inventory, NumTimesTalkedTo, ...) - even
		// an empty list is meaningful (nobody survived last time), so
		// this must not fall through to the fresh-parse branch below,
		// which would wrongly resurrect the area's originally-placed
		// actors. See Game::AreaCache's own comment.
		Game::AreaCache::CachedArea& cache =
			Game::Get()->GetAreaCache()->areas[Name()];
		for (Actor* actor : cache.actors) {
			AddObject(actor);
			// No Release() here (unlike the TempState loop above) - the
			// single reference _UnloadArea() Acquire()'d for the cache is
			// exactly the one fActors needs now; there was never a second,
			// temporary one to give back (TempState's extra Acquire() has
			// to coexist with the source area's own still-in-fActors
			// reference for a moment, since RemoveObject() deliberately
			// doesn't release that one - not the case here, where the
			// cache Acquire() and the old fActors membership's Release()
			// happen back to back in the very same _UnloadArea() loop).
			std::cout << "\t + ";
			std::cout << actor->LongName() << "(" << actor->Name() << ")";
			std::cout << "(id: " << actor->GlobalID() << ")";
			std::cout << std::endl;
			std::flush(std::cout);
		}
		cache.actors.clear();
	} else {
		for (uint16 i = 0; i < fArea->CountActors(); i++) {
			if (fArea->ActorEntryRemoved(i))
				continue;
			Actor* actor = fArea->GetActorAt(i);
			AddObject(actor);
			std::cout << "\t + ";
			std::cout << actor->LongName() << "(" << actor->Name() << ")";
			std::cout << "(id: " << actor->GlobalID() << ")";
			std::cout << std::endl;
			std::flush(std::cout);
		}
	}
	std::cout << std::endl;

	// The game's global NPCs whose area this is (a new game's companions
	// and story characters, whoever left the party here, ...): they are
	// the Game's, not this area's - see NPCRoster.
	std::cout << "- Loading global NPCs:" << std::endl;
	Game* game = Game::Get();
	for (uint16 n = 0; n < game->NPCs().Count(); n++) {
		Actor* npc = game->NPCs().At(n);
		if (strcasecmp(npc->AreaName().CString(), Name()) != 0)
			continue;
		npc->Acquire();
		AddObject(npc);
		npc->SetPosition(npc->Position());
		std::cout << "\t + " << npc->LongName() << "(" << npc->Name() << ")"
			<< "(id: " << npc->GlobalID() << ")" << std::endl;
	}
	std::cout << std::endl;

	std::cout << Log::Green << "AreaRoom: done loading actors!" << Log::Normal << std::endl;
}


void
AreaRoom::_InitDoors()
{
	std::cout << "Initializing Doors...";
	std::flush(std::cout);

	const uint32 numDoors = fWed->CountDoors();
	for (uint32 c = 0; c < numDoors; c++) {
		// The door count comes from the WED; the door data from the ARE.
		// A malformed area (e.g. AR0900) can list more doors in the WED
		// than the ARE actually carries - DoorAt() returns NULL for those.
		IE::door* areaDoor = fArea->DoorAt(c);
		if (areaDoor == NULL)
			continue;
		Door *door = new Door(areaDoor, fArea);
		AddObject(door);
		door->UpdateSearchMapBlocking();
		fWed->LinkDoorWithTiledObject(door);
		for (uint32 i = 0; i < door->fTilesOpen.size(); i++) {
			fBackMap->TileAt(door->fTilesOpen[i])->SetDoor(door);
		}
	}
	std::cout << "Done! Found " << numDoors << " doors." << std::endl;
}


void
AreaRoom::_InitContainers()
{
	std::cout << "Initializing Containers...";
	std::flush(std::cout);

	const auto& cachedContents =
		Game::Get()->GetAreaCache()->areas[Name()].containerContents;

	const uint32 numContainers = fArea->CountContainers();
	for (uint32 c = 0; c < numContainers; c++) {
		Container *container = fArea->GetContainerAt(c);
		// Visited this area earlier this session: restore what was left
		// in this container (looting isn't written back to the ARE
		// resource, so GetContainerAt() just re-parsed its original
		// contents).
		auto cached = cachedContents.find(c);
		if (cached != cachedContents.end())
			container->SetContainerItems(cached->second);
		AddObject(container);
	}
	std::cout << "Done! Found " << numContainers << " containers!" << std::endl;
}


// An actor's current region (Actor::fRegion) is only cleared by its own
// movement, via Actor::_UpdateRegions() calling Region::ActorExited() when
// the actor's position leaves the region's bounds - there's no equivalent
// hook for an actor being destroyed while still standing inside one.
// Without this, the region's fObjectsInside (a raw, unreferenced Actor*
// list) keeps a dangling pointer to the destroyed actor, which a later
// Region::ActorEntered()/IsActorInside() call (from some other, still-alive
// actor walking through) dereferences - a real heap-use-after-free, found
// via a crash in the BG2 opening cutscene once _CleanDestroyedObjects()
// below actually started freeing actors (see its own comment).
//
// Region::ActorExited() only detaches this actor from *the region's own*
// list - it doesn't touch the actor's own fRegion, so also clear that
// here (SetRegion(NULL), same as what _UpdateRegions() itself does right
// after its own ActorExited() call). Without it, an actor that survives
// its area unloading (a party member, or now a Game::AreaCache-cached
// one - see its own comment) keeps pointing at a Region object that's
// about to be destroyed a few lines below in _UnloadArea() - a second,
// separate heap-use-after-free, found the same way as the first: an
// actor cached and restored into AR0602 across a real area round-trip
// (never having moved again, so Actor::_UpdateRegions() never got a
// chance to self-correct fRegion) crashed on the area's *next* unload.
static void
_DetachFromCurrentRegion(Actor* actor)
{
	Region* region = actor->CurrentRegion();
	if (region != NULL) {
		region->ActorExited(actor);
		actor->SetRegion(NULL);
	}
}


void
AreaRoom::_CleanDestroyedObjects()
{
	// TODO: Remove other objects?
	ActorsList::iterator i = fActors.begin();
	while (i != fActors.end()) {
		Actor* actor = *i;
		if (actor->ToBeDestroyed()) {
			if (actor == Core::Get()->CutsceneActor()) {
				// TODO: is this correct ?
				// Clear the dangling reference before releasing the
				// actor below - same convention Core::UpdateLogic()
				// already follows at its own EndCutsceneMode() call
				// site (nils fCutsceneActor first).
				Core::Get()->SetCutsceneActor(NULL);
				Core::Get()->EndCutsceneMode();
				//return;
			}
			std::cout << "Destroy actor " << actor->Name() << std::endl;
			// A destroyed global NPC is gone from the game, not just from
			// this area (the list's reference goes, this room's below).
			Game::Get()->NPCs().Remove(actor);
			Game::Get()->ForgetActor(actor);
			_DetachFromCurrentRegion(actor);
			actor->ClearActionList();
			actor->SetArea(NULL);
			Core::Get()->UnregisterObject(actor);

			i = fActors.erase(i);
			// Mirror _UnloadArea()'s cleanup: fActors held an implicit
			// reference (from construction for a plain actor, or from
			// the extra Acquire() _LoadActors() takes for party members)
			// that must be released now that the actor is no longer in
			// the list
			actor->Release();
		} else
			i++;
	}
}


void
AreaRoom::_EmbedActorCRE(Actor* actor)
{
	// A runtime-spawned actor (CreateCreature* etc.) or a party member was
	// never one of this area's own placed actors to begin with, so there's
	// no ARE actor-table slot to embed it into - IndexOfActorEntry()
	// returns -1 for those, silently skipped (a party member's CRE is the
	// GAM save's job, not the area checkpoint's).
	if (fArea == NULL || actor == NULL || actor->CRE() == NULL)
		return;

	int32 index = fArea->IndexOfActorEntry(actor->AreaActorEntry());
	if (index < 0)
		return;

	std::vector<uint8> creData;
	actor->CRE()->RawData(creData);
	fArea->SetEmbeddedCRE((uint16)index, creData);
}


void
AreaRoom::WriteCheckpoint()
{
	if (fArea == NULL)
		return;

	for (Actor* actor : fActors)
		_EmbedActorCRE(actor);

	std::error_code checkpointError;
	std::filesystem::create_directories(AreaCheckpointDir(), checkpointError);
	if (!fArea->WriteToFile(_AreaCheckpointPath(Name()).c_str())) {
		std::cerr << "AreaRoom::WriteCheckpoint(): failed to checkpoint "
			<< Name() << std::endl;
	}
}


void
AreaRoom::_UnloadArea()
{
	std::cout << "AreaRoom::_UnloadArea(" << Name() << ")" << std::endl;
	// TODO: On quit, Core has already deleted the GraphicsEngine,
	// so here it's NULL. Change order of object destruction
	// so it doesn't happen.
	GraphicsEngine* gfx = GraphicsEngine::Get();
	if (gfx != NULL)
		gfx->ScreenBitmap()->Clear(0);

	DetachFromWindow();

	SelectActor(NULL);

	if (fMouseOverObject != NULL)
		fMouseOverObject.Unset();

	ClearScripts();

	for (auto actor : fActors) {
		//UnregisterObject(*i);
		// TODO: NOT CORRECT, but if an object has actions, they keep a reference to the object
		// and this blocks deletion of said object
		if (actor == Core::Get()->CutsceneActor()) {
			// Same dangling-reference guard as _CleanDestroyedObjects()
			// above (see its own comment) - reachable here too now that
			// an area change mid-cutscene (see Core::RequestAreaChange())
			// can unload this area, and thus release this actor, while
			// it's still Core's fCutsceneActor.
			Core::Get()->SetCutsceneActor(NULL);
			Core::Get()->EndCutsceneMode();
		}
		// A party member survives this - Release() below only drops the
		// implicit reference _LoadActors() gave this room, Party still
		// owns it - and keeps going in the new area, so clearing its
		// action list here would throw away a legitimate in-progress
		// action instead of merely one belonging to an actor that's
		// actually going away. Reproduced: a cutscene queuing a
		// multi-tick FADEFROMCOLOR on the party leader to fade back in
		// once the new area loads - ClearActionList() wiped it out
		// mid-fade (right after its first call, which sets the fade to
		// fully black), leaving the screen stuck black forever since
		// nothing else ever finishes raising it back up.
		if (Game::Get()->NPCs().Contains(actor)) {
			// A global NPC is the Game's, not this area's: it stays where
			// it is (AreaName(), Position()) for whenever this area is
			// loaded again, and isn't part of the area's cached actors or
			// checkpoint. Nothing runs for it in the meantime.
			actor->ClearActionList();
			actor->SetArea(NULL);
		} else if (!actor->InParty()) {
			actor->ClearActionList();
			// Cache it (see Game::AreaCache's own comment) instead of
			// just letting Release() below drop it to 0 and destroy it -
			// this area's own actors (an NPC's dialogue state like
			// NumTimesTalkedTo, quest globals tied to them, etc.) should
			// still be there if the party comes back. Unlike a surviving
			// party member (always immediately re-added to whichever
			// area loads next, so its own stale Area() pointer here is
			// never actually read), a cached actor can sit parked for a
			// long time before this specific area is revisited (if
			// ever) - nil its Area() so nothing reads a dangling
			// AreaRoom* in the meantime, same as _CleanDestroyedObjects()
			// already does for actors that are actually being destroyed.
			actor->Acquire();
			actor->SetArea(NULL);
			Game::Get()->GetAreaCache()->areas[Name()].actors.push_back(actor);

			// Also register this actor's current CRE bytes (HP,
			// inventory, spellbook, status, ...) for the on-disk
			// checkpoint below - the in-memory cache line just above
			// already covers a same-session revisit (the live Actor/
			// CREResource objects are reused verbatim), but a process
			// restart only has whatever WriteToFile() wrote to disk.
			_EmbedActorCRE(actor);
		}
		_DetachFromCurrentRegion(actor);

		actor->Release();
	}
	fActors.clear();

	for (uint32 c = 0; c < fRegions.size(); c++) {
		if (fRegions[c] != NULL)
			fRegions[c]->Release();
	}
	fRegions.clear();

	// Remember each container's remaining contents (looting mutates the
	// C++ Container, never the ARE resource) so a chest emptied this
	// session stays empty on re-entry - see _InitContainers().
	auto& cachedContents =
		Game::Get()->GetAreaCache()->areas[Name()].containerContents;
	for (uint32 c = 0; c < fContainers.size(); c++) {
		if (fContainers[c] != NULL) {
			cachedContents[c] = fContainers[c]->ContainerItems();
			fContainers[c]->Release();
		}
	}
	fContainers.clear();

	for (uint32 c = 0; c < fDoors.size(); c++) {
		if (fDoors[c] != NULL)
			fDoors[c]->Release();
	}
	fDoors.clear();

	for (uint32 c = 0; c < fAnimations.size(); c++)
		delete fAnimations[c];
	fAnimations.clear();

	if (fBackMap != NULL) {
		delete fBackMap;
		fBackMap = NULL;
	}

	if (fBlitMask != NULL) {
		fBlitMask->Release();
		fBlitMask = NULL;
	}

	gResManager->ReleaseResource(fWed);
	fWed = NULL;
	// Checkpoint this area's own current state to disk too (not just the
	// in-memory cache below) - see ARAResource::WriteToFile()'s own
	// comment for exactly what that captures. Every actor that needed
	// embedding was already handled above, in the loop that just cleared
	// fActors, so WriteCheckpoint()'s own embedding pass here is a no-op -
	// called anyway for the single file write, rather than duplicating it.
	// Always written, even when Game::Load() is about to discard this
	// session's unsaved progress - Load() wipes and rebuilds the whole
	// checkpoint directory from the save being loaded right after
	// (Core::UnloadCurrentRoom()) anyway, so writing here first is
	// harmless, just about to be overwritten wholesale.
	WriteCheckpoint();

	// Kept alive in the in-memory cache too (see Game::AreaCache's own
	// comment) rather than released - it owns the IE::door/IE::actor
	// structs Door/Actor objects alias directly (fAreaDoor/fActor), so a
	// door's open/closed/locked state (an actor's own state is handled
	// separately, above) would otherwise reset to the file's static
	// defaults every time this area is left and re-entered. Ownership
	// transfers as-is (no extra Acquire()) - this room already held the
	// one reference GetARA()/LoadFromFile()/the cache handoff gave it.
	Game::Get()->GetAreaCache()->areas[Name()].area = fArea;
	fArea = NULL;

	// Loose items dropped on the floor here (see AddGroundItem()) - not
	// in the ARE resource, so they'd be lost otherwise. Session-only.
	Game::Get()->GetAreaCache()->areas[Name()].groundPiles = std::move(fGroundPiles);
	fGroundPiles.clear();
	if (fHeightMap != NULL) {
		fHeightMap->Release();
		fHeightMap = NULL;
	}
	if (fLightMap != NULL) {
		fLightMap->Release();
		fLightMap = NULL;
	}
	if (fSearchMap != NULL) {
		delete fSearchMap;
		fSearchMap = NULL;
	}

	gResManager->TryEmptyResourceCache();
}


bool
AreaRoom::_IsVisibleOnScreen(const Actor* actor) const
{
	try {
		GFX::rect actorFrame = rect_to_gfx_rect(actor->Frame());
		GFX::rect mapRect = rect_to_gfx_rect(VisibleMapArea());
		if (actorFrame.Intersects(mapRect))
			return true;
	} catch (...) {
		// most likely there is no animation, so actor->Frame() throws an exception
	}
	return false;
}


bool
AreaRoom::_GetEntrance(const std::string& entranceName, IE::entrance& outEntrance) const
{
	for (uint32 e = 0; !entranceName.empty() && e < fArea->CountEntrances(); e++) {
		IE::entrance entrance = fArea->EntranceAt(e);
		// Case insensitive comparison
		if (strcasecmp(entranceName.c_str(), entrance.name) == 0) {
			outEntrance = entrance;
			return true;
		}
	}

	// No name, or none the area has: the first entrance.
	if (!entranceName.empty()) {
		std::cerr << Log::Red << "_GetEntrance: no entrance named " << entranceName
			<< Log::Normal << std::endl;
	}
	try {
		outEntrance = fArea->EntranceAt(0);
		return true;
	} catch (std::out_of_range& ex) {
		std::cerr << Log::Red << "_GetEntrance: no entrance at 0" << Log::Normal << std::endl;
	}
	return false;
}
