// The runtime's heap: the heap choice, malloc / calloc / free on top of the small-block heaps,
// msize and realloc, and the new handler.
//
// Retail: movie.dll, the statically linked C runtime.

#include "RuntimeInternal.h"

#include <stdlib.h>
#include <string.h>

HANDLE g_MovieCrtHeap = nullptr;
// Helpers local to this file.
namespace
{
    int g_MovieHeapKind = 0;

    int (__cdecl* g_MovieNewHandler)(unsigned int) = nullptr;
    int g_MovieNewMode = 0;

    // FUN_06ad52bc. DAT_06ae1090 starts 0, so this returns 0 until a handler is stored.
    int MovieCallNewHandler(unsigned int size)
    {
        if (g_MovieNewHandler != nullptr && g_MovieNewHandler(size) != 0)
        {
            return 1;
        }
        return 0;
    }

    // FUN_06ad2b38. The major and minor linker version from the optional header.
    void MovieReadLinkerVersion(uint8_t* out)
    {
        *(uint32_t*)out = 0;
        const IMAGE_DOS_HEADER* image = reinterpret_cast<const IMAGE_DOS_HEADER*>(GetModuleHandleA(nullptr));
        if (image->e_magic != IMAGE_DOS_SIGNATURE)
        {
            return;
        }
        int32_t lfaNew = image->e_lfanew;
        if (lfaNew == 0)
        {
            return;
        }
        const IMAGE_NT_HEADERS* nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(reinterpret_cast<const uint8_t*>(image) + lfaNew);
        out[0] = nt->OptionalHeader.MajorLinkerVersion;
        out[1] = nt->OptionalHeader.MinorLinkerVersion;
    }

    void MovieUpperAscii(char* text)
    {
        while (*text != 0)
        {
            if (*text >= 'a' && *text <= 'z')
            {
                *text = (char)(*text - 0x20);
            }
            text = text + 1;
        }
    }

    // FUN_06ad2b65. NT major >= 5 returns 1. Else the environment override, else 2 or 3.
    int MovieChooseHeapKind()
    {
        OSVERSIONINFOEXA version;
        memset(&version, 0, sizeof(version));
        version.dwOSVersionInfoSize = 0x94;
#pragma warning(suppress: 4996)
        if (GetVersionExA((OSVERSIONINFOA*)&version) != 0)
        {
            if (version.dwPlatformId == 2 && version.dwMajorVersion >= 5)
            {
                return 1;
            }
        }

        char env[0x1090];
        char module[MAX_PATH];
        DWORD got = GetEnvironmentVariableA("__MSVCRT_HEAP_SELECT", env, 0x1090);
        if (got == 0)
        {
            uint8_t linker[4];
            MovieReadLinkerVersion(linker);
            if (linker[0] < 6)
            {
                return 2;
            }
            return 3;
        }
        MovieUpperAscii(env);
        char* value = env;
        if (strncmp(env, "__GLOBAL_HEAP_SELECTED", 0x16) != 0)
        {
            memset(module, 0, sizeof(module));
            GetModuleFileNameA(nullptr, module, MAX_PATH);
            if (module[0] != 0)
            {
                MovieUpperAscii(module);
            }
            value = strstr(env, module);
            if (value == nullptr)
            {
                uint8_t linker[4];
                MovieReadLinkerVersion(linker);
                if (linker[0] < 6)
                {
                    return 2;
                }
                return 3;
            }
        }
        char* comma = strchr(value, ',');
        if (comma == nullptr)
        {
            uint8_t linker[4];
            MovieReadLinkerVersion(linker);
            if (linker[0] < 6)
            {
                return 2;
            }
            return 3;
        }
        char* number = comma + 1;
        char* scan = number;
        while (*scan != 0)
        {
            if (*scan == ';')
            {
                *scan = 0;
                break;
            }
            scan = scan + 1;
        }
        int kind = MovieCrtStrtol(number, nullptr, 10);
        if (kind == 1 || kind == 2 || kind == 3)
        {
            return kind;
        }
        uint8_t linker[4];
        MovieReadLinkerVersion(linker);
        if (linker[0] < 6)
        {
            return 2;
        }
        return 3;
    }
} // namespace

// FUN_06ad2cad. HeapCreate, then the small-block init when the kind is 2 or 3.
int MovieHeapInit(int serializeFlag)
{
    DWORD options = 0;
    if (serializeFlag == 0)
    {
        options = 1;
    }
    HANDLE heap = HeapCreate(options, 0x1000, 0);
    g_MovieCrtHeap = heap;
    if (heap == nullptr)
    {
        return 0;
    }
    int kind = MovieChooseHeapKind();
    g_MovieHeapKind = kind;
    if (kind == 3)
    {
        if (MovieSbhInit(0x3F8) == 0)
        {
            HeapDestroy(g_MovieCrtHeap);
            return 0;
        }
    }
    else if (kind == 2)
    {
        if (MovieOldSbhInit() == nullptr)
        {
            HeapDestroy(g_MovieCrtHeap);
            return 0;
        }
    }
    return 1;
}

// FUN_06ad2d0a. Kind 3 releases each region and the group table. Kind 2 walks the descriptor ring. Then HeapDestroy.
void MovieHeapShutdown()
{
    if (g_MovieHeapKind == 3)
    {
        if (g_MovieSbhCount > 0)
        {
            int index = 0;
            while (index < g_MovieSbhCount)
            {
                MovieSbhGroup* group = g_MovieSbhGroups + index;
                VirtualFree(group->region, 0x100000, 0x4000);
                VirtualFree(group->region, 0, 0x8000);
                HeapFree(g_MovieCrtHeap, 0, group->header);
                index = index + 1;
            }
        }
        HeapFree(g_MovieCrtHeap, 0, g_MovieSbhGroups);
    }
    else if (g_MovieHeapKind == 2)
    {
        MovieOldSbhImage();
        MovieOldSbhDesc* head = &g_MovieOldSbhFirst;
        MovieOldSbhDesc* cursor = head;
        do
        {
            if (cursor->region != nullptr)
            {
                VirtualFree(cursor->region, 0, 0x8000);
            }
            cursor = cursor->next;
        }
        while (cursor != head);
    }
    HeapDestroy(g_MovieCrtHeap);
}

// Helpers local to this file.
namespace
{
    unsigned int MovieRoundHeapSize(unsigned int size)
    {
        if (size == 0)
        {
            size = 1;
        }
        size = size + 0x0F;
        size = (size & 0xFFFFFF00) | (size & 0xF0);
        return size;
    }

    // FUN_06ad0991. Mode 1 (NT >= 5) is HeapAlloc. Mode 3 uses the V6 heap.
    void* MovieHeapAlloc(unsigned int size)
    {
        if (g_MovieHeapKind == 3)
        {
            if (size <= g_MovieSbhThreshold)
            {
                MovieLock(9);
                void* block = nullptr;
                __try
                {
                    block = MovieSbhAlloc(size);
                }
                __finally
                {
                    MovieUnlock(9);
                }
                if (block != nullptr)
                {
                    return block;
                }
            }
        }
        else if (g_MovieHeapKind == 2)
        {
            unsigned int rounded = 0x10;
            if (size != 0)
            {
                rounded = (size + 0x0F) & 0xFFFFFFF0;
            }
            if (rounded <= 0x1E0)
            {
                MovieLock(9);
                void* block = nullptr;
                __try
                {
                    block = MovieOldSbhAlloc(rounded >> 4);
                }
                __finally
                {
                    MovieUnlock(9);
                }
                if (block != nullptr)
                {
                    return block;
                }
            }
            return HeapAlloc(g_MovieCrtHeap, 0, rounded);
        }

        size = MovieRoundHeapSize(size);
        return HeapAlloc(g_MovieCrtHeap, 0, size);
    }
} // namespace

// FUN_06ad5414. calloc. Kind 3 and kind 2 are zeroed after the small-block alloc; the heap path uses flags 8.
void* MovieCrtCalloc(unsigned int count, unsigned int size)
{
    unsigned int product = count * size;
    unsigned int ask = product;
    if (product <= 0xFFFFFFE0)
    {
        if (ask == 0)
        {
            ask = 1;
        }
        ask = (ask + 0x0F) & 0xFFFFFFF0;
    }
    for (;;)
    {
        void* block = nullptr;
        if (ask <= 0xFFFFFFE0)
        {
            if (g_MovieHeapKind == 3 && product <= g_MovieSbhThreshold)
            {
                MovieLock(9);
                __try
                {
                    block = MovieSbhAlloc(product);
                }
                __finally
                {
                    MovieUnlock(9);
                }
                if (block != nullptr)
                {
                    memset(block, 0, product);
                }
            }
            else if (g_MovieHeapKind == 2 && ask <= 0x1E0)
            {
                MovieLock(9);
                __try
                {
                    block = MovieOldSbhAlloc(ask >> 4);
                }
                __finally
                {
                    MovieUnlock(9);
                }
                if (block != nullptr)
                {
                    memset(block, 0, ask);
                }
            }
            if (block == nullptr)
            {
                block = HeapAlloc(g_MovieCrtHeap, 8, ask);
            }
        }
        if (block != nullptr || g_MovieNewMode == 0)
        {
            return block;
        }
        if (MovieCallNewHandler(ask) == 0)
        {
            return nullptr;
        }
    }
}

// 06ad0965 __nh_malloc. Does not throw.
void* MovieNhMalloc(unsigned int size, int nhFlag)
{
    if (size > 0xFFFFFFE0)
    {
        return nullptr;
    }
    for (;;)
    {
        void* block = MovieHeapAlloc(size);
        if (block != nullptr || nhFlag == 0)
        {
            return block;
        }
        if (MovieCallNewHandler(size) == 0)
        {
            return nullptr;
        }
    }
}

// FUN_06ad07b3. Mode 1 is HeapFree. A null pointer returns.
void MovieHeapFree(void* block)
{
    if (block == nullptr)
    {
        return;
    }
    if (g_MovieHeapKind == 3)
    {
        MovieLock(9);
        MovieSbhGroup* group = nullptr;
        __try
        {
            group = MovieSbhFind(block);
            if (group != nullptr)
            {
                MovieSbhFree(group, block);
            }
        }
        __finally
        {
            MovieUnlock(9);
        }
        if (group != nullptr)
        {
            return;
        }
    }
    else if (g_MovieHeapKind == 2)
    {
        MovieLock(9);
        uint8_t* header = nullptr;
        __try
        {
            MovieOldSbhDesc* desc = nullptr;
            uint8_t* page = nullptr;
            header = MovieOldSbhFind(block, &desc, &page);
            if (header != nullptr)
            {
                MovieOldSbhFree(desc, page, header);
            }
        }
        __finally
        {
            MovieUnlock(9);
        }
        if (header != nullptr)
        {
            return;
        }
    }
    HeapFree(g_MovieCrtHeap, 0, block);
}

unsigned int MovieMsize(void* block)
{
    if (block == nullptr || g_MovieCrtHeap == nullptr)
    {
        return 0;
    }
    return (unsigned int)HeapSize(g_MovieCrtHeap, 0, block);
}

// Helpers local to this file.
namespace
{
    unsigned int MovieHeapCopyLength(void* block, unsigned int size, int oldKind)
    {
        unsigned int have = 0;
        if (oldKind == 3)
        {
            have = *(uint32_t*)((uint8_t*)block - 4) - 1;
        }
        else
        {
            have = (unsigned int)(*(uint8_t*)block) << 4;
        }
        if (have > size)
        {
            have = size;
        }
        return have;
    }
} // namespace

// FUN_06ad15a6. _realloc. Kind 1 is HeapReAlloc with flags 0 after the 16-byte round.
void* MovieHeapRealloc(void* block, unsigned int size)
{
    if (block == nullptr)
    {
        return MovieNhMalloc(size, g_MovieNewMode);
    }
    if (size == 0)
    {
        MovieHeapFree(block);
        return nullptr;
    }
    void* result = nullptr;
    for (;;)
    {
        result = nullptr;
        if (g_MovieHeapKind == 3)
        {
            if (size <= 0xFFFFFFE0)
            {
                MovieLock(9);
                MovieSbhGroup* group = nullptr;
                __try
                {
                    group = MovieSbhFind(block);
                    if (group != nullptr)
                    {
                        if (size <= g_MovieSbhThreshold)
                        {
                            if (MovieSbhResize(group, block, size) == 0)
                            {
                                result = MovieSbhAlloc(size);
                                if (result != nullptr)
                                {
                                    unsigned int copy = MovieHeapCopyLength(block, size, 3);
                                    memmove(result, block, copy);
                                    group = MovieSbhFind(block);
                                    MovieSbhFree(group, block);
                                }
                            }
                            else
                            {
                                result = block;
                            }
                        }
                        if (result == nullptr)
                        {
                            unsigned int rounded = size;
                            if (rounded == 0)
                            {
                                rounded = 1;
                            }
                            rounded = (rounded + 0x0F) & 0xFFFFFFF0;
                            result = HeapAlloc(g_MovieCrtHeap, 0, rounded);
                            if (result != nullptr)
                            {
                                unsigned int copy = MovieHeapCopyLength(block, rounded, 3);
                                memmove(result, block, copy);
                                MovieSbhFree(group, block);
                            }
                        }
                    }
                }
                __finally
                {
                    MovieUnlock(9);
                }
                if (group == nullptr)
                {
                    unsigned int rounded = size;
                    if (rounded == 0)
                    {
                        rounded = 1;
                    }
                    rounded = (rounded + 0x0F) & 0xFFFFFFF0;
                    size = rounded;
                    result = HeapReAlloc(g_MovieCrtHeap, 0, block, rounded);
                }
            }
        }
        else if (g_MovieHeapKind == 2)
        {
            unsigned int rounded = size;
            if (size <= 0xFFFFFFE0)
            {
                if (size == 0)
                {
                    rounded = 0x10;
                }
                else
                {
                    rounded = (size + 0x0F) & 0xFFFFFFF0;
                }
                size = rounded;
            }
            if (rounded <= 0xFFFFFFE0)
            {
                MovieLock(9);
                MovieOldSbhDesc* desc = nullptr;
                uint8_t* page = nullptr;
                uint8_t* header = nullptr;
                __try
                {
                    header = MovieOldSbhFind(block, &desc, &page);
                    if (header == nullptr)
                    {
                        result = HeapReAlloc(g_MovieCrtHeap, 0, block, rounded);
                    }
                    else
                    {
                        if (rounded < 0x1E0)
                        {
                            unsigned int classValue = rounded >> 4;
                            if (MovieOldSbhResize(desc, page, header, classValue) == 0)
                            {
                                result = MovieOldSbhAlloc(classValue);
                                if (result != nullptr)
                                {
                                    unsigned int copy = (unsigned int)(*header) << 4;
                                    if (copy > rounded)
                                    {
                                        copy = rounded;
                                    }
                                    memmove(result, block, copy);
                                    MovieOldSbhFree(desc, page, header);
                                }
                            }
                            else
                            {
                                result = block;
                            }
                        }
                        if (result == nullptr)
                        {
                            result = HeapAlloc(g_MovieCrtHeap, 0, rounded);
                            if (result != nullptr)
                            {
                                unsigned int copy = (unsigned int)(*header) << 4;
                                if (copy > rounded)
                                {
                                    copy = rounded;
                                }
                                memmove(result, block, copy);
                                MovieOldSbhFree(desc, page, header);
                            }
                        }
                    }
                }
                __finally
                {
                    MovieUnlock(9);
                }
            }
        }
        else
        {
            if (size <= 0xFFFFFFE0)
            {
                if (size == 0)
                {
                    size = 1;
                }
                size = (size + 0x0F) & 0xFFFFFFF0;
                result = HeapReAlloc(g_MovieCrtHeap, 0, block, size);
            }
        }
        if (result != nullptr || g_MovieNewMode == 0)
        {
            return result;
        }
        if (MovieCallNewHandler(size) == 0)
        {
            return nullptr;
        }
    }
}
