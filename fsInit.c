/**************************************************************
* Class::  CSC-415-01 Summer 2026
* Name::  Manisha Chand, Diane Bilse, Raul Trujillo, Justin 
* 	       Pailano, Nikita Shanker
* Student IDs::  924844476,DIANE, 925064579, JUSTIN, 922562612
* GitHub-Name::  
* Group-Name::  Meow Meow
* Project:: Basic File System
*
* File:: fsInit.c
*
* Description::  Checks VCB status and handles startup
*		initializations of freespace and the root directory
**************************************************************/
#include <stdlib.h>
#include <unistd.h>
#include <sys/types.h>
#include <stdio.h>
#include <string.h>

#include "fsLow.h"
#include "mfs.h"
#include "fsVCB.h"

/*			Start - STUB CODE FOR 'fsInit.c' TESTING
* 
* Not real implementations of VCB, freespace, or directory.
* Allows 'fsInit.c' to run tests before receiving:
* 		'fsVCB.c', 'fsFreespace.c', 'fsDirectory.c'
* 
* When fully integrated, remove via the following:
* 1. Delete Stubcode Functions below
* 2. include missing headers: 'fsVCB.h', 'fsFreespace.h', 'fsDirectory.h'
*/

// TEMPORARY STUB FUNCTIONS - REMOVE AFTER MERGING PENDING FILES
#define FSINIT_USING_STUBCODE 1

#define FSINIT_VCB_VALID 1
#define FSINIT_VCB_INVALID 0
#define FSINIT_VCB_ERROR -1

#define TEMP_FAT_START_BLOCK 1
#define TEMP_FAT_BLOCK_COUNT 153

// Temporary Function Prototypes
//int checkVCB(uint64_t numberOfBlocks, uint64_t blockSize);
//int writeVCB(void);

int initFreeSpace(uint64_t totalBlocks, uint64_t blockSize);
int loadFreeSpace(uint64_t fatStart, uint64_t fatBlocks);
int writeFreeSpace(void);
void closeFreeSpace(void);

int initRootDirectory(void);

#if FSINIT_USING_STUBCODE

/*int checkVCB(uint64_t numberOfBlocks, uint64_t blockSize){
	(void) numberOfBlocks;
	(void) blockSize;

	printf("via stubcode: checkVCB has been called\n");
	return FSINIT_VCB_INVALID;
}

int writeVCB(void){
	printf("via stubcode: writeVCB has been called\n");
	return 0;
}*/

int initFreeSpace(uint64_t totalBlocks, uint64_t blockSize){
	(void) totalBlocks;
	(void) blockSize;

	printf("via stubcode: initFreeSpace has been called\n");
	return 0;
}

int loadFreeSpace(uint64_t fatStart, uint64_t fatBlocks){
	(void) fatStart;
	(void) fatBlocks;

	printf("via stubcode: loadFreeSpace has been called\n");
	return 0;
}

int writeFreeSpace(void){
	printf("via stubcode: writeFreeSpace has been called\n");
	return 0;
}

void closeFreeSpace(void){
	printf("via stubcode: closeFreeSpace has been called\n");
}

int initRootDirectory(void){
	printf("via stubcode: initRootDirectory has been called\n");
	return 0;
}

#endif
// End - STUB CODE FOR 'fsInit.c' TESTING

/* initFileSystem: 
*	vcbStatus determines if mounting to existing 
*	volume or else builds a new Milestone1 volume
*/
int initFileSystem (uint64_t numberOfBlocks, uint64_t blockSize){
	printf ("Initializing File System with %ld blocks with a block size of %ld\n", 
		numberOfBlocks, blockSize);
	
	int vcbStatus = checkVCB(numberOfBlocks, blockSize);

	if (vcbStatus == FSINIT_VCB_VALID){
		//	(swap args after teammates fatStart, fatBlocks 'pending names')
		if (loadFreeSpace(TEMP_FAT_START_BLOCK, TEMP_FAT_BLOCK_COUNT) != 0){
			return -1;
		}

		return 0;
	}

	if (vcbStatus == FSINIT_VCB_INVALID){
		if (initFreeSpace(numberOfBlocks, blockSize) != 0){
			return -1;
		}

		if (initRootDirectory() != 0){
			return -1;
		}

		if (writeFreeSpace() != 0){
			return -1;
		}

		if (writeVCB() != 0){
			return -1;
		}

		return 0;
	}

	if (vcbStatus == FSINIT_VCB_ERROR){
		return -1;
	}

	return -1;
}

void exitFileSystem (){
	writeFreeSpace();
	closeFreeSpace();

	printf ("System exiting\n");
}