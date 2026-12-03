// Modular reduction of long integers and signed sliding-window exponentiation for the movie.dll
// crypto library.
//
// Built on the limb helpers of MovieField*.cpp and the windowed multiply of Karatsuba.cpp.
// Declared in Crypto.h.
//
// Retail: movie.dll, the reduction and exponentiation code.

#include "Crypto.h"
#include "MovieFieldHolder.h"


// High limb first. -1 when Left < Right, 0 when equal, 1 when Left > Right.
// SBB EAX,EAX / OR EAX,1 after the first differing limb. 06ac45fb and 06ac481d.
static int CompareDescending(unsigned int* left, unsigned int* right, unsigned int count)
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

static void CopyDwords(unsigned int* dest, unsigned int* source, unsigned int count)
{
    unsigned int index;
    for (index = 0; index < count; index = index + 1)
    {
        dest[index] = source[index];
    }
}

static void ZeroDwords(unsigned int* dest, unsigned int count)
{
    unsigned int index;
    for (index = 0; index < count; index = index + 1)
    {
        dest[index] = 0;
    }
}

// Walk from the high limb. 06ac4a34.
static unsigned int SignificantLimbs(unsigned int* limbs, unsigned int count)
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

// SAR / NOT / AND 1 (at 06ac46ff). Reference is the right operand plus 0x1C4.
static unsigned int* AlignOddSlot(unsigned int* slot, unsigned char* reference)
{
    int delta = (int)(reference - (unsigned char*)slot);
    int bit = (~(delta >> 2)) & 1;
    return slot + bit;
}

// 0x06ac45a0. Modular reduction of a long integer. RET 0x18.
// Mode 0 shifts, then three product stages off +0x4A8, +0x830 and +0x120.
// Any other mode uses the factors at +0xA74 and then +0x120.
// Count above LimbCount+2*Dispatch[0], or equal and not strictly below the modulus, stores 0x1F and returns 0.
// A nonzero carry/borrow accumulator stores 0x20. Returns 1 only when that accumulator is 0.
long __stdcall ReduceLimbsModulo(unsigned int* source, unsigned int count, unsigned int mode, unsigned int* dest, unsigned int* modulus, void* scratch)
{
    unsigned char* context = (unsigned char*)modulus;
    unsigned int* dispatch = (unsigned int*)modulus[0x43];
    unsigned int limbCount = modulus[0x40];
    unsigned int second = dispatch[0];
    unsigned int shift = modulus[0x46];
    unsigned int limit = limbCount + (second * 2);
    unsigned int span = second + limbCount;
    MovieModScratch* work;
    unsigned int* input;
    unsigned int* tempA;
    unsigned int* tempB;
    unsigned int* shifted;
    unsigned int* product;
    unsigned int* productHigh;
    unsigned int* pairBase;
    unsigned int* pairTail;
    unsigned int* active;
    unsigned int* aligned;
    unsigned int accumulator;

    if (count > limit)
    {
        g_MovieGraphCode = 0x1f;
        return 0;
    }
    if (count == limit)
    {
        if (CompareDescending(source + (second * 2), modulus, limbCount) >= 0)
        {
            g_MovieGraphCode = 0x1f;
            return 0;
        }
    }

    work = (MovieModScratch*)scratch;
    if (work == 0)
    {
        work = (MovieModScratch*)Movie_AllocateBlock(sizeof(MovieModScratch));
        if (work == 0)
        {
            ZeroDwords(dest, limbCount);
            return 0;
        }
    }

    input = work->product;
    tempA = work->tempA;
    tempB = work->tempB;
    shifted = work->shifted;
    product = work->reduceProduct;
    productHigh = work->reduceProductHigh;
    pairBase = work->pairBase;
    pairTail = work->pairTail;
    CopyDwords(input, source, count);
    ZeroDwords(input + count, limit - count);

    if (mode == 0)
    {
        unsigned int difference;
        long borrow;
        if (shift == 0)
        {
            accumulator = 0;
            active = input;
        }
        else
        {
            accumulator = ShiftLimbs(input, shift, shifted, (int)limit);
            active = shifted;
        }

        aligned = AlignOddSlot(pairBase, context + 0x4a8 + 0x1c4);
        Movie_EvaluateWindow(active + span, second, aligned, (unsigned char*)pairTail, dispatch);
        Movie_MultiplyWindows((unsigned int*)aligned, (unsigned int*)pairTail, (unsigned int*)(context + 0x4a8), (unsigned int*)(context + 0x65c), product, (unsigned int*)dispatch);
        Movie_MultiplyWindows((unsigned int*)aligned, (unsigned int*)pairTail, (unsigned int*)(context + 0x66c), (unsigned int*)(context + 0x820), productHigh, (unsigned int*)dispatch);
        CopyDwords(tempA, product, second);
        AddLimbs(productHigh, (int)(second * 2), product + second, (int)second, (int)(tempA + second));
        (input + span)[-1] = (input + span)[-1] & (0xffffffff >> (shift & 0x1f));
        borrow = SubtractLimbs(input, tempA, (int)input, (int)span);
        if (borrow != 0)
        {
            long added = Movie_AddLimbsCarry(input + second, modulus, (int)(input + second), (int)limbCount);
            difference = (unsigned int)borrow - (unsigned int)added;
        }
        else
        {
            difference = 0;
            if (CompareDescending(input + second, modulus, limbCount) >= 0)
            {
                difference = (unsigned int)SubtractLimbs(input + second, modulus, (int)(input + second), (int)limbCount);
            }
        }
        accumulator = accumulator | difference;
        if (shift != 0)
        {
            accumulator = accumulator | ShiftLimbs(input, shift, shifted, (int)span);
        }

        aligned = AlignOddSlot(pairBase, context + 0x830 + 0x1c4);
        Movie_EvaluateWindow(active + limbCount, second, aligned, (unsigned char*)pairTail, dispatch);
        Movie_MultiplyWindows((unsigned int*)aligned, (unsigned int*)pairTail, (unsigned int*)(context + 0x830), (unsigned int*)(context + 0x9e4), product, (unsigned int*)dispatch);
        CopyDwords(tempA, product, second * 2);
        difference = (unsigned int)Movie_AddLimbsCarry(tempA, active + limbCount - second, (int)tempA, (int)(second * 2));
        if (((active + limbCount)[-1] & 0x80000000) != 0)
        {
            difference = difference + (unsigned int)AddLimbs(tempA, (int)(second * 2), (unsigned int*)(context + 0x9f4), (int)second, (int)tempA);
        }
        accumulator = accumulator | difference;

        aligned = AlignOddSlot(pairBase, context + 0x120 + 0x1c4);
        Movie_EvaluateWindow(tempA + second, second, aligned, (unsigned char*)pairTail, dispatch);
        Movie_MultiplyWindows((unsigned int*)aligned, (unsigned int*)pairTail, (unsigned int*)(context + 0x120), (unsigned int*)(context + 0x2d4), product, (unsigned int*)dispatch);
        Movie_MultiplyWindows((unsigned int*)aligned, (unsigned int*)pairTail, (unsigned int*)(context + 0x2e4), (unsigned int*)(context + 0x498), productHigh, (unsigned int*)dispatch);
        CopyDwords(tempB, product, second);
        AddLimbs(productHigh, (int)(second * 2), product + second, (int)second, (int)(tempB + second));
        accumulator = accumulator | (unsigned int)SubtractLimbs(input, tempB, (int)input, (int)span);
        if (CompareLimbs((int)input, SignificantLimbs(input, span), (int)modulus, (int)limbCount) < 0)
        {
            CopyDwords(dest, input, limbCount);
        }
        else
        {
            borrow = SubtractLimbs(input, modulus, (int)dest, (int)limbCount);
            accumulator = accumulator | (input[limbCount] - (unsigned int)borrow);
        }
    }
    else
    {
        unsigned int* mid;
        long firstBorrow;
        long secondBorrow;
        aligned = AlignOddSlot(pairBase, context + 0xa74 + 0x1c4);
        Movie_EvaluateWindow(input, second, aligned, (unsigned char*)pairTail, dispatch);
        Movie_MultiplyWindows((unsigned int*)aligned, (unsigned int*)pairTail, (unsigned int*)(context + 0xa74), (unsigned int*)(context + 0xc28), product, (unsigned int*)dispatch);
        Movie_MultiplyWindows((unsigned int*)aligned, (unsigned int*)pairTail, (unsigned int*)(context + 0xc38), (unsigned int*)(context + 0xdec), productHigh, (unsigned int*)dispatch);
        CopyDwords(tempA, product, second);
        AddLimbs(productHigh, (int)(second * 2), product + second, (int)second, (int)(tempA + second));
        mid = input + second;
        firstBorrow = SubtractLimbs(mid, tempA, (int)mid, (int)span);
        if (second <= 0x18)
        {
            Movie_MultiplyLowLimbs(mid, (unsigned int*)(context + 0xdfc), tempB, second);
        }
        else
        {
            Movie_EvaluateWindow(mid, second, pairBase, (unsigned char*)pairTail, dispatch);
            Movie_MultiplyWindows((unsigned int*)pairBase, (unsigned int*)pairTail, (unsigned int*)(context + 0xe7c), (unsigned int*)(context + 0x1030), product, (unsigned int*)dispatch);
            CopyDwords(tempB, product, second * 2);
        }
        aligned = AlignOddSlot(pairBase, context + 0x120 + 0x1c4);
        Movie_EvaluateWindow(tempB, second, aligned, (unsigned char*)pairTail, dispatch);
        if (mid == 0)
        {
            Movie_MultiplyWindows((unsigned int*)aligned, (unsigned int*)pairTail, (unsigned int*)(context + 0x120), (unsigned int*)(context + 0x2d4), product, (unsigned int*)dispatch);
        }
        else
        {
            Movie_MultiplyWindowCross((unsigned int*)aligned, (unsigned char*)pairTail, (unsigned int*)(context + 0x120), (unsigned char*)(context + 0x2d4), mid, product, dispatch);
        }
        Movie_MultiplyWindows((unsigned int*)aligned, (unsigned int*)pairTail, (unsigned int*)(context + 0x2e4), (unsigned int*)(context + 0x498), productHigh, (unsigned int*)dispatch);
        CopyDwords(tempA, product, second);
        AddLimbs(productHigh, (int)(second * 2), product + second, (int)second, (int)(tempA + second));
        secondBorrow = SubtractLimbs(input + (second * 2), tempA + second, (int)dest, (int)limbCount);
        accumulator = (unsigned int)firstBorrow + (unsigned int)secondBorrow;
        if (accumulator != 0)
        {
            accumulator = accumulator - (unsigned int)Movie_AddLimbsCarry(dest, modulus, (int)dest, (int)limbCount);
            if (accumulator != 0)
            {
                accumulator = accumulator - (unsigned int)Movie_AddLimbsCarry(dest, modulus, (int)dest, (int)limbCount);
            }
        }
    }

    if (accumulator != 0)
    {
        g_MovieGraphCode = 0x20;
    }
    if (scratch == 0)
    {
        Movie_FreeBlock(work);
    }
    if (accumulator != 0)
    {
        return 0;
    }
    return 1;
}

struct WindowPair
{
    int first;
    int second;
};

// Slot records are 0x204 bytes. Data sits at +0x140, the use-count at +0x200 inside the record.
static unsigned int* WindowSlot(unsigned char* frame, int index)
{
    return (unsigned int*)(frame + 0x140 + (index * 0x204));
}

static unsigned int* WindowFlag(unsigned char* frame, int index)
{
    return (unsigned int*)(frame + 0x340 + (index * 0x204));
}

// 0x06ac5610. Signed sliding-window exponentiation. RET 0x1C, seven arguments.
// Window is accepted only for 3..7. The 0x11578 frame is the chkstk block.
// State at +0x2C is the object FUN_06ac6a90, FUN_06ac7680, FUN_06ac61a0 and FUN_06ac69a0 index:
// +0 success, +4 kind-is-2-or-3, +8 refill counter, +0xC window half, +0x10 field holder.
// +0x11184 is the depth counter at state+0x11158.
long __stdcall ExponentiateSlidingWindow(void* base, int window, int span, void* exponent, int exponentCount, void* dest, void* fieldHolder)
{
    unsigned char frame[0x11578];
    unsigned int* state = (unsigned int*)(frame + 0x2c);
    unsigned int* fieldObject = *(unsigned int**)fieldHolder;
    unsigned int* exponentLimbs = (unsigned int*)exponent;
    int* field = (int*)fieldHolder;
    unsigned int half = 1u << ((window - 1) & 0x1f);
    unsigned int limbCount = fieldObject[0];
    unsigned int kindFlag = 0;
    unsigned int bitLength = (unsigned int)LimbBitLength((int)exponent, exponentCount);
    unsigned int* bufD = (unsigned int*)(frame + 0xd584);
    unsigned int* bufDA = (unsigned int*)(frame + 0xda84);
    unsigned int* bufDf = (unsigned int*)(frame + 0xdf84);
    WindowPair* pairs = (WindowPair*)(frame + 0x40);
    int pairCount = 0;
    int windowBase;
    int accum;
    unsigned int bitIndex;
    unsigned char* cursor;
    unsigned int index;

    *(unsigned int*)(frame + 0x11184) = 0;
    if (fieldObject[2] == 2 || fieldObject[2] == 3)
    {
        kindFlag = 1;
    }
    state[1] = kindFlag;
    state[2] = 0;
    state[3] = half;
    *(void**)(state + 4) = fieldHolder;
    state[0] = 1;
    if ((unsigned int)window < 3 || (unsigned int)window > 7)
    {
        state[0] = 0;
    }

    if ((int)half >= 0)
    {
        unsigned int filled = half + 1;
        index = 0;
        while (filled != 0)
        {
            if (state[0] != 0 && StoreFieldUnit(WindowSlot(frame, (int)index), field) != 0)
            {
                state[0] = 1;
            }
            else
            {
                state[0] = 0;
            }
            *WindowFlag(frame, (int)index) = 0;
            index = index + 1;
            filled = filled - 1;
        }
    }

    if ((window - 3) != 0 && state[0] != 0)
    {
        int shift = window - 3;
        int step = 0;
        int limit = window - 3;
        while (state[0] != 0 && step != limit)
        {
            unsigned int power = 1u << shift;
            unsigned int spanCount = power - (unsigned int)(step & 1);
            if ((int)spanCount >= 1)
            {
                int pairIndex = pairCount;
                unsigned int triple = power * 3;
                unsigned int k = 1;
                pairCount = pairCount + (int)spanCount;
                while (k <= spanCount)
                {
                    pairs[pairIndex].first = (int)triple;
                    pairs[pairIndex].second = (int)k;
                    *WindowFlag(frame, (int)triple) = *WindowFlag(frame, (int)triple) + 1;
                    *WindowFlag(frame, (int)k) = *WindowFlag(frame, (int)k) + 1;
                    pairIndex = pairIndex + 1;
                    k = k + 1;
                }
            }
            step = step + 1;
            shift = shift - 1;
        }
    }

    windowBase = -window;
    accum = 0;
    bitIndex = 0;
    cursor = (unsigned char*)base;
    while ((bitIndex < bitLength || accum != 0) && state[0] != 0)
    {
        unsigned int threshold;
        unsigned int squareAt;
        if (bitIndex < bitLength)
        {
            unsigned int word = exponentLimbs[bitIndex >> 5];
            unsigned int bit = (word >> (bitIndex & 0x1f)) & 1;
            unsigned int place = (bitIndex - (unsigned int)windowBase) & 0x1f;
            accum = accum + (int)(bit << place);
        }
        threshold = (unsigned int)window + (unsigned int)windowBase;
        if (bitIndex >= threshold)
        {
            unsigned int mask = (half << 2) - 1;
            int digit = (int)(((unsigned int)accum + half) & mask) - (int)half;
            unsigned int bound;
            if (digit > (int)half)
            {
                digit = digit - (int)(half << 1);
            }
            accum = accum - digit;
            if (digit != 0)
            {
                unsigned int sign = 1;
                unsigned int magnitude = (unsigned int)digit;
                if (digit < 0)
                {
                    sign = 0xffffffff;
                    magnitude = (unsigned int)(-digit);
                }
                Movie_QueueOrCommitFieldLimbs(bufD, magnitude, state, sign);
            }
            if (accum < 0)
            {
                state[0] = 0;
            }
            else
            {
                int aligned = accum >> (window & 0x1f);
                aligned = aligned << (window & 0x1f);
                if (accum != aligned)
                {
                    state[0] = 0;
                }
            }
            bound = (unsigned int)window * (unsigned int)span;
            if (threshold <= bound)
            {
                windowBase = (int)threshold;
                accum = accum >> (window & 0x1f);
                if (state[0] != 0 && SeedFieldWork((unsigned int*)cursor, bufD, field, bufDf) != 0)
                {
                    state[0] = 1;
                }
                else
                {
                    state[0] = 0;
                }
                cursor = cursor + (limbCount * 8);
            }
        }
        squareAt = (unsigned int)window + (unsigned int)windowBase;
        while (bitIndex >= squareAt)
        {
            if (((~(unsigned int)accum) & 1) == 0)
            {
                break;
            }
            if (state[0] == 0)
            {
                break;
            }
            if (bitIndex >= (bitLength - 1) && accum <= (int)half)
            {
                break;
            }
            accum = accum / 2;
            if (MultiplyFieldLimbs(bufD, bufD, field, bufDf) == 0)
            {
                state[0] = 0;
            }
            else
            {
                state[0] = 1;
            }
            windowBase = windowBase + 1;
            squareAt = squareAt + 1;
        }
        if ((unsigned int)bitIndex < (unsigned int)windowBase || bitIndex > ((unsigned int)window + (unsigned int)windowBase))
        {
            state[0] = 0;
        }
        bitIndex = bitIndex + 1;
    }

    if (state[0] != 0)
    {
        unsigned int changed = 1;
        while (state[0] != 0 && changed != 0)
        {
            int written = 0;
            int write = 0;
            int read = 0;
            int previous = pairCount;
            if (pairCount != 0)
            {
                int left = pairCount;
                while (left != 0)
                {
                    int first = pairs[read].first;
                    int second = pairs[read].second;
                    int sum = first + second;
                    int diff = first - second;
                    if (*WindowFlag(frame, sum) == 0 && *WindowFlag(frame, diff) == 0)
                    {
                        Movie_RecordWindowSumDiff(WindowSlot(frame, sum), WindowSlot(frame, diff), first, second, (int*)state);
                        if (state[0] == 0 || StoreFieldUnit(WindowSlot(frame, sum), field) == 0 || StoreFieldUnit(WindowSlot(frame, diff), field) == 0)
                        {
                            state[0] = 0;
                        }
                        else
                        {
                            state[0] = 1;
                        }
                    }
                    else
                    {
                        pairs[write].first = first;
                        pairs[write].second = second;
                        written = written + 1;
                        write = write + 1;
                    }
                    read = read + 1;
                    left = left - 1;
                }
            }
            changed = (written != previous) ? 1u : 0u;
            pairCount = written;
            if (changed == 0 && state[2] != 0)
            {
                changed = 1;
                Movie_AdvanceFieldRecordStates((int*)state);
            }
        }
    }

    if ((int)half >= 1)
    {
        unsigned int left = half;
        index = 1;
        while (left != 0)
        {
            if (*WindowFlag(frame, (int)index) != 0 && state[0] != 0)
            {
                state[0] = 0;
            }
            index = index + 1;
            left = left - 1;
        }
    }
    if (state[0] != 0 && Movie_LoadFieldOne(bufDA, field, bufDf) != 0)
    {
        state[0] = 1;
    }
    else
    {
        state[0] = 0;
    }

    if (state[0] != 0)
    {
        int powerShift = window - 3;
        unsigned int powerStep = 0;
        unsigned int powerLimit = (unsigned int)(window - 3);
        while (state[0] != 0 && powerStep <= powerLimit)
        {
            unsigned int power = 1u << (powerShift & 0x1f);
            unsigned int* slot = WindowSlot(frame, (int)(power * 3));
            if (MultiplyFieldLimbs(bufDA, bufDA, field, bufDf) == 0 || Movie_SeedAndMultiplyLimbs(bufDA, slot, bufDA, (unsigned int*)field, bufDf) == 0 || StoreFieldUnit(slot, field) == 0)
            {
                state[0] = 0;
            }
            else
            {
                state[0] = 1;
            }
            powerStep = powerStep + 1;
            powerShift = powerShift - 1;
        }
    }
    if (state[0] != 0)
    {
        if (SeedFieldWork(WindowSlot(frame, 4), bufD, field, bufDf) != 0 && MultiplyFieldLimbs(bufD, bufD, field, bufDf) != 0 && Movie_SeedAndMultiplyLimbs(bufD, WindowSlot(frame, 2), bufD, (unsigned int*)field, bufDf) != 0 && Movie_MultiplyPairedLimbs(bufD, bufDA, bufD, (unsigned int*)field, bufDf) != 0 && Movie_SeedAndMultiplyLimbs(bufDA, WindowSlot(frame, 1), bufDA, (unsigned int*)field, bufDf) != 0)
        {
            state[0] = 1;
        }
        else
        {
            state[0] = 0;
        }
    }
    if (state[0] != 0)
    {
        if (MultiplyFieldLimbs(bufD, bufD, field, bufDf) != 0 && Movie_MultiplyPairedLimbs(bufD, bufDA, bufDA, (unsigned int*)field, bufDf) != 0 && Movie_ScalePairByTail(bufDA, (unsigned int*)dest, field, bufDf) != 0)
        {
            state[0] = 1;
        }
        else
        {
            state[0] = 0;
        }
    }

    if ((int)half < 1)
        return (long)state[0];

    int slot = 1;
    while (slot <= (int)half)
    {
        if (state[0] == 0)
        {
            return 0;
        }
        if (*WindowFlag(frame, slot) != 0)
        {
            state[0] = 0;
        }
        if (slot > 4)
        {
            if (Movie_FieldElementIsUnit((int)WindowSlot(frame, slot), field) == 0)
            {
                state[0] = 0;
            }
        }
        slot = slot + 1;
    }
    return (long)state[0];
}
