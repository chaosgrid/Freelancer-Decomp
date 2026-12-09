// The division and field-element helpers of the movie.dll crypto library: division by one limb,
// field-element add and negate, window slot bookkeeping, and drawing a random limb below a bound.
//
// Declared in Crypto.h.
//
// Retail: movie.dll, the field-element helpers.

#include "Crypto.h"
#include "MovieFieldHolder.h"


#include <intrin.h>

// One-limb division. A leading dividend limb below the divisor is the starting remainder
// and, when quotient is nonzero, a zero digit. A count below 2 with no reciprocal uses
// Movie_DivideDoubleWord. Otherwise the reciprocal (built by StoreLeadingReciprocal when
// absent) estimates each digit. The slow path's quotient slot keeps its previous value when
// Movie_DivideDoubleWord returns on status 9.
// Retail: 0x06ac52f0
unsigned int __stdcall Movie_DivideByLimb(unsigned int* dividend, unsigned int divisorLimb, unsigned int* reciprocal, unsigned int quotient, int dividendCount)
{
    unsigned int remainder = 0;
    int count = dividendCount;
    unsigned int* quotientLimbs = (unsigned int*)quotient;
    if (dividendCount != 0)
    {
        unsigned int top = dividend[dividendCount - 1];
        if (top < divisorLimb)
        {
            remainder = top;
            count = dividendCount - 1;
            if (quotient != 0)
            {
                quotientLimbs[count] = 0;
            }
        }
    }
    if (reciprocal == 0 && (unsigned int)count < 2)
    {
        if (count - 1 == -1)
            return remainder;

        int digitSlot = dividendCount;
        int index = count;
        do
        {
            unsigned int limb = dividend[index - 1];
            Movie_DivideDoubleWord(limb, remainder, divisorLimb, &digitSlot, (int*)&remainder);
            if (quotient != 0)
            {
                quotientLimbs[index - 1] = (unsigned int)digitSlot;
            }
            index = index - 1;
        }
        while (index != 0);
        return remainder;
    }
    unsigned int localReciprocal[2];
    unsigned int* inverse = reciprocal;
    if (inverse == 0)
    {
        StoreLeadingReciprocal((int)&divisorLimb, 1, localReciprocal);
        inverse = localReciprocal;
    }
    if (count - 1 == -1)
    {
        return remainder;
    }
    int index = count - 1;
    int left = count;
    do
    {
        unsigned int limb = dividend[index];
        unsigned int shift = inverse[1];
        unsigned int shiftBits = shift & 0x1f;
        unsigned int inverseShift = (0x1f - shift) & 0x1fu;
        unsigned int high = ((limb >> 1) >> inverseShift) | (remainder << shiftBits);
        unsigned int low = limb << shiftBits;
        unsigned int inverseLimb = inverse[0];
        unsigned long long wide = (unsigned long long)inverseLimb * (unsigned long long)high;
        wide = wide + (unsigned long long)low + ((unsigned long long)high << 32);
        if ((low & 0x80000000) != 0)
        {
            wide = wide + (unsigned long long)(inverseLimb >> 1);
        }
        unsigned int estimate = (unsigned int)(wide >> 32);
        unsigned int wrapped = 0xffffffff - estimate;
        unsigned int remainderGap = remainder - divisorLimb;
        unsigned long long step = (unsigned long long)divisorLimb * (unsigned long long)wrapped;
        step = step + (unsigned long long)limb + ((unsigned long long)remainderGap << 32);
        unsigned int stepLow = (unsigned int)step;
        unsigned int stepHigh = (unsigned int)(step >> 32);
        remainder = (stepHigh & divisorLimb) + stepLow;
        if (quotient != 0)
        {
            quotientLimbs[index] = stepHigh - wrapped;
        }
        index = index - 1;
        left = left - 1;
    }
    while (left != 0);
    return remainder;
}

// The field's One is the constant Movie_BindFieldHeader installs. Two copies, then three zero
// groups.
// Retail: 0x06ac7570
long __stdcall Movie_LoadFieldOne(unsigned int* work, int* fieldHolder, unsigned int* scratch)
{
    int* field = (int*)fieldHolder[0];
    int limbCount = field[0];
    unsigned int* constant = ((MovieField*)field)->One;
    (void)scratch;
    if (Movie_CopyFieldGroups(constant, work, 1, field) == 0)
    {
        return 0;
    }
    if (Movie_CopyFieldGroups(constant, work + limbCount, 1, field) == 0)
    {
        return 0;
    }
    if (Movie_ZeroFieldGroups(work + (limbCount * 2), 3, field) == 0)
    {
        return 0;
    }
    return 1;
}

// The unit path folds any nonzero StoreFieldUnit result to 1.
// Retail: 0x06ac75d0
long __stdcall Movie_ScalePairByTail(unsigned int* first, unsigned int* second, int* fieldHolder, unsigned int* scratch)
{
    int* field = (int*)fieldHolder[0];
    int limbCount = field[0];
    unsigned int* fieldWords = (unsigned int*)field;
    unsigned int* tail = first + (limbCount * 2);
    if (Movie_FieldLimbsAreZero((int)tail, field) != 0)
    {
        if (StoreFieldUnit(second, fieldHolder) != 0)
        {
            return 1;
        }
        return 0;
    }
    unsigned int* scratchHigh = scratch + limbCount;
    if (Movie_FieldUnaryByKind(tail, scratch, fieldWords) == 0)
    {
        return 0;
    }
    if (Movie_MultiplyFieldLimbs(scratch, scratch, scratchHigh, fieldWords) == 0)
    {
        return 0;
    }
    if (Movie_MultiplyFieldLimbs(first, scratchHigh, second, fieldWords) == 0)
    {
        return 0;
    }
    if (Movie_MultiplyFieldLimbs(scratch, scratchHigh, scratchHigh, fieldWords) == 0)
    {
        return 0;
    }
    if (Movie_MultiplyFieldLimbs(first + limbCount, scratchHigh, second + limbCount, fieldWords) == 0)
    {
        return 0;
    }
    return 1;
}

// Counters live at state[index * 0x81 + 0xC5]; a counter that is not positive is rejected.
// state[4] is the field holder passed to Movie_FieldElementIsUnit. state[2] > 0x12 (unsigned)
// runs Movie_AdvanceFieldRecordStates.
// Retail: 0x06ac7680
void __stdcall Movie_RecordWindowSumDiff(unsigned int* sumSlot, unsigned int* diffSlot, int first, int second, int* state)
{
    int* fieldHolder = (int*)state[4];
    if (state[0] == 0)
    {
        return;
    }
    if (first <= 0 || second <= 0 || first > state[3] || second > state[3])
    {
        state[0] = 0;
        return;
    }
    int* firstCounter = state + (first * 0x81 + 0xC5);
    if (*firstCounter <= 0)
    {
        state[0] = 0;
        return;
    }
    int* secondCounter = state + (second * 0x81 + 0xC5);
    if (*secondCounter <= 0)
    {
        state[0] = 0;
        return;
    }
    *firstCounter = *firstCounter - 1;
    *secondCounter = *secondCounter - 1;
    if (Movie_FieldElementIsUnit((int)sumSlot, fieldHolder) == 0)
    {
        if (Movie_FieldElementIsUnit((int)diffSlot, fieldHolder) == 0)
        {
            if ((unsigned int)state[2] > 0x12)
            {
                Movie_AdvanceFieldRecordStates(state);
            }
        }
    }
    Movie_AssignWindowSlot(sumSlot, diffSlot, first, state, 1);
    Movie_AssignWindowSlot(sumSlot, diffSlot, second, state, -1);
}

// The limb count is read before Movie_AllocateFieldRecord. A failed copy still writes the record
// header and increments the slot counter. The saved state[0] is replaced by 0/1 only on the
// record path. Early rejects leave state[0] unchanged.
// Retail: 0x06ac7760
void __stdcall Movie_AssignWindowSlot(unsigned int* first, unsigned int* second, int slot, int* state, int sign)
{
    int* fieldHolder = (int*)state[4];
    int* field = (int*)fieldHolder[0];
    int limbCount = field[0];
    int savedState = state[0];
    if (slot < 0 || slot > state[3] || savedState == 0)
    {
        return;
    }
    if (Movie_FieldElementIsUnit((int)first, fieldHolder) != 0)
    {
        Movie_CommitFieldSlot(second, slot, (unsigned int*)state, sign);
    }
    else if (Movie_FieldElementIsUnit((int)second, fieldHolder) != 0)
    {
        Movie_CommitFieldSlot(first, slot, (unsigned int*)state, 1);
    }
    else
    {
        int recordIndex = Movie_AllocateFieldRecord(state);
        unsigned char* record = (unsigned char*)state + (unsigned int)recordIndex * 0x410;
        unsigned int* pair = (unsigned int*)(record + 0x8418);
        int stored = 0;
        field = (int*)fieldHolder[0];
        if (Movie_CopyFieldGroups(first, pair, 2, field) != 0 &&
            Movie_CopyOrNegatePair(second, pair + (limbCount * 2), fieldHolder, sign) != 0)
        {
            stored = 1;
        }
        *(int*)(record + 0x8818) = 1;
        *(int*)(record + 0x881c) = 2;
        *(int*)(record + 0x8820) = slot;
        int counterIndex = slot * 0x81 + 0xC5;
        state[counterIndex] = (int)((unsigned int)state[counterIndex] + 1);
        savedState = stored;
    }
    if (state[0] != 0 && savedState != 0)
    {
        state[0] = 1;
        return;
    }
    state[0] = 0;
}

// Helpers local to this file.
namespace
{
    // Any nonzero value becomes 1.
    long Movie_Flag(long value)
    {
        if (value != 0)
        {
            return 1;
        }
        return 0;
    }

    // Kind 2/3 ending of Movie_AddFieldElements. The XOR runs even when the multiplies
    // returned 0, reading whatever the temporary buffers hold.
    // Retail: 0x06ac7a3d
    long Movie_MixBinaryElements(unsigned int* left, unsigned int* right, unsigned int* dest, unsigned int* fieldHolder, int* field, int count, unsigned int* tempA, unsigned int* tempB, unsigned int* tempC, int succeeded)
    {
        int keep = 0;
        unsigned int* fieldWords = (unsigned int*)field;
        if (succeeded != 0 && Movie_MultiplyFieldLimbs(tempB, tempB, tempA, fieldWords) != 0)
        {
            keep = 1;
        }
        if (count != 0)
        {
            unsigned int* holderWords = ((MovieFieldRecord*)fieldHolder)->Left;
            int index = 0;
            do
            {
                tempA[index] = tempA[index] ^ right[index] ^ holderWords[index] ^ tempB[index];
                index = index + 1;
            }
            while (index != count);
        }
        if (keep != 0 && Movie_MultiplyFieldLimbs(tempB, tempA, tempC, fieldWords) != 0)
        {
            keep = 1;
        }
        else
        {
            keep = 0;
        }
        if (count == 0)
        {
            return keep;
        }
        unsigned int* leftHigh = left + count;
        unsigned int* destHigh = dest + count;
        int index = 0;
        do
        {
            unsigned int low = left[index] ^ tempA[index];
            unsigned int high = leftHigh[index] ^ tempC[index] ^ low;
            destHigh[index] = high;
            dest[index] = low;
            index = index + 1;
        }
        while (index != count);
        return keep;
    }

    // Kind 1 ending of Movie_AddFieldElements, once the common product is in tempB.
    // Retail: 0x06ac7d67
    long Movie_FinishKind1Add(unsigned int* left, unsigned int* right, unsigned int* dest, int* field, int count, unsigned int* tempA, unsigned int* tempB, unsigned int* tempC)
    {
        unsigned int* fieldWords = (unsigned int*)field;
        unsigned int* leftHigh = left + count;
        unsigned int* destHigh = dest + count;
        if (Movie_MultiplyFieldLimbs(tempB, tempB, tempA, fieldWords) == 0)
        {
            return 0;
        }
        if (Movie_SubtractFieldLimbs(tempA, left, tempA, field) == 0)
        {
            return 0;
        }
        if (Movie_SubtractFieldLimbs(tempA, right, tempA, field) == 0)
        {
            return 0;
        }
        if (Movie_SubtractFieldLimbs(left, tempA, tempC, field) == 0)
        {
            return 0;
        }
        if (Movie_CopyFieldGroups(tempA, dest, 1, field) == 0)
        {
            return 0;
        }
        if (Movie_MultiplyFieldLimbs(tempB, tempC, tempA, fieldWords) == 0)
        {
            return 0;
        }
        if (Movie_SubtractFieldLimbs(tempA, leftHigh, destHigh, field) == 0)
        {
            return 0;
        }
        return 1;
    }
} // namespace

// Retail: 0x06ac78a0
long __stdcall Movie_AddFieldElements(unsigned int* left, unsigned int* right, unsigned int* dest, int sign, unsigned int* fieldHolder)
{
    int* field = (int*)fieldHolder[0];
    int kind = field[2];
    int kind23 = 0;
    int count;
    unsigned int* leftHigh;
    unsigned int* rightHigh;
    unsigned int tempA[64];
    unsigned int tempB[64];
    unsigned int tempC[64];
    int* holder = (int*)fieldHolder;
    if (kind == 2 || kind == 3)
    {
        kind23 = 1;
    }
    count = field[0];
    leftHigh = left + count;
    rightHigh = right + count;
    if (kind != 1 && kind23 == 0)
    {
        return 0;
    }
    if (sign != 1 && sign != -1)
    {
        if (kind23 == 0)
        {
            return 0;
        }
        return Movie_MixBinaryElements(left, right, dest, fieldHolder, field, count, tempA, tempB, tempC, 0);
    }
    if (Movie_FieldElementIsUnit((int)right, holder) != 0)
    {
        return Movie_Flag(Movie_CopyFieldGroups(left, dest, 2, field));
    }
    if (Movie_FieldElementIsUnit((int)left, holder) != 0)
    {
        if (sign == 1)
        {
            return Movie_Flag(Movie_CopyFieldGroups(right, dest, 2, field));
        }
        return Movie_Flag(Movie_NegateFieldPair(right, dest, holder));
    }
    if (sign == -1)
    {
        if (Movie_CopyFieldGroups(rightHigh, tempA, 1, field) == 0)
        {
            if (kind23 == 0)
            {
                return 0;
            }
            return Movie_MixBinaryElements(left, right, dest, fieldHolder, field, count, tempA, tempB, tempC, 0);
        }
    }
    else if (kind23 != 0)
    {
        if (Movie_AddFieldLimbs(right, rightHigh, tempA, field) == 0)
        {
            return Movie_MixBinaryElements(left, right, dest, fieldHolder, field, count, tempA, tempB, tempC, 0);
        }
    }
    else if (Movie_NegateFieldLimbs(rightHigh, tempA, field) == 0)
    {
        return 0;
    }
    if (Movie_FieldLimbsEqual((int)left, (int)right, field) != 0)
    {
        if (Movie_FieldLimbsEqual((int)leftHigh, (int)tempA, field) != 0)
        {
            return Movie_Flag(StoreFieldUnit(dest, holder));
        }
        if (kind23 == 0)
        {
            unsigned int* factor = ((MovieFieldRecord*)fieldHolder)->Left;
            if (Movie_AddFieldLimbs(leftHigh, leftHigh, tempA, field) == 0)
            {
                return 0;
            }
            if (Movie_MultiplyFieldLimbs(left, left, tempB, (unsigned int*)field) == 0)
            {
                return 0;
            }
            if (Movie_AddFieldLimbs(tempB, factor, tempC, field) == 0)
            {
                return 0;
            }
            if (Movie_AddFieldLimbs(tempB, tempC, tempC, field) == 0)
            {
                return 0;
            }
            if (Movie_AddFieldLimbs(tempB, tempC, tempC, field) == 0)
            {
                return 0;
            }
            if (Movie_MultiplyAfterUnary(tempC, tempA, tempB, (unsigned int*)field) == 0)
            {
                return 0;
            }
            return Movie_FinishKind1Add(left, right, dest, field, count, tempA, tempB, tempC);
        }
        if (Movie_MultiplyAfterUnary(leftHigh, left, tempB, (unsigned int*)field) == 0)
        {
            return Movie_MixBinaryElements(left, right, dest, fieldHolder, field, count, tempA, tempB, tempC, 0);
        }
        if (Movie_AddFieldLimbs(left, tempB, tempB, field) == 0)
        {
            return Movie_MixBinaryElements(left, right, dest, fieldHolder, field, count, tempA, tempB, tempC, 0);
        }
        return Movie_MixBinaryElements(left, right, dest, fieldHolder, field, count, tempA, tempB, tempC, 1);
    }
    if (Movie_AddFieldLimbs(leftHigh, tempA, tempC, field) == 0)
    {
        if (kind23 == 0)
        {
            return 0;
        }
        return Movie_MixBinaryElements(left, right, dest, fieldHolder, field, count, tempA, tempB, tempC, 0);
    }
    if (kind23 != 0 && Movie_AddFieldLimbs(tempC, right, tempC, field) == 0)
    {
        return Movie_MixBinaryElements(left, right, dest, fieldHolder, field, count, tempA, tempB, tempC, 0);
    }
    if (Movie_SubtractFieldLimbs(left, right, tempA, field) == 0)
    {
        if (kind23 == 0)
        {
            return 0;
        }
        return Movie_MixBinaryElements(left, right, dest, fieldHolder, field, count, tempA, tempB, tempC, 0);
    }
    if (Movie_MultiplyAfterUnary(tempC, tempA, tempB, (unsigned int*)field) == 0)
    {
        if (kind23 == 0)
        {
            return 0;
        }
        return Movie_MixBinaryElements(left, right, dest, fieldHolder, field, count, tempA, tempB, tempC, 0);
    }
    if (kind23 == 0)
    {
        return Movie_FinishKind1Add(left, right, dest, field, count, tempA, tempB, tempC);
    }
    return Movie_MixBinaryElements(left, right, dest, fieldHolder, field, count, tempA, tempB, tempC, 1);
}

// Kind 1 compares each half with the limbs at the field's Modulus from the top limb and rejects
// any difference. Any other kind returns 1 only when all 2*field[0] limbs are 0.
// Retail: 0x06ac7e60
long __stdcall Movie_FieldElementIsUnit(int limbs, int* fieldHolder)
{
    int* field = (int*)fieldHolder[0];
    int kind = field[2];
    int limbCount = field[0];
    unsigned int* words = (unsigned int*)limbs;
    int index;
    if (kind != 1)
    {
        index = limbCount + limbCount;
        while (index != 0)
        {
            unsigned int limb = words[index - 1];
            index = index - 1;
            if (limb != 0)
            {
                return 0;
            }
        }
        return 1;
    }
    unsigned int* reference = (unsigned int*)field[4];
    index = limbCount;
    while (index != 0)
    {
        unsigned int leftLimb = words[index - 1];
        unsigned int rightLimb = reference[index - 1];
        index = index - 1;
        if (leftLimb != rightLimb)
        {
            return 0;
        }
    }
    words = words + limbCount;
    index = limbCount;
    while (index != 0)
    {
        unsigned int leftLimb = words[index - 1];
        unsigned int rightLimb = reference[index - 1];
        index = index - 1;
        if (leftLimb != rightLimb)
        {
            return 0;
        }
    }
    return 1;
}

// Both call results are folded to 0 or 1. Only sign +1 and -1 match.
// Retail: 0x06ac7f20
long __stdcall Movie_CopyOrNegatePair(unsigned int* source, unsigned int* dest, int* fieldHolder, int sign)
{
    if (sign == 1)
    {
        return Movie_Flag(Movie_CopyFieldGroups(source, dest, 2, (int*)fieldHolder[0]));
    }
    if (sign == -1)
    {
        return Movie_Flag(Movie_NegateFieldPair(source, dest, fieldHolder));
    }
    return 0;
}

// A unit source copies its high half. Kind 1 otherwise negates the high half.
// Any other kind adds the low half to the high half. The low half is then copied.
// Retail: 0x06ac7f80
long __stdcall Movie_NegateFieldPair(unsigned int* source, unsigned int* dest, int* fieldHolder)
{
    int* field = (int*)fieldHolder[0];
    int limbCount = field[0];
    unsigned int* sourceHigh = source + limbCount;
    unsigned int* destHigh = dest + limbCount;
    long step;
    if (Movie_FieldElementIsUnit((int)source, fieldHolder) != 0)
    {
        step = Movie_CopyFieldGroups(sourceHigh, destHigh, 1, field);
    }
    else if (field[2] == 1)
    {
        step = Movie_NegateFieldLimbs(sourceHigh, destHigh, field);
    }
    else
    {
        step = Movie_AddFieldLimbs(source, sourceHigh, destHigh, field);
    }
    if (step == 0)
    {
        return 0;
    }
    if (Movie_CopyFieldGroups(source, dest, 1, field) == 0)
    {
        return 0;
    }
    return 1;
}

// Kind 1 builds 0x1B * right^3 and (left+left)^2, then left * that sum + the cube, and rejects a zero.
// Kinds 2 and 3 reject a zero right. Success copies both inputs over those temporaries.
// record[0] = fieldWords is stored before the copies and is left in place if a copy returns 0.
// Retail: 0x06ac8200
long __stdcall Movie_CommitFieldPair(unsigned int* left, unsigned int* right, unsigned int* fieldWords, unsigned int* record)
{
    int* field = (int*)fieldWords;
    int kind = field[2];
    unsigned int* low = ((MovieFieldRecord*)record)->Left;
    unsigned int* high = ((MovieFieldRecord*)record)->Right;
    if (kind == 1)
    {
        if (Movie_SetFieldFromSigned(0x1b, high, field) == 0)
        {
            return 0;
        }
        if (Movie_MultiplyFieldLimbs(high, right, high, fieldWords) == 0)
        {
            return 0;
        }
        if (Movie_MultiplyFieldLimbs(high, right, high, fieldWords) == 0)
        {
            return 0;
        }
        if (Movie_MultiplyFieldLimbs(high, right, high, fieldWords) == 0)
        {
            return 0;
        }
        if (Movie_AddFieldLimbs(left, left, low, field) == 0)
        {
            return 0;
        }
        if (Movie_MultiplyFieldLimbs(low, low, low, fieldWords) == 0)
        {
            return 0;
        }
        if (Movie_MultiplyThenAddField(left, low, high, low, fieldWords) == 0)
        {
            return 0;
        }
        if (Movie_FieldLimbsAreZero((int)low, field) != 0)
        {
            return 0;
        }
    }
    else if (kind <= 1 || kind > 3)
    {
        return 0;
    }
    else if (Movie_FieldLimbsAreZero((int)right, field) != 0)
    {
        return 0;
    }
    record[0] = (unsigned int)fieldWords;
    if (Movie_CopyFieldGroups(left, low, 1, field) == 0)
    {
        return 0;
    }
    if (Movie_CopyFieldGroups(right, high, 1, field) == 0)
    {
        return 0;
    }
    return 1;
}

// The shift comes from the highest set bit of (gap | 1), which cannot be zero.
// Movie_FillByteBuffer rewrites that dword until the top bits fit in the gap.
// Retail: 0x06ac8300
unsigned int __stdcall Movie_DrawBoundedLimb(unsigned int minuend, unsigned int subtrahend)
{
    unsigned int gap;
    unsigned int mixed;
    unsigned long bitIndex;
    unsigned int shift;
    unsigned int drawn;
    if (subtrahend < minuend)
    {
        g_MovieGraphCode = 0x2d;
        return minuend;
    }
    gap = subtrahend - minuend;
    mixed = gap | 1;
    bitIndex = 0;
    _BitScanReverse(&bitIndex, mixed);
    shift = 0x20u - ((unsigned int)bitIndex + 1);
    do
    {
        Movie_FillByteBuffer((unsigned char*)&mixed, 4);
        drawn = mixed >> shift;
    }
    while (drawn > gap);
    return drawn + minuend;
}

// CompareLimbs against the dword 1. A non-positive result, or a zero top limb, zeros dest and
// sets status 0x30. Otherwise ReduceLimbsBelow runs until dest has a nonzero limb.
// Retail: 0x06ac8410
void __stdcall Movie_FillRandomBelow(int source, void* dest, unsigned int count)
{
    unsigned int one = 1;
    unsigned int* words = (unsigned int*)dest;
    unsigned int index;
    if (CompareLimbs(source, count, (int)&one, 1) <= 0 || ((unsigned int*)source)[count - 1] == 0)
    {
        g_MovieGraphCode = 0x30;
        for (index = 0; index < count; index = index + 1)
        {
            words[index] = 0;
        }
        return;
    }
    do
    {
        ReduceLimbsBelow(source, (unsigned char*)dest, count);
        index = count;
        while (index != 0)
        {
            unsigned int limb = words[index - 1];
            index = index - 1;
            if (limb != 0)
            {
                return;
            }
        }
    }
    while (index == 0);
}

// Multiply, then add the buffer limb, then add the carry; the sum fits in 64 bits.
// Retail: 0x06ac8490
unsigned int __stdcall Movie_AddScaledLimbs(int source, unsigned int scale, unsigned int* buffer, int count)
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
        unsigned long long wide = (unsigned long long)limbs[index] * (unsigned long long)scale;
        wide = wide + buffer[index];
        wide = wide + carry;
        buffer[index] = (unsigned int)wide;
        carry = (unsigned int)(wide >> 32);
        index = index + 1;
        left = left - 1;
    }
    while (left != 0);
    return carry;
}

// An odd count adds one limb first; the rest goes two limbs per step. The second right limb of
// a pair is read before the first limb is stored. count 0 returns 0. The carry out is 0 or 1.
// Retail: 0x06ac85c0
long __stdcall Movie_AddLimbsCarry(unsigned int* left, unsigned int* right, int dest, int count)
{
    int steps;
    int half;
    unsigned int* cursor;
    unsigned int* rightPast;
    int delta;
    unsigned int sum;
    unsigned int other;
    unsigned int carry;
    unsigned long long wide;
    if (count == 0)
    {
        return 0;
    }
    steps = (int)(0 - (unsigned int)count);
    half = steps >> 1;
    cursor = left;
    rightPast = right + count;
    unsigned int* out = (unsigned int*)dest;
    (void)delta;
    sum = cursor[0];
    other = right[0];
    carry = 0;
    if ((steps & 1) != 0)
    {
        cursor = cursor + 1;
        wide = (unsigned long long)sum + other;
        sum = (unsigned int)wide;
        carry = (unsigned int)(wide >> 32);
        half = half + 1;
        if (half == 0)
        {
            *out = sum;
            return (long)carry;
        }
        *out++ = sum;
        sum = cursor[0];
        other = *(rightPast + (half * 2));
    }
    for (;;)
    {
        cursor = cursor + 2;
        wide = (unsigned long long)sum + other + carry;
        sum = (unsigned int)wide;
        carry = (unsigned int)(wide >> 32);
        other = *(rightPast + (half * 2) + 1);
        *out++ = sum;
        sum = cursor[-1];
        wide = (unsigned long long)sum + other + carry;
        sum = (unsigned int)wide;
        carry = (unsigned int)(wide >> 32);
        half = half + 1;
        if (half == 0)
        {
            break;
        }
        *out++ = sum;
        sum = cursor[0];
        other = *(rightPast + (half * 2));
    }
    *out = sum;
    return (long)carry;
}

// Subtracts the 64-bit product, then the running borrow; the negated high dword is the next borrow.
// Retail: 0x06ac8630
unsigned int __stdcall Movie_SubtractScaledLimbs(int source, unsigned int digit, unsigned int* buffer, int count)
{
    unsigned int* limbs = (unsigned int*)source;
    unsigned int borrow = 0;
    int left = count;
    int index = 0;
    if (count == 0)
    {
        return 0;
    }
    do
    {
        unsigned long long product = (unsigned long long)limbs[index] * (unsigned long long)digit;
        unsigned int productLow = (unsigned int)product;
        unsigned int productHigh = (unsigned int)(product >> 32);
        unsigned int bufferLimb = buffer[index];
        unsigned int diff = bufferLimb - productLow;
        unsigned int borrowBit = (bufferLimb < productLow) ? 1u : 0u;
        unsigned int high = 0 - productHigh - borrowBit;
        unsigned int borrowBit2 = (diff < borrow) ? 1u : 0u;
        diff = diff - borrow;
        high = high - borrowBit2;
        buffer[index] = diff;
        borrow = 0 - high;
        index = index + 1;
        left = left - 1;
    }
    while (left != 0);
    return borrow;
}
