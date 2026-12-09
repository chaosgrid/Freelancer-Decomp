// The runtime's V5 small-block heap (__old_sbh_*): pages and descriptors.
//
// Retail: movie.dll, the statically linked C runtime.

#include "RuntimeInternal.h"

#include <string.h>

MovieOldSbhDesc g_MovieOldSbhFirst;
// Helpers local to this file.
namespace
{
    MovieOldSbhDesc* g_MovieOldSbhRover = nullptr;
    int g_MovieOldSbhFullPages = 0;
    int g_MovieOldSbhImageReady = 0;

    uint8_t* MovieOldSbhSentinelValue()
    {
        return (uint8_t*)(uintptr_t)0xFFFFFFFF;
    }
} // namespace

// Sets up g_MovieOldSbhFirst once: Next and Prev point at itself, and the region is -1.
void MovieOldSbhImage()
{
    if (g_MovieOldSbhImageReady != 0)
    {
        return;
    }
    g_MovieOldSbhFirst.Next = &g_MovieOldSbhFirst;
    g_MovieOldSbhFirst.Prev = &g_MovieOldSbhFirst;
    g_MovieOldSbhFirst.Region = MovieOldSbhSentinelValue();
    g_MovieOldSbhFirst.RegionLimit = MovieOldSbhSentinelValue();
    g_MovieOldSbhRover = &g_MovieOldSbhFirst;
    g_MovieOldSbhImageReady = 1;
}

// Helpers local to this file.
namespace
{
    // MEM_RELEASE the region. The static descriptor's region is set back to -1.
    // Retail: 0x06ad4d1c
    void MovieOldSbhRelease(MovieOldSbhDesc* desc)
    {
        VirtualFree(desc->Region, 0, 0x8000);
        if (g_MovieOldSbhRover == desc)
        {
            g_MovieOldSbhRover = desc->Prev;
        }
        if (desc != &g_MovieOldSbhFirst)
        {
            desc->Prev->Next = desc->Next;
            desc->Next->Prev = desc->Prev;
            HeapFree(g_MovieCrtHeap, 0, desc);
            return;
        }
        desc->Region = MovieOldSbhSentinelValue();
    }

    // Decommit full 4KB pages, up to Limit of them, walking the descriptor list backward.
    // Retail: 0x06ad4d72
    void MovieOldSbhTrim(int limit)
    {
        MovieOldSbhImage();
        MovieOldSbhDesc* desc = g_MovieOldSbhFirst.Prev;
        for (;;)
        {
            if (desc->Region != MovieOldSbhSentinelValue())
            {
                int freed = 0;
                uint32_t* pair = &desc->PageInfo[0x3FF * 2];
                int pageOff = 0x3FF000;
                for (;;)
                {
                    if (pair[0] == 0xF0 && VirtualFree(desc->Region + pageOff, 0x1000, 0x4000) != 0)
                    {
                        pair[0] = 0xFFFFFFFF;
                        g_MovieOldSbhFullPages = g_MovieOldSbhFullPages - 1;
                        if (desc->CommitCursor == nullptr || desc->CommitCursor > pair)
                        {
                            desc->CommitCursor = pair;
                        }
                        freed = freed + 1;
                        limit = limit - 1;
                        if (limit == 0)
                        {
                            break;
                        }
                    }
                    pageOff = pageOff - 0x1000;
                    pair = pair - 2;
                    if (pageOff < 0)
                    {
                        break;
                    }
                }
                MovieOldSbhDesc* current = desc;
                desc = desc->Prev;
                if (freed != 0 && current->PageInfo[0] == 0xFFFFFFFF)
                {
                    uint32_t* scan = &current->PageInfo[2];
                    int count = 1;
                    while (count < 0x400 && *scan == 0xFFFFFFFF)
                    {
                        count = count + 1;
                        scan = scan + 2;
                    }
                    if (count == 0x400)
                    {
                        MovieOldSbhRelease(current);
                    }
                }
            }
            if (desc == g_MovieOldSbhFirst.Prev)
            {
                return;
            }
            if (limit <= 0)
            {
                return;
            }
        }
    }
} // namespace

// Reserve 4MB and commit the first 64KB. Region == -1 reuses the static descriptor.
// Retail: 0x06ad4bd8
MovieOldSbhDesc* MovieOldSbhInit()
{
    MovieOldSbhImage();
    MovieOldSbhDesc* desc = nullptr;
    if (g_MovieOldSbhFirst.Region == MovieOldSbhSentinelValue())
    {
        desc = &g_MovieOldSbhFirst;
    }
    else
    {
        desc = static_cast<MovieOldSbhDesc*>(HeapAlloc(g_MovieCrtHeap, 0, sizeof(MovieOldSbhDesc)));
        if (desc == nullptr)
        {
            return nullptr;
        }
    }
    uint8_t* region = (uint8_t*)VirtualAlloc(nullptr, 0x400000, 0x2000, 4);
    if (region == nullptr)
    {
        if (desc != &g_MovieOldSbhFirst)
        {
            HeapFree(g_MovieCrtHeap, 0, desc);
        }
        return nullptr;
    }
    if (VirtualAlloc(region, 0x10000, 0x1000, 4) == nullptr)
    {
        VirtualFree(region, 0, 0x8000);
        if (desc != &g_MovieOldSbhFirst)
        {
            HeapFree(g_MovieCrtHeap, 0, desc);
        }
        return nullptr;
    }
    if (desc == &g_MovieOldSbhFirst)
    {
        if (desc->Next == nullptr)
        {
            desc->Next = desc;
        }
        if (desc->Prev == nullptr)
        {
            desc->Prev = desc;
        }
    }
    else
    {
        desc->Next = &g_MovieOldSbhFirst;
        desc->Prev = g_MovieOldSbhFirst.Prev;
        g_MovieOldSbhFirst.Prev = desc;
        desc->Prev->Next = desc;
    }
    desc->RegionLimit = region + 0x400000;
    uint32_t* pair = desc->PageInfo;
    desc->CommitCursor = &desc->PageInfo[0x10 * 2];
    desc->Region = region;
    desc->Rover = pair;
    int index = 0;
    do
    {
        int atLeast = 0;
        if (index >= 0x10)
        {
            atLeast = 1;
        }
        int value = ((atLeast - 1) & 0xF1) - 1;
        pair[0] = (uint32_t)value;
        pair[1] = 0xF1;
        pair = pair + 2;
        index = index + 1;
    } while (index < 0x400);
    memset(region, 0, 0x10000);
    uint8_t* page = region;
    while (page < desc->Region + 0x10000)
    {
        page[0xF8] = (uint8_t)(page[0xF8] | 0xFF);
        *(uint8_t**)page = page + 8;
        *(uint32_t*)(page + 4) = 0xF0;
        page = page + 0x1000;
    }
    return desc;
}

// Descriptor and page that own the pointer, plus the class byte inside the page.
// Retail: 0x06ad4e34
uint8_t* MovieOldSbhFind(void* block, MovieOldSbhDesc** outDesc, uint8_t** outPage)
{
    MovieOldSbhImage();
    MovieOldSbhDesc* start = &g_MovieOldSbhFirst;
    MovieOldSbhDesc* desc = start;
    for (;;)
    {
        if ((uint8_t*)block > desc->Region && (uint8_t*)block < desc->RegionLimit)
        {
            break;
        }
        desc = desc->Next;
        if (desc == start)
        {
            return nullptr;
        }
    }
    if (((uintptr_t)block & 0xF) != 0)
    {
        return nullptr;
    }
    uintptr_t pageBits = (uintptr_t)block & ~(uintptr_t)0xFFF;
    if (((uintptr_t)block & 0xFFF) < 0x100)
    {
        return nullptr;
    }
    *outDesc = desc;
    *outPage = (uint8_t*)pageBits;
    int delta = (int)((uintptr_t)block - pageBits) - 0x100;
    return (uint8_t*)pageBits + 8 + (delta >> 4);
}

// Add the freed class back onto the page and trim after 0x20 full pages.
// Retail: 0x06ad4e8b
void MovieOldSbhFree(MovieOldSbhDesc* desc, uint8_t* page, uint8_t* header)
{
    int index = (int)((page - desc->Region) >> 12);
    uint32_t* pair = desc->PageInfo + (index * 2);
    pair[0] = pair[0] + *header;
    *header = 0;
    pair[1] = 0xF1;
    if (pair[0] == 0xF0)
    {
        g_MovieOldSbhFullPages = g_MovieOldSbhFullPages + 1;
        if (g_MovieOldSbhFullPages == 0x20)
        {
            MovieOldSbhTrim(0x10);
        }
    }
}

// Helpers local to this file.
namespace
{
    // User pointer from the class byte: (header + 8) << 4 - page * 15.
    // Retail: 0x06ad51eb
    uint8_t* MovieOldSbhUser(uint8_t* page, uint8_t* header)
    {
        uintptr_t encoded = ((uintptr_t)(header + 8) << 4) - ((uintptr_t)page * 15);
        return (uint8_t*)encoded;
    }

    // Carve Class bytes out of one committed page. 0 means this page cannot.
    // Retail: 0x06ad50d8
    uint8_t* MovieOldSbhCarve(uint8_t* page, unsigned int freeCount, unsigned int classValue)
    {
        unsigned int run = *(uint32_t*)(page + 4);
        uint8_t* cursor = *(uint8_t**)page;
        uint8_t* sentinel = page + 0xF8;
        uint8_t* start = cursor;
        if (run >= classValue)
        {
            uint8_t* next = cursor + classValue;
            *cursor = (uint8_t)classValue;
            if (next < sentinel)
            {
                *(uint8_t**)page = next;
                *(uint32_t*)(page + 4) = run - classValue;
            }
            else
            {
                *(uint32_t*)(page + 4) = 0;
                *(uint8_t**)page = page + 8;
            }
            return MovieOldSbhUser(page, cursor);
        }
        uint8_t* at = cursor;
        if (*(cursor + run) != 0)
        {
            at = cursor + run;
        }
        while (at + classValue < sentinel)
        {
            if (*at != 0)
            {
                at = at + *at;
                continue;
            }
            unsigned int zeros = 1;
            uint8_t* scan = at + 1;
            while (*scan == 0)
            {
                scan = scan + 1;
                zeros = zeros + 1;
            }
            if (zeros >= classValue)
            {
                uint8_t* end = at + classValue;
                if (end < sentinel)
                {
                    *(uint8_t**)page = end;
                    *(uint32_t*)(page + 4) = zeros - classValue;
                }
                else
                {
                    *(uint32_t*)(page + 4) = 0;
                    *(uint8_t**)page = page + 8;
                }
                *at = (uint8_t)classValue;
                return MovieOldSbhUser(page, at);
            }
            if (at == start)
            {
                *(uint32_t*)(page + 4) = zeros;
            }
            else
            {
                freeCount = freeCount - zeros;
                if (freeCount < classValue)
                {
                    return nullptr;
                }
            }
            at = scan;
        }
        uint8_t* pos = page + 8;
        while (pos < start)
        {
            if (pos + classValue >= sentinel)
            {
                return nullptr;
            }
            if (*pos != 0)
            {
                pos = pos + *pos;
                continue;
            }
            unsigned int zeros = 1;
            uint8_t* scan = pos + 1;
            while (*scan == 0)
            {
                scan = scan + 1;
                zeros = zeros + 1;
            }
            if (zeros >= classValue)
            {
                uint8_t* end = pos + classValue;
                if (end < sentinel)
                {
                    *(uint8_t**)page = end;
                    *(uint32_t*)(page + 4) = zeros - classValue;
                }
                else
                {
                    *(uint32_t*)(page + 4) = 0;
                    *(uint8_t**)page = page + 8;
                }
                *pos = (uint8_t)classValue;
                return MovieOldSbhUser(page, pos);
            }
            freeCount = freeCount - zeros;
            if (freeCount < classValue)
            {
                return nullptr;
            }
            pos = scan;
        }
        return nullptr;
    }
} // namespace

// Class is the size already shifted right by 4. A miss is 0.
// Retail: 0x06ad4ed0
uint8_t* MovieOldSbhAlloc(unsigned int classValue)
{
    MovieOldSbhImage();
    MovieOldSbhDesc* start = g_MovieOldSbhRover;
    MovieOldSbhDesc* desc = start;
    for (;;)
    {
        if (desc->Region != MovieOldSbhSentinelValue())
        {
            uint32_t* end = desc->PastEnd;
            uint32_t* pair = desc->Rover;
            if ((uint8_t*)pair < (uint8_t*)end)
            {
                int byteOff = (int)((uint8_t*)pair - (uint8_t*)desc->PageInfo);
                uint8_t* page = desc->Region + ((byteOff >> 3) << 12);
                while ((uint8_t*)pair < (uint8_t*)end)
                {
                    if ((int)pair[0] >= (int)classValue && pair[1] > classValue)
                    {
                        uint8_t* block = MovieOldSbhCarve(page, pair[0], classValue);
                        if (block != nullptr)
                        {
                            g_MovieOldSbhRover = desc;
                            pair[0] = pair[0] - classValue;
                            desc->Rover = pair;
                            return block;
                        }
                        pair[1] = classValue;
                    }
                    pair = pair + 2;
                    page = page + 0x1000;
                }
            }
            uint32_t* stop = desc->Rover;
            pair = desc->PageInfo;
            uint8_t* page = desc->Region;
            while ((uint8_t*)pair < (uint8_t*)stop)
            {
                if ((int)pair[0] >= (int)classValue && pair[1] > classValue)
                {
                    uint8_t* block = MovieOldSbhCarve(page, pair[0], classValue);
                    if (block != nullptr)
                    {
                        g_MovieOldSbhRover = desc;
                        pair[0] = pair[0] - classValue;
                        desc->Rover = pair;
                        return block;
                    }
                    pair[1] = classValue;
                }
                page = page + 0x1000;
                pair = pair + 2;
            }
        }
        desc = desc->Next;
        if (desc == start)
        {
            break;
        }
    }

    MovieOldSbhDesc* first = &g_MovieOldSbhFirst;
    desc = first;
    for (;;)
    {
        if (desc->Region != MovieOldSbhSentinelValue() && desc->CommitCursor != nullptr)
        {
            break;
        }
        desc = desc->Next;
        if (desc != first)
            continue;

        MovieOldSbhDesc* created = MovieOldSbhInit();
        if (created == nullptr)
        {
            return nullptr;
        }
        uint8_t* page = created->Region;
        page[8] = (uint8_t)classValue;
        *(uint8_t**)page = page + classValue + 8;
        *(uint32_t*)(page + 4) = 0xF0 - classValue;
        g_MovieOldSbhRover = created;
        uint32_t* firstPair = created->PageInfo;
        firstPair[0] = firstPair[0] - (unsigned int)(uint8_t)classValue;
        return page + 0x100;
    }

    uint32_t* cursor = desc->CommitCursor;
    int count = 0;
    int byteOff = (int)((uint8_t*)cursor - (uint8_t*)desc->PageInfo);
    uint8_t* page = desc->Region + ((byteOff >> 3) << 12);
    uint32_t* scan = cursor;
    if (*scan == 0xFFFFFFFF)
    {
        while (count < 0x10)
        {
            scan = scan + 2;
            count = count + 1;
            if (*scan != 0xFFFFFFFF)
            {
                break;
            }
        }
    }
    unsigned int bytes = (unsigned int)count << 12;
    if (VirtualAlloc(page, bytes, 0x1000, 4) != page)
    {
        return nullptr;
    }
    memset(page, 0, bytes);
    uint32_t* info = cursor;
    if (count > 0)
    {
        uint8_t* header = page + 4;
        int left = count;
        do
        {
            header[0xF4] = (uint8_t)(header[0xF4] | 0xFF);
            *(uint8_t**)(header - 4) = header + 4;
            *(uint32_t*)header = 0xF0;
            info[0] = 0xF0;
            info[1] = 0xF1;
            header = header + 0x1000;
            info = info + 2;
            left = left - 1;
        } while (left != 0);
    }
    g_MovieOldSbhRover = desc;
    uint32_t* limit = desc->PastEnd;
    uint32_t* nextFree = info;
    while ((uint8_t*)nextFree < (uint8_t*)limit)
    {
        if (*nextFree == 0xFFFFFFFF)
        {
            break;
        }
        nextFree = nextFree + 2;
    }
    if ((uint8_t*)nextFree < (uint8_t*)limit)
    {
        desc->CommitCursor = nextFree;
    }
    else
    {
        desc->CommitCursor = nullptr;
    }
    page[8] = (uint8_t)classValue;
    desc->Rover = cursor;
    cursor[0] = cursor[0] - classValue;
    *(uint32_t*)(page + 4) = *(uint32_t*)(page + 4) - classValue;
    *(uint8_t**)page = page + classValue + 8;
    return page + 0x100;
}
