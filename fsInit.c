/**************************************************************
* Class::  CSC-415-01 Summer 2026
* Name::  Manisha Chand, Diane Bilse, Raul Trujillo, Justin
* 	       Pailano, Nikita Shanker
* Student IDs::  924844476, 920900965, 925064579, 922226783, 922562612
* GitHub-Name::  build4me2
* Group-Name::  Meow Meow
* Project:: Basic File System
*
* File:: fsInit.c
*
* Description::  Checks VCB status and handles startup
*		initializations for freespace and the root directory.
**************************************************************/
#include <stdlib.h>
#include <unistd.h>
#include <sys/types.h>
#include <stdio.h>
#include <string.h>

#include "fsLow.h"
#include "mfs.h"
#include "fsVCB.h"
#include "fsFreeSpace.h"
#include "fsDirectory.h"

#define FSINIT_VCB_VALID 1
#define FSINIT_VCB_INVALID 0
#define FSINIT_VCB_ERROR -1

//owned by mfs.c: loads root and seeds the cwd and path caches
extern int initCwdState(void);

//owned by mfs.c: returns the caches at shutdown
extern void releaseCwdState(void);

/* initFileSystem: 
*	vcbStatus determines if mounting to existing 
*	volume or else builds a new Milestone1 volume
*	While formatting, data is recorded in the VCB via fsInit.
*/
int initFileSystem (uint64_t numberOfBlocks, uint64_t blockSize){
	printf ("Initializing File System with %ld blocks with a block size of %ld\n", 
		numberOfBlocks, blockSize);
	
	int vcbStatus = checkVCB(numberOfBlocks, blockSize);

	if (vcbStatus == FSINIT_VCB_VALID){
		if (loadFreeSpace(vcb.fatStart, vcb.fatBlocks) != 0){
			return -1;
		}
		
		setFreeSpaceState(vcb.freeChainHead, vcb.freeBlockCount);

		
     		 /*
      		* Relative paths mean nothing without a current directory,
      		* so mounting ends by loading root and seeding the cwd -
      		* otherwise the first shell command would have no tree.
      		*/
      		if (initCwdState() != 0){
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

		vcb.rootDirStart = getRootDirStart();
		vcb.rootDirBlocks = ROOT_DIR_BLOCKS;

		if (writeFreeSpace() != 0){
			return -1;
		}

		if (writeVCB() != 0){
			return -1;
		}

		//same seeding on the format path: a brand new volume
      		//must also come up with root as the current directory
      		if (initCwdState() != 0){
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

	//caches are returned after the final flush so nothing the
      	//flush path might read has been freed under it
      	releaseCwdState();

	printf ("System exiting\n");
}
