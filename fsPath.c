/**************************************************************
* Class::  CSC-415-01 Summer 2026
* Name::  Manisha Chand, Diane Bilse, Raul Trujillo, Justin
* 	       Pailano, Nikita Shanker
* Student IDs::  924844476, 920900965, 925064579, 922226783, 922562612
* GitHub-Name::  build4me2
* Group-Name::  Meow Meow
* Project:: Basic File System
*
* File:: fsPath.c
*
* Description::  Path resolution: walks a path string component
* by component through on-disk directories and reports the loaded
* parent plus the last element's slot. Every fs_ function starts
* from this walk, so name lookup has exactly one implementation.
*
**************************************************************/
#include <stdlib.h>
#include <string.h>

#include "fsPath.h"

/*
* fsDirectory's Milestone 2 contract: reads a whole directory
* into a malloc'd buffer by walking its FAT chain block by block.
* Declared here only until fsDirectory.h carries it - the
* prototype is the agreed team interface, not this module's own.
*/
dirEntry_t *loadDirectory(uint64_t startBlock);

/*
* Walk starting points, seeded by their owners through
* setPathStart. Static because whether a given buffer is shared
* or private to one walk is this module's secret - callers must
* go through ppRelease instead of guessing.
*/
static dirEntry_t *cachedRoot = NULL;
static dirEntry_t *cachedCwd = NULL;

void setPathStart(dirEntry_t *rootDir, dirEntry_t *cwdDir) {
	cachedRoot = rootDir;
	cachedCwd = cwdDir;
}

/*
* The two caches are shared with every other caller, so only
* buffers this module loaded for its own walk may be freed. Every
* exit path funnels through here so the free-vs-keep decision
* exists in one place instead of at each return.
*/
static void releaseIfNotCached(dirEntry_t *dir) {
	if (dir != NULL && dir != cachedRoot && dir != cachedCwd) {
		free(dir);
	}
}

/*
* A directory describes itself: its "." entry records the byte
* size of the whole entry table, so capacity travels with the
* data and no caller can pass a count that disagrees with the
* disk. Depends on every directory creator keeping that field
* correct - the same invariant M1 established for root.
*/
static int entryCount(dirEntry_t *dir) {
	return (int)(dir[0].size / sizeof(dirEntry_t));
}

/*
* Name lookup over in-use slots. Linear scan is the right cost: a
* directory holds a few dozen entries, so anything smarter buys
* nothing and would impose an ordering the disk layout never
* promised. "." and ".." match like any other name, which is why
* the walk below needs no special cases for them.
*/
static int findInDir(dirEntry_t *dir, const char *name) {
	int count = entryCount(dir);
	for (int i = 0; i < count; i++) {
		if ((dir[i].flags & DE_IN_USE) && strcmp(dir[i].name, name) == 0) {
			return i;
		}
	}
	return PP_INDEX_NOT_FOUND;
}

int parsePath(const char *path, ppInfo_t *ppi) {
	if (path == NULL || path[0] == '\0' || ppi == NULL) {
		return -1;
	}

	/*
	* Absolute paths restart at root; anything else is relative to
	* where the user already stands. Both caches come from the
	* mount path, so a NULL here means there is no mounted tree to
	* walk - refuse instead of dereferencing.
	*/
	dirEntry_t *current = (path[0] == '/') ? cachedRoot : cachedCwd;
	if (current == NULL) {
		return -1;
	}

	/*
	* Tokenizing is destructive and callers hand in shell
	* arguments they still need afterward, so the walk consumes a
	* private copy and the caller's string is never touched.
	*/
	char *copy = malloc(strlen(path) + 1);
	if (copy == NULL) {
		return -1;
	}
	strcpy(copy, path);

	char *savePtr = NULL;
	char *token = strtok_r(copy, "/", &savePtr);

	/*
	* No tokens means the path was only slashes: the root itself.
	* Root is the one directory with no parent, so it is reported
	* as its own parent through its "." slot - callers then treat
	* root exactly like any other resolved directory instead of
	* each inventing a special case.
	*/
	if (token == NULL) {
		ppi->parent = cachedRoot;
		ppi->index = 0;
		strcpy(ppi->lastElement, ".");
		free(copy);
		return 0;
	}

	while (token != NULL) {
		/*
		* A name that cannot fit in an entry can neither exist nor
		* ever be created; truncating instead would let two
		* different names silently collide on disk.
		*/
		if (strlen(token) > FS_MAX_NAME_LEN) {
			releaseIfNotCached(current);
			free(copy);
			return -1;
		}

		/*
		* The token after this one must be known before judging
		* this one, because the LAST component obeys a different
		* rule than a middle one: it is allowed to be absent.
		*/
		char *next = strtok_r(NULL, "/", &savePtr);
		int slot = findInDir(current, token);

		if (next == NULL) {
			/*
			* End of the walk: report what was found and stop.
			* Whether an absent last element is failure (stat) or
			* the goal (mkdir) is the caller's decision, per the
			* header contract - deciding here would break mkdir.
			*/
			ppi->parent = current;
			ppi->index = slot;
			strcpy(ppi->lastElement, token);
			free(copy);
			return 0;
		}

		/*
		* A component with more path after it must exist and must
		* be a directory - there is nothing to descend into
		* otherwise, so no caller can ever do anything at such a
		* path and the whole parse is invalid.
		*/
		if (slot == PP_INDEX_NOT_FOUND
				|| (current[slot].flags & DE_DIRECTORY) == 0) {
			releaseIfNotCached(current);
			free(copy);
			return -1;
		}

		dirEntry_t *child = loadDirectory(current[slot].startBlock);
		if (child == NULL) {
			releaseIfNotCached(current);
			free(copy);
			return -1;
		}

		/*
		* Each level is released the moment the walk moves past
		* it; holding the whole ancestry would leak one buffer per
		* path component on every single parse.
		*/
		releaseIfNotCached(current);
		current = child;
		token = next;
	}

	//unreachable: the loop always returns at the last token
	free(copy);
	return -1;
}

void ppRelease(ppInfo_t *ppi) {
	if (ppi == NULL) {
		return;
	}
	releaseIfNotCached(ppi->parent);
	ppi->parent = NULL;
}
