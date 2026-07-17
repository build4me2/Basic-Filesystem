/**************************************************************
* Class::  CSC-415-01 Summer 2026
* Name::  Manisha Chand, Diane Bilse, Raul Trujillo, Justin
* 	       Pailano, Nikita Shanker
* Student IDs::  924844476, 920900965, 925064579, 922226783, 922562612
* GitHub-Name::  build4me2
* Group-Name::  Meow Meow
* Project:: Basic File System
*
* File:: fsPath.h
*
* Description::  Interface for path resolution. Every fs_ function
* receives a path string, so the walk from string to directory
* entry is written once here and shared, instead of five slightly
* different walks with five sets of bugs.
*
**************************************************************/

#ifndef FSPATH_H
#define FSPATH_H

#include "fsdirEntry.h"

/*
* Index value meaning the last element is not in its parent.
* Not-found is data, not an error: fs_mkdir REQUIRES this outcome
* (what it creates must not exist yet) while fs_stat treats the
* same outcome as failure. Only the caller knows which, so the
* parser reports it neutrally instead of deciding for everyone.
*/
#define PP_INDEX_NOT_FOUND -1

/*
* The parser's full answer. The target's entry alone would not be
* enough: create, delete, and rename all mutate the PARENT
* directory, so callers need the loaded parent and the slot
* position, not just the thing at the end of the path. The name is
* a copy because the parser tokenizes a private copy of the path
* that is gone when the parse returns.
*/
typedef struct ppInfo {
	dirEntry_t *parent;	//loaded directory holding the last element
	int index;		//slot of last element, or PP_INDEX_NOT_FOUND
	char lastElement[FS_MAX_NAME_LEN + 1];
} ppInfo_t;

/*
* Seed: hands the parser the two loaded directories a walk can
* start from - root for absolute paths, cwd for relative ones.
* The owners (fsInit at mount, fs_setcwd on every change) pass the
* pointers in, so this module never reaches into another module's
* state; same reasoning as setFreeSpaceState in the free space
* module. Must be re-called whenever the cwd buffer is replaced,
* or the next relative parse walks freed memory.
*/
void setPathStart(dirEntry_t *rootDir, dirEntry_t *cwdDir);

/*
* Resolves path into ppi. Returns 0 when everything up to the
* parent exists, -1 when the path is unusable: NULL or empty, a
* component name over FS_MAX_NAME_LEN, or a MIDDLE component that
* is missing or is a file. The asymmetry with the last element is
* the whole design: a broken middle means nothing can ever be at
* this path, but a missing LAST element is a valid answer (see
* PP_INDEX_NOT_FOUND). "/" resolves to root with index at its "."
* entry, so callers never special-case the one directory that has
* no parent. The caller's string is never modified - shell
* arguments are still needed after the parse.
*/
int parsePath(const char *path, ppInfo_t *ppi);

/*
* Releases the parent a parse handed out. A function because
* ownership is conditional: a walk ending at root or cwd returns
* the shared cache, and freeing that crashes every later call,
* while any other parent was loaded only for this walk and leaks
* if kept. Centralizing the free-vs-keep test here means no caller
* ever makes that decision on its own.
*/
void ppRelease(ppInfo_t *ppi);

#endif
