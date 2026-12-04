// The declarations the parts of movie.dll's C runtime share: the small-block heaps' descriptors
// and the functions and data one part defines and another uses.
//
// Retail: movie.dll, the statically linked C runtime.

#pragma once

#include <stdint.h>
#include <windows.h>

struct MovieSbhGroup
{
    uint32_t bitmapLo;
    uint32_t bitmapHi;
    uint32_t commitMap;
    uint8_t* region;
    uint8_t* header;
};

struct MovieOldSbhDesc
{
    MovieOldSbhDesc* next;
    MovieOldSbhDesc* prev;
    uint32_t* rover;
    uint32_t* commitCursor;
    uint8_t* region;
    uint8_t* regionLimit;
    uint32_t pageInfo[0x800];
    uint32_t pastEnd[2];
};

// RuntimeLocks.cpp
void MovieInitStaticLocks();
void MovieUnlock(int index);
void MovieLock(int index);
void MovieLockOnexit();
void MovieUnlockOnexit();

// RuntimeLocale.cpp
int MovieCrtStrtol(const char* text, char** end, int base);

// Sbh.cpp
extern unsigned int g_MovieSbhThreshold;
extern MovieSbhGroup* g_MovieSbhGroups;
extern int g_MovieSbhCount;
int MovieSbhInit(unsigned int threshold);
void* MovieSbhAlloc(unsigned int size);
MovieSbhGroup* MovieSbhFind(void* block);
void MovieSbhFree(MovieSbhGroup* group, void* block);
int MovieSbhResize(MovieSbhGroup* group, void* block, unsigned int size);

// OldSbh.cpp
extern MovieOldSbhDesc g_MovieOldSbhFirst;
void MovieOldSbhImage();
MovieOldSbhDesc* MovieOldSbhInit();
uint8_t* MovieOldSbhFind(void* block, MovieOldSbhDesc** outDesc, uint8_t** outPage);
void MovieOldSbhFree(MovieOldSbhDesc* desc, uint8_t* page, uint8_t* header);
uint8_t* MovieOldSbhAlloc(unsigned int classValue);
int MovieOldSbhResize(MovieOldSbhDesc* desc, uint8_t* page, uint8_t* header, unsigned int classValue);

// Heap.cpp
extern HANDLE g_MovieCrtHeap;
int MovieHeapInit(int serializeFlag);
void MovieHeapShutdown();
void* MovieCrtCalloc(unsigned int count, unsigned int size);
void* MovieNhMalloc(unsigned int size, int nhFlag);
void MovieHeapFree(void* block);
unsigned int MovieMsize(void* block);
void* MovieHeapRealloc(void* block, unsigned int size);

// RuntimeExit.cpp
void MovieRuntimeError(unsigned int code);
void MovieExit(int code);
void MovieAmsgExit(int runtimeError);
void (__cdecl* MovieOnexitRegister(void (__cdecl* callback)()))();

// RuntimeSignals.cpp
extern LPTOP_LEVEL_EXCEPTION_FILTER g_MovieSavedFilter;
int MovieInitThreadData();
int* MovieErrnoSlot();
