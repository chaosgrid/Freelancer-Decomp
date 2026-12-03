// The modular and division arithmetic of the movie.dll crypto library: add, subtract, negate,
// shift and multiply modulo a number, reduction, limb division, and the block allocator.
//
// Also holds the allocation counter and the processor-specific initialization. Declared in
// Crypto.h.
//
// Retail: movie.dll, the modular arithmetic code.

#include "Crypto.h"
#include "MovieFieldHolder.h"


#include <windows.h>

// DAT_06ae0980. Allocation counter. Only 0x06ac4f80 and 0x06ac4fb0 touch it.
int g_MovieAllocCount = 0;

static void Movie_CopyLimbs(unsigned int* dest, unsigned int* source, unsigned int count)
{
    unsigned int index;
    for (index = 0; index < count; index = index + 1)
    {
        dest[index] = source[index];
    }
}

static void Movie_ZeroLimbs(unsigned int* dest, unsigned int count)
{
    unsigned int index;
    for (index = 0; index < count; index = index + 1)
    {
        dest[index] = 0;
    }
}

// Walk from the high limb. Returns 0 when every limb is 0.
static unsigned int Movie_SignificantCount(unsigned int* limbs, unsigned int count)
{
    unsigned int index = count;
    while (index != 0)
    {
        unsigned int limb = limbs[index - 1];
        index = index - 1;
        if (limb != 0)
        {
            return index + 1;
        }
    }
    return 0;
}

// High limb first. -1 when Left < Right, 0 when equal, 1 when Left > Right.
// SBB EAX,EAX / OR EAX,1 after the first differing limb.
static int Movie_CompareDescending(unsigned int* left, unsigned int* right, unsigned int count)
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
            int sign = (int)(0 - borrow);
            return sign | 1;
        }
    }
    return 0;
}

// SAR / NOT / AND 1, then the slot plus that bit (at 06ac419d and 06ac4272).
static unsigned int* Movie_AlignDword(unsigned int* slot, unsigned char* reference)
{
    int delta = (int)(reference - (unsigned char*)slot);
    int bit = (~(delta >> 2)) & 1;
    return slot + bit;
}

// Shared by 0x06ac4fd0 and the inlined copy at 0x06ac5206.
// Shift counts are masked to 5 bits, matching SHR/SHL by CL.
static unsigned int Movie_ReciprocalHigh(unsigned int carry, unsigned int top, unsigned int second, unsigned int* reciprocal)
{
    unsigned int shift = reciprocal[1] & 0x1f;
    unsigned int invShift = (0x1f - reciprocal[1]) & 0x1fu;
    unsigned int hi = ((top >> 1) >> invShift) | (carry << shift);
    unsigned int lo = ((second >> 1) >> invShift) | (top << shift);
    unsigned int inverse = reciprocal[0];
    unsigned long long product = (unsigned long long)inverse * (unsigned long long)hi;
    unsigned long long sum = product + (unsigned long long)lo + ((unsigned long long)hi << 32);
    if ((lo & 0x80000000) != 0)
    {
        sum = sum + (unsigned long long)(inverse >> 1);
    }
    return (unsigned int)(sum >> 32);
}

// 0x06ac4080
// Field_0x110 == 0 copies LimbCount limbs. Otherwise reduces modulo (mode 1).
// Returns the significant limb count, or 0 when the reduction fails.
unsigned int __stdcall Movie_CopyOrReduceField(unsigned int* source, unsigned int* dest, unsigned int* modulus)
{
    unsigned int limbCount = modulus[0x40];
    if (modulus[0x44] == 0)
    {
        Movie_CopyLimbs(dest, source, limbCount);
    }
    else if (ReduceLimbsModulo(source, limbCount, 1, dest, modulus, 0) == 0)
    {
        return 0;
    }
    return Movie_SignificantCount(dest, limbCount);
}

// 0x06ac40e0
// Sum = Left + Right. Subtracts Modulus unless the sum produced no carry and is below it.
// Status 0x19 when the subtract's borrow disagrees with the add's carry.
void __stdcall Movie_AddModulo(unsigned int* left, unsigned int* right, unsigned int* sum, unsigned int* modulus)
{
    unsigned int limbCount = modulus[0x40];
    long carry = Movie_AddLimbsCarry(left, right, (int)sum, (int)limbCount);
    if (carry == 0)
    {
        if (Movie_CompareDescending(sum, modulus, limbCount) < 0)
        {
            return;
        }
    }
    long borrow = SubtractLimbs(sum, modulus, (int)sum, (int)limbCount);
    if (carry - borrow != 0)
    {
        g_MovieGraphCode = 0x19;
    }
}

// 0x06ac4160
// Product of Left and Right (one expand when they alias), then modular reduction.
// Allocates a 0x231C scratch when Scratch is null and frees it on the way out.
void __stdcall Movie_MultiplyModulo(unsigned int* left, unsigned int* right, unsigned int* dest, unsigned int* modulus, unsigned int* scratch)
{
    unsigned int limbCount = modulus[0x40];
    unsigned int* dispatch = (unsigned int*)modulus[0x42];
    unsigned int* work = scratch;
    MovieModScratch* block;
    unsigned int* leftMark;
    unsigned int* product;
    unsigned int* aligned;
    if (work == 0)
    {
        work = (unsigned int*)Movie_AllocateBlock(sizeof(MovieModScratch));
        if (work == 0)
        {
            return;
        }
    }
    block = (MovieModScratch*)work;
    leftMark = block->leftMark;
    product = block->product;
    aligned = Movie_AlignDword(block->rightWindow, (unsigned char*)block);
    Movie_EvaluateWindow(left, limbCount, work, (unsigned char*)leftMark, dispatch);
    if (left == right)
    {
        Movie_MultiplyWindows(work, leftMark, work, leftMark, product, dispatch);
    }
    else
    {
        unsigned int* rightMark = block->rightMark;
        Movie_EvaluateWindow(right, limbCount, aligned, (unsigned char*)rightMark, dispatch);
        Movie_MultiplyWindows(work, leftMark, aligned, rightMark, product, dispatch);
    }
    ReduceLimbsModulo(product, limbCount + limbCount, modulus[0x44], dest, modulus, work);
    if (scratch == 0)
    {
        Movie_FreeBlock(work);
    }
}
// 0x06ac4250
// Expands Source, multiplies it by the (Factor, FactorTail) pair, then reduces.
void __stdcall Movie_MultiplyFactorModulo(unsigned int* source, unsigned int* factor, unsigned int* factorTail, unsigned int* dest, unsigned int* modulus, unsigned int* scratch)
{
    MovieModScratch* block = (MovieModScratch*)scratch;
    unsigned int* rightWindow = block->rightWindow;
    unsigned int* rightMark = block->rightMark;
    unsigned int* product = block->product;
    unsigned int* aligned = Movie_AlignDword(rightWindow, (unsigned char*)factor);
    unsigned int* dispatch = (unsigned int*)modulus[0x42];
    unsigned int limbCount = modulus[0x40];
    Movie_EvaluateWindow(source, limbCount, aligned, (unsigned char*)rightMark, dispatch);
    Movie_MultiplyWindows(aligned, rightMark, factor, factorTail, product, dispatch);
    ReduceLimbsModulo(product, limbCount << 1, modulus[0x44], dest, modulus, scratch);
}
// 0x06ac42e0
// Multiplies the four terms the caller already laid out, then reduces.
void __stdcall Movie_MultiplyTermsModulo(unsigned int* termA, unsigned int* termB, unsigned int* termC, unsigned int* termD, unsigned int* dest, unsigned int* modulus, unsigned int* scratch)
{
    unsigned int* product = ((MovieModScratch*)scratch)->product;
    unsigned int limbCount = modulus[0x40];
    Movie_MultiplyWindows(termA, termB, termC, termD, product, (unsigned int*)modulus[0x42]);
    ReduceLimbsModulo(product, limbCount << 1, modulus[0x44], dest, modulus, scratch);
}

// 0x06ac4340
// Dest = -Source modulo Modulus. A zero source stays zero; otherwise Dest = Modulus - Dest.
void __stdcall Movie_NegateModulo(unsigned int* source, unsigned int* dest, unsigned int* modulus)
{
    unsigned int limbCount = modulus[0x40];
    unsigned int accum = 0;
    unsigned int index;
    if (limbCount == 0)
    {
        return;
    }
    for (index = 0; index < limbCount; index = index + 1)
    {
        unsigned int limb = source[index];
        dest[index] = limb;
        accum = accum | limb;
    }
    if (accum != 0)
    {
        SubtractLimbs(modulus, dest, (int)dest, (int)limbCount);
    }
}

// 0x06ac4390
// Shifts Dest left (BitCount > 0) or right (BitCount < 0), reducing modulo Modulus.
// A right shift of an even modulus stores status 0x1c. A failed correction stores 0x1a or 0x1b.
void __stdcall Movie_ShiftModulo(unsigned int* source, int bitCount, unsigned int* dest, unsigned int* modulus)
{
    unsigned int limbCount = modulus[0x40];
    int remaining = bitCount;
    if (limbCount == 0)
    {
        return;
    }
    if (source != dest)
    {
        Movie_CopyLimbs(dest, source, limbCount);
    }
    if (remaining < 0 && (modulus[0] & 1) == 0)
    {
        g_MovieGraphCode = 0x1c;
        return;
    }
    while (remaining > 0)
    {
        int chunk = 0x20;
        unsigned int carry;
        unsigned int second = 0;
        unsigned int estimate;
        unsigned int product;
        unsigned int diff;
        if (remaining <= 0x20)
        {
            chunk = remaining;
        }
        carry = ShiftLimbs(dest, (unsigned int)chunk, dest, (int)limbCount);
        if (limbCount >= 2)
        {
            second = dest[limbCount - 2];
        }
        estimate = Movie_EstimateQuotient(carry, dest[limbCount - 1], second, modulus + 0x45);
        product = Movie_SubtractScaledLimbs((int)modulus, estimate, dest, (int)limbCount);
        diff = carry - product;
        if (diff == 0 && Movie_CompareDescending(dest, modulus, limbCount) < 0)
        {
            remaining = remaining - chunk;
            continue;
        }
        long borrow = SubtractLimbs(dest, modulus, (int)dest, (int)limbCount);
        if (diff - (unsigned int)borrow != 0)
        {
            g_MovieGraphCode = 0x1a;
            return;
        }
        remaining = remaining - chunk;
    }
    if (remaining >= 0)
    {
        return;
    }
    while (remaining < 0)
    {
        int amount = -remaining;
        int chunk = 0x20;
        unsigned int mask;
        unsigned int scaled;
        unsigned int mixed;
        unsigned int carry;
        unsigned int keep;
        if (amount <= 0x20)
        {
            chunk = amount;
        }
        keep = (unsigned int)(0x20 - chunk);
        mask = 0xffffffff >> keep;
        scaled = (0 - (modulus[0x47] * dest[0])) & mask;
        mixed = Movie_AddScaledLimbs((int)modulus, scaled, dest, (int)limbCount);
        carry = ShiftLimbs(dest, (unsigned int)(-chunk), dest, (int)limbCount);
        dest[limbCount - 1] = dest[limbCount - 1] | (mixed << keep);
        if (carry != 0)
        {
            g_MovieGraphCode = 0x1b;
            return;
        }
        remaining = remaining + chunk;
    }
}

// 0x06ac4550
// Dest = Left - Right. On borrow, adds Modulus back.
// Status 0x1d when that add's carry disagrees with the borrow.
void __stdcall Movie_SubtractModulo(unsigned int* left, unsigned int* right, unsigned int* dest, unsigned int* modulus)
{
    unsigned int limbCount = modulus[0x40];
    long borrow = SubtractLimbs(left, right, (int)dest, (int)limbCount);
    if (borrow != 0)
    {
        long carry = Movie_AddLimbsCarry(dest, modulus, (int)dest, (int)limbCount);
        if (borrow - carry != 0)
        {
            g_MovieGraphCode = 0x1d;
        }
    }
}

// 0x06ac4db0
// Splits Source at min(Count, Bound[0]) into Dest+0x1B4 and Dest+0x1C4.
// Status 0x38 when the tail is longer than Bound[0].
void __stdcall Movie_SplitLimbs(unsigned int* source, unsigned int count, unsigned int* dest, unsigned int* bound)
{
    unsigned int limit = bound[0];
    unsigned int head = limit;
    unsigned int tail;
    if (count <= limit)
    {
        head = count;
    }
    tail = count - head;
    if (tail > limit)
    {
        g_MovieGraphCode = 0x38;
        return;
    }
    Movie_EvaluateWindow(source, head, dest, (unsigned char*)(dest + 0x6d), bound);
    Movie_EvaluateWindow(source + head, tail, dest + 0x71, (unsigned char*)(dest + 0xde), bound);
}

// 0x06ac4e20
// Reduces Source[0..Count) into Dest. Field_0x110 == 0 copies and zero-pads.
// Otherwise the value is staged at Workspace+0x100 and reduced.
// Returns 0 after clearing Dest when the 0x261C workspace cannot be allocated.
long __stdcall Movie_ReduceModulo(unsigned int* source, unsigned int count, unsigned int* dest, unsigned int* modulus)
{
    unsigned int limbCount = modulus[0x40];
    unsigned int* workspace = (unsigned int*)Movie_AllocateBlock(0x261c);
    unsigned int* from;
    unsigned int length;
    if (workspace == 0)
    {
        Movie_ZeroLimbs(dest, limbCount);
        return 0;
    }
    if (CompareLimbs((int)source, count, (int)modulus, (int)limbCount) < 0)
    {
        from = source;
        length = Movie_SignificantCount(source, count);
    }
    else
    {
        length = (unsigned int)Movie_DivideLimbs(source, count, modulus, (int)limbCount, modulus + 0x45, 0, workspace);
        from = workspace;
    }
    if (modulus[0x44] == 0)
    {
        Movie_CopyLimbs(dest, from, length);
        Movie_ZeroLimbs(dest + length, limbCount - length);
    }
    else
    {
        unsigned int prefix = modulus[0x41];
        Movie_CopyLimbs(workspace + 0x40 + prefix, from, length);
        Movie_ZeroLimbs(workspace + 0x40, prefix);
        ReduceLimbsModulo(workspace + 0x40, prefix + length, 0, dest, modulus, workspace + 0xc0);
    }
    Movie_FreeBlock(workspace);
    return 1;
}

// 0x06ac4f40
// 386 (0x182) and 486 (0x1E6), and anything whose processor level is below 6, pass 4.
// Every other processor passes 0xC.
void __cdecl Movie_InitForProcessor()
{
    SYSTEM_INFO info;
    GetSystemInfo(&info);
    if (info.dwProcessorType != 0x182 && info.dwProcessorType != 0x1e6 && info.wProcessorLevel >= 6)
    {
        FillWindowTable(0xc);
    }
    else
    {
        FillWindowTable(4);
    }
}

// 0x06ac4f80
// LocalAlloc(LMEM_FIXED). Status 0x2b on failure. Otherwise increments DAT_06ae0980.
void* __stdcall Movie_AllocateBlock(unsigned int size)
{
    void* block = LocalAlloc(0, size);
    if (block == 0)
    {
        g_MovieGraphCode = 0x2b;
        return 0;
    }
    g_MovieAllocCount = g_MovieAllocCount + 1;
    return block;
}

// 0x06ac4fb0
void __stdcall Movie_FreeBlock(void* block)
{
    if (block != 0)
    {
        g_MovieAllocCount = g_MovieAllocCount - 1;
        LocalFree(block);
    }
}

// 0x06ac4fd0
unsigned int __stdcall Movie_EstimateQuotient(unsigned int carry, unsigned int top, unsigned int second, unsigned int* reciprocal)
{
    return Movie_ReciprocalHigh(carry, top, second, reciprocal);
}

// 0x06ac5050
// Quotient and remainder of a 64-bit dividend by a 32-bit divisor.
// Status 9 when High >= Divisor, which also covers a zero divisor.
void __stdcall Movie_DivideDoubleWord(unsigned int low, unsigned int high, unsigned int divisor, int* quotient, int* remainder)
{
    unsigned long long dividend;
    unsigned int quot;
    if (high >= divisor)
    {
        g_MovieGraphCode = 9;
        return;
    }
    dividend = ((unsigned long long)high << 32) | low;
    quot = (unsigned int)(dividend / divisor);
    *quotient = (int)quot;
    *remainder = (int)(low - quot * divisor);
}

// 0x06ac5090
// Divides Dividend by Divisor. Remainder lands in Remainder.
// Quotient digits are stored at Quotient when that address is nonzero, high digit first.
// Returns the remainder's significant length. Status 0xB, 0xC, or 0xA, and 0, on the error paths.
int __stdcall Movie_DivideLimbs(unsigned int* dividend, unsigned int dividendCount, unsigned int* divisor, int divisorCount, unsigned int* reciprocal, unsigned int quotient, unsigned int* remainder)
{
    if (divisorCount == 0)
    {
        g_MovieGraphCode = 0xb;
        return 0;
    }
    if (dividendCount < (unsigned int)divisorCount)
    {
        unsigned int length = Movie_SignificantCount(dividend, dividendCount);
        Movie_CopyLimbs(remainder, dividend, dividendCount);
        return (int)length;
    }
    if (divisor[divisorCount - 1] == 0)
    {
        g_MovieGraphCode = 0xc;
        return 0;
    }
    if (divisorCount == 1)
    {
        remainder[0] = Movie_DivideByLimb(dividend, divisor[0], reciprocal, quotient, (int)dividendCount);
    }
    else
    {
        unsigned int localReciprocal[2];
        unsigned int* inverse = reciprocal;
        int index = (int)(dividendCount - (unsigned int)divisorCount);
        if (inverse == 0)
        {
            StoreLeadingReciprocal((int)divisor, (unsigned int)divisorCount, localReciprocal);
            inverse = localReciprocal;
        }
        remainder[divisorCount - 1] = 0;
        Movie_CopyLimbs(remainder, dividend + index + 1, (unsigned int)(divisorCount - 1));
        if (index != -1)
        {
            unsigned int quotientAt = quotient + (unsigned int)index * 4;
            do
            {
                unsigned int savedHigh = remainder[divisorCount - 1];
                int cursor = divisorCount - 1;
                unsigned int digit = 0;
                int runEstimate = 1;
                if (cursor != 0)
                {
                    while (cursor != 0)
                    {
                        remainder[cursor] = remainder[cursor - 1];
                        cursor = cursor - 1;
                    }
                }
                remainder[0] = dividend[index];
                if (savedHigh == 0 && Movie_CompareDescending(remainder, divisor, (unsigned int)divisorCount) < 0)
                {
                    runEstimate = 0;
                }
                if (runEstimate != 0)
                {
                    unsigned int top = remainder[divisorCount - 1];
                    unsigned int second = remainder[divisorCount - 2];
                    unsigned int high = Movie_ReciprocalHigh(savedHigh, top, second, inverse);
                    unsigned int mul;
                    if (high == 0xffffffff)
                    {
                        digit = 0xffffffff;
                    }
                    else
                    {
                        digit = high + 1;
                    }
                    mul = Movie_SubtractScaledLimbs((int)divisor, digit, remainder, divisorCount);
                    if (mul > savedHigh)
                    {
                        digit = digit - 1;
                        long carry = Movie_AddLimbsCarry(remainder, divisor, (int)remainder, divisorCount);
                        mul = mul - (unsigned int)carry;
                    }
                    if (mul != savedHigh)
                    {
                        g_MovieGraphCode = 0xa;
                        return 0;
                    }
                }
                if (quotient != 0)
                {
                    *(unsigned int*)quotientAt = digit;
                }
                index = index - 1;
                quotientAt = quotientAt - 4;
            }
            while (index != -1);
        }
    }
    return (int)Movie_SignificantCount(remainder, (unsigned int)divisorCount);
}
