/**************************************************************
* Class::  CSC-415-01 Summer 2026
* Name::  Manisha Chand, Diane Bilse, Raul Trujillo, Justin 
* 	       Pailano, Nikita Shanker
* Student IDs::  924844476, 920900965, 925064579, JUSTIN, 922562612
* GitHub-Name::  build4me2
* Group-Name::  Meow Meow
* Project:: Basic File System
*
* File:: fsLoadWriteCloseFreeSpace.c
*
* Description::  This program will load the VCB and FAT free space
*                write to blocks in the free space, and closes the 
*                free space, flushing and releasing the RAM.
*
**************************************************************/

#include <stdio.h>
#include <stdlib.h>

#include "fsLow.h"


static uint32_t *fat = NULL;        // FAT in memory
static uint32_t *vcb = NULL;        // VCB in memory

static uint64_t fatEntries = 0;     // Number of FAT entries
static uint64_t freeBlocks = 0;     // Number of free blocks  

static uint64_t fatStartBlock;      // Holds starting block to write free space
static uint64_t fatBlockCount;      // Holds number of blocks to write free space

#define BLOCK_SIZE 512
#define FAT_FREE 0

/*
* Rebuilds the RAM cache from disk, takes allocation from the caller, so this
* module never depends on VCB internals.
*/
int loadFreeSpace (uint64_t fatStart, uint64_t fatBlocks) {
    fatStartBlock = fatStart;
    fatBlockCount = fatBlocks;

    uint64_t bytes = fatBlocks * BLOCK_SIZE;

    fat = malloc(bytes);

    if (fat == NULL) {
        return -1;
    }

    if (LBAread(fat, fatBlocks, fatStart) != fatBlocks) {
        free(fat);
        fat = NULL;
        return -1;
    }

    fatEntries = bytes / sizeof(uint32_t);      //FAT entries from total bytes read

    freeBlocks = 0;

    /*
    * Counts how many blocks are free
    */
    for (uint64_t i = 0; i < fatEntries; i++) {
        if (fat[i] == FAT_FREE) {
            freeBlocks++;
        }
    }

    return 0;
}

/*
* Writes and persists FAT and the VCB that mirrors it in one call, 
* as they are in one state, should not be written separately.
*/
int writeFreeSpace (void) {

    if (vcb == NULL || fat == NULL){
        return -1;  
    }

    uint64_t totalBlocks = 1 + fatBlockCount;       //Includes VCB, starts at Block 0
                                                    //FAT starts at Block 1

    if (LBAwrite(vcb, totalBlocks, fatStartBlock - 1) != totalBlocks) {
        return -1;
    }

    return 0;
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