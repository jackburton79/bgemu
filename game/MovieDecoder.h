#ifndef __MOVIEDECODER_H
#define __MOVIEDECODER_H

#include <jgame/Bitmap.h>

using namespace jgame;


#define DEBUG 1

namespace jgame {
namespace GFX {
	struct Color;
}
}
class MovieDecoderObserver {
public:
	virtual ~MovieDecoderObserver() {};
	virtual void BlockDecoded(uint8 opcode, const GFX::rect& rect) = 0;
	virtual void Print() = 0;
};
namespace jgame { class GraphicsEngine; }
namespace jgame { class Stream; }
class MovieDecoder {
public:
	MovieDecoder();
	~MovieDecoder();

	bool AllocateBuffer(uint16 width, uint16 height, uint16 version, bool trueColor);
	bool InitVideoMode(uint16 width, uint16 height, uint16 flags);
	void BlitBackBuffer();

	void SetDecodingMap(uint8 *map, uint32 size);
	void SetPalette(uint16 start, uint16 count, uint8 palette[]);
	void DecodeDataBlock(Stream *stream, uint32 length);

	Bitmap *CurrentFrame();

	void SetDecoderObserver(MovieDecoderObserver* observer);
	int Test();

private:
	uint8 *fDecodingMap;
	uint32 fMapSize;

	Bitmap *fNewFrame;
	Bitmap *fCurrentFrame;
	Bitmap *fScratchBuffer;

	GFX::Color fColors[256] = {};
	GFX::rect fActiveRect;
	uint16 fVersion;

	MovieDecoderObserver* fObserver;

	void Opcode0(Stream* stream, uint8* pixels, GFX::rect* rect);
	void Opcode1(Stream* stream, uint8* pixels, GFX::rect* rect);
	void Opcode2(Stream* stream, uint8* pixels, GFX::rect* rect);
	void Opcode3(Stream* stream, uint8* pixels, GFX::rect* rect);
	void Opcode4(Stream* stream, uint8* pixels, GFX::rect* rect);
	void Opcode5(Stream* stream, uint8* pixels, GFX::rect* rect);
	void Opcode6(Stream* stream, uint8* pixels, GFX::rect* rect);
	void Opcode7(Stream* stream, uint8* pixels, GFX::rect* rect);
	void Opcode8(Stream* stream, uint8* pixels, GFX::rect* rect);
	void Opcode9(Stream* stream, uint8* pixels, GFX::rect* rect);
	void OpcodeA(Stream* stream, uint8* pixels, GFX::rect* rect);
	void OpcodeB(Stream* stream, uint8* pixels, GFX::rect* rect);
	void OpcodeC(Stream* stream, uint8* pixels, GFX::rect* rect);
	void OpcodeD(Stream* stream, uint8* pixels, GFX::rect* rect);
	void OpcodeE(Stream* stream, uint8* pixels, GFX::rect* rect);
	void OpcodeF(Stream* stream, uint8* pixels, GFX::rect* rect);

#if DEBUG
	void TestInit(uint8 opcode, const uint8 data[], uint32 size, const char* name = NULL);
	void TestExecute(uint8 opcode, const uint8 data[], uint32 size, const char* name = NULL);
	void TestFinish(Bitmap* bitmap, const uint8 expectedResult[], uint32 dataSize);
	void TestOpcode4A();
	void TestOpcode4B();
	void TestOpcode7A();
	void TestOpcode7B();
	void TestOpcode8A();
	void TestOpcode8B();
	void TestOpcode8C();
	void TestOpcode9A();
	void TestOpcode9B();
	void TestOpcode9C();
	void TestOpcodeA1();
	void TestOpcodeA2();
	void TestOpcodeA3();
	void TestOpcodeB();
	void TestOpcodeC();
	void TestOpcodeD();
	void TestOpcodeE();
	void TestOpcodeF();
#endif
};

typedef void (MovieDecoder::*opcode)(Stream* stream, uint8* pixels, GFX::rect* rect);

#endif // __MOVIEDECODER_H
