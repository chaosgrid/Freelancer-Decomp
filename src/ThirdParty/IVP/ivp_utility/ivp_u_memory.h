// Declaration of IVP_U_Memory: the bump / chunk arena that the IVP_Environment installs twice.
//
// Retail: Common.dll (Ipion physics), IVP_U_Memory.

#pragma once

#include <cstddef>
#include <cstdint>
#include <cstdlib>

// ============================================================================
// IVP_U_Memory: the bump/chunk arena installed twice into every
// IVP_Environment. The environment constructor splits the caller's
// Parms->MemoryBlock in half and hands one half to each arena through
// init_mem.
// ============================================================================
struct IVP_U_Memory
{
    // The caller-supplied (or first) chunk; set after init_mem and on the
    // reset path.
    void*    ChunkListStart;
    // Head of the chunk chain; each chunk's first dword is the link to the
    // previous head.
    void*    ChunkListHead;
    // Next free byte, 32-byte aligned; a chunk's payload starts at
    // (block + 0x23) & ~0x1F (32-byte header).
    char*    Cursor;
    // End of the current chunk's payload.
    char*    End;
    // 3 when constructed, 0 once init_mem ran. The friction and sim-unit
    // passes use it as a busy counter (incremented / decremented around a pass).
    uint16_t State;
    // Size - 0x20, a 16-bit field as in the original, so a block larger than
    // 0xFFFF + 0x20 truncates.
    uint16_t UsableSize;

    // The constructor is init_object. IVP_Environment's ctor
    // news two of these.
    IVP_U_Memory()
    {
        init_object();
    }

    // First usable byte of a chunk: past the 32-byte header, rounded up to 32
    // bytes.
    static char* ChunkPayload(void* Chunk)
    {
        return reinterpret_cast<char*>(((uintptr_t)Chunk + 0x23) & ~(uintptr_t)0x1F);
    }

    // ~IVP_Environment deletes both arenas through it.
    ~IVP_U_Memory()
    {
        free_mem();
    }

    void init_object()
    {
        ChunkListStart = nullptr;
        ChunkListHead  = nullptr;
        Cursor         = nullptr;
        End            = nullptr;
        State          = 3;
        UsableSize     = 0;
    }

    // Installs a caller-supplied block as the arena's current chunk; a null
    // block allocates the first heap chunk instead (GetMemNewBlock with size 0).
    void init_mem(char* Block, int32_t Size)
    {
        State = 0; // on both paths, before the branch

        if (Block == nullptr)
        {
            UsableSize = 0;
            GetMemNewBlock(0);
            ChunkListStart = ChunkListHead;
            return;
        }

        UsableSize = (uint16_t)(Size - 0x20);

        // The block's first dword becomes the link, then the block is the head.
        *reinterpret_cast<void**>(Block) = ChunkListHead;
        ChunkListHead = Block;

        Cursor = ChunkPayload(Block);
        End = Cursor + UsableSize;
        ChunkListStart = ChunkListHead;
    }

    // Frees every chunk above the original one, then rewinds the
    // cursor to the start of that chunk ("release everything allocated since
    // init_mem").
    void reset_chunks()
    {
        void* Node = ChunkListHead;
        while (Node != nullptr)
        {
            if (Node == ChunkListStart)
                break; // the original chunk is never freed
            void* Next = *static_cast<void**>(Node);
            free(Node);
            Node = Next;
        }

        char* FreeStart = ChunkPayload(ChunkListStart);
        Cursor = FreeStart;
        // UsableSize 0 means no caller block was installed: the 0x7fe0 default
        // chunk payload applies.
        End = FreeStart + (UsableSize != 0 ? UsableSize : 0x7fe0);
        ChunkListHead = ChunkListStart;
    }

    // The next link is read first; with UsableSize != 0 the walk stops at ChunkListStart
    // (the caller's block) without freeing it; every other chunk is freed.
    // Then the four pointers are zeroed.
    void free_mem()
    {
        void* Node = ChunkListHead;
        while (Node != nullptr)
        {
            void* const Next = *static_cast<void**>(Node);
            if (UsableSize != 0 && Node == ChunkListStart)
            {
                break;
            }
            free(Node);
            Node = Next;
        }
        Cursor = nullptr;
        End = nullptr;
        ChunkListHead = nullptr;
        ChunkListStart = nullptr;
    }

    // GetMem's slow path. Mallocs a chunk of
    // max(0x7fd8, round32(Size)) payload bytes plus 0x28, links it in front of
    // the chain and hands out its first aligned byte. ChunkListStart is not
    // touched.
    void* GetMemNewBlock(int Size)
    {
        unsigned int Rounded = ((unsigned int)Size + 0x1f) & 0xffffffe0u;
        unsigned int Payload = 0x7fd8;
        if (Rounded > Payload)                                                       // unsigned
            Payload = Rounded;
        char* Block = static_cast<char*>(malloc(Payload + 0x28));
        *reinterpret_cast<void**>(Block) = ChunkListHead;
        ChunkListHead = Block;
        char* Start = ChunkPayload(Block);
        Cursor = Start + Rounded;
        End = Start + Payload;
        return Start;
    }

    // Bump allocation. The new cursor (Cursor + Size + 0x1f) & ~0x1f is
    // committed when below End (unsigned), else GetMemNewBlock.
    void* GetMem(int Size)
    {
        char* Old = Cursor;
        char* New = reinterpret_cast<char*>(((uintptr_t)Old + (unsigned int)Size + 0x1f) & ~(uintptr_t)0x1F);
        if ((uintptr_t)New < (uintptr_t)End)
        {
            Cursor = New;
            return Old;
        }
        return GetMemNewBlock(Size);
    }
};
