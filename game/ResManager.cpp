#include "2DAResource.h"
#include "Archive.h"
#include "AreaResource.h"
#include "BamResource.h"
#include "BmpResource.h"
#include "BCSResource.h"
#include "CHUIResource.h"
#include "CreResource.h"
#include "Core.h"
#include "DLGResource.h"
#include "GamResource.h"
#include "GeneratedIDS.h"
#include "IDSResource.h"
#include "ITMResource.h"
#include "IETypes.h"
#include "KeyDatabase.h"
#include "KEYResource.h"
#include <jgame/Log.h>
#include "MOSResource.h"
#include "MveResource.h"
#include "PLTResource.h"
#include "ResManager.h"
#include "Resource.h"
#include "SPLResource.h"
#include "STOResource.h"
#include "TisResource.h"
#include "TLKResource.h"
#include "VVCResource.h"
#include "WAVResource.h"
#include "WedResource.h"
#include "WMAPResource.h"

#include <assert.h>
#include <algorithm>
#include <iostream>
#include <limits.h>

using namespace jgame;

#define USE_OVERRIDE 1

#define OVERRIDE_MASK	0x00
#define CACHE_MASK		0x01
#define CD_MASK			0xFC

#define LOC_ROOT		0x01
#define LOC_CD1			0x1 << 2
#define LOC_CD2			0x1 << 3
#define LOC_CD3			0x1 << 4
#define LOC_CD4			0x1 << 5
#define LOC_CD5			0x1 << 6

#define GET_CD(loc)			((loc) & CD_MASK)
#define IS_IN_CACHE(loc)	((loc) & CACHE_MASK)
#define IS_OVERRIDE(loc)	((loc) & OVERRIDE_MASK)

ResourceManager* gResManager = NULL;

static TLKResource* sDialogs;
static IDSResource* sAlignment;
static IDSResource* sGeneral;
static IDSResource* sAnimate;
static IDSResource* sAniSnd;
static IDSResource* sRaces;
static IDSResource* sGenders;
static IDSResource* sClasses;
static IDSResource* sSpecifics;
static IDSResource* sTriggers;
static IDSResource* sActions;
static IDSResource* sObjects;
static IDSResource* sEA;
static IDSResource* sGameTimes;
static IDSResource* sTimes;
static IDSResource* sTimeOfDays;

const char *kKeyResource = "Chitin.key";
const char *kDialogResource = "dialog.tlk";

const char* kComponentName = "ResourceManager: ";

ResourceManager::ResourceManager(const char* path)
	:
	fKeyDB(NULL),
	fDebugLevel(0)
{
	// TODO: Move this elsewhere!
	IE::check_objects_size();

	std::cout << "ResourceManager: set resources path to '";
	fResourcesPath.SetTo(path);
	std::cout << fResourcesPath.String();
	std::cout << "' (from '" << path;
	std::cout << "')" << std::endl;

	fKeyDB = new KeyDatabase();

	std::string keyFilePath = GetFullPath(kKeyResource, LOC_ROOT);
	if (!fKeyDB->Load(keyFilePath.c_str())) {
		throw std::runtime_error("Cannot find key file");
	}
}


ResourceManager::~ResourceManager()
{
	std::cout << kComponentName << "~ResourceManager()" << std::endl;

	gResManager->ReleaseResource(sTimeOfDays);
	gResManager->ReleaseResource(sTimes);
	gResManager->ReleaseResource(sGameTimes);
	gResManager->ReleaseResource(sEA);
	gResManager->ReleaseResource(sObjects);
	gResManager->ReleaseResource(sActions);
	gResManager->ReleaseResource(sTriggers);
	gResManager->ReleaseResource(sSpecifics);
	gResManager->ReleaseResource(sGenders);
	gResManager->ReleaseResource(sRaces);
	gResManager->ReleaseResource(sClasses);
	gResManager->ReleaseResource(sGeneral);
	gResManager->ReleaseResource(sAniSnd);
	gResManager->ReleaseResource(sAnimate);
	gResManager->ReleaseResource(sAlignment);
	gResManager->ReleaseResource(sDialogs);


	std::cout << kComponentName << "Cached resources...";
	std::cout << std::endl;
	for (auto resource: fCachedResources) {
		if (fDebugLevel > 0) {
			std::cout << "resource: " << resource.second->Name();
			std::cout << "(" << strresource(resource.second->Type()) << ")";
			std::cout << " (refcount = " << resource.second->RefCount() << ")..." << std::endl;
		}
	}
	for (auto& injected : fInjectedResources) {
		if (injected.second != NULL && injected.second->Release())
			delete injected.second;
	}
	fInjectedResources.clear();

	std::cout << kComponentName << "Deleting cached resources...";
	std::cout << std::endl;
	for (auto resource: fCachedResources) {
		if (fDebugLevel > 0) {
			std::cout << "Deleting " << resource.second->Name();
			std::cout << "(" << strresource(resource.second->Type()) << ")";
			std::cout << " (refcount = " << resource.second->RefCount() << ")..." << std::endl;
		}
		if (resource.second->Release())
			delete resource.second;
	}

	delete fKeyDB;
	//TryEmptyResourceCache(true);

	for (auto archive: fArchives) {
		delete archive.second;
	}

	std::cout << kComponentName << "Destroyed." << std::endl;
}


/* static */
bool
ResourceManager::Initialize(const char *path)
{
	try {
		if (gResManager == NULL)
			gResManager = new ResourceManager(path);
	} catch (std::exception& e) {
		std::cerr << Log::InRed(e.what()) << std::endl;
		return false;
	}
	return true;
}


/* static */
void
ResourceManager::Destroy()
{
	delete gResManager;
}


void
ResourceManager::SetDebug(int level)
{
	fDebugLevel = level;
}


bool
ResourceManager::ResourceExists(const res_ref& ref, uint16 type) const
{
	return fKeyDB->Find({ ref, type }) != NULL;
}


std::vector<res_ref>
ResourceManager::ResourceNames(uint16 type) const
{
	return fKeyDB->ResourceNames(type);
}


Resource*
ResourceManager::GetResource(const char* fullName)
{
	std::string leaf = fullName;
	leaf.erase(std::min(leaf.find('.'), leaf.size()));
	res_ref name = leaf.c_str();

	auto logError = [&](const std::string& message) {
		std::cerr << Log::InRed(kComponentName) << Log::InRed("GetResource(") << Log::InRed(fullName)
			<< Log::InRed("): ") << Log::InRed(message) << std::endl;
	};

	int type;
	try {
		type = res_string_to_type(fullName);
	} catch (std::exception& e) {
		logError(e.what());
		return NULL;
	}

	if (type < 0) {
		// No "NAME.EXT" given (res_string_to_type() returns -1, rather
		// than throwing, specifically for "no extension present" - see
		// its own header comment) - try every known resource type until
		// one matches, instead of falling through to GetResource(name,
		// -1) below: that cast -1 to a uint16 (65535), which never
		// matches any real type, so the caller would always get a
		// "resource does not exist" error instead of a real lookup.
		// (Originally found via a real crash on `-d GUIINV`/`-d SLNG01`
		// - strresource(65535) used to return NULL, fed unguarded into
		// a std::string append a few lines below in the "does not
		// exist" case; that's now fixed at the source in strresource()
		// itself, since every other call site had the same exposure.)
		for (int i = 0; i < CountResourceTypes(); i++) {
			uint16 candidateType = (uint16)ResourceTypeAt(i);
			if (ResourceExists(name, candidateType))
				return GetResource(name, candidateType);
		}
		logError("no resource with any known type matches this name");
		return NULL;
	}

	return GetResource(name, (uint16)type);
}


Resource*
ResourceManager::GetResource(const res_ref &name, uint16 type)
{
	if (!strcmp(name.CString(), "")) {
		std::cerr << Log::Yellow << kComponentName << "GetResource() called with empty name!" << std::endl;
		std::cerr << Log::Normal;
		return NULL;
	}

	{
		auto it = fInjectedResources.find({ name.CString(), type });
		if (it != fInjectedResources.end()) {
			it->second->Acquire();
			return it->second;
		}
	}

	const ref_type id = {name, type};
	const KeyResEntry *entry = fKeyDB->Find(id);
	if (entry == NULL) {
		std::cerr << Log::InRed(kComponentName) << Log::InRed("GetResource(");
		std::cerr << Log::InRed(name.CString()) << Log::InRed(", ") << Log::InRed(strresource(type));
		std::cerr << Log::InRed("): Resource does not exist!") << std::endl;
		return NULL;
	}

	Resource *result = _FindResource(*entry);
#if USE_OVERRIDE
	if (result == NULL)
		result = _LoadResourceFromOverride(*entry);
#endif
	if (result == NULL)
		result = _LoadResource(*entry);

	if (result != NULL)
		result->Acquire();

	//std::cout << "\t" << "-> refcount " << result->RefCount() << std::endl;
	return result;
}


TLKResource*
ResourceManager::GetTLK(const char* name)
{
	Resource* tlk = NULL;
	Archive *archive = NULL;
	try {
		if (fDebugLevel > 0)
			std::cout << "\t-> Loading Dialogs file '" << name << "'... ";
		tlk = new TLKResource("TLK");
		std::string path = GetFullPath(name, LOC_ROOT);
		archive = Archive::Create(path.c_str());
		if (archive == NULL || tlk->Load(archive, 0) == false)
			return NULL;

		tlk->Acquire();
		if (fDebugLevel > 0)
			std::cout << Log::InGreen("OK!") << std::endl;
	} catch (std::exception& e) {
		if (fDebugLevel > 0)
			std::cout << Log::InRed("FAILED!");
		std::cerr << Log::InRed(e.what()) << std::endl;
		if (tlk->Release())
			delete tlk;
		tlk = NULL;
	}

	delete archive;
	return dynamic_cast<TLKResource*>(tlk);
}


ARAResource*
ResourceManager::GetARA(const res_ref& name)
{
	Resource* resource = GetResource(name, RES_ARA);
	return static_cast<ARAResource*>(resource);
}


BAMResource*
ResourceManager::GetBAM(const res_ref& name)
{
	Resource* resource = GetResource(name, RES_BAM);
	return static_cast<BAMResource*>(resource);
}


BMPResource*
ResourceManager::GetBMP(const res_ref& name)
{
	Resource* resource = GetResource(name, RES_BMP);
	return static_cast<BMPResource*>(resource);
}


BCSResource*
ResourceManager::GetBCS(const res_ref& name)
{
	Resource* resource = GetResource(name, RES_BCS);
	return static_cast<BCSResource*>(resource);
}


CHUIResource*
ResourceManager::GetCHUI(const res_ref& name)
{
	Resource* resource = GetResource(name, RES_CHU);
	return static_cast<CHUIResource*>(resource);
}


CREResource*
ResourceManager::GetCRE(const res_ref& name)
{
	Resource* resource = GetResource(name, RES_CRE);
	return static_cast<CREResource*>(resource);
}


DLGResource*
ResourceManager::GetDLG(const res_ref& name)
{
	Resource* resource = GetResource(name, RES_DLG);
	return static_cast<DLGResource*>(resource);
}


GamResource*
ResourceManager::GetGAM(const res_ref& name)
{
	Resource* resource = GetResource(name, RES_GAM);
	return static_cast<GamResource*>(resource);
}


IDSResource*
ResourceManager::GetIDS(const res_ref& name)
{
	Resource* resource = GetResource(name, RES_IDS);
	return static_cast<IDSResource*>(resource);
}


ITMResource*
ResourceManager::GetITM(const res_ref& name)
{
	Resource* resource = GetResource(name, RES_ITM);
	return static_cast<ITMResource*>(resource);
}


MOSResource*
ResourceManager::GetMOS(const res_ref& name)
{
	Resource* resource = GetResource(name, RES_MOS);
	return static_cast<MOSResource*>(resource);
}


MVEResource*
ResourceManager::GetMVE(const res_ref& name)
{
	Resource* resource = GetResource(name, RES_MVE);
	return static_cast<MVEResource*>(resource);
}


TISResource*
ResourceManager::GetTIS(const res_ref& name)
{
	Resource* resource = GetResource(name, RES_TIS);
	return static_cast<TISResource*>(resource);
}


TWODAResource*
ResourceManager::Get2DA(const res_ref& name)
{
	Resource* resource = GetResource(name, RES_2DA);
	return static_cast<TWODAResource*>(resource);
}


PLTResource*
ResourceManager::GetPLT(const res_ref& name)
{
	Resource* resource = GetResource(name, RES_PLT);
	return static_cast<PLTResource*>(resource);
}


SPLResource*
ResourceManager::GetSPL(const res_ref& name)
{
	Resource* resource = GetResource(name, RES_SPL);
	return static_cast<SPLResource*>(resource);
}


STOResource*
ResourceManager::GetSTO(const res_ref& name)
{
	Resource* resource = GetResource(name, RES_STO);
	return static_cast<STOResource*>(resource);
}


WEDResource*
ResourceManager::GetWED(const res_ref& name)
{
	Resource* resource = GetResource(name, RES_WED);
	return static_cast<WEDResource*>(resource);
}


WMAPResource*
ResourceManager::GetWMAP(const res_ref& name)
{
	Resource* resource = GetResource(name, RES_WMP);
	return static_cast<WMAPResource*>(resource);
}


VVCResource*
ResourceManager::GetVVC(const res_ref& name)
{
	Resource* resource = GetResource(name, RES_VVC);
	return static_cast<VVCResource*>(resource);
}


const char*
ResourceManager::ResourcesPath() const
{
	return fResourcesPath.String();
}


WAVResource*
ResourceManager::GetWAV(const res_ref& name)
{
	Resource* resource = GetResource(name, RES_WAV);
	return static_cast<WAVResource*>(resource);
}


void
ResourceManager::GetCachedResourcesList(StringList& list)
{
	for (auto resource : fCachedResources) {
		std::string resourceName = resource.second->Name();
		resourceName.append("(");
		resourceName.append(strresource(resource.second->Type()));
		resourceName.append(")");
		list.push_back(resourceName);
	}
}


void
ResourceManager::InjectResource(const res_ref& name, uint16 type,
								Resource* resource)
{
	if (resource == NULL)
		return;
	const std::pair<std::string, uint16> key(name.CString(), type);
	auto existing = fInjectedResources.find(key);
	if (existing != fInjectedResources.end()) {
		if (existing->second->Release())
			delete existing->second;
	}
	// Resources start at refcount 0 (see Resource's ctor); the map takes
	// one reference of its own, balanced by the teardown below.
	resource->Acquire();
	fInjectedResources[key] = resource;
}


void
ResourceManager::ReleaseResource(Resource* resource)
{
	if (resource != NULL) {
		/*const int32 refCount = resource->RefCount();
		std::cout << kComponentName << "ReleaseResource(";
		std::cout << resource->Name() << ", " << strresource(resource->Type());
		std::cout << ")";
		std::cout << ": refcount was " << refCount;*/
		uint32 key = resource->Key();
		if (resource->Release()) {
			// Only drop the cache slot if it actually holds *this*
			// resource - a runtime-built resource (character CRE, a
			// hand-loaded ARE checkpoint) has key 0 and was never
			// cached, so a blind erase(0) would evict whatever legit
			// resource happens to sit at key 0 and orphan it.
			auto iterator = fCachedResources.find(key);
			if (iterator != fCachedResources.end() && iterator->second == resource)
				fCachedResources.erase(iterator);
			delete resource;
			//std::cout << " and is now 0. Resource deleted";
		} /*else
			std::cout << " and is now " << resource->RefCount();
		std::cout << "." << std::endl;*/
	}
}


std::string
ResourceManager::GetFullPath(std::string name, uint16 location)
{
	//std::cout << "ResourceManager::GetFullPath(" << name << ", 0x";
	//std::cout << std::hex << location << ")" << std::endl;

	Storage::Path pathName(fResourcesPath);
	if (pathName.InitCheck() != 0)
		throw std::runtime_error("Invalid path");

	// TODO: Introduce the concept of a "current cd"
	// although since the game is fully installed it doesn't
	// really matter
	std::string locationString = "( In ";
	uint32 cd = GET_CD(location);
	if ((location & LOC_ROOT) == 0) {
		//if (IS_OVERRIDE(location))
		//	printf("\tshould check in override\n");
		// TODO: this represents the LIST of cd where
		// we can find the resource.
		// some resources exist on many cds.
		if (cd & LOC_CD1) {
			pathName.Append("CD1/");
			locationString.append("CD 1");
		} else if (cd & LOC_CD2) {
			pathName.Append("CD2/");
			locationString.append("CD 2");
		} else if (cd & LOC_CD3) {
			pathName.Append("CD3/");
			locationString.append("CD 3");
		} else if (cd & LOC_CD4) {
			pathName.Append("CD4/");
			locationString.append("CD 4");
		} else if (cd & LOC_CD5) {
			pathName.Append("CD5/");
			locationString.append("CD 5");
		}
	} else
		locationString.append("ROOT");

	locationString.append(" )");

	//std::cout << locationString;

	//printf("CD: 0x%x ", GET_CD(location));
	//std::cout << std::endl;

	pathName.Append(name.c_str(), false);

	return pathName.String();
}


Resource*
ResourceManager::_LoadResource(const KeyResEntry &entry)
{
	const int bifIndex = RES_BIF_INDEX(entry.key);

	if (fDebugLevel > 0) {
		std::cout << kComponentName << "LoadResource(";
		std::cout << entry.name.CString() << ", " << strresource(entry.type);
		std::cout << ")" << std::endl;
	}
	const KeyFileEntry* fileEntry = fKeyDB->GetBIF(bifIndex);
	Archive *archive = fArchives[fileEntry->name];
	if (archive == NULL) {
		std::string fullPath = GetFullPath(fileEntry->name, fileEntry->location);
		if (fDebugLevel > 0) {
			std::cout << "\t-> Loading archive '" << fullPath << "'... ";
			std::flush(std::cout);
		}
		archive = Archive::Create(fullPath.c_str());
		if (archive == NULL) {
			if (fDebugLevel > 0)
				std::cout << Log::InRed("FAILED!") << std::endl;
			return NULL;
		}
		if (fDebugLevel > 0)
			std::cout << Log::InGreen("OK!") << std::endl;
		fArchives[fileEntry->name] = archive;
	}

	Resource *resource = Resource::Create(entry.name, entry.type,
										entry.key, archive);
	if (resource == NULL) {
		if (fDebugLevel > 0)
			std::cout << Log::InRed(kComponentName) << Log::InRed("FAILED Loading resource!") << std::endl;
		return NULL;
	}

	resource->Acquire();
	fCachedResources[resource->Key()] = resource;
	if (fDebugLevel > 0) {
		std::cout << "\t-> Resource " << entry.name.CString();
		std::cout << " (" << strresource(entry.type) << ") ";
		std::cout << "loaded correctly!" << std::endl;
	}
	return resource;
}


Resource*
ResourceManager::_LoadResourceFromOverride(const KeyResEntry& entry)
{
	// TODO: Try the other override directories (dialogs, characters, etc.... override)

	Resource *resource = NULL;
	if (entry.type == RES_BCS)
		resource = _LoadResourceFromOverride(entry, "scripts");
	if (resource == NULL)
		resource = _LoadResourceFromOverride(entry, "override");
	return resource;
}


Resource*
ResourceManager::_LoadResourceFromOverride(const KeyResEntry& entry,
		const char* overridePath)
{
	std::string fullPath = GetFullPath(overridePath, LOC_ROOT);

	Archive* dirArchive = Archive::Create(fullPath.c_str());

	//std::cout << "Archive created" << std::endl;
	// TODO: Merge the code with the rest ?
	if (dirArchive == NULL)
		return NULL;

	Resource *resource = Resource::Create(entry.name, entry.type,
										entry.key, dirArchive);
	if (resource == NULL) {
		delete dirArchive;
		return NULL;
	}

	resource->Acquire();
	fCachedResources[resource->Key()] = resource;

	if (fDebugLevel > 0) {
		std::cout << "Resource " << entry.name << "(";
		std::cout << strresource(entry.type) << ")";
		std::cout << "loaded correctly from override!" << std::endl;
	}
	delete dirArchive;
	return resource;
}


void
ResourceManager::PrintResources(int32 type)
{
	fKeyDB->PrintResources(type);
}


void
ResourceManager::PrintBIFs()
{
	fKeyDB->PrintBIFs();
}


/* static */
std::string
ResourceManager::HeightMapName(const char *name)
{
	std::string hmName = name;
	hmName.append("HT");
	return hmName;
}


/* static */
std::string
ResourceManager::LightMapName(const char *name)
{
	std::string lmName = name;
	lmName.append("LM");
	return lmName;
}


/* static */
std::string
ResourceManager::SearchMapName(const char *name)
{
	std::string srName = name;
	srName.append("SR");
	return srName;
}


Resource*
ResourceManager::_FindResource(const KeyResEntry &entry)
{
	auto iter = fCachedResources.find(entry.key);
	if (iter == fCachedResources.end())
		return NULL;

	return iter->second;
}



void
ResourceManager::TryEmptyResourceCache()
{
#if 0
	// TODO: This causes font resources (amongs others) to be unloaded
	// when they are still used. Need to fix resource unloading
	auto it = fCachedResources.begin();
	while (it != fCachedResources.end()) {
		if ((*it)->RefCount() == 1) {
			//std::cout << "deleting resource " << (*it)->Name() << std::endl;
			delete *it;
		} else {
			//std::cout << "releasing resource " << (*it)->Name() << "(still used)" << std::endl;
			(*it)->Release();
		}

		it = fCachedResources.erase(it);
	}
#endif
}


// IDTable
TLKResource*
Dialogs()
{
	if (sDialogs == NULL) {
		sDialogs = gResManager->GetTLK(kDialogResource);
		if (sDialogs == NULL)
			throw std::runtime_error("Cannot load dialog resource!");
	}
	return sDialogs;
}


/* static */
std::string
IDTable::GetDialog(int32 i)
{
	std::string text;
	TLKEntry* entry = GetTLKEntry(i);
	if (entry != NULL) {
		text = entry->text;
		delete entry;
	}
	return text;
}


TLKEntry*
IDTable::GetTLKEntry(int32 i)
{
	if (sDialogs == NULL)
		sDialogs = gResManager->GetTLK(kDialogResource);
	if (sDialogs != NULL)
		return sDialogs->EntryAt(i);
	assert(sDialogs != NULL);
	return NULL;
}


std::string
IDTable::AlignmentAt(int32 i)
{
	if (sAlignment == NULL)
		sAlignment = gResManager->GetIDS("ALIGNMENT");

	return sAlignment->StringForID(i);
}


// See RaceName()/AlignmentName()/ClassName()'s own comment (ResManager.h)
// for why these three tables are hardcoded here rather than loaded from a
// game resource - values and strrefs from GemRB's unhardcoded/bg1(2)/
// races.2da, aligns.2da and classes.2da, which agree on every row both
// games share (BG2 adds a few extra races/classes, included below too -
// harmless on BG1, where a CRE simply never has one of those ids).
struct id_strref { uint32 id; uint32 strref; };

static const id_strref kRaceNames[] = {
	{ 1, 7193 },	// Human
	{ 2, 7194 },	// Elf
	{ 3, 7197 },	// Half-Elf
	{ 4, 7182 },	// Dwarf
	{ 5, 7195 },	// Halfling
	{ 6, 7196 },	// Gnome
	{ 7, 53186 },	// Half-Orc (BG2)
	{ 124, 54775 },	// Illithid (BG2)
	{ 153, 8332 },	// Tiefling (BG2)
};

// Keyed by the CRE's own alignment byte (upper nibble ethics, lower
// nibble morality - e.g. 0x11 = Lawful Good), not a plain 0-8 index.
static const id_strref kAlignmentNames[] = {
	{ 0x11, 7186 },	// Lawful Good
	{ 0x21, 7183 },	// Neutral Good
	{ 0x31, 7189 },	// Chaotic Good
	{ 0x12, 7188 },	// Lawful Neutral
	{ 0x22, 7185 },	// True Neutral
	{ 0x32, 7191 },	// Chaotic Neutral
	{ 0x13, 7187 },	// Lawful Evil
	{ 0x23, 7184 },	// Neutral Evil
	{ 0x33, 7190 },	// Chaotic Evil
};

// CAP_REF (the "title" column - what a UI shows, as opposed to NAME_REF)
// per class/multi-class id. Doesn't cover a kit (e.g. Barbarian, which
// shares plain Fighter's id 2 - disambiguated only by the kit field,
// which this table has no notion of) - falls back the same as any other
// id outside the table.
static const id_strref kClassNames[] = {
	{ 1, 1081 },	// Mage
	{ 2, 1076 },	// Fighter
	{ 3, 1079 },	// Cleric
	{ 4, 1082 },	// Thief
	{ 5, 1083 },	// Bard
	{ 6, 1078 },	// Paladin
	{ 7, 1056 },	// Fighter/Mage
	{ 8, 1053 },	// Fighter/Cleric
	{ 9, 1052 },	// Fighter/Thief
	{ 10, 1074 },	// Fighter/Mage/Thief
	{ 11, 1080 },	// Druid
	{ 12, 1077 },	// Ranger
	{ 13, 1057 },	// Mage/Thief
	{ 14, 1058 },	// Cleric/Mage
	{ 15, 1065 },	// Cleric/Thief
	{ 16, 1066 },	// Fighter/Druid
	{ 17, 1075 },	// Fighter/Mage/Cleric
	{ 18, 1073 },	// Cleric/Ranger
	{ 19, 45856 },	// Sorcerer (BG2)
	{ 20, 45858 },	// Monk (BG2)
};

template<size_t N> static std::string
_LookUpStrRef(const id_strref (&table)[N], uint32 id)
{
	for (const id_strref& entry : table) {
		if (entry.id == id)
			return IDTable::GetDialog(entry.strref);
	}
	return std::string();
}


std::string
IDTable::RaceName(uint32 raceID)
{
	return _LookUpStrRef(kRaceNames, raceID);
}


std::string
IDTable::AlignmentName(uint8 alignmentValue)
{
	return _LookUpStrRef(kAlignmentNames, alignmentValue);
}


std::string
IDTable::ClassName(uint32 classID)
{
	std::string name = _LookUpStrRef(kClassNames, classID);
	// BG2's multi-class titles embed a <FIGHTERTYPE> token, which GemRB's
	// TLKImporter always resolves to strref 10174 (the fighter's own name).
	static const std::string kFighterToken = "<FIGHTERTYPE>";
	const size_t position = name.find(kFighterToken);
	if (position != std::string::npos)
		name.replace(position, kFighterToken.size(), GetDialog(10174));
	return name;
}


std::string
IDTable::GeneralAt(int32 i)
{
	if (sGeneral == NULL)
		sGeneral = gResManager->GetIDS("GENERAL");

	return sGeneral->StringForID(i);
}


std::string
IDTable::AnimationAt(int32 i)
{
	if (sAnimate == NULL)
		sAnimate = gResManager->GetIDS("ANIMATE");
	return sAnimate->StringForID(i);
}


std::string
IDTable::AniSndAt(int32 i)
{
	if (sAniSnd == NULL) {
		sAniSnd = gResManager->GetIDS("ANISND");
		if (sAniSnd == NULL) {
			// No AniSnd.ids file, let's use our own.
			sAniSnd = GeneratedIDS::CreateIDSResource("ANISND");
			// Acquire a reference in this case, since Resources starts
			// with a refcount of 0
			sAniSnd->Acquire();
		}
	}
	std::string string = sAniSnd->StringForID(i);
	// lines are like
	// 28928 = MBAS     CGAMEANIMATIONTYPE_BASILISK
	// so truncate at first space
	return string.substr(0, string.find(' '));
}


std::string
IDTable::RaceAt(int32 i)
{
	if (sRaces == NULL)
		sRaces = gResManager->GetIDS("RACE");
	return sRaces->StringForID(i);
}


std::string
IDTable::GenderAt(int32 i)
{
	if (sGenders == NULL)
		sGenders = gResManager->GetIDS("GENDER");
	return sGenders->StringForID(i);
}


int32
IDTable::GenderID(std::string string)
{
	if (sGenders == NULL)
		sGenders = gResManager->GetIDS("GENDER");
	return sGenders->IDForString(string);
}


std::string
IDTable::ClassAt(int32 i)
{
	if (sClasses == NULL)
		sClasses = gResManager->GetIDS("CLASS");
	return sClasses->StringForID(i);
}


std::string
IDTable::SpecificAt(int32 i)
{
	if (sSpecifics == NULL)
		sSpecifics = gResManager->GetIDS("SPECIFIC");

	return sSpecifics->StringForID(i);
}


std::string
IDTable::TriggerName(int32 i)
{
	if (sTriggers == NULL)
		sTriggers = gResManager->GetIDS("TRIGGER");

	std::string name = sTriggers->StringForID(i);
	if (name.empty()) {
		// Real vanilla BG1's own TRIGGER.IDS stops at id ~16500 - it's
		// missing entries for engine-universal triggers introduced (or
		// just first documented) later, even though the engine itself
		// handles the same numeric opcode identically in both games
		// (confirmed: BG1's compiled .bcs data uses OR() by raw opcode
		// just fine - only *text* parsing of a stored trigger string,
		// e.g. a DLG state trigger, needs this name-to-signature lookup
		// at all, so this gap is specific to that path). Patch the
		// handful of gaps actually hit by real content/tests as they're
		// found here, rather than only trusting whatever the loaded
		// game's own IDS file happens to contain - confirmed against
		// BG2's own real TRIGGER.IDS ("16521 = OR(I:ORCOUNT*)").
		if (i == 16521)
			name = "OR(I:ORCOUNT*)";
		else if (i == 16510)
			name = "AreaCheck(S:ResRef*)";
		else if (i == 16579)
			name = "XP(O:OBJECT*,I:XP)";
		else if (i == 16580)
			name = "XPGT(O:OBJECT*,I:XP)";
		else if (i == 16581)
			name = "XPLT(O:OBJECT*,I:XP)";
	}
	return name;
}


int32
IDTable::TriggerID(std::string name)
{
	if (sTriggers == NULL)
		sTriggers = gResManager->GetIDS("TRIGGER");
	return sTriggers->IDForString(name);
}


std::string
IDTable::ActionName(int32 i)
{
	if (sActions == NULL)
		sActions = gResManager->GetIDS("ACTION");
	return sActions->StringForID(i);
}


int32
IDTable::ActionID(std::string name)
{
	if (sActions == NULL)
		sActions = gResManager->GetIDS("ACTION");
	return sActions->IDForString(name);
}


int32
IDTable::ObjectID(std::string string)
{
	if (sObjects == NULL)
		sObjects = gResManager->GetIDS("OBJECT");
	return sObjects->IDForString(string);
}


std::string
IDTable::ObjectAt(int32 i)
{
	if (sObjects == NULL)
		sObjects = gResManager->GetIDS("OBJECT");
	return sObjects->StringForID(i);
}


std::string
IDTable::EnemyAllyAt(int32 i)
{
	if (sEA == NULL)
		sEA = gResManager->GetIDS("EA");
	return sEA->StringForID(i);
}


int32
IDTable::EnemyAllyValue(std::string string)
{
	if (sEA == NULL)
		sEA = gResManager->GetIDS("EA");
	return sEA->IDForString(string);
}


std::string
IDTable::GameTimeAt(int32 i)
{
	if (sGameTimes == NULL)
		sGameTimes = gResManager->GetIDS("GTIMES");
	return sGameTimes->StringForID(i);
}


std::string
IDTable::TimeAt(int32 i)
{
	if (sTimes == NULL)
		sTimes = gResManager->GetIDS("TIME");
	return sTimes->StringForID(i);
}


std::string
IDTable::TimesOfDayAt(int32 i)
{
	if (sTimeOfDays == NULL)
		sTimeOfDays = gResManager->GetIDS("TIMEODAY");
	return sTimeOfDays->StringForID(i);
}
