/**************************************************************
* Class::  CSC-415-01 Summer 2026
* Name::  Manisha Chand, Diane Bilse, Raul Trujillo, Justin 
* 	       Pailano, Nikita Shanker
* Student IDs::  924844476, 920900965, 925064579, 922226783, 922561612
* GitHub-Name::  build4me2
* Group-Name::  Meow Meow
* Project:: Basic File System
*
* File:: fsDirectory.c
*
* Description::  Builds the root directory: requests blocks from
*   the free space system, initializes all directory entries to
*   free, sets up "." and ".." for the root, and writes the
*   result to disk.
*
**************************************************************/

#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "fsDirectory.h"
#include "fsdirEntry.h"
#include "fsFreeSpace.h"
#include "fsLow.h"

#define BLOCK_SIZE 512

static uint64_t rootDirStartBlock = 0;

static void setupDotEntry(dirEntry_t * entry, const char *name, uint32_t blk, uint64_t bytes, int64_t t) {
    strncpy (entry -> name, name, FS_MAX_NAME_LEN);
    entry -> name [FS_MAX_NAME_LEN] = '\0';
    entry -> size = bytes;
    entry -> startBlock = blk;
    entry -> timeCreated = t;
    entry -> timeModified = t;
    entry -> timeAccessed = t;
    entry -> flags = DE_IN_USE | DE_DIRECTORY;
}

int initRootDirectory (void) {
    uint64_t totalBytes = ROOT_DIR_BLOCKS * BLOCK_SIZE;
    uint64_t dirDataSize = ROOT_DIR_ENTRIES * sizeof(dirEntry_t);

    dirEntry_t *rootDir = malloc (totalBytes);
        if (rootDir == NULL) {
            return -1;
        }

    memset (rootDir, 0, totalBytes);

    uint32_t startBlock = allocateBlocks(ROOT_DIR_BLOCKS);
    if (startBlock == FAT_INVALID) {
        free(rootDir);
        return -1;
    }
    
    int64_t now = (int64_t)time(NULL);

    setupDotEntry (&rootDir[0], ".", startBlock, dirDataSize, now);
    setupDotEntry (&rootDir[1], "..", startBlock, dirDataSize, now);

    uint64_t blocksWritten = LBAwrite(rootDir, ROOT_DIR_BLOCKS, startBlock);

    free(rootDir);

    if (blocksWritten != ROOT_DIR_BLOCKS) {
        return -1;
    }

    rootDirStartBlock = startBlock;
    return 0;
}

uint64_t getRootDirStart(void) {
    return rootDirStartBlock;
}