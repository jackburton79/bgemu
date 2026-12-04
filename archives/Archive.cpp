#include "Archive.h"
#include "BIFArchive.h"
#include "DirectoryArchive.h"
#include <jgame/Log.h>
#include "FileArchive.h"
#include <jgame/Utils.h>

#include <stdio.h>
#include <string.h>
#include <new>

using namespace jgame;

/* static */
Archive*
Archive::Create(const char *path)
{
	Archive* archive = NULL;
	const char* ext = extension(path);
	try {
		if (ext == NULL) { // TODO: Not so nice
			archive = new DirectoryArchive(path);
		} else if (!strcasecmp(ext, "bif"))
			archive = new BIFArchive(path);
		else {
			archive = new PlainFileArchive(path);
		}
	} catch (std::exception& e) {
		std::cerr << Log::Red << e.what() << Log::Normal << std::endl;
		delete archive;
		archive = NULL;
	}
	return archive;
}
