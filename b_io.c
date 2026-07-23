/**************************************************************
* Class::  CSC-415-01 Summer 2026
* Name::  Manisha Chand, Diane Bilse, Raul Trujillo, Justin
* 	       Pailano, Nikita Shanker
* Student IDs::  924844476, 920900965, 925064579, 922226783, 922562612
* GitHub-Name::  build4me2
* Group-Name::  Meow Meow
* Project:: Basic File System
*
* File:: b_io.c
*
* Description:: Basic File System - Key File I/O Operations
*
**************************************************************/

#include <stdio.h>
#include <unistd.h>
#include <stdlib.h>			// for malloc
#include <string.h>			// for memcpy
#include <sys/types.h>
#include <sys/stat.h>
#include <fcntl.h>
#include "b_io.h"
#include "fsdirEntry.h"
#include "fsPath.h"
#include "fsFreeSpace.h"
#include "fsVCB.h"
#include <stdint.h>
#include <time.h>

#include "fsPath.h"
#include "fsDirectory.h"
#include "fsFreeSpace.h"
#include "fsVCB.h"
#include "fsLow.h"

//owned by mfs.c: re-reads the root/cwd caches after a directory write
extern void refreshDirCaches(uint64_t dirStart);

#define MAXFCBS 20

typedef struct b_fcb
	{

	char * buf;		//holds the open file buffer
	int index;		//holds the current position in the buffer
	int buflen;		//holds how many valid bytes are in the buffer
		/*
	* The caller's position, kept as a byte offset AND the block
	* holding it: FAT chains only walk forward, so remembering
	* the current block makes sequential I/O one chain hop per
	* block instead of a walk from the head on every call.
	*/
	uint64_t filePos;	//byte offset of the next read/write
	uint32_t currentBlock;	//block containing filePos

	/*
	* The file's on disk identity. startBlock 0 means no blocks
	* yet: block 0 is the VCB, impossible for a file, so it is a
	* collision free sentinel for a created or truncated file
	* whose first write will allocate. Size is tracked live here
	* and only written back to the directory at close.
	*/
	uint32_t startBlock;	//head of the file's chain, 0 = none yet
	uint64_t fileSize;	//live size in byte
	uint64_t allocatedBlocks;	//capacity, so write knows when to grow

	/*
	* Where this file's directory entry lives, found once at
	* open. Without it, close could not write the final size and
	* time back, and a written file would show its old size
	* after remount.
	*/
	uint64_t parentStart;	//start block of the owning directory
	int entryIndex;		//slot within that drectory

	/*
	* The open mode lets read refuse a write-only descriptor and
	* vice versa; dirty is what makes close flush only when the
	* buffer really holds bytes the disk has not seen.
	*/
	int openFlags;		//access mode given to b_open
	char dirty;		//buffer holds unwritten bytes
	} b_fcb;
	
b_fcb fcbArray[MAXFCBS];

int startup = 0;	//Indicates that this has not been initialized

//Method to initialize our file system
void b_init ()
	{
	//init fcbArray to all free
	for (int i = 0; i < MAXFCBS; i++)
		{
		fcbArray[i].buf = NULL; //indicates a free fcbArray
		}
		
	startup = 1;
	}

//Method to get a free FCB element
b_io_fd b_getFCB ()
	{
	for (int i = 0; i < MAXFCBS; i++)
		{
		if (fcbArray[i].buf == NULL)
			{
			return i;		//Not thread safe (But do not worry about it for this assignment)
			}
		}
	return (-1);  //all in use
	}
	
// Interface to open a buffered file
// Modification of interface for this assignment, flags match the Linux flags for open
// O_RDONLY, O_WRONLY, or O_RDWR
b_io_fd b_open (char * filename, int flags)
	{
	b_io_fd returnFd;

		
	if (startup == 0) b_init();  //Initialize our system
	
	//returnFd = b_getFCB();				// get our own file descriptor
	
	if (filename == NULL)
		{
		return (-1);
		}

	ppInfo_t pp;
	if (parsePath(filename, &pp) != 0)
		{
		return (-1);
		}

	uint64_t parentStart = pp.parent[0].startBlock;
	int slot = pp.index;
	int mutated = 0;

	if (slot == PP_INDEX_NOT_FOUND)
		{
		/*
		* An absent file is only an error when creation was not
		* requested. Creation writes the entry NOW, not at close:
		* a crash between open and close then leaves a valid empty
		* file, never data in a file no directory knows about.
		*/
		if ((flags & O_CREAT) == 0)
			{
			ppRelease(&pp);
			return (-1);
			}

		int count = (int)(pp.parent[0].size / sizeof(dirEntry_t));
		slot = -1;
		for (int i = 0; i < count; i++)
			{
			if ((pp.parent[i].flags & DE_IN_USE) == 0)
				{
				slot = i;
				break;
				}
			}
		if (slot == -1)
			{
			ppRelease(&pp);
			return (-1);		//parent directory is full
			}

		/*
		* A new file owns no blocks until its first write - the 0
		* sentinel keeps empty files free of blocks they may never
		* use, and delete already treats 0 as nothing-to-release.
		*/
		int64_t now = (int64_t)time(NULL);
		memset(&pp.parent[slot], 0, sizeof(dirEntry_t));
		strncpy(pp.parent[slot].name, pp.lastElement, FS_MAX_NAME_LEN);
		pp.parent[slot].name[FS_MAX_NAME_LEN] = '\0';
		pp.parent[slot].timeCreated = now;
		pp.parent[slot].timeModified = now;
		pp.parent[slot].timeAccessed = now;
		pp.parent[slot].flags = DE_IN_USE;

		if (writeDirectory(pp.parent, parentStart) != 0)
			{
			ppRelease(&pp);
			return (-1);
			}
		mutated = 1;
		}
	else
		{
		/*
		* Only files open: read/write on a directory would treat
		* its entry table as file data and corrupt it.
		*/
		if (pp.parent[slot].flags & DE_DIRECTORY)
			{
			ppRelease(&pp);
			return (-1);
			}

		if ((flags & O_TRUNC) && pp.parent[slot].startBlock != 0)
			{
			/*
			* The chain returns to the free list and the entry
			* forgets it in the same step, so no state exists
			* where the entry points at blocks the allocator owns.
			*/
			if (releaseBlocks((uint32_t)pp.parent[slot].startBlock) != 0)
				{
				ppRelease(&pp);
				return (-1);
				}
			pp.parent[slot].startBlock = 0;
			pp.parent[slot].size = 0;
			pp.parent[slot].timeModified = (int64_t)time(NULL);

			if (writeDirectory(pp.parent, parentStart) != 0
					|| writeFreeSpace() != 0)
				{
				ppRelease(&pp);
				return (-1);
				}
			mutated = 1;
			}
		}

	dirEntry_t entry = pp.parent[slot];
	ppRelease(&pp);

	/*
	* Cache refresh waits until the parse result is released: the
	* parent may BE the cached root/cwd buffer, and refreshing
	* frees that buffer - doing it earlier would leave pp pointing
	* into freed memory and release it a second time.
	*/
	if (mutated)
		{
		refreshDirCaches(parentStart);
		}

	returnFd = b_getFCB();		// get our own file descriptor
	if (returnFd == -1)
		{
		return (-1);					// all FCBs in use
		}

	b_fcb * fcb = &fcbArray[returnFd];
	fcb->buf = malloc(vcb.blockSize);
	if (fcb->buf == NULL)
		{
		return (-1);
		}

	fcb->index = 0;
	fcb->buflen = 0;
	fcb->startBlock = (uint32_t)entry.startBlock;
	fcb->fileSize = entry.size;


	/*
	* Capacity is counted from the chain itself rather than stored
	* anywhere, so open and disk can never disagree about how many
	* blocks the file really owns.
	*/
	fcb->allocatedBlocks = 0;
	uint32_t block = fcb->startBlock;
	while (block != 0 && block != FAT_EOC)
		{
		if (block == FAT_INVALID)
			{
			free(fcb->buf);
			fcb->buf = NULL;
			return (-1);				// corrupt chain
			}
		fcb->allocatedBlocks++;
		block = getNextBlock(block);
		}
		
	/*
	* Append starts at the end, everything else at zero. The block
	* holding that position is found by hopping the chain once
	* here so later I/O never re-walks from the head.
	*/
	fcb->filePos = (flags & O_APPEND) ? entry.size : 0;
	fcb->currentBlock = fcb->startBlock;
	for (uint64_t hop = 0; hop < fcb->filePos / vcb.blockSize; hop++)
		{
		uint32_t next = getNextBlock(fcb->currentBlock);
		if (next == FAT_EOC || next == FAT_INVALID)
			{
			break;		// position sits at the chain's very end
			}
		fcb->currentBlock = next;
		}

							// check for error - all used FCB's
	fcb->openFlags = flags;
	fcb->dirty = 0;
	fcb->parentStart = parentStart;
	fcb->entryIndex = slot;
	return (returnFd);						// all set
	}


// Interface to seek function	
int b_seek (b_io_fd fd, off_t offset, int whence)
	{
	uint64_t newOffset;
	uint64_t blocksIn;
	uint32_t block;

	if (startup == 0) b_init();  //Initialize our system

	// check that fd is between 0 and (MAXFCBS-1)
	if ((fd < 0) || (fd >= MAXFCBS) || (fcbArray[fd].buf == NULL))
		{
		return (-1); 					//invalid file descriptor
		}

	/*
      	* A dirty buffer holds bytes the disk has not seen. It must
      	* flush BEFORE the position moves - after the re-walk below,
      	* currentBlock names the seek target and the staged bytes
      	* would land in the wrong block, silently corrupting a
      	* write-seek-write sequence.
      	*/
      	if (fcbArray[fd].dirty)
		{
              	LBAwrite(fcbArray[fd].buf, 1, fcbArray[fd].currentBlock);
              	fcbArray[fd].dirty = 0;
              	}

	switch (whence) {
		case SEEK_SET:
			if (offset < 0) return -1;
			newOffset = (uint64_t)offset;
			break;
		case SEEK_CUR:
			if (offset < 0 && (uint64_t)(-offset) > fcbArray[fd].filePos) return -1;
			newOffset = fcbArray[fd].filePos + offset;
			break;
		case SEEK_END:
			if (offset < 0 && (uint64_t)(-offset) > fcbArray[fd].fileSize) return -1;
			newOffset = fcbArray[fd].fileSize + offset;
			break;
		default:
			return -1;
	}

	if (newOffset > fcbArray[fd].fileSize) {
		return -1; // no seeking past EOF in this design
	}

	fcbArray[fd].filePos = newOffset;

	if (fcbArray[fd].startBlock == 0) {
		fcbArray[fd].currentBlock = 0; // empty file, nothing to walk
	} else {
		blocksIn = newOffset / vcb.blockSize;
		block = fcbArray[fd].startBlock;
		for (uint64_t i = 0; i < blocksIn; i++) {
			block = getNextBlock(block);
			if (block == FAT_INVALID || block == FAT_EOC) {
				return -1; // offset beyond what the chain covers
			}
		}
		fcbArray[fd].currentBlock = block;
	}

	fcbArray[fd].buflen = 0; // force re-read of buffer on next b_read
	fcbArray[fd].index = 0;

	return 0;
	}


// Interface to write function	
int b_write(b_io_fd fd, char *buffer, int count)
{
	if (startup == 0)
	{
		b_init();
	}

	if ((fd < 0) || (fd >= MAXFCBS) || fcbArray[fd].buf == NULL)
	{
		return -1;
	}

	if (buffer == NULL || count < 0)
	{
		return -1;
	}

	if (count == 0)
	{
		return 0;
	}

	if ((fcbArray[fd].openFlags & O_ACCMODE) == O_RDONLY)
	{
		return -1;
	}

	b_fcb *fcb = &fcbArray[fd];
	int blockSize = (int)vcb.blockSize;
	int bytesWritten = 0;

	while (bytesWritten < count)
	{
		if (fcb->startBlock == 0)
		{
			uint32_t newBlock = allocateBlocks(1);

			if (newBlock == FAT_INVALID)
			{
				return -1;
			}

			fcb->startBlock = newBlock;
			fcb->currentBlock = newBlock;
			fcb->allocatedBlocks = 1;
			fcb->index = 0;
			fcb->buflen = 0;
		}

		if ((fcb->filePos / vcb.blockSize) >= fcb->allocatedBlocks)
		{
			uint32_t newBlock = extendChain(fcb->startBlock, 1);

			if (newBlock == FAT_INVALID)
			{
				return -1;
			}

			fcb->currentBlock = newBlock;
			fcb->allocatedBlocks++;
			fcb->index = 0;
			fcb->buflen = 0;
		}

		int blockOffset = (int)(fcb->filePos % vcb.blockSize);

		if (fcb->buflen == 0)
		{
			if (blockOffset != 0 || fcb->filePos < fcb->fileSize)
			{
				if (LBAread(fcb->buf, 1, fcb->currentBlock) != 1)
				{
					return -1;
				}
			} else {
				memset(fcb->buf, 0, blockSize);
			}

			fcb->index = blockOffset;
			fcb->buflen = blockSize;
		}

		int bytesToCopy = (blockSize - blockOffset);

		if (bytesToCopy > count - bytesWritten)
		{
			bytesToCopy = count - bytesWritten;
		}

		memcpy(fcb->buf + blockOffset, buffer + bytesWritten, bytesToCopy);

		fcb->dirty = 1;
		fcb->index = blockOffset + bytesToCopy;
		fcb->filePos += bytesToCopy;
		bytesWritten += bytesToCopy;

		if (fcb->filePos > fcb->fileSize)
		{
			fcb->fileSize = fcb->filePos;
		}

		if (fcb->index == blockSize)
		{
			if (LBAwrite(fcb->buf, 1, fcb->currentBlock) != 1)
			{
				return -1;
			}

			fcb->dirty = 0;
			fcb->index = 0;
			fcb->buflen = 0;

			if (bytesWritten < count)
			{
				if ((fcb->filePos / vcb.blockSize) >= fcb->allocatedBlocks)
				{
					uint32_t newBlock = extendChain(fcb->startBlock, 1);

					if (newBlock == FAT_INVALID)
					{
						return -1;
					}

					fcb->currentBlock = newBlock;
					fcb->allocatedBlocks++;
				} else {
					uint32_t nextBlock = getNextBlock(fcb->currentBlock);

					if (nextBlock == FAT_INVALID || nextBlock == FAT_EOC)
					{
						return -1;
					}

					fcb->currentBlock = nextBlock;
				}
			} else if (fcb->filePos < fcb->fileSize) {
				uint32_t nextBlock = getNextBlock(fcb->currentBlock);

				if (nextBlock != FAT_INVALID && nextBlock != FAT_EOC)
				{
					fcb->currentBlock = nextBlock;
				}
			}
		}
	}

	return bytesWritten;
}



// Interface to read a buffer

// Filling the callers request is broken into three parts
// Part 1 is what can be filled from the current buffer, which may or may not be enough
// Part 2 is after using what was left in our buffer there is still 1 or more block
//        size chunks needed to fill the callers request.  This represents the number of
//        bytes in multiples of the blocksize.
// Part 3 is a value less than blocksize which is what remains to copy to the callers buffer
//        after fulfilling part 1 and part 2.  This would always be filled from a refill 
//        of our buffer.
//  +-------------+------------------------------------------------+--------+
//  |             |                                                |        |
//  | filled from |  filled direct in multiples of the block size  | filled |
//  | existing    |                                                | from   |
//  | buffer      |                                                |refilled|
//  |             |                                                | buffer |
//  |             |                                                |        |
//  | Part1       |  Part 2                                        | Part3  |
//  +-------------+------------------------------------------------+--------+
int b_read (b_io_fd fd, char * buffer, int count)
{
	if (startup == 0)
	{
		b_init();
	}

	if ((fd < 0) || (fd >= MAXFCBS) || fcbArray[fd].buf == NULL)
	{
		return -1;
	}

	if (buffer == NULL || count < 0)
	{
		return -1;
	}

	if (count == 0)
	{
		return 0;
	}

	if ((fcbArray[fd].openFlags & O_ACCMODE) == O_WRONLY)
	{
		return -1;
	}

	b_fcb *fcb = &fcbArray[fd];

	if (fcb->filePos >= fcb->fileSize)
	{
		return 0;
	}

	int blockSize = (int)vcb.blockSize;
	int bytesRead = 0;
	int bytesLeft = count;
	uint64_t bytesLeftInFile = fcb->fileSize - fcb->filePos;

	if ((uint64_t)bytesLeft > bytesLeftInFile)
	{
		bytesLeft = (int)bytesLeftInFile;
	}

	while (bytesRead < bytesLeft)
	{
		if (fcb->currentBlock == 0 || fcb->currentBlock == FAT_INVALID ||
			fcb->currentBlock == FAT_EOC)
		{
				return bytesRead;
		}

		if (fcb->buflen == 0 || fcb->index >= fcb->buflen)
		{
			int blockOffset = (int)(fcb->filePos % vcb.blockSize);

			if (LBAread(fcb->buf, 1, fcb->currentBlock) != 1)
			{
				return -1;
			}

			int validBytes = (blockSize - blockOffset);

			if ((uint64_t)validBytes > bytesLeftInFile)
			{
				validBytes = (int)bytesLeftInFile;
			}

			fcb->index = blockOffset;
			fcb->buflen = (blockOffset + validBytes);
		}

		int bytesToCopy = (fcb->buflen - fcb->index);

		if (bytesToCopy > bytesLeft - bytesRead)
		{
			bytesToCopy = (bytesLeft - bytesRead);
		}

		memcpy(buffer + bytesRead, fcb->buf + fcb->index, bytesToCopy);

		fcb->index += bytesToCopy;
		fcb->filePos += bytesToCopy;
		bytesRead += bytesToCopy;
		bytesLeftInFile -= bytesToCopy;

		if (fcb->index >= fcb->buflen)
		{
			fcb->index = 0;
			fcb->buflen = 0;

			if (fcb->filePos < fcb->fileSize)
			{
				uint32_t nextBlock = getNextBlock(fcb->currentBlock);

				if (nextBlock == FAT_INVALID || nextBlock == FAT_EOC)
				{
					return bytesRead;
				}

				fcb->currentBlock = nextBlock;
			}
		}
	}

	return bytesRead;
}
	
// Interface to Close the file	
int b_close (b_io_fd fd)
	{
		if (startup == 0) b_init();

	if ((fd < 0) || (fd >= MAXFCBS))
		{
		return (-1);
		}

	b_fcb * fcb = &fcbArray[fd];
	if (fcb->buf == NULL)
		{
		return (-1);		// not an open file
		}

	/*
	* The staging buffer may hold the file's final partial block;
	* it reaches disk before the entry does, so the size the
	* directory records is never ahead of the data behind it.
	*/
	if (fcb->dirty)
		{
		LBAwrite(fcb->buf, 1, fcb->currentBlock);
		}

	/*
	* Writable opens settle the directory entry here: size, chain
	* head and modified time changed only in RAM while the file
	* was open, and the entry is the only place a remount can
	* learn them from. Read-only opens changed nothing on disk,
	* so they skip the writes entirely.
	*/
	if ((fcb->openFlags & O_ACCMODE) != O_RDONLY)
		{
		dirEntry_t * parent = loadDirectory(fcb->parentStart);
		if (parent == NULL)
			{
			free(fcb->buf);
			fcb->buf = NULL;
			return (-1);
			}
		parent[fcb->entryIndex].size = fcb->fileSize;
		parent[fcb->entryIndex].startBlock = fcb->startBlock;
		parent[fcb->entryIndex].timeModified = (int64_t)time(NULL);

		int failed = (writeDirectory(parent, fcb->parentStart) != 0);
		free(parent);

		/*
		* Writes also moved the FAT; the entry and the table
		* flush in the same close so the two disk structures
		* always describe the same file.
		*/
		if (failed || writeFreeSpace() != 0)
			{
			free(fcb->buf);
			fcb->buf = NULL;
			return (-1);
			}
		refreshDirCaches(fcb->parentStart);
		}

	free(fcb->buf);
	fcb->buf = NULL;	// the free marker and the resource are one

	return (0);

	}
