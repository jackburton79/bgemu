#include "BmpResource.h"

#include <jgame/Bitmap.h>
#include <jgame/Stream.h>

using namespace jgame;



/* static */
Resource*
BMPResource::Create(const res_ref& name)
{
	return new BMPResource(name);
}


BMPResource::BMPResource(const res_ref &name)
	:
	Resource(name, RES_BMP)
{
}


BMPResource::~BMPResource()
{
}


Bitmap*
BMPResource::Image()
{
	return Bitmap::Load(fData->Data(), fData->Size());
}


bool
BMPResource::Load(Archive *archive, uint32 key)
{
	return Resource::Load(archive, key);
}
