/**************************************************************
* Class::  CSC-415-01 Summer 2026
* Name::  Manisha Chand, Diane Bilse, Raul Trujillo, Justin
* 		Pailano, Nikita Shanker
* Student IDs::  924844476, 920900965, 925064579, 922226783, 922561612
* GitHub-Name::  build4me2
* Group-Name::  Meow Meow
* Project:: Basic File System
*
* File:: fsFreeSpace.c
*
* Description:: FAT based free space management, one uint32_t per
*		block; FAT[i] names the block that follows i in its chain,
*		and the free blocks form one more chain. The table is
*		cached in RAM and flushed together with the VCB.
*
**************************************************************/
#include <stdlib.h>
#include <string.h>
#include <stdio.h>

#include "fsLow.h"
#include "fsFreeSpace.h"
#include "fsVCB.h"

/*
* The module's single source of truth. Static so no other file can
* touch a FAT entry directly - the invariant "every block is in
* exactly one chain" is only enforceable if all mutation happens
* behind this file's functions.
*/
static uint32_t *fat = NULL;		// RAM cache of the whole table
static uint64_t fatStartBlock;		// first LBA block the table occupies
static uint64_t fatBlockCount;		// how many blocks the table occupies
static uint64_t fatEntries;			// number of FAT entries
static uint64_t totalBlockCount;	// blocks in the volume
static uint32_t freeChainHead;		// first block of the free chain
static uint64_t freeBlockCount;		// tracked so queries stay O(1)
static uint64_t freeBlocks;			// number of free blocks

/*
* The design fixes the volume at 512-byte blocks. fsLow offers no
* way to ask the partition for its block size, so the mount path
* has to size its buffer from this constant; the format path
* overwrites it with the real parameter it receives.
*/
#define FS_DEFAULT_BLOCK_SIZE 512u
static uint64_t volumeBlockSize = FS_DEFAULT_BLOCK_SIZE;

/*
* Format path: manufactures the initial table for a brand new
* volume and writes it to disk in one call.
* Returns 0 on success, -1 on bad parameters, failed allocation,
* or failed disk write. Assumes the volume is NOT yet formatted -
* calling this on a live volume erases every chain on it.
*/
int initFreeSpace(uint64_t totalBlocks, uint64_t blockSize) {
	if (totalBlocks == 0 || blockSize == 0) {
		return -1;
	}

	/*
      	* The design bounds volumes by what a uint32_t entry can name;
      	* a bigger volume would silently truncate block numbers into
      	* the table, so the documented limit is enforced, not assumed.
      	*/
      	if (totalBlocks >= FAT_INVALID) {
		return -1;
      	}

	/*
	* Size the table: one uint32_t per block, rounded UP to whole
	* blocks, because LBAwrite moves whole blocks - a buffer cut at
	* the exact byte count would let the last write run past the
	* end of the allocation.
	*/
	uint64_t fatBytes = totalBlocks * sizeof(uint32_t);
	uint64_t fatBlocks = (fatBytes + blockSize - 1) / blockSize;

	/*
	* A volume too small to hold VCB + FAT + at least one free
	* block can never work; refuse it before touching anything.
	*/
	if (totalBlocks <= fatBlocks + 1) {
		return -1;
	}

	fat = malloc(fatBlocks * blockSize);
	if (fat == NULL) {
		return -1;
	}

	/*
	* Zero the padding after the last real entry so the bytes that
	* reach the disk are deterministic and every hex dump of the
	* table is explainable.
	*/
	memset(fat, 0, fatBlocks * blockSize);

	/*
      	* Block 0 (VCB) is a one-block chain nothing links to. The FAT's
      	* own blocks are threaded into ONE chain of their own, ending in
      	* EOC, so the table can be read by the same chain-walking method
      	* used for any file - no special code or stored length needed to
      	* traverse it. Neither chain is reachable from the free chain,
      	* so the allocator can never hand these blocks out.
      	*/
      	fat[0] = FAT_EOC;
      	for (uint64_t i = 1; i < fatBlocks; i++) {
              	fat[i] = (uint32_t)(i + 1);
      	}
      	fat[fatBlocks] = FAT_EOC;

	/*
	* Thread every remaining block into ONE free chain: each block
	* names its neighbor and the last block in the volume ends the
	* chain. Allocation later is pointer surgery on this chain, no
	* searching ever.
	*/
	for (uint64_t i = fatBlocks + 1; i < totalBlocks - 1; i++) {
		fat[i] = (uint32_t)(i + 1);
	}
	fat[totalBlocks - 1] = FAT_EOC;

	fatStartBlock = 1;		//by design: FAT begins right after the VCB
	fatBlockCount = fatBlocks;
	totalBlockCount = totalBlocks;
	volumeBlockSize = blockSize;
	freeChainHead = (uint32_t)(fatBlocks + 1); 	//first block past the metadat
	freeBlockCount = totalBlocks - (fatBlocks + 1);

	/*
	* One write for the whole table: LBA I/O is the expensive
	* operation here, so it is paid once, not once per block.
	*/
	if (LBAwrite(fat, fatBlockCount, fatStartBlock) != fatBlockCount) {
		/*
		* If the table never reached the disk the format did not
		* happen; keeping the RAM copy would let the program run on
		* a volume that will not exist after a restart. Fail closed.
		*/
		free(fat);
		fat = NULL;
		return -1;
	}

	return 0;
}


/*
* Rebuilds the RAM cache from disk, takes allocation from the caller, so this
* module never depends on VCB internals.
*/
int loadFreeSpace (uint64_t fatStart, uint64_t fatBlocks) {
    
	if (fat != NULL) {		// re-mounting
    	free(fat);
    	fat = NULL;
	}
	
	uint64_t bytes = fatBlocks * volumeBlockSize;

    fat = malloc(bytes);

    if (fat == NULL) {
        return -1;
    }

	/* Read FAT from disk, free memory if read fails*/
    if (LBAread(fat, fatBlocks, fatStart) != fatBlocks) {
        free(fat);
        fat = NULL;
        return -1;
    }

	fatStartBlock = fatStart;
	fatBlockCount = fatBlocks;

	/*
	* The table's last block is padding past the real entry count,
      	* so deriving the total from table bytes inflates it and
      	* weakens every bounds check in this module. The VCB records
      	* the honest total and was validated before this call.
      	*/
      	totalBlockCount = vcb.totalBlocks;


    return 0;
}

/*
* Mount-path seed: hands the module the free chain head and count
* that the caller read out of the VCB. Split from loadFreeSpace so
* this module never parses the VCB itself - the caller already has
* those two values and simply passes them through.
*/
void setFreeSpaceState(uint32_t chainHead, uint64_t freeCount) {
	freeChainHead = chainHead;
	freeBlockCount = freeCount;
}

/*
* Mirror-out for the VCB module: writeVCB() copies this head (and
* getFreeBlockCount()) into the VCB structure before writing block
* 0, so the two disk structures always describe the same state.
*/
uint32_t getFreeChainHead(void) {
	return freeChainHead;
}

/*
* Hands out count blocks as a new EOC-terminated chain and returns
* its head, or FAT_INVALID on any failure. All-or-nothing: the
* request is checked against the free count BEFORE any link is
* touched, so a failed request can never leave a half-detached
* chain that no one owns.
*/
uint32_t allocateBlocks(uint64_t count) {
	if (fat == NULL || count == 0 || count > freeBlockCount) {
		return FAT_INVALID;
	}

	/*
      	* The head is seeded from the VCB at mount, so a corrupt volume
      	* could hand this module a head outside the table. Refusing here
      	* keeps a bad VCB from turning into an out-of-bounds table read.
      	*/
      	if (freeChainHead >= totalBlockCount) {
        	return FAT_INVALID;
	}

	/*
	* Walk to the count-th free block. The blocks BETWEEN head and
	* there keep their existing links, which is the FAT elegance:
	* the slice is already internally chained, nothing to build.
	*/
	uint32_t chainHead = freeChainHead;
	uint32_t current = freeChainHead;
	for (uint64_t i = 1; i < count; i++) {
		/*
		* A link that leaves the table (EOC too early, or a garbage
              	* value from a corrupt table) means the counter and the
              	* chain disagree. Nothing has been modified yet, so
              	* refusing here leaves the volume safe.
              	*/
		if (fat[current] >= totalBlockCount) {
			return FAT_INVALID;
              	}

		current = fat[current];
	}

	/*
	* Two-step: the free chain resumes after the slice, and the
	* slice is terminated. When the volume runs dry the head simply
	* becomes EOC, which the count check above already rejects.
	*/
	freeChainHead = fat[current];
	fat[current] = FAT_EOC;
	freeBlockCount -= count;

	return chainHead;
}


/*
* Appends count fresh blocks to the end of an existing chain and
* returns the first appended block, or FAT_INVALID on any
* failure. Built ON TOP of allocateBlocks instead of carving on
* its own: the allocator already detaches an EOC-terminated slice
* all-or-nothing, so extending becomes one link write and the two
* paths can never disagree about how carving works. The tail walk
* happens BEFORE the allocation, so a corrupt chain is refused
* with nothing detached and nothing to roll back.
*/
uint32_t extendChain(uint32_t chainStart, uint64_t count) {
	/*
	* Same metadata fence as releaseBlocks: a chain claiming to
	* start inside the VCB or the FAT's own blocks is corruption,
	* and extending it would thread file links through metadata.
	*/
	if (fat == NULL || count == 0 || chainStart >= totalBlockCount
			|| chainStart <= fatBlockCount) {
		return FAT_INVALID;
	}

	/*
	* Find the tail, validating every hop and bounding the walk so
	* a cyclic chain from a corrupt table terminates instead of
	* spinning forever. Nothing is modified during this walk.
	*/
	uint64_t walked = 1;
	uint32_t tail = chainStart;
	while (fat[tail] != FAT_EOC) {
		if (fat[tail] >= totalBlockCount || walked > totalBlockCount) {
			return FAT_INVALID;
		}
		tail = fat[tail];
		walked++;
	}

	uint32_t sliceStart = allocateBlocks(count);
	if (sliceStart == FAT_INVALID) {
		return FAT_INVALID;
	}

	/*
	* The slice is already internally chained and EOC-terminated;
	* replacing the old tail's EOC with the slice head is the
	* entire append.
	*/
	fat[tail] = sliceStart;

	return sliceStart;
}

/*
* Splices a whole chain back onto the free chain. The length is
* discovered by walking to EOC, per the published contract, so a
* caller can never pass a wrong count and leak blocks. The walk
* happens BEFORE any link changes, so a corrupt chain is refused
* with the table untouched - same all-or-nothing rule as
* allocateBlocks. RAM only: the caller decides when the state is
* consistent enough to persist with writeFreeSpace.
*/
int releaseBlocks(uint32_t chainStart) {
	/*
	* Blocks 0 through the FAT's last block are the volume's
	* metadata; putting any of them on the free chain would let the
	* allocator hand out the VCB or the table itself later.
	*/
	if (fat == NULL || chainStart >= totalBlockCount
			|| chainStart <= fatBlockCount) {
		return -1;
	}

	/*
	* Walk to the chain's tail, validating every hop: a link
	* outside the table means corruption, and a count exceeding
	* the volume means the chain loops - without this bound a
	* cyclic chain would walk forever.
	*/
	uint64_t count = 1;
	uint32_t current = chainStart;
	while (fat[current] != FAT_EOC) {
		if (fat[current] >= totalBlockCount || count > totalBlockCount) {
			return -1;
		}
		current = fat[current];
		count++;
	}

	/*
	* Head splice: the released tail takes over the current free
	* head and the released start becomes the new head. O(chain
	* length) with no searching - the mirror of how allocateBlocks
	* carves from the head.
	*/
	fat[current] = freeChainHead;
	freeChainHead = chainStart;
	freeBlockCount += count;

	return 0;
}


/*
* One chain hop from the RAM cache. Every file read and seek is
* built on repeated calls of this, which is exactly why the table
* is cached: the hop must be a memory read, never disk I/O.
* Returns FAT_INVALID for wild indexes so a corrupted caller walks
* into a sentinel instead of into someone else's chain.
*/
uint32_t getNextBlock(uint32_t block) {
	if (fat == NULL || block >= totalBlockCount) {
		return FAT_INVALID;
	}
	return fat[block];
}

/*
* O(1) free-space query from the tracked counter. Kept instead of
* recomputed because walking the free chain is O(n) and callers ask often.
*/
uint64_t getFreeBlockCount(void) {
	return freeBlockCount;
}

/*
* Writes and persists FAT and the VCB that mirrors it in one call, 
* as they are in one state, should not be written separately.
*/
int writeFreeSpace (void) {

    if (fat == NULL){
        return -1;  
    }

	/* writes updated fat to disk*/
    if (LBAwrite(fat, vcb.fatBlocks, vcb.fatStart) != vcb.fatBlocks) {
        return -1;
    }


    return writeVCB();;
}

/*
* Final flush and releases the RAM.
*/
void closeFreeSpace (void) {
    
	if (fat != NULL) {
        writeFreeSpace();       //Saves FAT
        free(fat);
        fat = NULL;
    }

    fatEntries = 0;
    freeBlocks = 0;
}
