/**************************************************************
* Class::  CSC-415-01 Summer 2026
* Name::  Manisha Chand, Diane Bilse, Raul Trujillo, Justin
* 	       Pailano, Nikita Shanker
* Student IDs::  924844476, 920900965, 925064579, 922226783, 922562612
* GitHub-Name::  build4me2
* Group-Name::  Meow Meow
* Project:: Basic File System
*
* File:: fsVCB.h
*
* Description::  Defines the volume control block (VCB) structure.
* The VCB contains information about the volume layout such as the FAT
* location, root directory, and free space management. 
**************************************************************/
/*
* A cold started program knows only read block 0; all other fields need to be 
* stored to locate every other structure on the volume.
*/
#ifndef FSVCB_H
#define FSVCB_H

#include <stdint.h>

/* 
* A constant 64-bit signature is the entire format vs mount decision in the 
* initFileSystem.
*/
#define FS_MAGIC   0x415f4653c5c41501ULL

typedef struct vcb {
	
	uint64_t magic;	

	//stored even if init gets them as a parameter, cause volume must be 
	//self-describing, and a mismatch with parameters detects a wrong volume
	//setting, and refuses to mount.
	uint64_t totalBlocks;		
	
	uint64_t blockSize;
	uint64_t fatStart;		

	//derivable by convention, still stored: 16-byte
	//convention into a recorded fact and removes the formula that could drift.
	uint64_t fatBlocks;
	
	//immutable once it is allocated, because without it, the tree is unreachable.
	uint64_t rootDirStart;		
	uint64_t rootDirBlocks;

	//FAT chain needs to persist, its head cannot exist anywhere else
	//mutates on every alloc/free 
	uint64_t freeChainHead;		

	//recomputable by walking the free chain
	//kept for O(1) queries and must be flushed with freeChainHead as one unit.
	uint64_t freeBlockCount;		

}vcb_t;
_Static_assert(sizeof(vcb_t) <= 512, "VCB must fit in one block");

extern vcb_t vcb;

//writes VCB to logical block 0
int writeVCB(void); 

//reads and checks for a valid VCB 
int checkVCB(uint64_t numberOfBlocks, uint64_t blockSize); 

#endif
