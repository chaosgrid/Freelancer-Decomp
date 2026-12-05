// The runtime's V5 small-block heap (__old_sbh_*): pages, descriptors, and its in-place resize.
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

// Image: next/prev of 06addc50 point at themselves, and the region dword is -1.
void MovieOldSbhImage()
{
    if (g_MovieOldSbhImageReady != 0)
    {
        return;
    }
    g_MovieOldSbhFirst.next = &g_MovieOldSbhFirst;
    g_MovieOldSbhFirst.prev = &g_MovieOldSbhFirst;
    g_MovieOldSbhFirst.region = MovieOldSbhSentinelValue();
    g_MovieOldSbhFirst.regionLimit = MovieOldSbhSentinelValue();
    g_MovieOldSbhRover = &g_MovieOldSbhFirst;
    g_MovieOldSbhImageReady = 1;
}

// Helpers local to this file.
namespace
{
    // FUN_06ad4d1c. MEM_RELEASE the region. The static descriptor's region is set back to -1.
    void MovieOldSbhRelease(MovieOldSbhDesc* desc)
    {
        VirtualFree(desc->region, 0, 0x8000);
        if (g_MovieOldSbhRover == desc)
        {
            g_MovieOldSbhRover = desc->prev;
        }
        if (desc != &g_MovieOldSbhFirst)
        {
            desc->prev->next = desc->next;
            desc->next->prev = desc->prev;
            HeapFree(g_MovieCrtHeap, 0, desc);
            return;
        }
        desc->region = MovieOldSbhSentinelValue();
    }

    // FUN_06ad4d72. Decommit full 4KB pages, up to Limit of them, walking the descriptor list backward.
    void MovieOldSbhTrim(int limit)
    {
        MovieOldSbhImage();
        MovieOldSbhDesc* desc = g_MovieOldSbhFirst.prev;
        for (;;)
        {
            if (desc->region != MovieOldSbhSentinelValue())
            {
                int freed = 0;
                uint32_t* pair = (uint32_t*)((uint8_t*)desc + 0x2010);
                int pageOff = 0x3FF000;
                for (;;)
                {
                    if (pair[0] == 0xF0 && VirtualFree(desc->region + pageOff, 0x1000, 0x4000) != 0)
                    {
                        pair[0] = 0xFFFFFFFF;
                        g_MovieOldSbhFullPages = g_MovieOldSbhFullPages - 1;
                        if (desc->commitCursor == nullptr || desc->commitCursor > pair)
                        {
                            desc->commitCursor = pair;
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
                desc = desc->prev;
                if (freed != 0 && current->pageInfo[0] == 0xFFFFFFFF)
                {
                    uint32_t* scan = (uint32_t*)((uint8_t*)current + 0x20);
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
            if (desc == g_MovieOldSbhFirst.prev)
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

// FUN_06ad4bd8. Reserve 4MB and commit the first 64KB. Region == -1 reuses the static descriptor.
MovieOldSbhDesc* MovieOldSbhInit()
{
    MovieOldSbhImage();
    MovieOldSbhDesc* desc = nullptr;
    if (g_MovieOldSbhFirst.region == MovieOldSbhSentinelValue())
    {
        desc = &g_MovieOldSbhFirst;
    }
    else
    {
        desc = (MovieOldSbhDesc*)HeapAlloc(g_MovieCrtHeap, 0, 0x2020);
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
        if (desc->next == nullptr)
        {
            desc->next = desc;
        }
        if (desc->prev == nullptr)
        {
            desc->prev = desc;
        }
    }
    else
    {
        desc->next = &g_MovieOldSbhFirst;
        desc->prev = g_MovieOldSbhFirst.prev;
        g_MovieOldSbhFirst.prev = desc;
        desc->prev->next = desc;
    }
    desc->regionLimit = region + 0x400000;
    uint32_t* pair = (uint32_t*)((uint8_t*)desc + 0x18);
    desc->commitCursor = (uint32_t*)((uint8_t*)desc + 0x98);
    desc->region = region;
    desc->rover = pair;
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
    while (page < desc->region + 0x10000)
    {
        page[0xF8] = (uint8_t)(page[0xF8] | 0xFF);
        *(uint8_t**)page = page + 8;
        *(uint32_t*)(page + 4) = 0xF0;
        page = page + 0x1000;
    }
    return desc;
}

// FUN_06ad4e34. Descriptor and page that own the pointer, plus the class byte inside the page.
uint8_t* MovieOldSbhFind(void* block, MovieOldSbhDesc** outDesc, uint8_t** outPage)
{
    MovieOldSbhImage();
    MovieOldSbhDesc* start = &g_MovieOldSbhFirst;
    MovieOldSbhDesc* desc = start;
    for (;;)
    {
        if ((uint8_t*)block > desc->region && (uint8_t*)block < desc->regionLimit)
        {
            break;
        }
        desc = desc->next;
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

// FUN_06ad4e8b. Add the freed class back onto the page and trim after 0x20 full pages.
void MovieOldSbhFree(MovieOldSbhDesc* desc, uint8_t* page, uint8_t* header)
{
    int index = (int)((page - desc->region) >> 12);
    uint32_t* pair = (uint32_t*)((uint8_t*)desc + 0x18) + (index * 2);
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
    // 06ad51eb. User pointer from the class byte: (header + 8) << 4 - page * 15.
    uint8_t* MovieOldSbhUser(uint8_t* page, uint8_t* header)
    {
        uintptr_t encoded = ((uintptr_t)(header + 8) << 4) - ((uintptr_t)page * 15);
        return (uint8_t*)encoded;
    }

    // FUN_06ad50d8. Carve Class bytes out of one committed page. 0 means this page cannot.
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

// FUN_06ad4ed0. Class is the size already shifted right by 4. A miss is 0.
uint8_t* MovieOldSbhAlloc(unsigned int classValue)
{
    MovieOldSbhImage();
    MovieOldSbhDesc* start = g_MovieOldSbhRover;
    MovieOldSbhDesc* desc = start;
    for (;;)
    {
        if (desc->region != MovieOldSbhSentinelValue())
        {
            uint32_t* end = (uint32_t*)((uint8_t*)desc + 0x2018);
            uint32_t* pair = desc->rover;
            if ((uint8_t*)pair < (uint8_t*)end)
            {
                int byteOff = (int)((uint8_t*)pair - (uint8_t*)desc) - 0x18;
                uint8_t* page = desc->region + ((byteOff >> 3) << 12);
                while ((uint8_t*)pair < (uint8_t*)end)
                {
                    if ((int)pair[0] >= (int)classValue && pair[1] > classValue)
                    {
                        uint8_t* block = MovieOldSbhCarve(page, pair[0], classValue);
                        if (block != nullptr)
                        {
                            g_MovieOldSbhRover = desc;
                            pair[0] = pair[0] - classValue;
                            desc->rover = pair;
                            return block;
                        }
                        pair[1] = classValue;
                    }
                    pair = pair + 2;
                    page = page + 0x1000;
                }
            }
            uint32_t* stop = desc->rover;
            pair = (uint32_t*)((uint8_t*)desc + 0x18);
            uint8_t* page = desc->region;
            while ((uint8_t*)pair < (uint8_t*)stop)
            {
                if ((int)pair[0] >= (int)classValue && pair[1] > classValue)
                {
                    uint8_t* block = MovieOldSbhCarve(page, pair[0], classValue);
                    if (block != nullptr)
                    {
                        g_MovieOldSbhRover = desc;
                        pair[0] = pair[0] - classValue;
                        desc->rover = pair;
                        return block;
                    }
                    pair[1] = classValue;
                }
                page = page + 0x1000;
                pair = pair + 2;
            }
        }
        desc = desc->next;
        if (desc == start)
        {
            break;
        }
    }

    MovieOldSbhDesc* first = &g_MovieOldSbhFirst;
    desc = first;
    for (;;)
    {
        if (desc->region != MovieOldSbhSentinelValue() && desc->commitCursor != nullptr)
        {
            break;
        }
        desc = desc->next;
        if (desc != first)
            continue;

        MovieOldSbhDesc* created = MovieOldSbhInit();
        if (created == nullptr)
        {
            return nullptr;
        }
        uint8_t* page = created->region;
        page[8] = (uint8_t)classValue;
        *(uint8_t**)page = page + classValue + 8;
        *(uint32_t*)(page + 4) = 0xF0 - classValue;
        g_MovieOldSbhRover = created;
        uint32_t* firstPair = (uint32_t*)((uint8_t*)created + 0x18);
        firstPair[0] = firstPair[0] - (unsigned int)(uint8_t)classValue;
        return page + 0x100;
    }

    uint32_t* cursor = desc->commitCursor;
    int count = 0;
    int byteOff = (int)((uint8_t*)cursor - (uint8_t*)desc) - 0x18;
    uint8_t* page = desc->region + ((byteOff >> 3) << 12);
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
    uint32_t* limit = (uint32_t*)((uint8_t*)desc + 0x2018);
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
        desc->commitCursor = nextFree;
    }
    else
    {
        desc->commitCursor = nullptr;
    }
    page[8] = (uint8_t)classValue;
    desc->rover = cursor;
    cursor[0] = cursor[0] - classValue;
    *(uint32_t*)(page + 4) = *(uint32_t*)(page + 4) - classValue;
    *(uint8_t**)page = page + classValue + 8;
    return page + 0x100;
}

// FUN_06ad51fc. Shrink or grow an old-heap block inside its page. 0 means allocate a new one.
int MovieOldSbhResize(MovieOldSbhDesc* desc, uint8_t* page, uint8_t* header, unsigned int classValue)
{
    unsigned int have = *header;
    uint32_t* pair = (uint32_t*)((uint8_t*)desc + 0x18) + (((page - desc->region) >> 12) * 2);
    if (classValue < have)
    {
        *header = (uint8_t)classValue;
        pair[0] = pair[0] + (have - classValue);
        pair[1] = 0xF1;
        return 1;
    }
    if (classValue <= have)
    {
        return 0;
    }
    uint8_t* end = header + classValue;
    if (page + 0xF8 < end)
    {
        return 0;
    }
    uint8_t* scan = header + have;
    while (scan < end && *scan == 0)
    {
        scan = scan + 1;
    }
    if (scan != end)
    {
        return 0;
    }
    *header = (uint8_t)classValue;
    if (header <= *(uint8_t**)page && *(uint8_t**)page < end)
    {
        if (end < page + 0xF8)
        {
            int gap = 0;
            *(uint8_t**)page = end;
            while (end[gap] == 0)
            {
                gap = gap + 1;
            }
            *(uint32_t*)(page + 4) = (uint32_t)gap;
        }
        else
        {
            *(uint32_t*)(page + 4) = 0;
            *(uint8_t**)page = page + 8;
        }
    }
    pair[0] = pair[0] + (have - classValue);
    return 1;
}
