// The runtime's V6 small-block heap (__sbh_*): groups, bitmaps, commit, and its in-place resize.
//
// Retail: movie.dll, the statically linked C runtime.

#include "RuntimeInternal.h"

#include <string.h>

unsigned int g_MovieSbhThreshold = 0;

MovieSbhGroup* g_MovieSbhGroups = nullptr;
int g_MovieSbhCount = 0;
// Helpers local to this file.
namespace
{
    int g_MovieSbhCapacity = 0;
    MovieSbhGroup* g_MovieSbhRover = nullptr;
    MovieSbhGroup* g_MovieSbhDecommit = nullptr;
    int g_MovieSbhDecommitRegion = 0;

    MovieSbhGroup* MovieSbhGrow();
    int MovieSbhCommit(MovieSbhGroup* group);

    uint32_t MovieSbhMask(int index)
    {
        return 0x80000000 >> (index & 0x1F);
    }

    void MovieSbhClearBit(MovieSbhGroup* group, uint8_t* header, int region, int bit)
    {
        uint32_t clear = ~MovieSbhMask(bit);
        uint8_t* countByte = header + 4 + bit;
        if (bit < 0x20)
        {
            uint32_t* map = (uint32_t*)(header + 0x44 + region * 4);
            *map = *map & clear;
            *countByte = (uint8_t)(*countByte - 1);
            if (*countByte == 0)
            {
                group->bitmapLo = group->bitmapLo & clear;
            }
        }
        else
        {
            uint32_t* map = (uint32_t*)(header + 0xC4 + region * 4);
            *map = *map & clear;
            *countByte = (uint8_t)(*countByte - 1);
            if (*countByte == 0)
            {
                group->bitmapHi = group->bitmapHi & clear;
            }
        }
    }

    void MovieSbhSetBit(MovieSbhGroup* group, uint8_t* header, int region, int bit)
    {
        uint32_t set = MovieSbhMask(bit);
        uint8_t* countByte = header + 4 + bit;
        uint8_t previous = *countByte;
        *countByte = (uint8_t)(previous + 1);
        if (bit < 0x20)
        {
            if (previous == 0)
            {
                group->bitmapLo = group->bitmapLo | set;
            }
            uint32_t* map = (uint32_t*)(header + 0x44 + region * 4);
            *map = *map | set;
        }
        else
        {
            if (previous == 0)
            {
                group->bitmapHi = group->bitmapHi | set;
            }
            uint32_t* map = (uint32_t*)(header + 0xC4 + region * 4);
            *map = *map | set;
        }
    }
} // namespace

// FUN_06ad4091. Allocate the group table (16 groups) and set the threshold.
int MovieSbhInit(unsigned int threshold)
{
    g_MovieSbhGroups = static_cast<MovieSbhGroup*>(HeapAlloc(g_MovieCrtHeap, 0, 0x10 * sizeof(MovieSbhGroup)));
    if (g_MovieSbhGroups == nullptr)
    {
        return 0;
    }
    g_MovieSbhDecommit = nullptr;
    g_MovieSbhCount = 0;
    g_MovieSbhRover = g_MovieSbhGroups;
    g_MovieSbhThreshold = threshold;
    g_MovieSbhCapacity = 0x10;
    return 1;
}

// Helpers local to this file.
namespace
{
    // FUN_06ad4736. Grow the group vector and reserve a 1MB region.
    MovieSbhGroup* MovieSbhGrow()
    {
        if (g_MovieSbhCount == g_MovieSbhCapacity)
        {
            uint32_t bytes = (uint32_t)((g_MovieSbhCapacity * 5 + 0x50) * 4);
            void* grown = HeapReAlloc(g_MovieCrtHeap, 0, g_MovieSbhGroups, bytes);
            if (grown == nullptr)
            {
                return nullptr;
            }
            g_MovieSbhCapacity = g_MovieSbhCapacity + 0x10;
            g_MovieSbhGroups = (MovieSbhGroup*)grown;
        }
        MovieSbhGroup* group = g_MovieSbhGroups + g_MovieSbhCount;
        group->header = (uint8_t*)HeapAlloc(g_MovieCrtHeap, 8, 0x41C4);
        if (group->header == nullptr)
        {
            return nullptr;
        }
        group->region = (uint8_t*)VirtualAlloc(nullptr, 0x100000, 0x2000, 4);
        if (group->region == nullptr)
        {
            HeapFree(g_MovieCrtHeap, 0, group->header);
            return nullptr;
        }
        group->commitMap = 0xFFFFFFFF;
        group->bitmapLo = 0;
        group->bitmapHi = 0;
        g_MovieSbhCount = g_MovieSbhCount + 1;
        *(int32_t*)group->header = -1;
        return group;
    }

    // FUN_06ad47e7. Commit one 32KB page inside the reserved region.
    int MovieSbhCommit(MovieSbhGroup* group)
    {
        uint8_t* header = group->header;
        int region = 0;
        int map = (int)group->commitMap;
        for (; map >= 0; map = map << 1)
        {
            region = region + 1;
        }
        uint8_t* desc = header + region * 0x204 + 0x144;
        uint8_t* list = desc;
        int left = 0x3F;
        do
        {
            *(int32_t*)(list + 8) = (int32_t)list;
            *(int32_t*)(list + 4) = (int32_t)list;
            list = list + 8;
            left = left - 1;
        } while (left != 0);

        uint8_t* page = group->region + region * 0x8000;
        if (VirtualAlloc(page, 0x8000, 0x1000, 4) == nullptr)
        {
            return -1;
        }
        uint8_t* cursor = page + 0x10;
        uint8_t* limit = page + 0x7000;
        uint8_t* next = cursor;
        if (page <= limit)
        {
            do
            {
                *(int32_t*)(cursor - 8) |= -1;
                *(int32_t*)(cursor + 0xFEC) |= -1;
                *(int32_t*)(cursor - 4) = 0xFF0;
                *(int32_t*)cursor = (int32_t)(cursor + 0xFFC);
                *(int32_t*)(cursor + 4) = (int32_t)(cursor - 0x1004);
                *(int32_t*)(cursor + 0xFE8) = 0xFF0;
                next = cursor + 0xFF0;
                cursor = cursor + 0x1000;
                if (next > limit)
                {
                    break;
                }
            } while (next <= limit);
        }
        *(int32_t*)(desc + 0x1FC) = (int32_t)(page + 0x0C);
        *(int32_t*)(page + 0x14) = (int32_t)(desc + 0x1F8);
        *(int32_t*)(desc + 0x200) = (int32_t)(page + 0x700C);
        *(int32_t*)(page + 0x7010) = (int32_t)(desc + 0x1F8);
        *(uint32_t*)(header + 0x44 + region * 4) = 0;
        *(uint32_t*)(header + 0xC4 + region * 4) = 1;
        uint8_t count = *(header + 0x43);
        *(header + 0x43) = (uint8_t)(count + 1);
        if (count == 0)
        {
            group->bitmapHi = group->bitmapHi | 1;
        }
        group->commitMap = group->commitMap & ~MovieSbhMask(region);
        return region;
    }
} // namespace

// FUN_06ad442d. V6 small-block allocate.
void* MovieSbhAlloc(unsigned int size)
{
    MovieSbhGroup* end = g_MovieSbhGroups + g_MovieSbhCount;
    uint32_t rounded = (size + 0x17) & 0xFFFFFFF0;
    int index = (int)(rounded >> 4) - 1;
    uint32_t maskLo;
    uint32_t maskHi;
    if (index < 0x20)
    {
        maskLo = 0xFFFFFFFF >> (index & 0x1F);
        maskHi = 0xFFFFFFFF;
    }
    else
    {
        maskHi = 0xFFFFFFFF >> ((index - 0x20) & 0x1F);
        maskLo = 0;
    }

    MovieSbhGroup* group = g_MovieSbhRover;
    while (group < end && (group->bitmapHi & maskHi) == 0 && (group->bitmapLo & maskLo) == 0)
    {
        group = group + 1;
    }
    if (group == end)
    {
        MovieSbhGroup* rover = g_MovieSbhRover;
        group = g_MovieSbhGroups;
        while (group < rover && (group->bitmapHi & maskHi) == 0 && (group->bitmapLo & maskLo) == 0)
        {
            group = group + 1;
        }
        if (group == rover)
        {
            group = g_MovieSbhGroups;
            while (group < end && group->commitMap == 0)
            {
                group = group + 1;
            }
            if (group == end)
            {
                group = g_MovieSbhGroups;
                while (group < rover && group->commitMap == 0)
                {
                    group = group + 1;
                }
                if (group == rover)
                {
                    group = MovieSbhGrow();
                    if (group == nullptr)
                    {
                        return nullptr;
                    }
                }
            }
            int region = MovieSbhCommit(group);
            *(int32_t*)group->header = region;
            if (*(int32_t*)group->header == -1)
            {
                return nullptr;
            }
        }
    }

    uint8_t* header = group->header;
    int region = *(int32_t*)header;
    uint32_t* loMaps = (uint32_t*)(header + 0x44);
    uint32_t* hiMaps = (uint32_t*)(header + 0xC4);
    if (region == -1 || ((hiMaps[region] & maskHi) == 0 && (loMaps[region] & maskLo) == 0))
    {
        region = 0;
        if ((hiMaps[0] & maskHi) == 0 && (loMaps[0] & maskLo) == 0)
        {
            do
            {
                region = region + 1;
            } while ((hiMaps[region] & maskHi) == 0 && (loMaps[region] & maskLo) == 0);
        }
    }

    int32_t* desc = (int32_t*)(header + 0x144 + region * 0x204);
    int bit = 0;
    uint32_t bits = loMaps[region] & maskLo;
    if (bits == 0)
    {
        bits = hiMaps[region] & maskHi;
        bit = 0x20;
    }
    while ((int32_t)bits >= 0)
    {
        bits = bits << 1;
        bit = bit + 1;
    }

    int32_t* block = (int32_t*)desc[bit * 2 + 1];
    int remain = *block - (int)rounded;
    int newIndex = (remain >> 4) - 1;
    if (newIndex > 0x3F)
    {
        newIndex = 0x3F;
    }
    g_MovieSbhRover = group;
    if (newIndex != bit)
    {
        if (block[1] == block[2])
        {
            MovieSbhClearBit(group, header, region, bit);
        }
        *(int32_t*)(block[2] + 4) = block[1];
        *(int32_t*)(block[1] + 8) = block[2];
        if (remain != 0)
        {
            int32_t* head = desc + newIndex * 2;
            block[1] = head[1];
            block[2] = (int32_t)head;
            head[1] = (int32_t)block;
            *(int32_t*)(block[1] + 8) = (int32_t)block;
            if (block[1] == block[2])
            {
                MovieSbhSetBit(group, header, region, newIndex);
            }
        }
    }
    if (remain != 0)
    {
        *block = remain;
        *(int32_t*)((uint8_t*)block + remain - 4) = remain;
    }
    int32_t* user = (int32_t*)((uint8_t*)block + remain);
    *user = (int32_t)rounded + 1;
    *(int32_t*)((uint8_t*)user + rounded - 4) = (int32_t)rounded + 1;
    int32_t count = *desc;
    *desc = count + 1;
    if (count == 0 && group == g_MovieSbhDecommit && region == g_MovieSbhDecommitRegion)
    {
        g_MovieSbhDecommit = nullptr;
    }
    *(int32_t*)header = region;
    return user + 1;
}

// FUN_06ad40d9. Group whose 1MB region contains the pointer, or null.
MovieSbhGroup* MovieSbhFind(void* block)
{
    MovieSbhGroup* group = g_MovieSbhGroups;
    MovieSbhGroup* end = g_MovieSbhGroups + g_MovieSbhCount;
    while (group < end)
    {
        uint32_t delta = (uint32_t)((uint8_t*)block - group->region);
        if (delta < 0x100000)
        {
            return group;
        }
        group = group + 1;
    }
    return nullptr;
}

// FUN_06ad4104. Return a V6 block to its size class.
void MovieSbhFree(MovieSbhGroup* group, void* block)
{
    uint8_t* header = group->header;
    int32_t* front = (int32_t*)((uint8_t*)block - 4);
    int region = (int)(((uint8_t*)block - group->region) >> 15);
    int32_t* desc = (int32_t*)(header + region * 0x204 + 0x144);
    uint32_t headerWord = (uint32_t)*front;
    uint32_t size = headerWord - 1;
    if ((size & 1) != 0)
    {
        return;
    }
    uint32_t nextWord = *(uint32_t*)((uint8_t*)front + size);
    uint32_t prevWord = *(uint32_t*)((uint8_t*)block - 8);
    int32_t* chunk = front;
    int nextIndex = 0;
    if ((nextWord & 1) == 0)
    {
        int classIndex = ((int)nextWord >> 4) - 1;
        if (classIndex > 0x3F)
        {
            classIndex = 0x3F;
        }
        int32_t* nextBlock = (int32_t*)((uint8_t*)front + size);
        if (nextBlock[1] == nextBlock[2])
        {
            MovieSbhClearBit(group, header, region, classIndex);
        }
        size = size + nextWord;
        *(int32_t*)(nextBlock[2] + 4) = nextBlock[1];
        *(int32_t*)(nextBlock[1] + 8) = nextBlock[2];
        nextIndex = ((int)size >> 4) - 1;
    }
    else
    {
        nextIndex = ((int)size >> 4) - 1;
    }
    if (nextIndex > 0x3F)
    {
        nextIndex = 0x3F;
    }
    int prevIndex = nextIndex;
    if ((prevWord & 1) == 0)
    {
        chunk = (int32_t*)((uint8_t*)front - prevWord);
        prevIndex = ((int)prevWord >> 4) - 1;
        if (prevIndex > 0x3F)
        {
            prevIndex = 0x3F;
        }
        size = size + prevWord;
        nextIndex = ((int)size >> 4) - 1;
        if (nextIndex > 0x3F)
        {
            nextIndex = 0x3F;
        }
        if (prevIndex != nextIndex)
        {
            if (chunk[1] == chunk[2])
            {
                MovieSbhClearBit(group, header, region, prevIndex);
            }
            *(int32_t*)(chunk[2] + 4) = chunk[1];
            *(int32_t*)(chunk[1] + 8) = chunk[2];
        }
    }
    if (((prevWord & 1) != 0) || (prevIndex != nextIndex))
    {
        int32_t* head = desc + nextIndex * 2;
        chunk[1] = head[1];
        chunk[2] = (int32_t)head;
        head[1] = (int32_t)chunk;
        *(int32_t*)(chunk[1] + 8) = (int32_t)chunk;
        if (chunk[1] == chunk[2])
        {
            MovieSbhSetBit(group, header, region, nextIndex);
        }
    }
    *chunk = (int32_t)size;
    *(int32_t*)((uint8_t*)chunk + size - 4) = (int32_t)size;
    *desc = *desc - 1;
    if (*desc != 0)
        return;

    if (g_MovieSbhDecommit != nullptr)
    {
        VirtualFree(g_MovieSbhDecommit->region + g_MovieSbhDecommitRegion * 0x8000, 0x8000, 0x4000);
        g_MovieSbhDecommit->commitMap = g_MovieSbhDecommit->commitMap | MovieSbhMask(g_MovieSbhDecommitRegion);
        *(uint32_t*)(g_MovieSbhDecommit->header + 0xC4 + g_MovieSbhDecommitRegion * 4) = 0;
        uint8_t hiCount = *(g_MovieSbhDecommit->header + 0x43);
        *(g_MovieSbhDecommit->header + 0x43) = (uint8_t)(hiCount - 1);
        if (*(g_MovieSbhDecommit->header + 0x43) == 0)
        {
            g_MovieSbhDecommit->bitmapHi = g_MovieSbhDecommit->bitmapHi & 0xFFFFFFFE;
        }
        if (g_MovieSbhDecommit->commitMap == 0xFFFFFFFF)
        {
            VirtualFree(g_MovieSbhDecommit->region, 0, 0x8000);
            HeapFree(g_MovieCrtHeap, 0, g_MovieSbhDecommit->header);
            MovieSbhGroup* next = g_MovieSbhDecommit + 1;
            int tailBytes = (int)((g_MovieSbhGroups + g_MovieSbhCount) - next) * (int)sizeof(MovieSbhGroup);
            if (tailBytes > 0)
            {
                memmove(g_MovieSbhDecommit, next, (size_t)tailBytes);
            }
            g_MovieSbhCount = g_MovieSbhCount - 1;
            if (g_MovieSbhDecommit < group)
            {
                group = group - 1;
            }
            g_MovieSbhRover = g_MovieSbhGroups;
        }
    }
    g_MovieSbhDecommit = group;
    g_MovieSbhDecommitRegion = region;
}

// FUN_06ad48e2. Grow or shrink a V6 block in place. 0 means the block was not resized.
int MovieSbhResize(MovieSbhGroup* group, void* block, unsigned int size)
{
    uint8_t* header = group->header;
    unsigned int rounded = (size + 0x17) & 0xFFFFFFF0;
    int region = (int)(((uint8_t*)block - group->region) >> 15);
    int32_t* desc = (int32_t*)(header + region * 0x204 + 0x144);
    int32_t* front = (int32_t*)((uint8_t*)block - 4);
    uint32_t have = (uint32_t)*front - 1;
    uint32_t nextWord = *(uint32_t*)((uint8_t*)front + have);
    int32_t* nextBlock = (int32_t*)((uint8_t*)front + have);
    if ((int)have < (int)rounded)
    {
        if ((nextWord & 1) != 0 || (int)(nextWord + have) < (int)rounded)
        {
            return 0;
        }
        int classIndex = ((int)nextWord >> 4) - 1;
        if (classIndex > 0x3F)
        {
            classIndex = 0x3F;
        }
        if (nextBlock[1] == nextBlock[2])
        {
            MovieSbhClearBit(group, header, region, classIndex);
        }
        *(int32_t*)(nextBlock[2] + 4) = nextBlock[1];
        *(int32_t*)(nextBlock[1] + 8) = nextBlock[2];
        int remain = (int)(nextWord + have - rounded);
        if (remain > 0)
        {
            int newIndex = (remain >> 4) - 1;
            int32_t* piece = (int32_t*)((uint8_t*)block - 4 + rounded);
            if (newIndex > 0x3F)
            {
                newIndex = 0x3F;
            }
            int32_t* head = desc + newIndex * 2;
            piece[1] = head[1];
            piece[2] = (int32_t)head;
            head[1] = (int32_t)piece;
            *(int32_t*)(piece[1] + 8) = (int32_t)piece;
            if (piece[1] == piece[2])
            {
                MovieSbhSetBit(group, header, region, newIndex);
            }
            *piece = remain;
            *(int32_t*)((uint8_t*)piece + remain - 4) = remain;
        }
        *(uint32_t*)((uint8_t*)block - 4) = rounded + 1;
        *(uint32_t*)((uint8_t*)block + rounded - 8) = rounded + 1;
    }
    else if ((int)rounded < (int)have)
    {
        int remain = (int)have - (int)rounded;
        *(uint32_t*)((uint8_t*)block - 4) = rounded + 1;
        int32_t* piece = (int32_t*)((uint8_t*)block - 4 + rounded);
        int newIndex = (remain >> 4) - 1;
        *(uint32_t*)((uint8_t*)piece - 4) = rounded + 1;
        if (newIndex > 0x3F)
        {
            newIndex = 0x3F;
        }
        if ((nextWord & 1) == 0)
        {
            int nextIndex = ((int)nextWord >> 4) - 1;
            if (nextIndex > 0x3F)
            {
                nextIndex = 0x3F;
            }
            if (nextBlock[1] == nextBlock[2])
            {
                MovieSbhClearBit(group, header, region, nextIndex);
            }
            *(int32_t*)(nextBlock[2] + 4) = nextBlock[1];
            *(int32_t*)(nextBlock[1] + 8) = nextBlock[2];
            remain = remain + (int)nextWord;
            newIndex = (remain >> 4) - 1;
            if (newIndex > 0x3F)
            {
                newIndex = 0x3F;
            }
        }
        int32_t* head = desc + newIndex * 2;
        piece[1] = head[1];
        piece[2] = (int32_t)head;
        head[1] = (int32_t)piece;
        *(int32_t*)(piece[1] + 8) = (int32_t)piece;
        if (piece[1] == piece[2])
        {
            MovieSbhSetBit(group, header, region, newIndex);
        }
        *piece = remain;
        *(int32_t*)((uint8_t*)piece + remain - 4) = remain;
    }
    return 1;
}
