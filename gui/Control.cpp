/*
 * Control.cpp
 *
 *  Created on: 19/ott/2012
 *      Author: stefano
 */

#include "Control.h"

#include "Button.h"
#include <jgame/GraphicsDefs.h>
#include "GUI.h"
#include "Label.h"
#include "Scrollbar.h"
#include "Slider.h"
#include "TextArea.h"
#include "TextEdit.h"
#include "Window.h"

using namespace jgame;


Control::Control(IE::control* control)
	:
	fWindow(NULL),
	fControl(control)
{
}


Control::~Control()
{
	// fControl was allocated with new uint8[]
	delete[] (uint8*)fControl;
}


uint32
Control::ID() const
{
	return fControl->id;
}


int
Control::Type() const
{
	return fControl->type;
}


IE::control*
Control::InternalControl() const
{
	return fControl;
}


/* virtual */
void
Control::Draw()
{
}


/* virtual */
void
Control::AttachedToWindow(::Window* window)
{
	fWindow = window;
}


/* virtual */
void
Control::DetachedFromWindow(::Window* window)
{
	fWindow = nullptr;
}


/* virtual */
void
Control::MouseMoved(IE::point point, uint32 transit)
{
	if (transit == MOUSE_ENTER)
		GUI::Get()->SetArrowCursor(IE::CURSOR_HAND);
}


/* virtual */
void
Control::MouseDown(IE::point point)
{
}


/* virtual */
void
Control::MouseUp(IE::point point)
{
}


/* virtual */
bool
Control::RightMouseDown(IE::point point)
{
	return false;
}


/* virtual */
void
Control::Pulse()
{
}


void
Control::Invoke()
{
	GUI::Get()->ControlInvoked(ID(), fWindow->ID(), fWindow->OwnerCHU());
}


void
Control::InvokeRightClick()
{
	GUI::Get()->ControlRightClicked(ID(), fWindow->ID(), fWindow->OwnerCHU());
}


void
Control::NotifyHovered(bool inside)
{
	GUI::Get()->ControlHovered(ID(), fWindow->ID(), fWindow->OwnerCHU(), inside);
}


IE::point
Control::Position() const
{
	IE::point point = { int16(fControl->x), int16(fControl->y) };
	return point;
}


void
Control::SetPosition(uint16 x, uint16 y)
{
	fControl->x = x;
	fControl->y = y;
}


IE::point
Control::ScreenPosition() const
{
	IE::point point = Position();
	fWindow->ConvertToScreen(point);
	return point;
}


uint16
Control::Width() const
{
	return fControl->w;
}


uint16
Control::Height() const
{
	return fControl->h;
}


GFX::rect
Control::Frame() const
{
	GFX::rect frame((sint16)fControl->x, (sint16)fControl->y,
			fControl->w, fControl->h);
	return frame;
}


void
Control::SetFrame(uint16 x, uint16 y, uint16 width, uint16 height)
{
	fControl->x = x;
	fControl->y = y;
	fControl->w = width;
	fControl->h = height;
}


void
Control::ConvertFromScreen(IE::point& point) const
{
	point.x -= Position().x ;
	point.y -= Position().y ;
}


Window *
Control::Window() const
{
	return fWindow;
}


void
Control::Print() const
{
	fControl->Print();
}


/* static */
Control*
Control::CreateControl(IE::control* control)
{
	switch (control->type) {
		case IE::CONTROL_BUTTON:
			return new Button((IE::button*)control);
		case IE::CONTROL_LABEL:
			return new Label((IE::label*)control);
		case IE::CONTROL_TEXTAREA:
			return new TextArea((IE::text_area*)control);
		case IE::CONTROL_SLIDER:
			return new Slider((IE::slider*)control);
		case IE::CONTROL_SCROLLBAR:
			return new Scrollbar((IE::scrollbar*)control);
		case IE::CONTROL_TEXTEDIT:
			return new TextEdit((IE::text_edit*)control);
		default:
			return new Control(control);
	}
}
