/**************************************************************
* Class::  CSC-415-01 Summer 2026
* Name::  Manisha Chand, Diane Bilse, Raul Trujillo, Justin
* 	       Pailano, Nikita Shanker
* Student IDs::  924844476, 920900965, 925064579, 922226783, 922562612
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
#include "fsVCB.h"

#define BLOCK_SIZE 512

//save start block after directory so getRootDirStart()
//hands it back later. Starts at 0 until we set it
static uint64_t rootDirStartBlock = 0;

// Fills in a "." or ".." directory entry. Shared by both since they only
// differ by name; avoids duplicating the same field assignments twice.
// entry = the slot to fill, name = "." or "..", blk = start block,
// bytes = directory data size, t = timestamp used for all three time fields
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

//Grabs ROOT_DIR_BLOCKS worth of space, zeroes everything out,
//sets slot 0 to "." and slot 1 to "..", and writes it to disk.
//Returns 0 if it worked, -1 if not.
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

/*
* Reads a whole directory by walking its FAT chain block by
* block. The walk itself sizes the buffer, so the disk's truth
* decides the length and a fragmented directory reads correctly -
* a contiguous multi-block read would silently corrupt the moment
* chains stop being adjacent. NULL on any broken link, so a
* corrupt chain surfaces as a failed load, never as a partial
* directory the caller cannot detect.
*/
dirEntry_t *loadDirectory(uint64_t startBlock) {
    uint64_t count = 0;
    uint32_t block = (uint32_t)startBlock;
    while (block != FAT_EOC) {
        if (block == FAT_INVALID) {
            return NULL;
        }
        count++;
        block = getNextBlock(block);
    }
    if (count == 0) {
        return NULL;
    }

    uint8_t *buffer = malloc(count * vcb.blockSize);
    if (buffer == NULL) {
        return NULL;
    }
    block = (uint32_t)startBlock;
    for (uint64_t i = 0; i < count; i++) {
        if (LBAread(buffer + i * vcb.blockSize, 1, block) != 1) {
            free(buffer);
            return NULL;
        }
        block = getNextBlock(block);
    }
    return (dirEntry_t *)buffer;
}


/*
* Mirror of loadDirectory: writes a directory buffer back along
* its FAT chain block by block. The chain is walked rather than
* trusted to be contiguous for the same reason the loader walks
* it - the links are the only truth about where a directory
* lives. Length agreement is structural: the writer follows the
* same chain the loader sized the buffer from.
*/
int writeDirectory(dirEntry_t *dir, uint64_t startBlock) {
    uint8_t *raw = (uint8_t *)dir;
    uint64_t written = 0;
    uint32_t block = (uint32_t)startBlock;

    while (block != FAT_EOC) {
        /*
        * A link outside the table, or a walk longer than the
        * volume, means the chain is corrupt; stopping is safer
        * than spraying blocks into someone else's data.
        */
        if (block == FAT_INVALID || written >= vcb.totalBlocks) {
            return -1;
        }
        if (LBAwrite(raw + written * vcb.blockSize, 1, block) != 1) {
            return -1;
        }
        written++;
        block = getNextBlock(block);
    }
    return 0;
}
