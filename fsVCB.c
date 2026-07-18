/**************************************************************
* Class::  CSC-415-01 Summer 2026
* Name::  Manisha Chand, Diane Bilse, Raul Trujillo, Justin
* 	       Pailano, Nikita Shanker
* Student IDs::  924844476, 920900965, 925064579, 922226783, 922562612
* GitHub-Name::  build4me2
* Group-Name::  Meow Meow
* Project:: Basic File System
*
* File:: fsVCB.c
*
* Description:: Implements the functions to validate an exisiting VCB,
* and writing the VCB. If there is no existing VCB, it is initalized.
* The VCB includes the information to restore locations of the FAT, root directory,
* and free space chain. 
* 
**************************************************************/
#include <stdio.h>
#include <stdint.h>
#include <string.h>

#include "fsVCB.h"
#include "fsFreeSpace.h"
#include "fsLow.h"

vcb_t vcb;

/*
 * Writes the VCB to logical block 0. 
 * Returns -1 if write fails and 0 if success.
 */
int writeVCB(void) {

   /*
    * The chain head and free count move on every allocation, and
    * their live values are owned by the free space module. Pulling
    * them here, at the moment of the write, means block 0 always
    * records the truth instead of whatever was guessed earlier.
    */
    vcb.freeChainHead = getFreeChainHead();
    vcb.freeBlockCount = getFreeBlockCount();

    //make sure VCB fits in one logical block of the volume
    if (sizeof(vcb_t) > vcb.blockSize) {
        return -1;
    }

    //LBAwrite writes a full block so the VCB is placed into a block sized
    //buffer and the buffer is written insead of writing directly from vcb_t
    uint8_t buffer[vcb.blockSize];

    //remaining bytes are cleared so old data is not left behind
    memset(buffer, 0, vcb.blockSize); 


    memcpy(buffer, &vcb, sizeof(vcb));

    if (LBAwrite(buffer, 1, 0) != 1) {
        return -1;
    }   

    return 0;
}

/*
 * Reads the VCB at mount time and validates that it belongs to the current
 * filesystem by checking magic number, block size, and total blocks. 
 * If there is no valid VCB, it is initialized.
 * Returns 1 if existing file system is found, 0 if no VCB is found;
 * VCB is initialized in memory, and -1 if read fails or there is an 
 * incompatible filesystem.
 */
int checkVCB(uint64_t numberOfBlocks, uint64_t blockSize) {

    //LBAread reads an entire block but vcb_t may not fill the entire block 
    //therefore, a block sized buffer is created to avoid writing past the 
    //VCB structure, so only the VCB data is copied into memory 
    uint8_t buffer[blockSize];

    if (LBAread(buffer, 1, 0) != 1) {
        return -1;
    }

    //make sure VCB fits in one block of the volume
    if (sizeof(vcb_t) > blockSize) {
        return -1;
    }

    memcpy(&vcb, buffer, sizeof(vcb));


    //verify the volume contains a valid filesystem by checking the magic number 
    if (vcb.magic != FS_MAGIC) {
        //initialize the VCB for a new filesystem 
        vcb.magic = FS_MAGIC;
        vcb.totalBlocks = numberOfBlocks;
        vcb.blockSize = blockSize;

        //logical block 0 is reserved for the VCB so the FAT starts at the next block
        vcb.fatStart = 1;

        //calculate the number of blocks needed for the FAT
        //each disk block has a uint32_t FAT entry and 
        //the result is rounded to ensure the FAT fits 
        vcb.fatBlocks = (numberOfBlocks * sizeof(uint32_t) + blockSize - 1)
        / blockSize;

        //root directory starts after the FAT
        vcb.rootDirStart = vcb.fatStart + vcb.fatBlocks;

        //reserve 12 blocks for the root directory 
        vcb.rootDirBlocks = 12;

        //first block after the root directory is where the free space chain starts
        vcb.freeChainHead = vcb.rootDirStart + vcb.rootDirBlocks;

        //remaining blocks are initially free
        vcb.freeBlockCount = numberOfBlocks - vcb.freeChainHead;


        return 0;
    }

    //verify the volume matches the block size and number of blocks
    if (vcb.blockSize != blockSize || vcb.totalBlocks != numberOfBlocks) {
        return -1;
    }

    return 1;
}  


