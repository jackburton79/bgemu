#pragma once

#include "Control.h"
#include <jgame/GraphicsDefs.h>
#include "IETypes.h"
#include "Object.h"

using namespace jgame;


class AreaEntry;
namespace jgame { class Bitmap; }
class Region;
class RoomBase : public Object, public Control {
public:
	RoomBase();

	virtual void Unload();

	virtual IE::rect Frame() const;

	// AreaRect is the size of the complete area map, starting at 0,0
	virtual GFX::rect AreaRect() const = 0;

	// The area of the map which is visible on screen
	IE::rect VisibleMapArea() const;
	IE::point AreaOffset() const;
	IE::point AreaCenterPoint() const;
	void SetAreaOffset(const IE::point& point);
	void SetRelativeAreaOffset(int16 xDelta, int16 yDelta);
	void SetAreaOffsetCenter(const IE::point& point);

	IE::point CenteredOffset(const IE::point& point) const;
	IE::point LeftToppedOffset(const IE::point& point) const;

	void SanitizeOffsetLeftTop(IE::point& point) const;
	void SanitizeOffsetCenter(IE::point& point) const;

	void ConvertToArea(GFX::rect& rect);
	void ConvertToArea(IE::point& point);
	void ConvertFromArea(GFX::rect& rect);
	void ConvertFromArea(IE::point& point);

	virtual void Draw() = 0;
	virtual void MouseDown(IE::point point) = 0;
	virtual void MouseMoved(IE::point point, uint32 transit) = 0;

	virtual void ToggleOverlays();
	virtual void TogglePolygons();
	virtual void ToggleAnimations();
	virtual void ToggleSearchMap();
	void ToggleConsole();

	virtual void ReloadArea() = 0;

	virtual void VideoAreaChanged(uint16 width, uint16 height);

	// Undoes the ReplaceControl() a subclass's constructor used to graft
	// itself into a CHU window (restoring whatever control used to sit
	// there). Must run before that window is destroyed (e.g. by
	// GUI::Clear()) - Window::~Window() deletes every control still in
	// its list, and this room is not heap-owned by the window/GUI.
	// Both Unload() paths already needed this; Core also calls it
	// directly when backgrounding a room for the world map without
	// unloading it (see Core::LoadWorldMap()/ReturnFromWorldMap()).
	void DetachFromWindow();

	// Rebuilds whatever GUI state Unload()/DetachFromWindow() tore down,
	// for a room that was backgrounded (not unloaded) and is becoming
	// the current room again - see Core::ReturnFromWorldMap(). Default
	// no-op: only AreaRoom is ever backgrounded like this.
	virtual void Resume();

private:
	IE::point fAreaOffset;

protected:
	Control* fSavedControl;

	virtual ~RoomBase();
};

