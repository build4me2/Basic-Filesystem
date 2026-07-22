/**************************************************************
* Class::  CSC-415-01 Summer 2026
* Name::  Manisha Chand, Diane Bilse, Raul Trujillo, Justin
* 	       Pailano, Nikita Shanker
* Student IDs::  924844476, 920900965, 925064579, 922226783, 922562612
* GitHub-Name::  build4me2
* Group-Name::  Meow Meow
* Project:: Basic File System
*
* File:: fsDirectory.h
*
* Description::  Header for the root directory setup functions.
*
**************************************************************/
#ifndef FSDIRECTORY_H
#define FSDIRECTORY_H

#include <stdint.h>
#include "fsdirEntry.h"

//amount of entires rootdir can hold and blocks it takes up
//54 entries * 112 bytes each fits in 12 blocks of 512 bytes
#define ROOT_DIR_ENTRIES 54
#define ROOT_DIR_BLOCKS 12

//builds and writes root directory 
int initRootDirectory(void);

//after init, it calls this to find out what block root directory starts on
uint64_t getRootDirStart(void);


/*
* Loads a whole directory into a malloc'd buffer by walking its
* FAT chain - the chain decides the length, so callers never pass
* a count that could disagree with the disk. Caller owns the
* buffer and must free it (unless a cache holds it; see fsPath).
*/
dirEntry_t *loadDirectory(uint64_t startBlock);

/*
* Mirror of loadDirectory: writes a directory buffer back along
* its FAT chain. Every mutator (create, delete, close) flushes
* through this one writer so fragmented directories stay correct.
*/
int writeDirectory(dirEntry_t *dir, uint64_t startBlock);

#endif
