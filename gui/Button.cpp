/*
 * Button.cpp
 *
 *  Created on: 19/ott/2012
 *      Author: stefano
 */

#include "BamResource.h"
#include "Button.h"
#include <jgame/GraphicsEngine.h>
#include "GUI.h"
#include "ResManager.h"
#include "RoomBase.h"
#include "TextSupport.h"
#include "Window.h"

#include <algorithm>
#include <string>

using namespace jgame;


Button::Button(IE::button* button)
	:
	Control(button),
	fDisabledBitmap(NULL),
	fSelectedBitmap(NULL),
	fPressedBitmap(NULL),
	fUnpressedBitmap(NULL),
	fIcon(NULL),
	fText(NULL),
	fIconCropped(false),
	fIconCount(0),
	fCoverBackground(false),
	fHighlighted(false),
	fEnabled(true),
	fSelected(false),
	fPressed(false),
	fToggled(false),
	fDragCapture(false),
	fArmedByPress(false),
	fFrameless(false)
{
	BAMResource *resource = gResManager->GetBAM(button->image);
	if (resource == NULL)
		return;

	try {
		fDisabledBitmap = resource->FrameForCycle(button->cycle, button->frame_disabled);
		fSelectedBitmap = resource->FrameForCycle(button->cycle, button->frame_selected);
		fPressedBitmap = resource->FrameForCycle(button->cycle, button->frame_pressed);
		fUnpressedBitmap = resource->FrameForCycle(button->cycle, button->frame_unpressed);
	} catch (...) {
		// A bad frame index in this control's own data (rare, but real -
		// see CHUIResource::GetWindow()'s comment on this exact case)
		// must not leak whatever FrameForCycle() allocated before
		// throwing, nor the BAM resource's extra reference below - the
		// constructor never finishes, so ~Button() never runs to release
		// them itself.
		gResManager->ReleaseResource(resource);
		if (fDisabledBitmap != NULL)
			fDisabledBitmap->Release();
		if (fSelectedBitmap != NULL)
			fSelectedBitmap->Release();
		if (fPressedBitmap != NULL)
			fPressedBitmap->Release();
		if (fUnpressedBitmap != NULL)
			fUnpressedBitmap->Release();
		throw;
	}
	gResManager->ReleaseResource(resource);
}


Button::~Button()
{
	if (fDisabledBitmap != NULL)
		fDisabledBitmap->Release();
	if (fSelectedBitmap != NULL)
		fSelectedBitmap->Release();
	if (fPressedBitmap != NULL)
		fPressedBitmap->Release();
	if (fUnpressedBitmap != NULL)
		fUnpressedBitmap->Release();
	if (fIcon != NULL)
		fIcon->Release();
	if (fText != NULL)
		fText->Release();
	if (fCountBitmap != NULL)
		fCountBitmap->Release();
}


void
Button::SetText(const std::string& text)
{
	if (fText != NULL) {
		fText->Release();
		fText = NULL;
	}
	if (text.empty())
		return;

	const GameFont* font = FontRoster::GetFont("TOOLFONT");
	if (font == NULL)
		return;

	// TOOLFONT needs this gradient supplied explicitly - see its own
	// comment (game/TextSupport.cpp) for why.
	fText = font->GetRenderedString(text, 0, &ToolfontPalette());
	if (fText != NULL) {
		fTextRect = GFX::rect(0, 0, fText->Width(), fText->Height());
		fTextRect.CenterIn(Frame());
	}
}


void
Button::SetLatched(bool latched)
{
	fLatched = latched;
}


void
Button::SetEnabled(bool enabled)
{
	fEnabled = enabled;
}


void
Button::SetFrameless(bool frameless)
{
	fFrameless = frameless;
}


void
Button::SetCycle(uint16 cycle)
{
	const IE::button* button = static_cast<const IE::button*>(fControl);
	BAMResource* resource = gResManager->GetBAM(button->image);
	if (resource == NULL)
		return;

	Bitmap* frames[4] = { NULL, NULL, NULL, NULL };
	try {
		frames[0] = resource->FrameForCycle(cycle, button->frame_disabled);
		frames[1] = resource->FrameForCycle(cycle, button->frame_selected);
		frames[2] = resource->FrameForCycle(cycle, button->frame_pressed);
		frames[3] = resource->FrameForCycle(cycle, button->frame_unpressed);
	} catch (...) {
		// A cycle this BAM doesn't have: keep the current art.
		for (Bitmap* frame : frames) {
			if (frame != NULL)
				frame->Release();
		}
		gResManager->ReleaseResource(resource);
		return;
	}
	gResManager->ReleaseResource(resource);

	Bitmap** slots[4] = { &fDisabledBitmap, &fSelectedBitmap, &fPressedBitmap,
		&fUnpressedBitmap };
	for (int i = 0; i < 4; i++) {
		if (*slots[i] != NULL)
			(*slots[i])->Release();
		*slots[i] = frames[i];
	}
}


bool
Button::SetArt(const res_ref& bam, const uint16 framesInCycle[4])
{
	BAMResource* resource = gResManager->GetBAM(bam);
	if (resource == NULL)
		return false;

	Bitmap* frames[4] = { NULL, NULL, NULL, NULL };
	try {
		for (int i = 0; i < 4; i++)
			frames[i] = resource->FrameForCycle(0, framesInCycle[i]);
	} catch (...) {
		for (Bitmap* frame : frames) {
			if (frame != NULL)
				frame->Release();
		}
		gResManager->ReleaseResource(resource);
		return false;
	}
	gResManager->ReleaseResource(resource);

	// Same slot order as SetCycle(): disabled, selected, pressed, unpressed.
	Bitmap** slots[4] = { &fUnpressedBitmap, &fPressedBitmap, &fSelectedBitmap,
		&fDisabledBitmap };
	for (int i = 0; i < 4; i++) {
		if (*slots[i] != NULL)
			(*slots[i])->Release();
		*slots[i] = frames[i];
	}
	return true;
}


void
Button::RestoreArt()
{
	SetCycle(static_cast<const IE::button*>(fControl)->cycle);
}


void
Button::SetIconCount(int count)
{
	if (count == fIconCount)
		return;
	fIconCount = count;
	if (fCountBitmap != NULL) {
		fCountBitmap->Release();
		fCountBitmap = NULL;
	}
	if (count > 1) {
		const GameFont* font = FontRoster::GetFont("TOOLFONT");
		if (font != NULL) {
			// TOOLFONT needs this gradient supplied explicitly - see
			// its own comment (game/TextSupport.cpp) for why.
			fCountBitmap = font->GetRenderedString(std::to_string(count), 0,
				&ToolfontPalette());
		}
	}
}


void
Button::SetIcon(Bitmap* icon, bool coverBackground)
{
	fCoverBackground = (icon != NULL) && coverBackground;
	if (icon == fIcon)
		return;
	if (fIcon != NULL)
		fIcon->Release();
	fIcon = icon;
	if (fIcon != NULL) {
		// Precompute the icon's centered position within the button's
		// own (window-local) frame here rather than in Draw() - both
		// inputs (the icon's fixed size, the button's static CHU-
		// authored frame) are unchanged between frames, so redoing this
		// on every single Draw() call would be wasted work.
		fIconRect = GFX::rect(0, 0, fIcon->Width(), fIcon->Height());
		fIconRect.CenterIn(Frame());
		const GFX::rect frame = Frame();
		fIconCropped = fIcon->Width() > frame.w || fIcon->Height() > frame.h;
		if (fIconCropped) {
			const int w = std::min<int>(fIcon->Width(), frame.w);
			const int h = std::min<int>(fIcon->Height(), frame.h);
			fIconSource = GFX::rect((fIcon->Width() - w) / 2, (fIcon->Height() - h) / 2, w, h);
			fIconRect = GFX::rect(frame.x + (frame.w - w) / 2, frame.y + (frame.h - h) / 2, w, h);
		}
	}
}


void
Button::SetHighlighted(bool highlighted)
{
	fHighlighted = highlighted;
}


void
Button::SetToggled(bool toggled)
{
	fToggled = toggled;
}


void
Button::SetDragCapture(bool captures)
{
	fDragCapture = captures;
}


void
Button::_DrawOutline(uint8 r, uint8 g, uint8 b)
{
	GFX::rect outline = Frame();
	fWindow->ConvertToScreen(outline);
	Bitmap* screen = GraphicsEngine::Get()->ScreenBitmap();
	uint32 color = screen->MapRGBColor(r, g, b);
	screen->StrokeRect(outline, color);
	outline.x += 1;
	outline.y += 1;
	outline.w -= 2;
	outline.h -= 2;
	screen->StrokeRect(outline, color);
}


/* virtual */
void
Button::AttachedToWindow(::Window* window)
{
	Control::AttachedToWindow(window);
}


/* virtual */
void
Button::Draw()
{
	const Bitmap* frame;
	// TODO: the CHU-authored "selected" frame (fSelectedBitmap) isn't used
	// here - for the command-bar icons this ends up wired to (the only
	// buttons SetToggled() is used for so far), it doesn't hold a distinct
	// highlighted look at all: it resolves to a valid, in-bounds frame,
	// but one that's visually identical to a *different* button's own
	// unpressed frame (confirmed by a real screenshot diff), not a
	// highlighted variant of this button's own icon. fToggled below draws
	// an explicit outline instead, same technique as fHighlighted's.
	if (!fEnabled)
		frame = fDisabledBitmap;
	else if (fPressed)
		frame = fPressedBitmap;
	else if (fLatched)
		frame = fSelectedBitmap != NULL ? fSelectedBitmap : fPressedBitmap;
	else
		frame = fUnpressedBitmap;
	if (frame != NULL && !fCoverBackground && !fFrameless) {
		GFX::rect destRect = Frame();
		fWindow->ConvertToScreen(destRect);
		GraphicsEngine::Get()->BlitToScreen(frame, NULL, &destRect);
	}
	if (fIcon != NULL) {
		// fIconRect (an item icon centered over the button's own frame,
		// e.g. for an inventory slot) was already computed in SetIcon()
		// - only the screen conversion needs to happen every frame.
		GFX::rect iconRect = fIconRect;
		fWindow->ConvertToScreen(iconRect);
		GraphicsEngine::Get()->BlitToScreen(fIcon, fIconCropped ? &fIconSource : NULL, &iconRect);

		if (fCountBitmap != NULL) {
			GFX::rect where(iconRect.x + iconRect.w - fCountBitmap->Width(),
							iconRect.y + iconRect.h - fCountBitmap->Height(),
							fCountBitmap->Width(), fCountBitmap->Height());
			GraphicsEngine::Get()->BlitToScreen(fCountBitmap, NULL, &where);
		}
	}
	if (fText != NULL) {
		GFX::rect textRect = fTextRect;
		fWindow->ConvertToScreen(textRect);
		GraphicsEngine::Get()->BlitToScreen(fText, NULL, &textRect);
	}
	if (fHighlighted)
		_DrawOutline(0, 255, 0);
	// Marks a command-bar icon whose window is currently open - same
	// double-stroke outline as fHighlighted's portrait-selection ring,
	// just amber instead of green so the two don't look identical.
	if (fToggled)
		_DrawOutline(255, 180, 0);
	Control::Draw();
}


/* virtual */
void
Button::MouseMoved(IE::point point, uint32 transit)
{
	Control::MouseMoved(point, transit);

	if (transit == Control::MOUSE_ENTER) {
		fSelected = true;
		NotifyHovered(true);
	} else if (transit == Control::MOUSE_EXIT) {
		fSelected = false;
		fPressed = false;
		NotifyHovered(false);
	}
}


/* virtual */
void
Button::MouseDown(IE::point point)
{
	if (!fEnabled)
		return;

	Control::MouseDown(point);
	fPressed = true;

	// Drag-capture buttons (inventory slots - see SetDragCapture()'s own
	// comment) fire their Invoke() here, at press time, instead of
	// waiting for MouseUp() below - a real press-drag-release gesture
	// releases over a *different* button, whose own MouseUp() (not
	// this one) does the resolving; this one needs to have already
	// picked its item up before that happens. Skipped while a drag is
	// already in progress (started by an earlier, separate press) so a
	// plain second click to complete the drop - this engine's other
	// supported gesture, two separate clicks - isn't mistaken for a new
	// pickup; that click's own MouseUp() below already handles it.
	fArmedByPress = fDragCapture && !GUI::Get()->IsDraggingItem();
	if (fArmedByPress)
		Invoke();
}


/* virtual */
bool
Button::RightMouseDown(IE::point point)
{
	if (!fEnabled)
		return false;

	InvokeRightClick();
	return true;
}


/* virtual */
void
Button::MouseUp(IE::point point)
{
	if (!fEnabled)
		return;

	Control::MouseUp(point);
	// fPressed cleared *before* Invoke(), not after: a control's action
	// can synchronously tear down and rebuild the whole GUI;
	// touching `this` after that point would be a use-after-free.
	fPressed = false;

	// This exact press already fired Invoke() above (picked an item up)
	// - if the release is still on this same button (a plain click, no
	// real drag), invoking again here would immediately drop the item
	// right back where it came from (MoveItemToSlot(x,x) is a no-op
	// "success" that clears the drag) and undo the pickup before the
	// player ever gets to place it. Skip it; the item stays held for
	// the next click/release. A real drag that moved off this button
	// before releasing never reaches this at all - Window::MouseUp()
	// dispatches to whichever button is under the cursor at release,
	// and that one's own fArmedByPress is false, so its Invoke() below
	// fires normally and completes the drop.
	if (fArmedByPress) {
		fArmedByPress = false;
		return;
	}
	Invoke();
}
