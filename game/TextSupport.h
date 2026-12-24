/*
 * TextDrawing.h
 *
 *  Created on: 03/set/2013
 *      Author: stefano
 */

#ifndef TEXTSUPPORT_H_
#define TEXTSUPPORT_H_


#include <jgame/SupportDefs.h>

#include <climits>
#include <map>
#include <string>

using namespace jgame;

class BAMResource;
namespace jgame { class Bitmap; }

namespace jgame {
namespace GFX {
	struct rect;
	struct point;
	class Palette;
}
}

enum text_attributes {
	TEXT_NONE = 0,
	TEXT_SELECTED = 4096
};


// Plain yellow and plain black text
extern const GFX::Palette kPaletteYellow;
extern const GFX::Palette kPaletteBlack;

// The gradient TOOLFONT (and TOOLTIP, same story) needs supplied
// explicitly whenever it's rendered - see the .cpp for why. Shared/
// lazily-built rather than a per-call-site local, so every caller gets
// the exact same color instead of each hand-rolling its own copy.
const GFX::Palette& ToolfontPalette();


class GameFont {
public:
	GameFont(const std::string& fontName);
	~GameFont();

	std::string Name() const;
	uint16 Height() const;
	uint16 StringWidth(const std::string& string, uint16* height = NULL) const;

	std::string TruncateString(std::string& string, uint16 maxWidth, uint16* truncatedWidth = NULL) const;

	// The RenderString methods only work if the destination
	// bitmap is 8-bit paletted
	void RenderString(const std::string& string,
					uint32 flags, Bitmap* bitmap,
					const GFX::Palette* palette = NULL) const;

	void RenderString(const std::string& string,
					uint32 flags, Bitmap* bitmap,
					const GFX::Palette* palette,
					const GFX::point& point,
					const uint32 maxWidth = UINT_MAX) const;

	Bitmap* GetRenderedString(const std::string& string,
							  uint32 flags,
							  const GFX::Palette* palette = NULL) const;

	uint8 TransparentIndex() const { return fTransparentIndex; };

	struct Glyph {
		int char_code;
		Bitmap* bitmap;
	};

private:
	GameFont(const GameFont&);

	void _LoadGlyphs(const std::string& fontName);
	void _RenderString(const std::string& string,
					uint32 flags, Bitmap* bitmap,
					const GFX::Palette* palette,
					const GFX::point& point,
					const uint32 maxWidth) const;
	void _PrepareGlyphs(const std::string& string, uint16& width, uint16& height,
				std::vector<Glyph> *glyphs = NULL) const;
	GFX::rect _GetContainerRect(uint16 textWidth,
								 uint32 flags,
								 const GFX::point& destPoint,
								 uint16 width, uint16 height,
								 uint16 containerHeight) const;
	GFX::rect _CalcGlyphRect(const Glyph& glyph, uint32 flags,
							   const GFX::rect& containerRect) const;

	std::string fName;

	typedef std::map<char, Glyph> GlyphMap;
	GlyphMap fGlyphs;
	uint16 fHeight;
	uint16 fBaseLine;
	GFX::Palette* fPalette;

	uint8 fTransparentIndex;
};


class FontRoster {
public:
	static const GameFont* GetFont(const std::string& name);
	static void Destroy();

private:
	typedef std::map<std::string, GameFont*> FontsMap;
	static FontsMap sFonts;
};


#endif /* TEXTDRAWING_H_ */
