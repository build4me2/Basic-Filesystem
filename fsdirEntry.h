/**************************************************************
* Class::  CSC-415-01 Summer 2026
* Name::  Manisha Chand, Diane Bilse, Raul Trujillo, Justin 
* 	       Pailano, Nikita Shanker
* Student IDs::  924844476, 920900965, 925064579, 922226783, 922561612
* GitHub-Name::  build4me2
* Group-Name::  Meow Meow
* Project:: Basic File System
*
* File:: fsdirEntry.h
*
* Description::  This is the struct that describes ONE directory
*   entry as it sits on the disk. fsDirectory.c uses this to make
*   and read directories.
*
**************************************************************/

#ifndef FSDIRENTRY_H
#define FSDIRENTRY_H

#include <stdint.h>

//max of name is 63 characters
#define FS_MAX_NAME_LEN 63

#define DE_IN_USE 0x01
#define DE_DIRECTORY 0X02

//one directory entry written straight to disk
typedef struct fsdirEntry {
    char name [FS_MAX_NAME_LEN + 1];
    uint64_t size;
    uint64_t startBlock;
    int64_t timeCreated;
    int64_t timeModified;
    int64_t timeAccessed;
    uint8_t flags;
} dirEntry_t;

_Static_assert(sizeof(dirEntry_t) == 112, "dirEntry_t must be 112 bytes");

#endif