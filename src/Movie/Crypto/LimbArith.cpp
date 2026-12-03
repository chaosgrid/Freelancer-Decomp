// The limb arithmetic of the movie.dll crypto library between the field helpers and SHA-1:
// scaled stores, low-half and schoolbook multiplication, add and subtract with carry, and the
// extended Euclid.
//
// Declared in Crypto.h.
//
// Retail: movie.dll, the wide limb arithmetic.

#include "Crypto.h"
#include "MovieFieldHolder.h"


static unsigned int Movie_SignificantLimbs(unsigned int* limbs, unsigned int count)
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

static void Movie_CopyLimbs(unsigned int* dest, unsigned int* source, unsigned int count)
{
    unsigned int index;
    for (index = 0; index < count; index = index + 1)
    {
        dest[index] = source[index];
    }
}

static void Movie_ZeroBytes(void* dest, unsigned int byteCount)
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

static unsigned int* Movie_BlockAt(unsigned int* block, unsigned int byteOffset)
{
    return (unsigned int*)((unsigned char*)block + byteOffset);
}

static unsigned int* Movie_BlockSlot(unsigned int* block, unsigned int slot)
{
    return Movie_BlockAt(block, slot << 8);
}

static unsigned int Movie_FrameWord(unsigned int* frame, unsigned int byteOffset)
{
    return frame[byteOffset >> 2];
}

static unsigned int Movie_SubBorrow(unsigned int minuend, unsigned int subtrahend, unsigned int borrow, unsigned int* difference)
{
    unsigned long long need = (unsigned long long)subtrahend + borrow;
    *difference = minuend - (unsigned int)need;
    return (minuend < need) ? 1u : 0u;
}

// 0x06ac86a0
// MUL, then ADD the running carry. The high half is the next carry. Count 0 returns 0.
unsigned int __stdcall Movie_StoreScaledLimbs(int source, unsigned int digit, unsigned int* dest, int count)
{
    unsigned int* limbs = (unsigned int*)source;
    unsigned int carry = 0;
    int left = count;
    int index = 0;
    if (count == 0)
    {
        return 0;
    }
    do
    {
        unsigned long long wide = (unsigned long long)limbs[index] * (unsigned long long)digit + carry;
        dest[index] = (unsigned int)wide;
        carry = (unsigned int)(wide >> 32);
        index = index + 1;
        left = left - 1;
    }
    while (left != 0);
    return carry;
}

// 0x06ac86f0
// Count <= 2 writes the low limbs with 32-bit IMUL and drops the add carry.
// Count >= 3 fills the 0x428-byte stack image: diagonal products at ESP+0x10, limb copies
// at ESP+0x220 and ESP+0x324. Cross terms are |Li-L0|*|Rj-R0| added at a sign-adjusted index.
// The odd and even epilogues subtract adjacent buffer limbs into Count outputs.
void __stdcall Movie_MultiplyLowLimbs(unsigned int* left, unsigned int* right, unsigned int* dest, unsigned int count)
{
    unsigned long long wide;
    unsigned int lo;
    unsigned int hi;
    if (count == 0)
    {
        return;
    }
    wide = (unsigned long long)left[0] * (unsigned long long)right[0];
    if ((int)count <= 2)
    {
        dest[0] = (unsigned int)wide;
        if (count != 2)
            return;

        unsigned int high = (unsigned int)(wide >> 32);
        high = high + (left[1] * right[0]);
        high = high + (left[0] * right[1]);
        dest[1] = high;
        return;
    }

    unsigned int frame[0x10a] = {};
    unsigned int index = 1;
    unsigned int leftBase;
    unsigned int rightBase;
    unsigned int highPos;
    unsigned int lowPos;
    frame[0x88] = left[0];
    frame[0xc9] = right[0];
    lo = (unsigned int)wide;
    hi = (unsigned int)(wide >> 32);
    while (index != count)
    {
        unsigned int sum = lo + hi;
        unsigned int carryBit = (sum < lo) ? 1u : 0u;
        unsigned int limbL = left[index];
        unsigned int limbR = right[index];
        unsigned int prodLo;
        unsigned int prodHi;
        unsigned int sum2;
        unsigned int carry2;
        frame[index * 2 + 4u] = lo;
        frame[index * 2 + 5u] = 0;
        frame[0x88 + index] = limbL;
        frame[0xc9 + index] = limbR;
        index = index + 1;
        wide = (unsigned long long)limbL * (unsigned long long)limbR;
        prodLo = (unsigned int)wide;
        prodHi = (unsigned int)(wide >> 32);
        sum2 = sum + prodLo;
        carry2 = (sum2 < sum) ? 1u : 0u;
        lo = sum2;
        hi = carryBit + prodHi;
        hi = hi + carry2;
    }
    frame[count * 2 + 4u] = lo;
    frame[count * 2 + 5u] = 0;
    frame[count * 2 + 6u] = 0;
    frame[count * 2 + 7u] = 0;

    leftBase = frame[0x88];
    rightBase = frame[0xc9];
    highPos = count * 2 - 2u;
    lowPos = 0;
    for (;;)
    {
        unsigned int termL = Movie_FrameWord(frame, 0x220u + highPos * 2);
        unsigned int termR = Movie_FrameWord(frame, 0x324u + highPos * 2);
        unsigned int cross = (termL - leftBase) * (termR - rightBase);
        unsigned int next;
        frame[count * 2 + 5u] = frame[count * 2 + 5u] + cross;
        lowPos = lowPos + 2;
        for (;;)
        {
            unsigned int rawL = Movie_FrameWord(frame, 0x21cu + highPos * 2);
            unsigned int rawR = Movie_FrameWord(frame, 0x320u + highPos * 2);
            unsigned int leftDelta = rawL - leftBase;
            unsigned int leftMask = (rawL < leftBase) ? 0xffffffff : 0;
            unsigned int rightDelta = rawR - rightBase;
            unsigned int rightMask = (rawR < rightBase) ? 0xffffffff : 0;
            unsigned int absL = (leftDelta + leftMask) ^ leftMask;
            unsigned int absR = (rightDelta + rightMask) ^ rightMask;
            unsigned int pos = highPos + lowPos - 3 + (leftMask ^ rightMask);
            unsigned int prodLo;
            unsigned int prodHi;
            unsigned int cur;
            unsigned int nextLimb;
            unsigned int sum;
            unsigned int carry;
            wide = (unsigned long long)absL * (unsigned long long)absR;
            prodLo = (unsigned int)wide;
            prodHi = (unsigned int)(wide >> 32);
            cur = frame[pos + 6];
            nextLimb = frame[pos + 8];
            sum = cur + prodLo;
            carry = (sum < cur) ? 1u : 0u;
            frame[pos + 6] = sum;
            highPos = highPos - 2;
            do
            {
                unsigned long long step;
                pos = pos + 2;
                step = (unsigned long long)nextLimb + prodHi + carry;
                frame[pos + 6] = (unsigned int)step;
                carry = (unsigned int)(step >> 32);
                prodHi = 0;
                nextLimb = frame[pos + 8];
            }
            while (carry != 0);
            if (lowPos == highPos)
            {
                break;
            }
            leftBase = Movie_FrameWord(frame, 0x21cu + lowPos * 2);
            rightBase = Movie_FrameWord(frame, 0x320u + lowPos * 2);
        }
        leftBase = Movie_FrameWord(frame, 0x220u + lowPos * 2);
        rightBase = Movie_FrameWord(frame, 0x324u + lowPos * 2);
        next = lowPos + 2;
        highPos = (highPos ^ 0xfffffffe) + count * 2;
        if ((int)next >= (int)highPos)
        {
            break;
        }
    }

    if ((count & 1) != 0)
    {
        unsigned int half = count >> 1;
        unsigned int at = 6;
        unsigned int borrow = 0;
        unsigned int diff;
        unsigned int* out = dest;
        borrow = Movie_SubBorrow(frame[at], frame[at + 1], 0, &diff);
        do
        {
            unsigned int low;
            unsigned int high;
            unsigned int pair0 = frame[at + 2];
            unsigned int pair1 = frame[at + 3];
            unsigned int next0 = frame[at + 4];
            unsigned int next1 = frame[at + 5];
            out[0] = diff;
            out = out + 2;
            borrow = Movie_SubBorrow(pair0, pair1, borrow, &low);
            borrow = Movie_SubBorrow(next0, next1, borrow, &high);
            at = at + 4;
            half = half - 1;
            out[-1] = low;
            diff = high;
        }
        while (half != 0);
        out[0] = diff;
        return;
    }

    {
        unsigned int half = count >> 1;
        unsigned int fold = (frame[0x88 + half] - leftBase) * (frame[0xc9 + half] - rightBase);
        unsigned int at = 6;
        unsigned int borrow = 0;
        unsigned int first;
        unsigned int second;
        unsigned int* out = dest;
        borrow = Movie_SubBorrow(frame[at], frame[at + 1], 0, &first);
        borrow = Movie_SubBorrow(frame[at + 2], frame[at + 3], borrow, &second);
        half = half - 1;
        out[0] = first;
        do
        {
            unsigned int low;
            unsigned int high;
            unsigned int pair0 = frame[at + 4];
            unsigned int pair1 = frame[at + 5];
            unsigned int next0 = frame[at + 6];
            unsigned int next1 = frame[at + 7];
            out[1] = second;
            out = out + 2;
            borrow = Movie_SubBorrow(pair0, pair1, borrow, &low);
            borrow = Movie_SubBorrow(next0, next1, borrow, &high);
            at = at + 4;
            half = half - 1;
            out[0] = low;
            second = high;
        }
        while (half != 0);
        out[1] = second - fold;
    }
}

// 0x06ac8910
// Retail pairs limbs with SBB, then propagates the borrow. A cleared borrow copies
// the untouched tail when Dest is not Left. The final borrow is 0 or 1.
long __stdcall Movie_SubtractLimbsWide(unsigned int* left, int leftCount, unsigned int* right, int rightCount, int sum)
{
    unsigned int* diff = (unsigned int*)sum;
    unsigned int borrow = 0;
    int index = 0;
    int remain;
    if (rightCount != 0)
    {
        for (index = 0; index < rightCount; index = index + 1)
        {
            unsigned long long need = (unsigned long long)right[index] + borrow;
            unsigned int limb = left[index];
            diff[index] = limb - (unsigned int)need;
            borrow = (limb < need) ? 1u : 0u;
        }
    }
    remain = leftCount - rightCount;
    while (remain != 0)
    {
        unsigned int limb = left[index];
        diff[index] = limb - borrow;
        borrow = (limb < borrow) ? 1u : 0u;
        index = index + 1;
        remain = remain - 1;
        if (borrow == 0 && remain != 0)
        {
            break;
        }
    }
    if (remain == 0)
    {
        return (long)borrow;
    }
    if (diff == left)
        return 0;

    while (remain != 0)
    {
        diff[index] = left[index];
        index = index + 1;
        remain = remain - 1;
    }
    return 0;
}

// 0x06ac8a40
// The longer vector is the left operand of AddLimbs. A nonzero carry becomes one more limb.
unsigned int __stdcall Movie_AddLimbsLength(unsigned int* left, unsigned int leftCount, unsigned int* right, unsigned int rightCount, int dest)
{
    long carry;
    unsigned int length;
    if (leftCount < rightCount)
    {
        carry = AddLimbs(right, (int)rightCount, left, (int)leftCount, dest);
        length = rightCount;
    }
    else
    {
        carry = AddLimbs(left, (int)leftCount, right, (int)rightCount, dest);
        length = leftCount;
    }
    if (carry != 0)
    {
        ((unsigned int*)dest)[length] = (unsigned int)carry;
        length = length + 1;
    }
    return length;
}

// 0x06ac8d90
// The longer vector is scaled once per limb of the shorter. Carries land at Dest[LongCount + k].
void __stdcall Movie_MultiplySchoolbook(unsigned int* left, unsigned int leftCount, unsigned int* right, unsigned int rightCount, unsigned int* dest)
{
    unsigned int* shortLimbs;
    unsigned int* longLimbs;
    unsigned int shortCount;
    unsigned int longCount;
    unsigned int index;
    if (leftCount > rightCount)
    {
        longLimbs = left;
        shortLimbs = right;
        shortCount = rightCount;
        longCount = leftCount;
    }
    else
    {
        shortLimbs = left;
        longLimbs = right;
        shortCount = leftCount;
        longCount = rightCount;
    }
    if (shortCount == 0)
    {
        for (index = 0; index < longCount; index = index + 1)
        {
            dest[index] = 0;
        }
        return;
    }
    dest[longCount] = Movie_StoreScaledLimbs((int)longLimbs, shortLimbs[0], dest, (int)longCount);
    index = 1;
    while (index != shortCount)
    {
        dest[index + longCount] = Movie_AddScaledLimbs((int)longLimbs, shortLimbs[index], dest + index, (int)longCount);
        index = index + 1;
    }
}

// 0x06ac8e40
// Workspace is 0x808 bytes: slots of 0x100 hold the two operands and the two coefficients,
// the quotient sits at +0x400, and the remainder at +0x608. Status 0x27, 0x25, or 0x26.
// 0x06ac91ab returns the gcd length without freeing the block.
unsigned int __stdcall Movie_ExtendedEuclidLimbs(unsigned int* operandA, unsigned int countA, unsigned int* operandB, unsigned int countB, unsigned int* coefficient, unsigned int* quotientOut, unsigned int* gcd, unsigned int* product)
{
    unsigned int sigA;
    unsigned int sigB;
    unsigned int* block;
    unsigned int lens[4];
    unsigned int selector;
    unsigned int resultCount;
    unsigned int* saved;
    sigA = Movie_SignificantLimbs(operandA, countA);
    sigB = Movie_SignificantLimbs(operandB, countB);
    block = (unsigned int*)Movie_AllocateBlock(0x808);
    if (g_MovieGraphCode != 0 || block == 0)
    {
        if (coefficient != 0)
        {
            Movie_ZeroBytes(coefficient, countB << 2);
        }
        if (quotientOut != 0)
        {
            Movie_ZeroBytes(quotientOut, countA << 2);
        }
        if (product != 0)
        {
            Movie_ZeroBytes(product, (countA + countB) << 2);
        }
        if (block != 0)
        {
            Movie_FreeBlock(block);
        }
        return 0;
    }

    Movie_CopyLimbs(block, operandA, sigA);
    Movie_CopyLimbs(Movie_BlockAt(block, 0x100), operandB, sigB);
    lens[0] = sigA;
    lens[1] = sigB;
    if (sigA == 0 || sigB == 0)
    {
        g_MovieGraphCode = 0x27;
        resultCount = Movie_AddLimbsLength(operandA, sigA, operandB, sigB, (int)gcd);
        Movie_FreeBlock(block);
        return resultCount;
    }

    Movie_BlockAt(block, 0x200)[0] = 1;
    lens[2] = 1;
    lens[3] = 0;
    selector = (CompareLimbs((int)Movie_BlockAt(block, 0x100), sigB, (int)block, sigA) > 0) ? 1u : 0u;
    if (lens[1 - selector] != 0)
    {
        do
        {
            unsigned int other;
            unsigned int quotientWidth;
            unsigned int* dividend;
            unsigned int* divisor;
            int remainderLen;
            unsigned int quotientLen;
            unsigned int productWidth;
            unsigned int productLen;
            if (g_MovieGraphCode != 0)
            {
                break;
            }
            other = 1 - selector;
            quotientWidth = lens[selector] - lens[other] + 1;
            dividend = Movie_BlockSlot(block, selector);
            divisor = Movie_BlockSlot(block, other);
            remainderLen = Movie_DivideLimbs(
                dividend,
                lens[selector],
                divisor,
                (int)lens[other],
                0,
                (unsigned int)Movie_BlockAt(block, 0x400),
                Movie_BlockAt(block, 0x608));
            lens[selector] = (unsigned int)remainderLen;
            Movie_CopyLimbs(dividend, Movie_BlockAt(block, 0x608), (unsigned int)remainderLen);
            quotientLen = Movie_SignificantLimbs(Movie_BlockAt(block, 0x400), quotientWidth);
            Movie_MultiplySchoolbook(
                Movie_BlockAt(block, 0x400),
                quotientLen,
                Movie_BlockSlot(block, other + 2),
                lens[other + 2],
                Movie_BlockAt(block, 0x608));
            productWidth = lens[other + 2] + quotientLen;
            productLen = Movie_SignificantLimbs(Movie_BlockAt(block, 0x608), productWidth);
            lens[selector + 2] = Movie_AddLimbsLength(
                Movie_BlockAt(block, 0x608),
                productLen,
                Movie_BlockSlot(block, selector + 2),
                lens[selector + 2],
                (int)Movie_BlockSlot(block, selector + 2));
            selector = other;
        }
        while (lens[1 - selector] != 0);
    }

    resultCount = lens[selector];
    Movie_CopyLimbs(gcd, Movie_BlockSlot(block, selector), resultCount);
    saved = Movie_BlockSlot(block, 3 - selector);
    if (CompareLimbs((int)operandB, countB, (int)saved, (int)lens[3 - selector]) < 0)
    {
        g_MovieGraphCode = 0x25;
        return resultCount;
    }
    if (CompareLimbs((int)saved, lens[3 - selector], (int)Movie_BlockSlot(block, selector + 2), (int)lens[selector + 2]) < 0)
    {
        g_MovieGraphCode = 0x25;
        return resultCount;
    }

    Movie_ZeroBytes(Movie_BlockAt(block, 0x200u + lens[2] * 4), (countB - lens[2]) << 2);
    Movie_ZeroBytes(Movie_BlockAt(block, 0x300u + lens[3] * 4), (countB - lens[3]) << 2);
    if (selector == 0)
    {
        Movie_CopyLimbs(coefficient, Movie_BlockAt(block, 0x200), countB);
    }
    else
    {
        SubtractLimbs(Movie_BlockAt(block, 0x200), Movie_BlockAt(block, 0x300), (int)coefficient, (int)countB);
    }
    if (product != 0)
    {
        Movie_MultiplySchoolbook(operandA, countA, saved, countB, product);
    }
    if (quotientOut == 0)
    {
        Movie_FreeBlock(block);
        return resultCount;
    }

    SubtractLimbs(saved, coefficient, (int)saved, (int)countB);
    Movie_MultiplySchoolbook(operandA, countA, saved, countB, Movie_BlockAt(block, 0x608));
    AddLimbs(
        Movie_BlockAt(block, 0x608),
        (int)(countA + countB),
        gcd,
        (int)resultCount,
        (int)Movie_BlockAt(block, 0x608));
    if (Movie_DivideLimbs(
            Movie_BlockAt(block, 0x608),
            sigB + countA,
            operandB,
            (int)sigB,
            0,
            (unsigned int)Movie_BlockAt(block, 0x400),
            saved) != 0)
    {
        g_MovieGraphCode = 0x26;
    }
    Movie_CopyLimbs(quotientOut, Movie_BlockAt(block, 0x400), countA);
    Movie_FreeBlock(block);
    return resultCount;
}
