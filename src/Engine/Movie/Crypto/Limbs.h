// The small limb and byte helpers of the movie.dll crypto library, one copy each: copy, zero,
// count and compare limbs, the window-slot alignment, byte copy and zero, rotate, and the
// subtract-with-borrow step. Limbs are 32-bit words, least significant first.
//
// Retail: movie.dll, inlined at every use (no function of their own).

#pragma once

// Copies count limbs from source to dest.
inline void CopyLimbs(unsigned int* dest, const unsigned int* source, unsigned int count)
{
    unsigned int index;
    for (index = 0; index < count; index = index + 1)
    {
        dest[index] = source[index];
    }
}

inline void ZeroLimbs(unsigned int* dest, unsigned int count)
{
    unsigned int index;
    for (index = 0; index < count; index = index + 1)
    {
        dest[index] = 0;
    }
}

// The number of limbs up to the highest one that is not 0, walking from the high limb; 0 when
// every limb is 0.
inline unsigned int SignificantLimbs(const unsigned int* limbs, unsigned int count)
{
    while (count != 0)
    {
        if (limbs[count - 1] != 0)
        {
            return count;
        }
        count = count - 1;
    }
    return 0;
}

// High limb first. -1 when Left < Right, 0 when equal, 1 when Left > Right.
// SBB EAX,EAX / OR EAX,1 after the first differing limb.
inline int CompareLimbsDescending(const unsigned int* left, const unsigned int* right, unsigned int count)
{
    unsigned int index = count;
    while (index != 0)
    {
        unsigned int leftLimb = left[index - 1];
        unsigned int rightLimb = right[index - 1];
        index = index - 1;
        if (leftLimb != rightLimb)
        {
            unsigned int borrow = (unsigned int)(leftLimb < rightLimb);
            return (int)((0 - borrow) | 1u);
        }
    }
    return 0;
}

// SAR / NOT / AND 1: Slot, plus one dword when the distance from Slot to Reference is an even
// number of dwords.
inline unsigned int* AlignOddSlot(unsigned int* slot, unsigned char* reference)
{
    int delta = (int)(reference - (unsigned char*)slot);
    int bit = (~(delta >> 2)) & 1;
    return slot + bit;
}

// Forward copy, dwords then bytes (REP MOVSD then REP MOVSB). x86 stores the dwords at whatever
// alignment the pointer has. Source and Dest do not overlap at any caller.
inline void CopyBytes(unsigned char* dest, const unsigned char* source, unsigned int count)
{
    unsigned int words = count >> 2;
    unsigned int tail = count & 3;
    unsigned int index;
    for (index = 0; index < words; index = index + 1)
    {
        reinterpret_cast<unsigned int*>(dest)[index] = reinterpret_cast<const unsigned int*>(source)[index];
    }
    dest = dest + (words * 4);
    source = source + (words * 4);
    for (index = 0; index < tail; index = index + 1)
    {
        dest[index] = source[index];
    }
}

// REP STOSD of 0, then REP STOSB.
inline void ZeroBytes(void* dest, unsigned int byteCount)
{
    unsigned int words = byteCount >> 2;
    unsigned int tail = byteCount & 3;
    unsigned int* dwords = (unsigned int*)dest;
    unsigned char* bytes;
    unsigned int index;
    for (index = 0; index < words; index = index + 1)
    {
        dwords[index] = 0;
    }
    bytes = (unsigned char*)dest + (words * 4);
    for (index = 0; index < tail; index = index + 1)
    {
        bytes[index] = 0;
    }
}

inline unsigned int RotateLeft(unsigned int value, unsigned int bits)
{
    return (value << bits) | (value >> (32 - bits));
}

// Left - Right - Borrow into *Difference; the borrow out (0 or 1).
inline unsigned int SubBorrow(unsigned int left, unsigned int right, unsigned int borrow, unsigned int* difference)
{
    unsigned long long need = (unsigned long long)right + (unsigned long long)borrow;
    *difference = left - (unsigned int)need;
    return (left < need) ? 1u : 0u;
}
