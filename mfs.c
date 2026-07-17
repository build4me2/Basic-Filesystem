/**************************************************************
* Class::  CSC-415-01 Summer 2026
* Name::  Manisha Chand, Diane Bilse, Raul Trujillo, Justin
* 	       Pailano, Nikita Shanker
* Student IDs::  924844476, 920900965, 925064579, 922226783, 922562612
* GitHub-Name::  build4me2
* Group-Name::  Meow Meow
* Project:: Basic File System
*
* File:: mfs.c
*
* Description::  Implementation of the file system interface in
* mfs.h. All function starts from the shared path walk in
* fsPath, so a question about a path is always answered the same
* way the rest of the system resolves it.
*
**************************************************************/
#include "mfs.h"
#include "fsPath.h"
#include "fsVCB.h"

/*
* The single lookup under every path query: resolve, then copy
* the found entry OUT of the parent buffer. A copy insteadof  a
* pointer because the parent may have been loaded just for this
* walk and must be released before returning, a pointer into it
* would outlive the buffer it points at, and no caller should
* carry 112 byte structsmload.
* Returns 0 without filled, -1 when the path is invalid or the
* target does not exist.
*/
static int lookupEntry(const char *path, dirEntry_t *out) {
	ppInfo_t pp;

	if (parsePath(path, &pp) != 0) {
		return -1;
	}
	if (pp.index == PP_INDEX_NOT_FOUND) {
		ppRelease(&pp);
		return -1;
	}

	*out = pp.parent[pp.index];
	ppRelease(&pp);
	return 0;
}

/*
* the shell uses  raw inside conditions, where a -1 read as "yes".
* To a caller asking "is a file here", a bad path, a missing name,
* and a directory are all the same fact - there is no file there, so
* every failure collapses to 0 instead of leaking a third state nobody tests.
*/
int fs_isFile(char *filename) {
	dirEntry_t entry;

	if (lookupEntry(filename, &entry) != 0) {
		return 0;
	}
	return (entry.flags & DE_DIRECTORY) == 0;
}

int fs_isDir(char *pathname) {
	dirEntry_t entry;

	if (lookupEntry(pathname, &entry) != 0) {
		return 0;
	}
	return (entry.flags & DE_DIRECTORY) != 0;
}

/*
* Translates on-disk entry into the caller's stat view. The
* block count is derived from the byte size at asktime instead
* of stored, so the two cannot  disagree on disk; rounding uP
* counts the final partly filled block, is allocated to the
* file al.
*/
int fs_stat(const char *path, struct fs_stat *buf) {
	if (buf == NULL) {
		return -1;
	}

	dirEntry_t entry;
	if (lookupEntry(path, &entry) != 0) {
		return -1;
	}

	buf->st_size = (off_t)entry.size;
	buf->st_blksize = (blksize_t)vcb.blockSize;
	buf->st_blocks = (blkcnt_t)((entry.size + vcb.blockSize - 1)
		/ vcb.blockSize);
	buf->st_accesstime = (time_t)entry.timeAccessed;
	buf->st_modtime = (time_t)entry.timeModified;
	buf->st_createtime = (time_t)entry.timeCreated;

	return 0;
}
