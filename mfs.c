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
#include "fsLow.h"
#include "fsFreeSpace.h"
#include <string.h>
#include <stdlib.h>
#include "fsDirectory.h"
#include <time.h>
#include <stdio.h>

#define FS_CWD_MAX 4096

static char currentWorkingPath[FS_CWD_MAX] = "/";
static dirEntry_t *rootDirectory = NULL;
static dirEntry_t *currentDirectory = NULL;

/*
* Directory mutations may travel through a freshly loaded copy
* while root or the cwd hold their own RAM copies of the same
* blocks; after any write, a cache describing those blocks must
* be re-read or every later path walk answers from a directory
* that no longer exists on disk. Called by mutators with the
* start block they wrote; at most two loads, and only after
* actual mutations, so reads stay free.
*/
void refreshDirCaches(uint64_t dirStart){
	if (rootDirectory != NULL
			&& rootDirectory[0].startBlock == dirStart){
		dirEntry_t *fresh = loadDirectory(dirStart);
		if (fresh != NULL){
			/*
			* Before the first cd the cwd aliases the root cache;
			* the alias must follow the replacement or it would
			* point at freed memory.
			*/
			if (currentDirectory == rootDirectory){
				currentDirectory = fresh;
			}
			free(rootDirectory);
			rootDirectory = fresh;
		}
	}

	if (currentDirectory != NULL && currentDirectory != rootDirectory
			&& currentDirectory[0].startBlock == dirStart){
		dirEntry_t *fresh = loadDirectory(dirStart);
		if (fresh != NULL){
			free(currentDirectory);
			currentDirectory = fresh;
		}
	}

	setPathStart(rootDirectory, currentDirectory);
}

/*
* the caches live for the whole
* session, so this is the one place they are returned, without
* it every exit leaks two directories and valgrind can never show
* a clean run.
*/
void releaseCwdState(void){
	if (currentDirectory != NULL && currentDirectory != rootDirectory){
		free(currentDirectory);
	}
	currentDirectory = NULL;
	if (rootDirectory != NULL){
		free(rootDirectory);
		rootDirectory = NULL;
	}
	setPathStart(NULL, NULL);
	strcpy(currentWorkingPath, "/");
}

int initCwdState(void){
	if (rootDirectory == NULL){
		rootDirectory = loadDirectory(vcb.rootDirStart);

		if (rootDirectory == NULL){
			return -1;
		}

		if (currentDirectory == NULL){
			currentDirectory = rootDirectory;
		}

		setPathStart(rootDirectory, currentDirectory);
	}

	return 0;
}

static int saveCwdPath(char *pathname){
	char combined[FS_CWD_MAX * 2];

      	if (pathname[0] == '/'){
             	 if (strlen(pathname) >= sizeof(combined)){
                     	 return -1;
              	}
              	strcpy(combined, pathname);
      	} else {
              	if (strlen(currentWorkingPath) + strlen(pathname) + 2
                              >= sizeof(combined)){
                     	 return -1;
              	}
              	strcpy(combined, currentWorkingPath);
              	strcat(combined, "/");
              	strcat(combined, pathname);
      	}

      	char *stack[FS_CWD_MAX / 2];
      	int depth = 0;
      	char *savePtr = NULL;
      	char *token = strtok_r(combined, "/", &savePtr);
      	while (token != NULL){
              	if (strcmp(token, ".") == 0){
                      //the path does not move
              	} else if (strcmp(token, "..") == 0){
                      //root's parent is root, so popping stops at the top
                      	if (depth > 0){
                              	depth--;
                      	}
              	} else {
                     	 stack[depth++] = token;
             	}
              	token = strtok_r(NULL, "/", &savePtr);
	}

      	char rebuilt[FS_CWD_MAX];
      	size_t used = 0;
      	rebuilt[0] = '\0';
      	for (int i = 0; i < depth; i++){
              	size_t need = strlen(stack[i]) + 1;
              	if (used + need + 1 >= sizeof(rebuilt)){
                      	return -1;
              	}
              	rebuilt[used++] = '/';
              	strcpy(&rebuilt[used], stack[i]);
              	used += strlen(stack[i]);
      	}
      	if (depth == 0){
              	strcpy(rebuilt, "/");
      	}

      	strcpy(currentWorkingPath, rebuilt);
      	return 0;
}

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

	/*
      	* The shell prints this buffer even when stat fails (ls -l
      	* ignores the return), so zeroing it first turns that mistake
      	* into harmless zeros instead of uninitialized stack garbage.
      	*/
      	memset(buf, 0, sizeof(struct fs_stat));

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

/*
 * Creates a new empty directory. Resolves the path with parsePath;
 * pp.parent is already the loaded entry table for the containing
 * directory (slot 0 is "." per the fs_delete/fs_rmdir convention),
 * so no separate read is needed here. Allocates fresh blocks for
 * the new directory's own "." / ".." table, writes it, then adds
 * an entry for it into the parent's table and flushes the parent.
 * Returns 0 on success, -1 on invalid path, -2 if the name already
 * exists, -3 if the parent directory has no free slot, -4 on a
 * free-space alloc/release failure, -5 on out of memory.
 */
int fs_mkdir(const char *pathname, mode_t mode) {
	(void)mode; // unused: no permission bits in this filesystem

	ppInfo_t pp;
	int64_t now;
	int entriesPerBlock;
	int totalSlots;
	int freeSlot = -1;
	uint32_t newStart;
	dirEntry_t *newDirectory;
	uint64_t parentBlockNumber;
	uint64_t parentBlockCount;

	if (pathname == NULL) {
		return -1;
	}

	if (parsePath(pathname, &pp) != 0) {
		return -1;
	}

	if (pp.index != PP_INDEX_NOT_FOUND) {
		ppRelease(&pp);
		return -2;
	}

	entriesPerBlock = vcb.blockSize / sizeof(dirEntry_t);
	totalSlots = (int)((pp.parent[0].size + vcb.blockSize - 1)
		/ vcb.blockSize) * entriesPerBlock;

	for (int i = 0; i < totalSlots; i++) {
		if ((pp.parent[i].flags & DE_IN_USE) == 0) {
			freeSlot = i;
			break;
		}
	}

	if (freeSlot == -1) {
		ppRelease(&pp);
		return -3;

	}

	newStart = allocateBlocks(ROOT_DIR_BLOCKS);
	if (newStart == FAT_INVALID) {
		ppRelease(&pp);
		return -4;
	}

	newDirectory = malloc(ROOT_DIR_BLOCKS * vcb.blockSize);
	if (newDirectory == NULL) {
		releaseBlocks(newStart);
		ppRelease(&pp);
		return -5;
	}
	memset(newDirectory, 0, ROOT_DIR_BLOCKS * vcb.blockSize);

	now = (int64_t)time(NULL);

	strcpy(newDirectory[0].name, ".");
	newDirectory[0].startBlock = newStart;

	newDirectory[0].size = ROOT_DIR_ENTRIES * sizeof(dirEntry_t);
	newDirectory[0].timeCreated = now;
	newDirectory[0].timeModified = now;
	newDirectory[0].timeAccessed = now;
	newDirectory[0].flags = DE_IN_USE | DE_DIRECTORY;

	strcpy(newDirectory[1].name, "..");
	newDirectory[1].startBlock = pp.parent[0].startBlock;
	newDirectory[1].size = pp.parent[0].size;
	newDirectory[1].timeCreated = now;
	newDirectory[1].timeModified = now;
	newDirectory[1].timeAccessed = now;
	newDirectory[1].flags = DE_IN_USE | DE_DIRECTORY;

	/*
	* Write follows the FAT chain block-by-block instead of one
	* multi-block LBAwrite, since allocateBlocks/releaseBlocks do
	* not guarantee the returned chain is physically contiguous -
	* only that it is correctly linked. Mirrors how loadDirectory
	* reads a directory back.
	*/
	{
		uint32_t writeBlock = newStart;
		int writeFailed = 0;
		for (int b = 0; b < ROOT_DIR_BLOCKS; b++) {
			if (LBAwrite((uint8_t *)newDirectory + b * vcb.blockSize,
					1, writeBlock) != 1) {
				writeFailed = 1;
				break;
			}
			if (b < ROOT_DIR_BLOCKS - 1) {
				writeBlock = getNextBlock(writeBlock);
				if (writeBlock == FAT_INVALID || writeBlock == FAT_EOC) {
					writeFailed = 1;
					break;
				}
			}
		}
		if (writeFailed) {
			free(newDirectory);
			releaseBlocks(newStart);
			ppRelease(&pp);
			return -1;
		}
	}
	free(newDirectory);

	memset(&pp.parent[freeSlot], 0, sizeof(dirEntry_t));
	strncpy(pp.parent[freeSlot].name, pp.lastElement,
		sizeof(pp.parent[freeSlot].name) - 1);
	pp.parent[freeSlot].name[sizeof(pp.parent[freeSlot].name) - 1] = '\0';
	pp.parent[freeSlot].startBlock = newStart;
	pp.parent[freeSlot].size = ROOT_DIR_ENTRIES * sizeof(dirEntry_t);
	pp.parent[freeSlot].timeCreated = now;
	pp.parent[freeSlot].timeModified = now;
	pp.parent[freeSlot].timeAccessed = now;
	pp.parent[freeSlot].flags = DE_IN_USE | DE_DIRECTORY;

	parentBlockNumber = pp.parent[0].startBlock;
	parentBlockCount = (pp.parent[0].size + vcb.blockSize - 1) / vcb.blockSize;

	/*
	* Same chain-following write for the parent's table, since the
	* parent's own blocks are equally not guaranteed contiguous.
	*/
	{
		uint32_t writeBlock = (uint32_t)parentBlockNumber;
		int writeFailed = 0;
		for (uint64_t b = 0; b < parentBlockCount; b++) {
			if (LBAwrite((uint8_t *)pp.parent + b * vcb.blockSize,
					1, writeBlock) != 1) {
				writeFailed = 1;
				break;
			}
			if (b < parentBlockCount - 1) {
				writeBlock = getNextBlock(writeBlock);
				if (writeBlock == FAT_INVALID || writeBlock == FAT_EOC) {
					writeFailed = 1;
					break;
				}
			}
		}
		if (writeFailed) {
			releaseBlocks(newStart);
			ppRelease(&pp);
			return -1;
		}
	}

	vcb.freeChainHead = getFreeChainHead();
	vcb.freeBlockCount = getFreeBlockCount();
	if (writeFreeSpace() != 0) {
		ppRelease(&pp);
		return -4;
	}

	ppRelease(&pp);
	refreshDirCaches(parentBlockNumber);
	return 0;
}

/*
 * Deletes a file from the filesystem. It uses the path parser to locate
 * the file entry within its parent directory. It verifies the 
 * target path is an existing file. If valid, the FAT block allocation
 * chain is recycled and attached back to the free space list, places a 
 * zeroes the parent directory entry - the free-slot convention
 * and writes the parent  back to the storage layer.
 * Returns 0 if successful, -1 if the path is invalid or a disk write fails,
 * -2 if the target is a directory and not a file, and -4 if free space
 *  management breaks
 */
int fs_delete(char *path) {
    ppInfo_t pp;

	if (path == NULL || strcmp(path, "/") == 0) {
		return -2;
	}

    //resolve path using parsePath
    if (parsePath(path, &pp) != 0) {
            return -1; //path resolution failed 

    }

    //validate target file exists 
    if (pp.index == PP_INDEX_NOT_FOUND) {
		ppRelease(&pp);
        return -1; //target file does not exist 
    }

	/*
      	* Deleting through a dot entry would release blocks while the
      	* real parent still lists the target - a dangling entry
      	* pointing at freed space.
      	*/
      	if (strcmp(pp.lastElement, ".") == 0
                      	|| strcmp(pp.lastElement, "..") == 0) {
              	ppRelease(&pp);
		return -2;
   	}
	//get the copy of target directory entry from the parent array 
	dirEntry_t targetEntry = pp.parent[pp.index];

	//validate that it is a file and not a directory
	if (targetEntry.flags & DE_DIRECTORY) {
		ppRelease(&pp);
		return -2; //target is a directory and not a file
	}

	//release the file's FAT block chain
    if(targetEntry.startBlock !=0 && targetEntry.startBlock != FAT_EOC
			&& targetEntry.startBlock != FAT_INVALID) {

		if (releaseBlocks((uint32_t)targetEntry.startBlock) != 0) {
			ppRelease(&pp);
			return -4;
		}

		vcb.freeChainHead = getFreeChainHead();
		vcb.freeBlockCount = getFreeBlockCount();

        if (writeFreeSpace() != 0) {
			ppRelease(&pp);
			return -4;
		}
    }

    //mark parent directory slot as deleted 
	memset(&pp.parent[pp.index], 0, sizeof(dirEntry_t));
	pp.parent[0].timeModified = (int64_t)time(NULL);

	//get parent directory start block from "." entry
	uint64_t parentBlockNumber = pp.parent[0].startBlock;

	//calculate number of blocks needed for parent directory
    uint64_t directoryBlockCount = (pp.parent[0].size +
		vcb.blockSize - 1) / vcb.blockSize;

	if (directoryBlockCount == 0) {
		ppRelease(&pp);
		return -1;
	}

	uint32_t writeBlock = (uint32_t)parentBlockNumber;

	for (uint64_t i = 0; i < directoryBlockCount; i++) {

		if (LBAwrite((uint8_t *)pp.parent + i * vcb.blockSize,
		    1, writeBlock) != 1) {

			ppRelease(&pp);
			return -1;

		}


	if (i < directoryBlockCount -1) {
		writeBlock = getNextBlock(writeBlock);

		if (writeBlock == FAT_INVALID || writeBlock == FAT_EOC) {
			ppRelease(&pp);
			return -1;
		}
	}
}

  ppRelease(&pp);
  refreshDirCaches(parentBlockNumber);
  return 0;
}


/*
 * Removes an empty directory from the filesystem. After resolving the 
 * path, it verifies that the target path is a directory and checks if
 * it is empty. If empty, the function releases its FAT allocation chain
 * by zeroing its slot - the free-slot convention  and writes storage 
 * Returns 0 if successful, -1 if the path is invalid or disk write fails,
 * -2 if target is a file and not a directory, -3 if the directory is not empty,
 *  -4 if releasing allocation chain failure, and -5 if out of memory 
 */

int fs_rmdir(const char *pathname) {
	ppInfo_t pp;

	//prevent removing root directory
	if (pathname == NULL || strcmp(pathname, "/") == 0) {
		return -2;
	}

    //resolve path
    if (parsePath(pathname, &pp) != 0) {
        return -1; //invalid path
    }

    //validate directory exists
    if (pp.index == PP_INDEX_NOT_FOUND) {
		ppRelease(&pp);
        return -1; 
    }

   if (strcmp(pp.lastElement, ".") == 0
                  || strcmp(pp.lastElement, "..") == 0) {
		ppRelease(&pp);
               	return -2;
    }

    dirEntry_t targetEntry = pp.parent[pp.index];

	//validate that it is a directory and not a file
	if (!(targetEntry.flags & DE_DIRECTORY)) {
		ppRelease(&pp);
		return -2;
	}

	//allocate a block buffer to check if the directory is empty 
	dirEntry_t *blockBuffer = malloc(vcb.blockSize);

	if(blockBuffer == NULL) {
		ppRelease(&pp);
		return -5; //out of memory 
	}

	uint32_t dirBlock = (uint32_t)targetEntry.startBlock;
	int entriesPerBlock = vcb.blockSize / sizeof(dirEntry_t);

	//scan every directory entry, ignore "." and ".."
	//if any other entry is in use, the directory is not empty
    while (dirBlock != 0 && dirBlock != FAT_EOC && dirBlock != FAT_INVALID) {

		//read a data block from disk into block buffer
        if (LBAread(blockBuffer, 1, dirBlock) != 1) {
			free(blockBuffer);
			ppRelease(&pp);
			return -1; //filesystem read failure
		}

		for (int i = 0; i < entriesPerBlock; i++) {

			dirEntry_t *entry = &blockBuffer[i];

			if (!(entry->flags & DE_IN_USE)) {
				continue;
			}

			if (strcmp(entry->name, ".") == 0) {
				continue;
			}

			if (strcmp(entry->name, "..") == 0) {
				continue;
			}

			free(blockBuffer);
			ppRelease(&pp);
			return -3;
		}

		dirBlock = getNextBlock(dirBlock);

		if(dirBlock == FAT_INVALID) {
			free(blockBuffer);
			ppRelease(&pp);
			return -4;
		}
	}

	free(blockBuffer);
        
	if (targetEntry.startBlock != 0 && targetEntry.startBlock != FAT_EOC
		&&targetEntry.startBlock != FAT_INVALID) {
			if (releaseBlocks((uint32_t)targetEntry.startBlock) != 0) {
					ppRelease(&pp);
					return -4;
			}

			vcb.freeChainHead = getFreeChainHead();
			vcb.freeBlockCount = getFreeBlockCount();

			if (writeFreeSpace() != 0) {
				ppRelease(&pp);
				return -4;
			}
 			}
        	
	memset(&pp.parent[pp.index], 0, sizeof(dirEntry_t));
	pp.parent[0].timeModified = (int64_t)time(NULL);

	uint64_t parentBlockNumber = pp.parent[0].startBlock;
	uint64_t directoryBlockCount = (pp.parent[0].size + vcb.blockSize -1)
	/ vcb.blockSize;

	uint32_t writeBlock = (uint32_t)parentBlockNumber;

	if (directoryBlockCount == 0) {
		ppRelease(&pp);
		return -1;
	}


	for (uint64_t i = 0; i < directoryBlockCount; i++) {
		if (LBAwrite((uint8_t *)pp.parent + i *vcb.blockSize,
			1, writeBlock) != 1) {
					ppRelease(&pp);
					return -1;
		}

		if (i < directoryBlockCount -1) {
			writeBlock = getNextBlock(writeBlock);

		if (writeBlock == FAT_INVALID || writeBlock == FAT_EOC) {
			ppRelease(&pp);
			return -1;
		}

		}
	}

	ppRelease(&pp);
	refreshDirCaches(parentBlockNumber);
	return 0;
}

/*
 * Moves or renames a file or directory. Resolves both paths with
 * parsePath. If old and new parent are the SAME directory, this
 * is a plain rename: the entry keeps its slot, only the name
 * changes, and only one parent table needs writing back. If the
 * parents differ, the entry is copied into a free slot in the new
 * parent and cleared from the old one - two parent writes. Moving
 * a DIRECTORY additionally requires updating that directory's own
 * ".." entry on disk to point at the new parent, since ".." is
 * the only place the parent link is recorded once a directory has
 * moved out from under fsPath's parent tracking.
 * Returns 0 on success, -1 on invalid path or disk failure, -2 if
 * source does not exist, -3 if destination name already exists,
 * -4 if the destination parent has no free slot.
 */
int fs_rename(const char *oldPath, const char *newPath) {
	ppInfo_t oldPP, newPP;
	dirEntry_t movedEntry;
	int64_t now;

	if (oldPath == NULL || newPath == NULL) {
		return -1;
	}

	if (parsePath(oldPath, &oldPP) != 0) {
		return -1;
	}
	if (oldPP.index == PP_INDEX_NOT_FOUND) {
		ppRelease(&oldPP);
		return -2; // source does not exist
	}

	movedEntry = oldPP.parent[oldPP.index];
	now = (int64_t)time(NULL);

	if (parsePath(newPath, &newPP) != 0) {
		ppRelease(&oldPP);
		return -1;
	}

		/*
	* An existing destination is only an error when it is not a
	* directory. An existing DIRECTORY as destination means "move
	* inside, keep the name" - the mv semantic every shell user
	* expects (mv file dir -> dir/file).
	*/
	if (newPP.index != PP_INDEX_NOT_FOUND) {
		dirEntry_t destEntry = newPP.parent[newPP.index];
		if ((destEntry.flags & DE_DIRECTORY) == 0) {
			ppRelease(&oldPP);
			ppRelease(&newPP);
			return -3; // destination file already exists
		}

		//moving a directory into itself would orphan the subtree
		if ((movedEntry.flags & DE_DIRECTORY)
				&& movedEntry.startBlock == destEntry.startBlock) {
			ppRelease(&oldPP);
			ppRelease(&newPP);
			return -1;
		}

		uint64_t destStart = destEntry.startBlock;
		uint64_t fromStart = oldPP.parent[0].startBlock;

		dirEntry_t *destDir = loadDirectory(destStart);
		if (destDir == NULL) {
			ppRelease(&oldPP);
			ppRelease(&newPP);
			return -1;
		}

		int slots = (int)(destDir[0].size / sizeof(dirEntry_t));
		int inSlot = -1;
		for (int i = 0; i < slots; i++) {
			if ((destDir[i].flags & DE_IN_USE)
					&& strcmp(destDir[i].name, movedEntry.name) == 0) {
				free(destDir);
				ppRelease(&oldPP);
				ppRelease(&newPP);
				return -3; //that name already lives in the destination
			}
			if (inSlot == -1 && (destDir[i].flags & DE_IN_USE) == 0) {
				inSlot = i;
			}
		}
		if (inSlot == -1) {
			free(destDir);
			ppRelease(&oldPP);
			ppRelease(&newPP);
			return -4; //destination directory full
		}

		//the entry travels whole - same name, same chain, no data moves
		destDir[inSlot] = movedEntry;
		destDir[inSlot].timeModified = now;

		//a moved directory's own ".." must follow it to the new home
		int failed = 0;
		if (movedEntry.flags & DE_DIRECTORY) {
			dirEntry_t *movedDir = loadDirectory(movedEntry.startBlock);
			if (movedDir == NULL) {
				failed = 1;
			} else {
				movedDir[1].startBlock = destStart;
				movedDir[1].size = destDir[0].size;
				movedDir[1].timeModified = now;
				failed = (writeDirectory(movedDir,
					movedEntry.startBlock) != 0);
				free(movedDir);
			}
		}

		if (!failed) {
			failed = (writeDirectory(destDir, destStart) != 0);
		}
		free(destDir);

		if (!failed) {
			//all-zero is the one free-slot convention
			memset(&oldPP.parent[oldPP.index], 0, sizeof(dirEntry_t));
			failed = (writeDirectory(oldPP.parent, fromStart) != 0);
		}

		ppRelease(&oldPP);
		ppRelease(&newPP);
		if (failed) {
			return -1;
		}
		refreshDirCaches(fromStart);
		refreshDirCaches(destStart);
		return 0;
	}

	/*
	* Same parent: rename in place. Comparing startBlock, since
	* that's the parent's disk identity - two ppInfo_t results can
	* point at the same physical directory even from different
	* path strings (e.g. "./foo" and "/cwd/foo").
	*/
	if (oldPP.parent[0].startBlock == newPP.parent[0].startBlock) {
		strncpy(oldPP.parent[oldPP.index].name, newPP.lastElement,
			sizeof(oldPP.parent[oldPP.index].name) - 1);
		oldPP.parent[oldPP.index].name[sizeof(oldPP.parent[oldPP.index].name) - 1] = '\0';
		oldPP.parent[oldPP.index].timeModified = now;

		uint64_t blockCount = (oldPP.parent[0].size + vcb.blockSize - 1) / vcb.blockSize;
		uint32_t writeBlock = (uint32_t)oldPP.parent[0].startBlock;
		int writeFailed = 0;
		for (uint64_t b = 0; b < blockCount; b++) {
			if (LBAwrite((uint8_t *)oldPP.parent + b * vcb.blockSize, 1, writeBlock) != 1) {
				writeFailed = 1;
				break;
			}
			if (b < blockCount - 1) {
				writeBlock = getNextBlock(writeBlock);
				if (writeBlock == FAT_INVALID || writeBlock == FAT_EOC) {
					writeFailed = 1;
					break;
				}
			}
		}

		ppRelease(&oldPP);
		ppRelease(&newPP);
		return writeFailed ? -1 : 0;
	}

	/*
	* Different parents: find a free slot in the destination,
	* write the moved entry there, then clear the old slot.
	*/
	int entriesPerBlock = vcb.blockSize / sizeof(dirEntry_t);
	int totalSlots = (int)((newPP.parent[0].size + vcb.blockSize - 1)
		/ vcb.blockSize) * entriesPerBlock;
	int freeSlot = -1;

	for (int i = 0; i < totalSlots; i++) {
		if ((newPP.parent[i].flags & DE_IN_USE) == 0) {
			freeSlot = i;
			break;
		}
	}
	if (freeSlot == -1) {
		ppRelease(&oldPP);
		ppRelease(&newPP);
		return -4; // destination directory full
	}

	memset(&newPP.parent[freeSlot], 0, sizeof(dirEntry_t));
	newPP.parent[freeSlot] = movedEntry;
	strncpy(newPP.parent[freeSlot].name, newPP.lastElement,
		sizeof(newPP.parent[freeSlot].name) - 1);
	newPP.parent[freeSlot].name[sizeof(newPP.parent[freeSlot].name) - 1] = '\0';
	newPP.parent[freeSlot].timeModified = now;

	/*
	* If the moved item is a directory, its OWN ".." entry (slot 1
	* of its own block) must point at the new parent - otherwise
	* the moved directory's ".." would still resolve to its old
	* location. This is written directly, bypassing loadDirectory,
	* since only one field of one block needs to change.
	*/
	if (movedEntry.flags & DE_DIRECTORY) {
		dirEntry_t *movedDir = loadDirectory(movedEntry.startBlock);
		if (movedDir == NULL) {
			ppRelease(&oldPP);
			ppRelease(&newPP);
			return -1;
		}
		movedDir[1].startBlock = newPP.parent[0].startBlock;
		movedDir[1].size = newPP.parent[0].size;
		movedDir[1].timeModified = now;

		uint64_t movedBlockCount = (movedDir[0].size + vcb.blockSize - 1) / vcb.blockSize;
		uint32_t writeBlock = (uint32_t)movedEntry.startBlock;
		int writeFailed = 0;
		for (uint64_t b = 0; b < movedBlockCount; b++) {
			if (LBAwrite((uint8_t *)movedDir + b * vcb.blockSize, 1, writeBlock) != 1) {
				writeFailed = 1;
				break;
			}
			if (b < movedBlockCount - 1) {
				writeBlock = getNextBlock(writeBlock);
				if (writeBlock == FAT_INVALID || writeBlock == FAT_EOC) {
					writeFailed = 1;
					break;
				}
			}
		}

		uint64_t renamedStart = oldPP.parent[0].startBlock;
		ppRelease(&oldPP);
               	ppRelease(&newPP);
		if (writeFailed) {
			return -1;
		}
		refreshDirCaches(renamedStart);
          	return 0;
	}

	// Write the new parent's table with the inserted entry
	{
		uint64_t newBlockCount = (newPP.parent[0].size + vcb.blockSize - 1) / vcb.blockSize;
		uint32_t writeBlock = (uint32_t)newPP.parent[0].startBlock;
		int writeFailed = 0;
		for (uint64_t b = 0; b < newBlockCount; b++) {
			if (LBAwrite((uint8_t *)newPP.parent + b * vcb.blockSize, 1, writeBlock) != 1) {
				writeFailed = 1;
				break;
			}
			if (b < newBlockCount - 1) {
				writeBlock = getNextBlock(writeBlock);
				if (writeBlock == FAT_INVALID || writeBlock == FAT_EOC) {
					writeFailed = 1;
					break;
				}
			}
		}
		if (writeFailed) {
			ppRelease(&oldPP);
			ppRelease(&newPP);
			return -1;
		}
	}

	// Clear the old slot
	memset(&oldPP.parent[oldPP.index], 0, sizeof(dirEntry_t));
	oldPP.parent[oldPP.index].flags &= ~DE_IN_USE;

	{
		uint64_t oldBlockCount = (oldPP.parent[0].size + vcb.blockSize - 1) / vcb.blockSize;
		uint32_t writeBlock = (uint32_t)oldPP.parent[0].startBlock;
		int writeFailed = 0;
		for (uint64_t b = 0; b < oldBlockCount; b++) {
			if (LBAwrite((uint8_t *)oldPP.parent + b * vcb.blockSize, 1, writeBlock) != 1) {
				writeFailed = 1;
				break;
			}
			if (b < oldBlockCount - 1) {
				writeBlock = getNextBlock(writeBlock);
				if (writeBlock == FAT_INVALID || writeBlock == FAT_EOC) {
					writeFailed = 1;
					break;
				}
			}
		}
		if (writeFailed) {
			ppRelease(&oldPP);
			ppRelease(&newPP);
			return -1; // entry now duplicated in both places - flag for team if this happens
		}
	}

	uint64_t movedFromStart = oldPP.parent[0].startBlock;
      	uint64_t movedToStart = newPP.parent[0].startBlock;
	ppRelease(&oldPP);
	ppRelease(&newPP);
	refreshDirCaches(movedFromStart);
      	refreshDirCaches(movedToStart);
	return 0;
}

// fs_getcwd
// Current working directory path is copied into the pathname.
char * fs_getcwd(char *pathname, size_t size){
	if (pathname == NULL || size == 0){
		return NULL;
	}

	if ((strlen(currentWorkingPath) + 1) > size){
		return NULL;
	}

	strcpy(pathname, currentWorkingPath);

	return pathname;
}

// fs_setcwd
// Current working directory changes when pathname is of a valid directory.
int fs_setcwd(char *pathname){
	if (pathname == NULL || pathname[0] == '\0'){
		return -1;
	}

	if (initCwdState() != 0){
		return -1;
	}

	ppInfo_t pp;

	if (parsePath(pathname, &pp) != 0){
		return -1;
	}

	if (pp.index == PP_INDEX_NOT_FOUND){
		ppRelease(&pp);
		return -1;
	}

	dirEntry_t targetEntry = pp.parent[pp.index];

	if ((targetEntry.flags & DE_DIRECTORY) == 0){
		ppRelease(&pp);
		return -1;
	}

	dirEntry_t *newDirectory = loadDirectory(targetEntry.startBlock);

	if (newDirectory == NULL){
		ppRelease(&pp);
		return -1;
	}

	if (saveCwdPath(pathname) != 0){
		free(newDirectory);
		ppRelease(&pp);
		return -1;
	}

	ppRelease(&pp);

	if (currentDirectory != NULL && currentDirectory != rootDirectory){
		free(currentDirectory);
	}

	currentDirectory = newDirectory;
	setPathStart(rootDirectory, currentDirectory);

	return 0;
}

/*
* Opening a directory loads a PRIVATE copy to iterate. Private
* because the shell stats entries mid-iteration, which runs fresh
* path walks, if this handle shared the cwd/root caches, closing
* it would free state those walks still depend on. loadDirectory
* always returns a fresh buffer, so the handle owns everything it
* points at and close can free unconditionally. Returns NULL on
* any failure , the shell tests nothing finer.
*/
fdDir *fs_opendir(const char *pathname) {
	ppInfo_t pp;

	if (parsePath(pathname, &pp) != 0) {
		return NULL;
	}
	if (pp.index == PP_INDEX_NOT_FOUND) {
		ppRelease(&pp);
		return NULL;
	}

	dirEntry_t targetEntry = pp.parent[pp.index];
	ppRelease(&pp);

	if ((targetEntry.flags & DE_DIRECTORY) == 0) {
		return NULL;
	}

	dirEntry_t *dir = loadDirectory(targetEntry.startBlock);
	if (dir == NULL) {
		return NULL;
	}

	fdDir *dirp = malloc(sizeof(fdDir));
	if (dirp == NULL) {
		free(dir);
		return NULL;
	}

	/*
	* One reusable result buffer for the whole iteration, per the
	* readdir contract: what readdir returns is valid only until
	* the next call, so per-entry allocation would buy nothing and
	* create a free burden no caller expects.
	*/
	dirp->di = malloc(sizeof(struct fs_diriteminfo));
	if (dirp->di == NULL) {
		free(dir);
		free(dirp);
		return NULL;
	}

	dirp->d_reclen = sizeof(fdDir);
	dirp->dirEntryPosition = 0;
	dirp->directory = dir;

	return dirp;
}

/*
* Hands out the next in-use entry. A directory's slot table is
* sparse , free and deleted slots sit between live ones - so the
* cursor advances slot by slot while the caller only ever sees
* occupied entries. NULL means the iteration is over; the shell
* loops on exactly that.
*/
struct fs_diriteminfo *fs_readdir(fdDir *dirp) {
	if (dirp == NULL || dirp->directory == NULL) {
		return NULL;
	}

	/*
	* Capacity comes from the directory's own "." entry, the same
	* selfdescription  other module reads - no stored count
	* to drift out of sync.
	*/
	int count = (int)(dirp->directory[0].size / sizeof(dirEntry_t));

	while (dirp->dirEntryPosition < count) {
		dirEntry_t *entry = &dirp->directory[dirp->dirEntryPosition];
		dirp->dirEntryPosition++;

		if (entry->flags & DE_IN_USE) {
			dirp->di->d_reclen = sizeof(struct fs_diriteminfo);
			dirp->di->fileType = (entry->flags & DE_DIRECTORY)
				? FT_DIRECTORY : FT_REGFILE;
			strcpy(dirp->di->d_name, entry->name);
			return dirp->di;
		}
	}

	return NULL;
}

/*
* The handle owns its directory copy and result buffer outright
*  so one close releases all three allocations
* with no aliasing to worry about.
*/
int fs_closedir(fdDir *dirp) {
	if (dirp == NULL) {
		return -1;
	}

	free(dirp->directory);
	free(dirp->di);
	free(dirp);

	return 0;
}
