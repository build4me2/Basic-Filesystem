/**************************************************************
* Class::  CSC-415-0# Fall 2025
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

	//*** TODO ***:  Modify to save or set any information needed
	//
	//
		
	if (startup == 0) b_init();  //Initialize our system
	
	returnFd = b_getFCB();				// get our own file descriptor
										// check for error - all used FCB's
	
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
int b_write (b_io_fd fd, char * buffer, int count)
	{
	if (startup == 0) b_init();  //Initialize our system

	// check that fd is between 0 and (MAXFCBS-1)
	if ((fd < 0) || (fd >= MAXFCBS))
		{
		return (-1); 					//invalid file descriptor
		}
		
		
	return (0); //Change this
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

	if (startup == 0) b_init();  //Initialize our system

	// check that fd is between 0 and (MAXFCBS-1)
	if ((fd < 0) || (fd >= MAXFCBS))
		{
		return (-1); 					//invalid file descriptor
		}
		
	return (0);	//Change this
	}
	
// Interface to Close the file	
int b_close (b_io_fd fd)
	{

	}
