// Modular reduction of long integers and signed sliding-window exponentiation for the movie.dll
// crypto library.
//
// Built on the limb helpers of MovieField*.cpp and the windowed multiply of Karatsuba.cpp.
// Declared in Crypto.h.
//
// Retail: movie.dll, the reduction and exponentiation code.

#include "Crypto.h"
#include "Limbs.h"
#include "MovieFieldHolder.h"


// Modular reduction of a long integer.
// Mode 0 shifts, then runs three window-product stages against factors kept in the modulus record.
// Any other mode uses another factor and then the last of those three.
// count above limbCount + 2*dispatch[0], or equal and not strictly below the modulus, stores 0x1F and returns 0.
// A nonzero carry/borrow accumulator stores 0x20. Returns 1 only when that accumulator is 0.
// Retail: 0x06ac45a0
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
        if (CompareLimbsDescending(source + (second * 2), modulus, limbCount) >= 0)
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
            ZeroLimbs(dest, limbCount);
            return 0;
        }
    }

    input = work->Product;
    tempA = work->TempA;
    tempB = work->TempB;
    shifted = work->Shifted;
    product = work->ReduceProduct;
    productHigh = work->ReduceProductHigh;
    pairBase = work->PairBase;
    pairTail = work->PairTail;
    CopyLimbs(input, source, count);
    ZeroLimbs(input + count, limit - count);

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

        aligned = AlignOddSlot(pairBase, context + 0x4a8 + 0x1c4);   // the reference is the right operand + 0x1c4
        Movie_EvaluateWindow(active + span, second, aligned, (unsigned char*)pairTail, dispatch);
        Movie_MultiplyWindows((unsigned int*)aligned, (unsigned int*)pairTail, (unsigned int*)(context + 0x4a8), (unsigned int*)(context + 0x65c), product, (unsigned int*)dispatch);
        Movie_MultiplyWindows((unsigned int*)aligned, (unsigned int*)pairTail, (unsigned int*)(context + 0x66c), (unsigned int*)(context + 0x820), productHigh, (unsigned int*)dispatch);
        CopyLimbs(tempA, product, second);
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
            if (CompareLimbsDescending(input + second, modulus, limbCount) >= 0)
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
        CopyLimbs(tempA, product, second * 2);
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
        CopyLimbs(tempB, product, second);
        AddLimbs(productHigh, (int)(second * 2), product + second, (int)second, (int)(tempB + second));
        accumulator = accumulator | (unsigned int)SubtractLimbs(input, tempB, (int)input, (int)span);
        if (CompareLimbs((int)input, SignificantLimbs(input, span), (int)modulus, (int)limbCount) < 0)
        {
            CopyLimbs(dest, input, limbCount);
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
        CopyLimbs(tempA, product, second);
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
            CopyLimbs(tempB, product, second * 2);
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
        CopyLimbs(tempA, product, second);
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

// Signed sliding-window exponentiation. window is accepted only for 3..7.
// state is the object Movie_QueueOrCommitFieldLimbs, Movie_RecordWindowSumDiff,
// Movie_AdvanceFieldRecordStates and Movie_CommitFieldSlot work on.
// Retail: 0x06ac5610
long __stdcall ExponentiateSlidingWindow(void* base, int window, int span, void* exponent, int exponentCount, void* dest, void* fieldHolder)
{
    MovieExponentState state;
    unsigned int* fieldObject = *(unsigned int**)fieldHolder;
    unsigned int* exponentLimbs = (unsigned int*)exponent;
    int* field = (int*)fieldHolder;
    unsigned int half = 1u << ((window - 1) & 0x1f);
    unsigned int limbCount = fieldObject[0];
    unsigned int kindFlag = 0;
    unsigned int bitLength = (unsigned int)LimbBitLength((int)exponent, exponentCount);
    unsigned int* bufD = state.Accumulator;
    unsigned int* bufDA = state.Product;
    unsigned int* bufDf = state.Scratch;
    MovieWindowPair* pairs = state.Pairs;
    int pairCount = 0;
    int windowBase;
    int accum;
    unsigned int bitIndex;
    unsigned char* cursor;
    unsigned int index;

    state.Depth = 0;
    if (fieldObject[2] == 2 || fieldObject[2] == 3)
    {
        kindFlag = 1;
    }
    state.BinaryField = (int)kindFlag;
    state.RecordCount = 0;
    state.Half = (int)half;
    state.FieldHolder = static_cast<MovieFieldRecord*>(fieldHolder);
    state.Success = 1;
    if ((unsigned int)window < 3 || (unsigned int)window > 7)
    {
        state.Success = 0;
    }

    if ((int)half >= 0)
    {
        unsigned int filled = half + 1;
        index = 0;
        while (filled != 0)
        {
            if (state.Success != 0 && StoreFieldUnit(state.Slots[index].Limbs, field) != 0)
            {
                state.Success = 1;
            }
            else
            {
                state.Success = 0;
            }
            state.Slots[index].UseCount = 0;
            index = index + 1;
            filled = filled - 1;
        }
    }

    if ((window - 3) != 0 && state.Success != 0)
    {
        int shift = window - 3;
        int step = 0;
        int limit = window - 3;
        while (state.Success != 0 && step != limit)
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
                    pairs[pairIndex].First = (int)triple;
                    pairs[pairIndex].Second = (int)k;
                    state.Slots[triple].UseCount = state.Slots[triple].UseCount + 1;
                    state.Slots[k].UseCount = state.Slots[k].UseCount + 1;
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
    while ((bitIndex < bitLength || accum != 0) && state.Success != 0)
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
                Movie_QueueOrCommitFieldLimbs(bufD, magnitude, &state, sign);
            }
            if (accum < 0)
            {
                state.Success = 0;
            }
            else
            {
                int aligned = accum >> (window & 0x1f);
                aligned = aligned << (window & 0x1f);
                if (accum != aligned)
                {
                    state.Success = 0;
                }
            }
            bound = (unsigned int)window * (unsigned int)span;
            if (threshold <= bound)
            {
                windowBase = (int)threshold;
                accum = accum >> (window & 0x1f);
                if (state.Success != 0 && SeedFieldWork((unsigned int*)cursor, bufD, field, bufDf) != 0)
                {
                    state.Success = 1;
                }
                else
                {
                    state.Success = 0;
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
            if (state.Success == 0)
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
                state.Success = 0;
            }
            else
            {
                state.Success = 1;
            }
            windowBase = windowBase + 1;
            squareAt = squareAt + 1;
        }
        if ((unsigned int)bitIndex < (unsigned int)windowBase || bitIndex > ((unsigned int)window + (unsigned int)windowBase))
        {
            state.Success = 0;
        }
        bitIndex = bitIndex + 1;
    }

    if (state.Success != 0)
    {
        unsigned int changed = 1;
        while (state.Success != 0 && changed != 0)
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
                    int first = pairs[read].First;
                    int second = pairs[read].Second;
                    int sum = first + second;
                    int diff = first - second;
                    if (state.Slots[sum].UseCount == 0 && state.Slots[diff].UseCount == 0)
                    {
                        Movie_RecordWindowSumDiff(state.Slots[sum].Limbs, state.Slots[diff].Limbs, first, second, &state);
                        if (state.Success == 0 || StoreFieldUnit(state.Slots[sum].Limbs, field) == 0 || StoreFieldUnit(state.Slots[diff].Limbs, field) == 0)
                        {
                            state.Success = 0;
                        }
                        else
                        {
                            state.Success = 1;
                        }
                    }
                    else
                    {
                        pairs[write].First = first;
                        pairs[write].Second = second;
                        written = written + 1;
                        write = write + 1;
                    }
                    read = read + 1;
                    left = left - 1;
                }
            }
            changed = (written != previous) ? 1u : 0u;
            pairCount = written;
            if (changed == 0 && state.RecordCount != 0)
            {
                changed = 1;
                Movie_AdvanceFieldRecordStates(&state);
            }
        }
    }

    if ((int)half >= 1)
    {
        unsigned int left = half;
        index = 1;
        while (left != 0)
        {
            if (state.Slots[index].UseCount != 0 && state.Success != 0)
            {
                state.Success = 0;
            }
            index = index + 1;
            left = left - 1;
        }
    }
    if (state.Success != 0 && Movie_LoadFieldOne(bufDA, field, bufDf) != 0)
    {
        state.Success = 1;
    }
    else
    {
        state.Success = 0;
    }

    if (state.Success != 0)
    {
        int powerShift = window - 3;
        unsigned int powerStep = 0;
        unsigned int powerLimit = (unsigned int)(window - 3);
        while (state.Success != 0 && powerStep <= powerLimit)
        {
            unsigned int power = 1u << (powerShift & 0x1f);
            unsigned int* slot = state.Slots[power * 3].Limbs;
            if (MultiplyFieldLimbs(bufDA, bufDA, field, bufDf) == 0 || Movie_SeedAndMultiplyLimbs(bufDA, slot, bufDA, (unsigned int*)field, bufDf) == 0 || StoreFieldUnit(slot, field) == 0)
            {
                state.Success = 0;
            }
            else
            {
                state.Success = 1;
            }
            powerStep = powerStep + 1;
            powerShift = powerShift - 1;
        }
    }
    if (state.Success != 0)
    {
        if (SeedFieldWork(state.Slots[4].Limbs, bufD, field, bufDf) != 0 && MultiplyFieldLimbs(bufD, bufD, field, bufDf) != 0 && Movie_SeedAndMultiplyLimbs(bufD, state.Slots[2].Limbs, bufD, (unsigned int*)field, bufDf) != 0 && Movie_MultiplyPairedLimbs(bufD, bufDA, bufD, (unsigned int*)field, bufDf) != 0 && Movie_SeedAndMultiplyLimbs(bufDA, state.Slots[1].Limbs, bufDA, (unsigned int*)field, bufDf) != 0)
        {
            state.Success = 1;
        }
        else
        {
            state.Success = 0;
        }
    }
    if (state.Success != 0)
    {
        if (MultiplyFieldLimbs(bufD, bufD, field, bufDf) != 0 && Movie_MultiplyPairedLimbs(bufD, bufDA, bufDA, (unsigned int*)field, bufDf) != 0 && Movie_ScalePairByTail(bufDA, (unsigned int*)dest, field, bufDf) != 0)
        {
            state.Success = 1;
        }
        else
        {
            state.Success = 0;
        }
    }

    if ((int)half < 1)
        return (long)state.Success;

    int slot = 1;
    while (slot <= (int)half)
    {
        if (state.Success == 0)
        {
            return 0;
        }
        if (state.Slots[slot].UseCount != 0)
        {
            state.Success = 0;
        }
        if (slot > 4)
        {
            if (Movie_FieldElementIsUnit((int)state.Slots[slot].Limbs, field) == 0)
            {
                state.Success = 0;
            }
        }
        slot = slot + 1;
    }
    return (long)state.Success;
}
