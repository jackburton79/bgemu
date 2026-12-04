/*
 * TextArea.h
 *
 *  Created on: 20/ott/2012
 *      Author: stefano
 */

#pragma once

#include "Control.h"

#include <string>
#include <vector>

namespace jgame {
namespace GFX {
	class Palette;
}
}
namespace jgame { class Bitmap; }
class GameFont;

using namespace jgame;

class Scrollbar;
class TextArea: public Control {
public:
	enum text_attributes {
		TEXTSPAN_SELECTED = 1,
		TEXTSPAN_RED = 2,
		TEXTSPAN_YELLOW = 4
	};

	class TextLine {
	public:
		TextLine();
		IE::rect Frame() const;

		std::string text;
		uint32 attributes;
		uint16 width;
		uint16 height;
		int32 dialog_option;
	};

	TextArea(IE::text_area* text);
	virtual ~TextArea();

	void Draw() override;
	void MouseDown(IE::point point) override;
	void MouseMoved(IE::point point, uint32 transit) override;

	void SetScrollbar(Scrollbar* scrollbar);

	void AddText(const char* text);
	void AddDialogText(const char* text, int32 dialogOption);
	void ClearText();
	
	typedef std::vector<TextArea::TextLine> TextLines;
	
	void SetLines(const TextLines& lines);
	void GetLines(TextLines& lines) const;

	void ScrollBy(int16 x, int16 y);
	void ScrollTo(int16 x, int16 y);

private:
	Bitmap* fBitmap;
	
	TextLines fLines;
	TextLine* fSelected;

	int16 fYOffset;
	bool fChanged;

	Scrollbar* fScrollbar;

	void _AddText(std::string textString, int32 dialogOption);
	void _UpdateScrollbar();
	const TextLine* _HitTestLines(IE::point point) const;
	// Total pixel height of all lines; how far the content can scroll.
	int16 _ContentHeight() const;
	int16 _MaxYOffset() const;
};

