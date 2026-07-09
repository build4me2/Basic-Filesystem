/**************************************************************
* Class::  CSC-415-01 Summer 2026
* Name::  Manisha Chand, Diane Bilse, Raul Trujillo, Justin 
* 	       Pailano, Nikita Shanker
* Student IDs::  924844476,DIANE, 925064579, JUSTIN, 922562612 (put in the same order as names)
* GitHub-Name::  build4me2
* Group-Name::  Meow Meow
* Project:: Basic File System
*
* File:: <name of this file>
*
* Description::  
*
**************************************************************/


#ifndef FSFREESPACE_H
#define FSFREESPACE_H

/*
* one uint per volume block. FAT[i] names the block that follows i in whatever
* chain it belongs to. The same table serves free tracking by forming one chain of
* free blocks; the head is stored in VCB and file mapping.
* The table is around 78 KB, is cached in RAM at mount, and chain walks are in
* memory reads. Disk stores the copy with every update flushed together with VCB.
*/

#include <stdint.h>

/*
* uint32_t entries, block num only reaches 19,530, so 4 bytes is enough headroom,
* 8 bytes would double the table and buy nothing. Sentinels sit at the top of the range,
* so real block numbers don't collide.
*/
#define FAT_EOC 0xFFFFFFFFu		//chain terminator
#define FAT_INVALID 0xFFFFFFFEu		//error return value

/*
* mark block 0 and fats block as reserved before building the free chain,
* it protects the VCB and the FAT's own blocks.
*/
int initFreeSpace(uint64_t totalBlocks, uint64_t blockSize);

/*
* Rebuilds the RAM cache from disk, takes allocation from the caller, so this
* module never depends on VCB internals.
*/
int loadFreeSpace(uint64_t fatStart, uint64_t fatBlocks);

/*
* Pops count blocks off the free chain and returns them as a new EOC-terminated
* chain. Head of the list allocation is O(count) with no searching, and the caller
* never sees each FAT entry.
*/
uint32_t allocateBlocks(uint64_t count);

/*
* Appends count fresh blocks to an existing chain, kept separate from
* allocateBlocks, so if the common file gets bigger, the chain cannot be orphaned.
*/
uint32_t extendChain(uint32_t chainStart, uint64_t count);

/*
* Splices an entire chain back onto the free chain. Takes only the head - length is 
* discovered by walking to EOC, so callers cannot pass a wrong count and leak
* blocks.
*/
int releaseBlocks(uint32_t chainStart);

/*
* One chain hop against the RAM cache. Every read and seek is built on this: 
* reaching byte N of a file costs N/blockSize calls, all memory reads, no disk I/O.
*/
uint32_t getNextBlock(uint32_t block);

/*
* The tracked counter so shell can call it freely.
*/
uint64_t getFreeBlockCount(void);

/*
* Persists FAT and the VCB that mirrors it in one call, as they are in one state,
* should not be written separately.
*/
int writeFreeSpace(void);

/*
* Final flush and releases the RAM.
*/
void closeFreeSpace(void);

#endif
