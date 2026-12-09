// The windowed multiplication of the movie.dll crypto library: Karatsuba products over windows
// of limbs, single-limb exponentiation, and the window evaluation.
//
// Declared in Crypto.h.
//
// Retail: movie.dll, the windowed multiply code.

#include "Crypto.h"
#include "MovieFieldHolder.h"

#include <intrin.h>

// Karatsuba helpers for Movie_FoldPartialProducts and Movie_SubtractHalves. A
// block's operand of 2*half limbs is Low (limbs 0..half) and High (half..2*half).

// Helpers local to this file.
namespace
{
    // dest = left + right + carryIn over count limbs, ascending; returns the carry out.
    unsigned int AddLimbRun(unsigned int* dest, const unsigned int* left, const unsigned int* right,
                            unsigned int count, unsigned int carryIn)
    {
        unsigned int carry = carryIn;
        for (unsigned int index = 0; index < count; ++index)
        {
            const unsigned long long sum = (unsigned long long)left[index] + right[index] + carry;
            dest[index] = (unsigned int)sum;
            carry = (unsigned int)(sum >> 32);
        }
        return carry;
    }

    // dest = left - right over count limbs, ascending; returns the borrow out.
    unsigned int SubtractLimbRun(unsigned int* dest, const unsigned int* left, const unsigned int* right,
                                 unsigned int count)
    {
        unsigned int borrow = 0;
        for (unsigned int index = 0; index < count; ++index)
        {
            const unsigned long long need = (unsigned long long)right[index] + borrow;
            const unsigned int minuend = left[index];
            dest[index] = (unsigned int)((unsigned long long)minuend - need);
            borrow = ((unsigned long long)minuend < need) ? 1u : 0u;
        }
        return borrow;
    }

    // dest = source + carry over count limbs; returns the carry out.
    unsigned int CopyLimbRunWithCarry(unsigned int* dest, const unsigned int* source, unsigned int count,
                                      unsigned int carry)
    {
        for (unsigned int index = 0; index < count; ++index)
        {
            const unsigned int value = source[index] + carry;
            carry = (carry != 0 && value == 0) ? 1u : 0u;
            dest[index] = value;
        }
        return carry;
    }

    // Ripples a carry (or a borrow) into limbs through at most reach limbs; what is
    // left after the last one is dropped.
    void RippleCarry(unsigned int* limbs, unsigned int carry, unsigned int reach)
    {
        for (unsigned int index = 0; carry != 0 && index < reach; ++index)
        {
            limbs[index] = limbs[index] + 1;
            carry = (limbs[index] == 0) ? 1u : 0u;
        }
    }

    void RippleBorrow(unsigned int* limbs, unsigned int borrow, unsigned int reach)
    {
        for (unsigned int index = 0; borrow != 0 && index < reach; ++index)
        {
            borrow = (limbs[index] == 0) ? 1u : 0u;
            limbs[index] = limbs[index] - 1;
        }
    }
} // namespace

// The width-product table g_WidthProducts is indexed by dispatch[2]. Slots 1..4, 6, 8 and 12
// are the Multiply*LimbPairs kernels; the other slots are empty.
typedef void (__stdcall *WidthProductFn)(unsigned int* left, unsigned int* right, unsigned int* product, unsigned int scale);

// Helpers local to this file.
namespace
{
    WidthProductFn const g_WidthProducts[13] =
    {
        0,
        MultiplyOneLimbPairs,
        MultiplyTwoLimbPairs,
        MultiplyThreeLimbPairs,
        MultiplyFourLimbPairs,
        0,
        MultiplySixLimbPairs,
        0,
        MultiplyEightLimbPairs,
        0,
        0,
        0,
        MultiplyTwelveLimbPairs
    };

    // 3^0 through 3^15. The loops below start at index halvings-1 and walk down to
    // index 0, so nothing reads before the table.
    unsigned int const g_PowersOfThree[16] =
    {
        0x00000001u, 0x00000003u, 0x00000009u, 0x0000001bu,
        0x00000051u, 0x000000f3u, 0x000002d9u, 0x0000088bu,
        0x000019a1u, 0x00004ce3u, 0x0000e6a9u, 0x0002b3fbu,
        0x00081bf1u, 0x001857d3u, 0x0048fb79u, 0x00daf26bu
    };

    void CopyOrZeroBytes(unsigned int* dest, unsigned int* source, unsigned int byteCount, int fillZero)
    {
        unsigned int words = byteCount >> 2;
        unsigned int tail = byteCount & 3;
        unsigned int index;
        unsigned char* destBytes = (unsigned char*)(dest + words);
        unsigned int tailIndex;
        if (fillZero == 0)
        {
            unsigned char* sourceBytes = (unsigned char*)(source + words);
            for (index = 0; index < words; index = index + 1)
            {
                dest[index] = source[index];
            }
            for (tailIndex = 0; tailIndex < tail; tailIndex = tailIndex + 1)
            {
                destBytes[tailIndex] = sourceBytes[tailIndex];
            }
        }
        else
        {
            for (index = 0; index < words; index = index + 1)
            {
                dest[index] = 0;
            }
            for (tailIndex = 0; tailIndex < tail; tailIndex = tailIndex + 1)
            {
                destBytes[tailIndex] = 0;
            }
        }
    }
} // namespace

// exponent is one limb. Below 2, dest is replaced by the field one
// (context + 0x451) or by base, and the return is 0. Otherwise the bits below the
// top pair walk a 2-bit window. The return is squares plus multiplies, including
// when dest is null and the limb calls are skipped.
// Retail: 0x06ac9a30
int __stdcall Movie_ExponentiateLimb(unsigned int* base, unsigned int exponent, unsigned int* dest, unsigned int* context)
{
    unsigned int multiplyCount = 0;
    unsigned int squareCount = 0;
    unsigned int byteCount;
    unsigned int* source;
    if (exponent <= 1)
    {
        if (dest == 0)
        {
            return 0;
        }
        source = context + 0x451;
        if (exponent != 0)
        {
            source = base;
        }
        byteCount = context[0x40] << 2;
        CopyOrZeroBytes(dest, source, byteCount, 0);
        return 0;
    }

    unsigned long bitIndex = 0;
    _BitScanReverse(&bitIndex, exponent);
    unsigned int shift = bitIndex + 1 - 2u;
    unsigned int top = exponent >> shift;
    unsigned int topIsThree = (top == 3) ? 1u : 0u;
    unsigned int* work = (unsigned int*)Movie_AllocateBlock(0x2e94);
    if (work == 0)
    {
        if (dest != 0)
        {
            byteCount = context[0x40] << 2;
            CopyOrZeroBytes(dest, 0, byteCount, 1);
        }
        return 0;
    }

    unsigned char* raw = (unsigned char*)work;
    unsigned int* low = work;
    unsigned int* lowTail = (unsigned int*)(raw + 0x514);
    unsigned int* second = (unsigned int*)(raw + 0x53c);
    unsigned int* secondTail = (unsigned int*)(raw + 0xa50);
    unsigned int* temp = (unsigned int*)(raw + 0xa78);
    unsigned int* scratch = (unsigned int*)(raw + 0xb78);
    unsigned int* dispatch = (unsigned int*)context[0x42];
    unsigned int limbCount = context[0x40];
    if (dest != 0)
    {
        Movie_EvaluateWindow(base, limbCount, low, (unsigned char*)lowTail, dispatch);
        Movie_MultiplyTermsModulo(low, lowTail, low, lowTail, dest, context, scratch);
    }
    squareCount = 1;
    if (topIsThree != 0)
    {
        if (dest != 0)
        {
            Movie_MultiplyFactorModulo(dest, low, lowTail, dest, context, scratch);
        }
        multiplyCount = 1;
    }
    if (shift != 0)
    {
        unsigned int window = 0;
        if (dest != 0)
        {
            Movie_EvaluateWindow(dest, limbCount, second, (unsigned char*)secondTail, dispatch);
        }
        while (shift != 0)
        {
            shift = shift - 1;
            unsigned int bit = (exponent >> shift) & 1;
            window = bit + window * 2;
            // Above 3 the switch is skipped and the shift is tested again.
            if (window > 3)
            {
            }
            else if (window <= 1)
            {
                if (dest != 0)
                {
                    Movie_MultiplyModulo(dest, dest, dest, context, scratch);
                }
                squareCount = squareCount + 1;
            }
            else if (window == 2)
            {
                multiplyCount = multiplyCount + 1;
                squareCount = squareCount + 1;
                window = 0;
                if (dest != 0)
                {
                    Movie_MultiplyFactorModulo(dest, low, lowTail, dest, context, scratch);
                    Movie_MultiplyModulo(dest, dest, dest, context, scratch);
                }
            }
            else
            {
                if (topIsThree == 0)
                {
                    if (dest != 0)
                    {
                        Movie_MultiplyTermsModulo(second, secondTail, low, lowTail, temp, context, scratch);
                        Movie_EvaluateWindow(temp, limbCount, second, (unsigned char*)secondTail, dispatch);
                    }
                    topIsThree = 1;
                    multiplyCount = multiplyCount + 1;
                }
                if (dest != 0)
                {
                    Movie_MultiplyModulo(dest, dest, dest, context, scratch);
                    Movie_MultiplyFactorModulo(dest, second, secondTail, dest, context, scratch);
                }
                multiplyCount = multiplyCount + 1;
                squareCount = squareCount + 1;
                window = 0;
            }
        }
        if (window != 0)
        {
            if (dest != 0)
            {
                Movie_MultiplyFactorModulo(dest, low, lowTail, dest, context, scratch);
            }
            multiplyCount = multiplyCount + 1;
        }
    }
    Movie_FreeBlock(work);
    return (int)(multiplyCount + squareCount);
}

// Retail: 0x06aca450
void __stdcall Movie_FillByteBuffer(unsigned char* buffer, unsigned int byteCount)
{
    GenerateRngBytes(0, 0, buffer, byteCount);
}

// dispatch[0] is the width, [1] the halving count, [2] the width-product
// index. The first call uses 3^halvings. Each later step folds product with one
// power, walking dispatch[2] upward and the power table downward.
// Retail: 0x06aca890
void __stdcall Movie_MultiplyWindows(unsigned int* left, unsigned int* leftTail, unsigned int* right, unsigned int* rightTail, unsigned int* product, unsigned int* dispatch)
{
    unsigned int halvings = dispatch[1];
    unsigned int width = dispatch[0];
    unsigned int selector = dispatch[2];
    g_WidthProducts[selector](left, right, product, g_PowersOfThree[halvings]);
    if (halvings == 0)
    {
        return;
    }
    unsigned int shift = halvings;
    unsigned int* factor = dispatch + 2;
    unsigned int const* power = g_PowersOfThree + (halvings - 1);
    while (shift != 0)
    {
        unsigned int scale = *power;
        unsigned int half = scale >> 1;
        Movie_FoldPartialProducts(
            product,
            width >> (shift & 31),
            scale,
            (*factor) << 1,
            (unsigned char*)leftTail + half,
            (unsigned char*)rightTail + half);
        power = power - 1;
        factor = factor + 1;
        shift = shift - 1;
    }
}

// halvings == 0 calls the width product with scale 1 and returns.
// Otherwise the slot is dispatch[halvings+1]. The mark bytes choose add versus subtract
// at the end: equal selects Movie_SubtractLimbsWide, different selects AddLimbs.
// Retail: 0x06acae10
void __stdcall Movie_MultiplyWindowCross(unsigned int* left, unsigned char* leftMark, unsigned int* right, unsigned char* rightMark, unsigned int* middle, unsigned int* product, unsigned int* dispatch)
{
    unsigned int selector = dispatch[2];
    unsigned int halvings = dispatch[1];
    WidthProductFn productFn = g_WidthProducts[selector];
    if (halvings == 0)
    {
        productFn(left, right, product, 1u);
        return;
    }

    unsigned int slot = dispatch[halvings + 1];
    unsigned int width = dispatch[0];
    unsigned int mask = (leftMark[0] == rightMark[0]) ? 0 : 0xffffffff;
    productFn(left + slot, right + slot, product + (slot * 2), g_PowersOfThree[halvings - 1] << 1);
    if (halvings != 1)
    {
        unsigned int shift = halvings;
        unsigned int leftTrips = halvings - 1;
        unsigned int const* power = g_PowersOfThree + (halvings - 2);
        unsigned int* factor = dispatch + 2;
        while (leftTrips != 0)
        {
            unsigned int current = power[0];
            unsigned int next = power[1];
            unsigned int sum = (next >> 1) + current;
            Movie_FoldPartialProducts(
                product + (slot * 2),
                width >> (shift & 31),
                current * 2,
                (*factor) << 1,
                leftMark + sum,
                rightMark + sum);
            power = power - 1;
            factor = factor + 1;
            shift = shift - 1;
            leftTrips = leftTrips - 1;
        }
    }

    unsigned int half = width >> 1;
    unsigned int carryOut = 0;
    unsigned int adjust = 2 - mask;
    unsigned int index;
    if (half != 0)
    {
        for (index = 0; index < half; index = index + 1)
        {
            unsigned int fromMiddle = middle[index];
            unsigned int fromSlot16 = product[(slot * 4) + index];
            unsigned int fromSlot8 = product[(slot * 2) + index];
            unsigned int fromHalf = product[half + index];
            // The four terms are summed in 64 bits: the low dword is the sum, the high one
            // counts the carries and is the next limb's adjust.
            const unsigned long long total = (unsigned long long)(fromSlot16 ^ mask) + fromHalf +
                                             (unsigned int)~fromSlot8 + (unsigned int)~fromMiddle + adjust;
            unsigned int mixed = (unsigned int)total;
            adjust = (unsigned int)(total >> 32);
            mixed = mixed + carryOut;
            unsigned int sum = fromSlot8 + mixed;
            product[index] = fromMiddle;
            product[half + index] = fromMiddle;
            product[(half * 2) + index] = sum;
            if (mixed != 0)
            {
                carryOut = (sum < mixed) ? 1u : 0u;
            }
        }
    }

    unsigned int* atHalf = product + half;
    unsigned int* atTwice = product + (half * 2);
    unsigned int* atTriple = product + (half * 3);
    unsigned int* atPair = product + (half + slot * 2);
    if (half != 0)
    {
        if (atPair == atTriple)
        {
            unsigned int limb = atTriple[0];
            unsigned int limit = 0xffffffff - carryOut;
            if (limb > limit)
            {
                AddLimbs(atPair, (int)half, &carryOut, 1, (int)atTriple);
            }
            else
            {
                atTriple[0] = limb + carryOut;
            }
        }
        else
        {
            AddLimbs(atPair, (int)half, &carryOut, 1, (int)atTriple);
        }
    }
    AddLimbs(atHalf, (int)(half * 3), atTwice, (int)(half * 2), (int)atHalf);
    if (mask == 0)
    {
        Movie_SubtractLimbsWide(atHalf, (int)(half * 3), product + (slot * 4), (int)(half * 2), (int)atHalf);
    }
    else
    {
        AddLimbs(atHalf, (int)(half * 3), product + (slot * 4), (int)(half * 2), (int)atHalf);
    }
}

// count above dispatch[0] sets status 0x37 and returns.
// Otherwise the source is copied, the gap to the width is zeroed, and each
// halving calls Movie_SubtractHalves. destTail is a byte address: the sign base adds power>>1.
// Retail: 0x06acb290
void __stdcall Movie_EvaluateWindow(unsigned int* source, unsigned int count, unsigned int* dest, unsigned char* destTail, unsigned int* dispatch)
{
    unsigned int depth = dispatch[1];
    unsigned int width = dispatch[0];
    unsigned int wordIndex = dispatch[depth + 2];
    if (count > width)
    {
        g_MovieGraphCode = 0x37;
        return;
    }

    unsigned int copyBytes = count << 2;
    CopyOrZeroBytes(dest, source, copyBytes, 0);
    unsigned int gap = width - count;
    unsigned int gapBytes = gap << 2;
    CopyOrZeroBytes(dest + count, 0, gapBytes, 1);
    if (depth == 0)
    {
        return;
    }

    unsigned int level = 0;
    unsigned int* factor = dispatch + depth + 1;
    while (level != depth)
    {
        unsigned int power = g_PowersOfThree[level];
        unsigned int scale = *factor;
        Movie_SubtractHalves(
            dest + wordIndex,
            width >> ((level + 1) & 31u),
            power,
            scale,
            destTail + (power >> 1));
        level = level + 1;
        factor = factor - 1;
    }
}

// Karatsuba recombination, one block per group, blocks ascending
// 3*slotWords limbs apart. A block holds three products slotWords limbs apart:
// P0 = Low*Low', P1 = High*High', P2 = |Low-High|*|Low'-High'|, each 2*half
// limbs. It is rewritten in place to the 4*half-limb product
//   P0 + (P0 + P1 -/+ P2) * B^half + P1 * B^(2*half)
// with P2 subtracted when the group's two sign bytes are equal, added otherwise.
// The carries out of the top quarter are not all kept: the carry out of
// P0.high + P1 is dropped, and the two carries rippled into the top quarter
// stop after half/2 limbs in the paired loop, after half limbs in the unrolled
// half 3 / 4 case (slotWords exactly 2*half). The paired loop does nothing for
// an odd half.
// Retail: 0x06aca920
void __stdcall Movie_FoldPartialProducts(unsigned int* products, unsigned int half, unsigned int groups,
                                         unsigned int slotWords, unsigned char* signLeft,
                                         unsigned char* signRight)
{
    const bool unrolled = (slotWords - half == half) && (half == 4 || half == 3);
    if (!unrolled && (half & 1) != 0)
        return;
    const unsigned int reach = unrolled ? half : (half >> 1);

    for (unsigned int group = 0; group < groups; ++group)
    {
        unsigned int* block = products + 3 * slotWords * group;
        unsigned int* second = block + half;
        unsigned int* third = block + 2 * half;
        unsigned int* top = block + 3 * half;
        const unsigned int* square1 = block + slotWords;
        const unsigned int* cross = block + 2 * slotWords;

        // Y = P0.high + P1 into the upper half.
        const unsigned int carryY = AddLimbRun(third, second, square1, half, 0);
        CopyLimbRunWithCarry(top, square1 + half, half, carryY);
        // Second quarter: P0.low + Y.low; third: Y.low + Y.high.
        const unsigned int carryMid = AddLimbRun(second, block, third, half, 0);
        const unsigned int carryHigh = AddLimbRun(third, third, top, half, carryMid);
        RippleCarry(top, carryHigh, reach);

        if (signLeft[group] == signRight[group])
            RippleBorrow(top, SubtractLimbRun(second, second, cross, 2 * half), reach);
        else
            RippleCarry(top, AddLimbRun(second, second, cross, 2 * half, 0), reach);
    }
}

// Karatsuba split, one block per trip, blocks walked downward from
// top, 3*stride limbs each. A block's 2*half-limb operand becomes three slots
// stride limbs apart: Low stays, High moves up to the second slot (top limb
// first), and |Low - High| goes to the third. signs[trip], counted from the
// lowest block, is 0xff when Low < High, else 0.
// Retail: 0x06acb0a0
void __stdcall Movie_SubtractHalves(unsigned int* top, unsigned int half, unsigned int blocks,
                                    unsigned int stride, unsigned char* signs)
{
    unsigned int* block = top;
    for (unsigned int remaining = blocks; remaining != 0; --remaining)
    {
        block = block - 3 * stride;
        const unsigned int* low = block;
        const unsigned int* high = block + half;

        bool lowBelowHigh = false;
        for (unsigned int index = half; index != 0; --index)
        {
            if (low[index - 1] != high[index - 1])
            {
                lowBelowHigh = low[index - 1] < high[index - 1];
                break;
            }
        }
        signs[remaining - 1] = lowBelowHigh ? 0xffu : 0x00u;
        if (lowBelowHigh)
            SubtractLimbRun(block + 2 * stride, high, low, half);
        else
            SubtractLimbRun(block + 2 * stride, low, high, half);

        if (stride != half)
        {
            for (unsigned int index = half; index != 0; --index)
                block[stride + index - 1] = high[index - 1];
        }
    }
}
