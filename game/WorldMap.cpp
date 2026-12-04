#include "WorldMap.h"

#include "BmpResource.h"
#include <jgame/Bitmap.h>
#include "Control.h"
#include "Core.h"
#include "Game.h"
#include "Graphics.h"
#include <jgame/GraphicsEngine.h>
#include "GUI.h"
#include "Label.h"
#include "MOSResource.h"
#include "ResManager.h"
#include "TextArea.h"
#include "TextSupport.h"
#include "TisResource.h"
#include "WMAPResource.h"

#include <algorithm>
#include <assert.h>
#include <cstring>
#include <iostream>
#include <stdexcept>

using namespace jgame;


WorldMap::WorldMap(const res_ref& previousArea, int direction)
	:
	fWorldMap(NULL),
	fWorldMapBackground(NULL),
	fWorldMapBitmap(NULL),
	fAreaUnderMouse(NULL),
	fCurrentAreaName(previousArea),
	fDirection(direction)
{
	GUI* gui = GUI::Get();
	gui->Clear();

	if (!gui->Load("GUIWMAP")) {
		throw std::runtime_error("Cannot load GUIWMAP");
	}

	gui->ShowWindow(0);
	gui->Show();

	SetName("WORLDMAP");

	GraphicsEngine::Get()->SetWindowCaption(Name());

	fWorldMap = gResManager->GetWMAP(Name());

	worldmap_entry entry = fWorldMap->WorldMapEntry();
	fWorldMapBackground = gResManager->GetMOS(entry.background_mos);
	if (fWorldMapBackground == NULL) {
		gResManager->ReleaseResource(fWorldMap);
		throw std::runtime_error("Cannot load World map bitmap");
	}
	fWorldMapBitmap = fWorldMapBackground->Image();
	_LoadAreaEntries();
	_RevealAdjacentAreas(previousArea, direction);

	for (uint32 i = 0; i < fWorldMap->CountAreaEntries(); i++) {
		AreaEntry* areaEntry = fAreaEntries.at(i);
		if (!areaEntry->IsVisible())
			continue;

		const Bitmap* iconFrame = areaEntry->Icon();
		IE::point position = areaEntry->Position();
		GFX::rect iconRect(int16(position.x - iconFrame->Frame().w / 2),
					int16(position.y - iconFrame->Frame().h / 2),
					iconFrame->Frame().w, iconFrame->Frame().h);

		iconFrame->BlitTo(fWorldMapBitmap, iconRect.LeftTop());

		if (!areaEntry->Caption().empty()) {
			const GameFont* font = FontRoster::GetFont("TOOLFONT");
			Bitmap* nameBitmap = font->GetRenderedString(areaEntry->Caption(), 0,
														 GFX::kPaletteBlack);
			if (nameBitmap != NULL) {
				GFX::rect textRect = nameBitmap->Frame();
				// center horizontally
				textRect.x = iconRect.x + (iconRect.w - textRect.w) / 2;
				textRect.y = iconRect.y + iconRect.h + 5;
				nameBitmap->BlitTo(fWorldMapBitmap, textRect.LeftTop());
				nameBitmap->Release();
			}
		}
	}

	::Window* window = gui->GetWindow(0);
	if (window != NULL) {
		fSavedControl = window->ReplaceControl(4, this);
	}

	// Control::Frame() is only valid from here on (ReplaceControl() above
	// is what copies the real w/h into it), and SetAreaOffsetCenter()
	// needs it to compute a centered offset - has to run after the icon
	// draw loop above, not before, even though it's previousArea's
	// *position* (not anything screen/offset-related) driving it.
	AreaEntry* currentEntry = _CenterOnArea(previousArea);
	_MarkCurrentArea(currentEntry);
}


WorldMap::~WorldMap()
{
	Unload();
}


/* virtual */
GFX::rect
WorldMap::AreaRect() const
{
	GFX::rect rect;
	rect.x = rect.y = 0;
	rect.w = fWorldMapBitmap->Width();
	rect.h = fWorldMapBitmap->Height();
	return rect;
}


void
WorldMap::Draw()
{
	GraphicsEngine* gfx = GraphicsEngine::Get();

	if (fWorldMap != NULL) {
		GFX::rect sourceRect = Control::Frame();
		ConvertToArea(sourceRect);
		GFX::rect visibleArea = rect_to_gfx_rect(VisibleMapArea());

		// Control::Frame() is window-relative
		GFX::rect viewPort = Control::Frame();
		Window()->ConvertToScreen(viewPort);
		gfx->BlitToScreen(fWorldMapBitmap, &visibleArea, &viewPort);
		if (fAreaUnderMouse != NULL) {
			GFX::rect areaRect = fAreaUnderMouse->Rect();
			areaRect.x += viewPort.x - AreaOffset().x;
			areaRect.y += viewPort.y - AreaOffset().y;
			GraphicsEngine::Get()->ScreenBitmap()->StrokeRect(areaRect, 600);
		}
	}
}


void
WorldMap::MouseDown(IE::point point)
{
	if (fAreaUnderMouse == NULL)
		return;

	// Clicking the area the party is actually standing in (backgrounded
	// in Core::fPreviousRoom) used to go through Core::LoadArea() like
	// any other destination - which unconditionally discards that
	// backgrounded room (see Core::UnloadCurrentRoom()) and builds a
	// fresh AreaRoom from scratch instead, at an arbitrary entrance
	// (WorldMap::MouseDown() passes no entrance name) rather than back
	// where the party actually was. ReturnFromWorldMap() - the same path
	// GUIWMAP's "Done" button already uses - is the correct one here: no
	// real travel is happening, the party never left.
	if (fAreaUnderMouse->Name() == fCurrentAreaName) {
		Core::Get()->ReturnFromWorldMap();
		return;
	}

	// Travel only along the links from the area left through an edge (a manual
	// open has no such area), the way GemRB finds the path.
	arealink_entry link;
	if (!_FindTravelLink(fAreaUnderMouse, link))
		return;

	const std::string entrance(link.entry_point, strnlen(link.entry_point, sizeof(link.entry_point)));
	Core::Get()->LoadArea(fAreaUnderMouse->Name(), fAreaUnderMouse->LongName(), entrance);
}


// An area the map lets the party go to: visible and reachable.
bool
WorldMap::_IsWalkable(const AreaEntry* area) const
{
	const uint32 kWalkable = AREA_VISIBLE | AREA_REACHABLE;
	return (area->Flags() & kWalkable) == kWalkable;
}


// The last link of the cheapest path from the area left to `destination`,
// through walkable areas by the links of all four edges, and so the entrance
// to arrive at. False if there is no path.
bool
WorldMap::_FindTravelLink(const AreaEntry* destination, arealink_entry& lastLink) const
{
	if (fDirection < 0)
		return false;

	const size_t count = fAreaEntries.size();
	size_t start = count;
	size_t target = count;
	for (size_t i = 0; i < count; i++) {
		if (fAreaEntries[i]->Name() == fCurrentAreaName)
			start = i;
		if (fAreaEntries[i] == destination)
			target = i;
	}
	if (start == count || target == count)
		return false;

	const uint32 kUnreached = 0xffffffff;
	std::vector<uint32> distance(count, kUnreached);
	std::vector<bool> done(count, false);
	std::vector<arealink_entry> via(count);
	distance[start] = 0;
	while (true) {
		size_t current = count;
		for (size_t i = 0; i < count; i++) {
			if (!done[i] && distance[i] != kUnreached
					&& (current == count || distance[i] < distance[current]))
				current = i;
		}
		if (current == count)
			break;
		done[current] = true;

		for (int direction = 0; direction < 4; direction++) {
			uint32 linkIndex, linkCount;
			fAreaEntries[current]->LinkRange(direction, &linkIndex, &linkCount);
			for (uint32 l = 0; l < linkCount; l++) {
				const arealink_entry link = fWorldMap->GetAreaLink(linkIndex + l);
				if (link.destination_index >= count || !_IsWalkable(fAreaEntries[link.destination_index]))
					continue;
				const uint32 total = distance[current] + link.travel_time * 4;
				if (total < distance[link.destination_index]) {
					distance[link.destination_index] = total;
					via[link.destination_index] = link;
				}
			}
		}
	}

	if (distance[target] == kUnreached || target == start)
		return false;
	lastLink = via[target];
	return true;
}


void
WorldMap::MouseMoved(IE::point point, uint32 transit)
{
	ConvertFromScreen(point);
	ConvertToArea(point);

	fAreaUnderMouse = NULL;

	for (const auto area : fAreaEntries) {
		if (_IsWalkable(area) && area->Rect().Contains(point.x, point.y)) {
			fAreaUnderMouse = area;
			break;
		}
	}

	GUI::Get()->SetArrowCursor(IE::CURSOR_HAND);
#if 0
	::Window* window = GUI::Get()->GetWindow(0);
	if (window == NULL)
		return;
	Label* label = dynamic_cast<Label*>(window->GetControlByID(268435458));
	if (label != NULL) {
		if (fAreaUnderMouse != NULL) {
			label->SetText(fAreaUnderMouse->Caption());
		} else
			label->SetText("");
	}
#endif
}


/* virtual */
void
WorldMap::Unload()
{
	_UnloadWorldMap();
	RoomBase::Unload();
}


/* virtual */
void
WorldMap::ReloadArea()
{
}


void
WorldMap::_UnloadWorldMap()
{
	std::cout << "WorldMap::Unload()" << std::endl;

	// TODO: here we could have been called by the Window destructor,
	// so some of these fields could have already been deleted
	DetachFromWindow();
	GraphicsEngine::Get()->ScreenBitmap()->Clear(0);

	for (auto entry : fAreaEntries)
		delete entry;
	fAreaEntries.clear();

	if (fWorldMap != nullptr) {
		gResManager->ReleaseResource(fWorldMap);
		fWorldMap = NULL;
	}
	if (fWorldMapBackground != nullptr) {
		gResManager->ReleaseResource(fWorldMapBackground);
		fWorldMapBackground = NULL;
	}
	if (fWorldMapBitmap != NULL) {
		fWorldMapBitmap->Release();
		fWorldMapBitmap = NULL;
	}

	gResManager->TryEmptyResourceCache();
}


void
WorldMap::_LoadAreaEntries()
{
	for (uint32 c = 0; c < fWorldMap->CountAreaEntries(); c++) {
		AreaEntry* areaEntry = fWorldMap->GetAreaEntry(c);

		areaEntry->SetFlags(Game::Get()->ApplyAreaMapFlags(areaEntry->Name().CString(),
			areaEntry->Flags()));

		fAreaEntries.push_back(areaEntry);
	}
}


// The area just left is visited, visible and reachable, and leaving it
// through an edge (`direction`, -1 for a manual open) makes the neighbors on
// that side that are AREA_VISIBLE_FROM_ADJACENT visible and reachable, as
// GemRB's WorldMap::UpdateAreaVisibility() does. Kept in Game so it survives
// this WorldMap; this instance's entries are updated too, since
// _LoadAreaEntries() already ran.
void
WorldMap::_RevealAdjacentAreas(const res_ref& previousArea, int direction)
{
	const uint32 kVisibleReachable = AREA_VISIBLE | AREA_REACHABLE;
	for (auto entry : fAreaEntries) {
		if (entry->Name() != previousArea)
			continue;

		Game::Get()->ChangeAreaMapFlags(previousArea.CString(),
			kVisibleReachable | AREA_VISITED, 0);
		entry->SetFlags(entry->Flags() | kVisibleReachable | AREA_VISITED);

		uint32 linkIndex, linkCount;
		entry->LinkRange(direction, &linkIndex, &linkCount);
		for (uint32 i = 0; i < linkCount; i++) {
			arealink_entry link = fWorldMap->GetAreaLink(linkIndex + i);
			if (link.destination_index >= fAreaEntries.size())
				continue;

			AreaEntry* destination = fAreaEntries[link.destination_index];
			if ((destination->Flags() & AREA_VISIBLE_FROM_ADJACENT) == 0)
				continue;

			Game::Get()->ChangeAreaMapFlags(destination->Name().CString(), kVisibleReachable, 0);
			destination->SetFlags(destination->Flags() | kVisibleReachable);
		}
		return;
	}
}


AreaEntry*
WorldMap::_CenterOnArea(const res_ref& areaName)
{
	for (auto entry : fAreaEntries) {
		if (entry->Name() != areaName)
			continue;

		SetAreaOffsetCenter(entry->Position());
		return entry;
	}
	return NULL;
}


// A permanent "you are here" marker (as opposed to the transient hover
// highlight WorldMap::Draw() already strokes around fAreaUnderMouse) for
// the area actually backgrounded under this WorldMap - baked directly
// into fWorldMapBitmap alongside the icons/captions above instead of
// redrawn every frame, same reasoning as those.
void
WorldMap::_MarkCurrentArea(const AreaEntry* entry)
{
	if (entry == NULL)
		return;

	GFX::rect rect = entry->Rect();
	uint32 color = fWorldMapBitmap->MapRGBColor(0, 255, 0);
	fWorldMapBitmap->StrokeRect(rect, color);
}
