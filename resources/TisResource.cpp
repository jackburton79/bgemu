#include <jgame/Bitmap.h>
#include "TisResource.h"
#include <jgame/GraphicsEngine.h>
#include <jgame/Stream.h>

using namespace jgame;


#define TIS_SIGNATURE "TIS "
#define TIS_VERSION_1 "V1.0"

const static int kTileDataSize = 1024 + 4096;
const static int kDataOffset = 8; //strlen(TIS_SIGNATURE) + strlen(TIS_VERSION_1);

/* static */
Resource*
TISResource::Create(const res_ref& name)
{
	return new TISResource(name);
}


TISResource::TISResource(const res_ref &name)
	:
	Resource(name, RES_TIS),
	fDataOffset(0)
{
}


TISResource::~TISResource()
{
	for (auto tile: fCachedTiles)
		tile.second->Release();
}


bool
TISResource::Load(Archive *archive, uint32 key)
{
	if (!Resource::Load(archive, key))
		return false;

	if (CheckSignature(TIS_SIGNATURE)) {
		if (CheckVersion(TIS_VERSION_1))
			fDataOffset = kDataOffset;
	}
	return true;
}


Bitmap*
TISResource::TileAt(int index)
{
	if (index < 0)
		return NULL;

	Bitmap* tile = NULL;
	auto entry = fCachedTiles.find(index);
	if (entry != fCachedTiles.end())
		tile = entry->second;
	else {
		tile = _GetTileAt(index);
		fCachedTiles[index] = tile;
	}

	if (tile != NULL)
		tile->Acquire();

	return tile;
}


Bitmap*
TISResource::_GetTileAt(int index)
{
	fData->Seek(fDataOffset + index * kTileDataSize, SEEK_SET);

	Bitmap* bitmap = new Bitmap(TILE_WIDTH, TILE_HEIGHT, 8);
	try {
		GFX::Palette palette;
		for (int i = 0; i < 256; i++) {
			palette.colors[i].b = fData->ReadByte();
			palette.colors[i].g = fData->ReadByte();
			palette.colors[i].r = fData->ReadByte();
			palette.colors[i].a = fData->ReadByte();
		}

		uint8 *pixels = reinterpret_cast<uint8*>(bitmap->Pixels());
		for (int i = 0; i < 4096; i++) {
			uint8 pixel = fData->ReadByte();
			*pixels++ = pixel;
		}

		bitmap->SetPalette(palette);
	} catch (...) {
		bitmap->Release();
		bitmap = NULL;
	}

	return bitmap;
}
