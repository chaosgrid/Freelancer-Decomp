// The limb and field helpers of the movie.dll crypto library: bit length, shifts, compare, add
// and subtract, the window table, shift-xor multiplication for binary fields and the binary gcd.
//
// Declared in Crypto.h.
//
// Retail: movie.dll, the limb and field helpers.

#include "Crypto.h"
#include "MovieFieldHolder.h"


#include <intrin.h>
#include <stddef.h>

// Helpers local to this file.
namespace
{
    // Powers of three consumed by FillWindowTable.
    const unsigned int g_PowersOfThree[8] =
    {
        0x00000001u, 0x00000003u, 0x00000009u, 0x0000001Bu,
        0x00000051u, 0x000000F3u, 0x000002D9u, 0x0000088Bu
    };

    // Twelve records of 7 dwords. The last record's product loop can write two dwords
    // past them, into the four spare dwords at the end.
    unsigned int g_WindowTable[12 * 7 + 4];
} // namespace

// Strip leading zero limbs, then scan the top limb. Result is the bit length.
// Retail: 0x06ac8d40
int __stdcall LimbBitLength(int limbs, int count)
{
    unsigned int* words = (unsigned int*)limbs;
    int left = count;
    unsigned int limb = 0;
    while (left != 0)
    {
        limb = words[left - 1];
        left = left - 1;
        if (limb != 0)
        {
            left = left + 1;
            break;
        }
    }
    if (left == 0)
    {
        return 0;
    }
    limb = words[left - 1];
    unsigned long bitIndex = 0;
    _BitScanReverse(&bitIndex, limb);
    unsigned int length = (unsigned int)left + 0x07ffffff;
    length = (length << 5) + bitIndex + 1;
    return (int)length;
}

// Shift limbs by a signed count in -32..32. Returns the spilled bits.
// Retail: 0x06ac8bd0
unsigned int __stdcall ShiftLimbs(unsigned int* source, unsigned int bitCount, unsigned int* dest, int count)
{
    int shift = (int)bitCount;
    int absShift = shift;
    int sign = absShift >> 31;
    absShift = (absShift ^ sign) - sign;
    if (absShift > 0x20)
    {
        g_MovieGraphCode = 0x28;
        return 0;
    }
    if (count == 0)
    {
        return 0;
    }
    if (shift > 0)
    {
        if (shift == 0x20)
        {
            unsigned int spilled = source[count - 1];
            int index = count - 1;
            while (index != 0)
            {
                dest[index] = source[index - 1];
                index = index - 1;
            }
            dest[0] = 0;
            return spilled;
        }
        unsigned int carry = 0;
        int left = count;
        unsigned int* cursor = source;
        unsigned int* out = dest;
        unsigned int inverse = (unsigned int)(0x20 - shift);
        while (left != 0)
        {
            unsigned int limb = *cursor++;
            unsigned int low = (limb << ((unsigned int)shift & 31)) | carry;
            carry = limb >> (inverse & 31);
            *out++ = low;
            left = left - 1;
        }
        return carry;
    }
    if (shift < 0)
    {
        if (shift == -0x20)
        {
            unsigned int spilled = source[0];
            if (count != 1)
            {
                int left = count - 1;
                unsigned int* cursor = source;
                unsigned int* out = dest;
                do
                {
                    cursor = cursor + 1;
                    out[0] = cursor[0];
                    out = out + 1;
                    left = left - 1;
                } while (left != 0);
            }
            dest[count - 1] = 0;
            return spilled;
        }
        unsigned int carry = 0;
        unsigned int amount = 0 - (unsigned int)shift;
        unsigned int* cursor = source + (count - 1);
        unsigned int* out = dest + (count - 1);
        int left = count;
        unsigned int cross = ((unsigned int)shift + 0x20) & 31u;
        while (left != 0)
        {
            unsigned int limb = *cursor--;
            unsigned int high = (limb >> (amount & 31)) | carry;
            carry = limb << cross;
            *out-- = high;
            left = left - 1;
        }
        return carry >> cross;
    }
    int left = count;
    unsigned int* from = source;
    unsigned int* to = dest;
    while (left != 0)
    {
        to[0] = from[0];
        from = from + 1;
        to = to + 1;
        left = left - 1;
    }
    return 0;
}

// Shift by an arbitrary bit count: bit shift, then a whole-limb slide.
// Retail: 0x06ac8b30
void __stdcall ShiftLimbsByBits(unsigned int* source, unsigned int bitCount, unsigned int* dest, unsigned int count)
{
    int shift = (int)bitCount;
    int wordShift;
    if (shift >= 0)
    {
        wordShift = (int)((unsigned int)shift >> 5);
    }
    else
    {
        unsigned int magnitude = 0 - (unsigned int)shift;
        magnitude = magnitude >> 5;
        wordShift = -(int)magnitude;
    }
    unsigned int bitShift = (unsigned int)(shift - (wordShift << 5));
    ShiftLimbs(source, bitShift, dest, (int)count);
    if (wordShift < 0)
    {
        unsigned int words = 0 - (unsigned int)wordShift;
        unsigned int index = 0;
        unsigned int* read = dest + words;
        if (count == 0)
        {
            return;
        }
        while (index != count)
        {
            unsigned int limb = 0;
            if (index + words < count)
            {
                limb = read[0];
            }
            dest[index] = limb;
            read = read + 1;
            index = index + 1;
        }
        return;
    }
    if (wordShift <= 0)
        return;

    unsigned int index = count - 1;
    if (index == 0xffffffff)
    {
        return;
    }
    while (index != 0xffffffff)
    {
        unsigned int limb = 0;
        if (index >= (unsigned int)wordShift)
        {
            limb = dest[index - (unsigned int)wordShift];
        }
        dest[index] = limb;
        index = index - 1;
    }
}

// Magnitude compare. 1 if left is greater, -1 if right is greater, 0 if equal.
// Retail: 0x06ac8a90
long __stdcall CompareLimbs(int left, unsigned int leftCount, int right, int rightCount)
{
    unsigned int* leftLimbs = (unsigned int*)left;
    unsigned int* rightLimbs = (unsigned int*)right;
    unsigned int leftLength = leftCount;
    unsigned int rightLength = (unsigned int)rightCount;
    unsigned int savedRight = rightLength;
    if (leftLength > rightLength)
    {
        do
        {
            if (leftLimbs[leftLength - 1] != 0)
            {
                return 1;
            }
            leftLength = leftLength - 1;
        } while (leftLength > rightLength);
    }
    if (rightLength > leftLength)
    {
        do
        {
            if (rightLimbs[savedRight - 1] != 0)
            {
                return -1;
            }
            savedRight = savedRight - 1;
        } while (savedRight > leftLength);
    }
    while (leftLength != 0)
    {
        unsigned int leftLimb = leftLimbs[leftLength - 1];
        unsigned int rightLimb = rightLimbs[leftLength - 1];
        if (leftLimb != rightLimb)
        {
            if (rightLimb < leftLimb)
            {
                return 1;
            }
            return -1;
        }
        leftLength = leftLength - 1;
    }
    return 0;
}

// Subtract count limbs. Returns the borrow.
// Retail: 0x06ac89d0
long __stdcall SubtractLimbs(unsigned int* minuend, unsigned int* subtrahend, int difference, int count)
{
    unsigned int* diff = (unsigned int*)difference;
    unsigned int borrow = 0;
    int index;
    if (count == 0)
    {
        return 0;
    }
    for (index = 0; index < count; index = index + 1)
    {
        unsigned long long need = (unsigned long long)subtrahend[index] + borrow;
        unsigned int limb = minuend[index];
        diff[index] = limb - (unsigned int)need;
        borrow = (limb < need) ? 1u : 0u;
    }
    return (long)borrow;
}

// Add rightCount limbs, then propagate the carry through left. Returns the carry.
// Retail: 0x06ac8500
long __stdcall AddLimbs(unsigned int* left, int leftCount, unsigned int* right, int rightCount, int sum)
{
    unsigned int* sumLimbs = (unsigned int*)sum;
    unsigned int carry = 0;
    int index = 0;
    if (rightCount != 0)
    {
        for (index = 0; index < rightCount; index = index + 1)
        {
            unsigned long long total = (unsigned long long)left[index] + (unsigned long long)right[index] + carry;
            sumLimbs[index] = (unsigned int)total;
            carry = (unsigned int)(total >> 32);
        }
    }
    int remain = leftCount - rightCount;
    while (remain != 0)
    {
        unsigned long long total = (unsigned long long)left[index] + carry;
        sumLimbs[index] = (unsigned int)total;
        carry = (unsigned int)(total >> 32);
        index = index + 1;
        remain = remain - 1;
        if (carry == 0 && remain != 0)
        {
            break;
        }
    }
    if (remain == 0)
    {
        return (long)carry;
    }
    if (sumLimbs == left)
        return 0;

    while (remain != 0)
    {
        sumLimbs[index] = left[index];
        index = index + 1;
        remain = remain - 1;
    }
    return 0;
}

// Normalize the leading limbs and store the reciprocal quotient plus the shift.
// Retail: 0x06ac54d0
void __stdcall StoreLeadingReciprocal(int limbs, unsigned int count, unsigned int* reciprocal)
{
    unsigned int* words = (unsigned int*)limbs;
    unsigned int top = words[count - 1];
    unsigned long bitIndex = 0;
    _BitScanReverse(&bitIndex, top);
    unsigned int shift = 0x20u - (bitIndex + 1);
    unsigned int mid = 0;
    unsigned int low = 0;
    if (count >= 2)
    {
        mid = words[count - 2];
    }
    if (count >= 3)
    {
        low = words[count - 3];
    }
    unsigned int shiftLess = (0x1f - shift) & 0x1fu;
    unsigned int norm = ((mid >> 1) >> shiftLess) | (top << (shift & 0x1f));
    unsigned int wide = ((low >> 1) >> shiftLess) | (mid << (shift & 0x1f));
    unsigned int quotient;
    unsigned int side;
    Movie_DivideDoubleWord(~wide, ~norm, norm, (int*)&quotient, (int*)&side);
    unsigned long long product = (unsigned long long)wide * (unsigned long long)quotient;
    if ((unsigned int)(product >> 32) > side)
    {
        quotient = quotient - 1;
    }
    unsigned int index = count - 1;
    unsigned int masked = (0xffffffff >> (shift & 0x1f)) - top;
    if (index != 0xffffffff)
    {
        unsigned int* cursor = words + index;
        for (;;)
        {
            if (masked >= quotient)
            {
                break;
            }
            unsigned int previous = 0;
            if (index != 0)
            {
                previous = cursor[-1];
            }
            unsigned int negPrevious = 0xffffffff - previous;
            unsigned int current = cursor[0];
            unsigned long long limbProduct = (unsigned long long)current * (unsigned long long)quotient;
            unsigned int productLow = (unsigned int)limbProduct;
            unsigned int productHigh = (unsigned int)(limbProduct >> 32);
            if (productHigh > masked || (productHigh == masked && productLow > negPrevious))
            {
                quotient = quotient - 1;
                break;
            }
            unsigned int diffLow = negPrevious - productLow;
            unsigned int borrow = (negPrevious < productLow) ? 1u : 0u;
            unsigned int diffHigh = masked - productHigh - borrow;
            if (diffHigh != 0 || diffLow >= quotient)
            {
                break;
            }
            masked = diffLow;
            cursor = cursor - 1;
            index = index - 1;
            if (index == 0xffffffff)
            {
                break;
            }
        }
    }
    reciprocal[0] = quotient;
    reciprocal[1] = shift;
}

// Fill the twelve window records: doubled widths, then products by 3^n.
// Retail: 0x06aca7d0
void __stdcall FillWindowTable(unsigned int width)
{
    unsigned int limit = width;
    if (width == 0)
    {
        limit = 4;
    }
    else if (width < 3 || width > 0xC)
    {
        g_MovieGraphCode = 0x2c;
    }
    unsigned int* record = g_WindowTable;
    unsigned int step = 1;
    for (;;)
    {
        unsigned int value = step;
        if ((int)(step - 4) >= 0)
        {
            value = record[-14] << 1;
        }
        unsigned int halvings = 0;
        unsigned int product = value;
        record[0] = value;
        if (value > limit)
        {
            do
            {
                product = product >> 1;
                halvings = halvings + 1;
            } while (product > limit);
        }
        record[1] = halvings;
        unsigned int factors = halvings + 1;
        unsigned int power = 0;
        while (factors != 0)
        {
            record[2 + power] = g_PowersOfThree[power] * product;
            power = power + 1;
            factors = factors - 1;
        }
        record = record + 7;
        step = step + 1;
        if (step - 1 == 0xC)
        {
            break;
        }
    }
}

// Walk the window table downward and keep the last slot whose width is >= limbCount.
// Retail: 0x06aca860
unsigned int* __stdcall FindWindowSlot(unsigned int limbCount)
{
    if (g_WindowTable[0] == 0)
    {
        FillWindowTable(0);
    }
    unsigned int* result = 0;
    unsigned int* cursor = g_WindowTable + (11 * 7);
    for (;;)
    {
        if (limbCount <= cursor[0])
        {
            result = cursor;
        }
        if (cursor == g_WindowTable)
        {
            break;
        }
        cursor = cursor - 7;
    }
    return result;
}

struct ShiftXorSide
{
    unsigned int Coefficient[64];
    unsigned int Value[64];
    unsigned int BitLength;
};

// Shift-and-XOR the longer side into the shorter until one bit length is zero.
// Retail: 0x06ac9d20
long __stdcall ReduceLimbsShiftXor(unsigned int* left, unsigned int leftBits, unsigned int* right, unsigned int rightBits, unsigned int* coefficient, unsigned int* remainder)
{
    unsigned int leftWords = (leftBits + 0x1f) >> 5;
    unsigned int rightWords = (rightBits + 0x1f) >> 5;
    unsigned int words = leftWords;
    if (leftWords <= rightWords)
    {
        words = rightWords;
    }
    unsigned int keepCoefficient = (coefficient != 0) ? 1u : 0u;
    if (words == 0 || words > 0x40)
    {
        return 0;
    }
    ShiftXorSide sides[2];
    unsigned int temp[64];
    unsigned int index;
    unsigned int side;
    for (index = 0; index < words; index = index + 1)
    {
        sides[0].Coefficient[index] = 0;
        sides[0].Value[index] = 0;
        sides[1].Coefficient[index] = 0;
        sides[1].Value[index] = 0;
    }
    sides[0].Coefficient[0] = sides[0].Coefficient[0] ^ 1;
    for (index = 0; index < leftWords; index = index + 1)
    {
        sides[0].Value[index] = left[index];
    }
    for (index = 0; index < rightWords; index = index + 1)
    {
        sides[1].Value[index] = right[index];
    }
    sides[0].BitLength = (unsigned int)LimbBitLength((int)left, (int)leftWords);
    sides[1].BitLength = (unsigned int)LimbBitLength((int)right, (int)rightWords);
    side = 0;
    for (;;)
    {
        unsigned int other = side ^ 1;
        if (sides[other].BitLength == 0)
        {
            break;
        }
        while (sides[other].BitLength <= sides[side].BitLength)
        {
            unsigned int diff = sides[side].BitLength - sides[other].BitLength;
            ShiftLimbsByBits(sides[other].Value, diff, temp, words);
            for (index = 0; index < words; index = index + 1)
            {
                sides[side].Value[index] = sides[side].Value[index] ^ temp[index];
            }
            sides[side].BitLength = (unsigned int)LimbBitLength((int)sides[side].Value, (int)words);
            if (keepCoefficient != 0)
            {
                ShiftLimbsByBits(sides[other].Coefficient, diff, temp, words);
                for (index = 0; index < words; index = index + 1)
                {
                    sides[side].Coefficient[index] = sides[side].Coefficient[index] ^ temp[index];
                }
            }
        }
        side = 1 - side;
    }
    if (remainder != 0)
    {
        for (index = 0; index < words; index = index + 1)
        {
            remainder[index] = sides[side].Value[index];
        }
    }
    if (coefficient != 0)
    {
        for (index = 0; index < rightWords; index = index + 1)
        {
            coefficient[index] = sides[side].Coefficient[index];
        }
    }
    return 1;
}

// Bit-serial shift-XOR multiply of left by right, reduced by modulus.
// Retail: 0x06ac9f60
long __stdcall MultiplyLimbsShiftXor(int left, int right, unsigned int* product, int modulus, unsigned int modulusBits)
{
    unsigned int words = (modulusBits + 0x1f) >> 5;
    int length = LimbBitLength(modulus, (int)((modulusBits >> 5) + 1));
    long fits = 0;
    unsigned int productLimbs[64];
    unsigned int index;
    if (length == (int)(modulusBits + 1))
    {
        fits = 1;
    }
    for (index = 0; index < words; index = index + 1)
    {
        productLimbs[index] = 0;
    }
    if (words != 0)
    {
        unsigned int bitIndex = modulusBits - 1;
        if (bitIndex != 0xffffffff)
        {
            unsigned int highWord = bitIndex >> 5;
            unsigned int highBit = bitIndex & 0x1f;
            unsigned int* leftLimbs = (unsigned int*)left;
            unsigned int* rightLimbs = (unsigned int*)right;
            unsigned int* modulusLimbs = (unsigned int*)modulus;
            do
            {
                unsigned int leftMask = 0u - (leftLimbs[bitIndex >> 5] >> (bitIndex & 0x1f) & 1);
                unsigned int highMask = 0u - (productLimbs[highWord] >> highBit & 1);
                unsigned int carry = 0;
                for (index = 0; index < words; index = index + 1)
                {
                    unsigned int limb = productLimbs[index];
                    unsigned int mixed = (rightLimbs[index] & leftMask) ^ (modulusLimbs[index] & highMask) ^ (limb << 1) ^ carry;
                    carry = limb >> 31;
                    productLimbs[index] = mixed;
                }
                unsigned int topMask = 0xffffffff >> ((words << 5) - modulusBits);
                productLimbs[words - 1] = productLimbs[words - 1] & topMask;
                bitIndex = bitIndex - 1;
            } while (bitIndex != 0xffffffff);
        }
    }
    for (index = 0; index < words; index = index + 1)
    {
        product[index] = productLimbs[index];
    }
    return fits;
}

// Seed the work buffer from the field, or hand the same buffers to Movie_LoadFieldOne.
// Retail: 0x06ac6bb0
long __stdcall SeedFieldWork(unsigned int* value, unsigned int* work, int* fieldHolder, unsigned int* upper)
{
    unsigned int* field = (unsigned int*)fieldHolder[0];
    unsigned int limbCount = field[0];
    if (Movie_FieldElementIsUnit((int)value, fieldHolder) != 0)
    {
        long step = Movie_LoadFieldOne(work, fieldHolder, upper);
        if (step != 0)
        {
            return 1;
        }
        return 0;
    }
    if (Movie_CopyFieldGroups(value, work, 2, (int*)field) == 0)
    {
        return 0;
    }
    if (Movie_CopyFieldGroups(((MovieField*)field)->One, work + (limbCount * 2), 1, (int*)field) == 0)
    {
        return 0;
    }
    if (Movie_ZeroFieldGroups(work + (limbCount * 3), 2, (int*)field) == 0)
    {
        return 0;
    }
    return 1;
}

// Multiply the value through the record's Left and Right.
// Retail: 0x06ac8010
long __stdcall MultiplyByFieldFactors(unsigned int* value, int* fieldHolder)
{
    MovieFieldRecord* record = (MovieFieldRecord*)fieldHolder;
    unsigned int* field = (unsigned int*)fieldHolder[0];
    unsigned int* high = value + field[0];
    unsigned int tempLow[64];
    unsigned int tempHigh[64];
    if (Movie_FieldElementIsUnit((int)value, fieldHolder) != 0)
    {
        return 1;
    }
    if (Movie_MultiplyFieldLimbs(value, value, tempLow, field) == 0)
    {
        return 0;
    }
    if (field[2] == 1)
    {
        if (Movie_AddFieldLimbs(tempLow, record->Left, tempLow, (int*)field) == 0)
        {
            return 0;
        }
        if (Movie_MultiplyFieldLimbs(value, tempLow, tempLow, field) == 0)
        {
            return 0;
        }
        if (Movie_AddFieldLimbs(tempLow, record->Right, tempLow, (int*)field) == 0)
        {
            return 0;
        }
        if (Movie_MultiplyFieldLimbs(high, high, tempHigh, field) == 0)
        {
            return 0;
        }
    }
    else
    {
        if (Movie_AddFieldLimbs(value, record->Left, tempHigh, (int*)field) == 0)
        {
            return 0;
        }
        if (Movie_MultiplyFieldLimbs(tempLow, tempHigh, tempLow, field) == 0)
        {
            return 0;
        }
        if (Movie_AddFieldLimbs(tempLow, record->Right, tempLow, (int*)field) == 0)
        {
            return 0;
        }
        if (Movie_AddFieldLimbs(high, value, tempHigh, (int*)field) == 0)
        {
            return 0;
        }
        if (Movie_MultiplyFieldLimbs(high, tempHigh, tempHigh, field) == 0)
        {
            return 0;
        }
    }
    if (Movie_FieldLimbsEqual((int)tempLow, (int)tempHigh, (int*)field) == 0)
    {
        return 0;
    }
    return 1;
}

// When the field kind is 1, copy the limbs at the field's Modulus into both halves. Otherwise
// zero both halves with Movie_ZeroFieldGroups.
// Retail: 0x06ac8190
long __stdcall StoreFieldUnit(unsigned int* dest, int* fieldHolder)
{
    unsigned int* field = (unsigned int*)fieldHolder[0];
    unsigned int limbCount = field[0];
    unsigned int index;
    if (field[2] == 1)
    {
        unsigned int* source = (unsigned int*)field[4];
        for (index = 0; index < limbCount; index = index + 1)
        {
            dest[index] = source[index];
        }
        for (index = 0; index < limbCount; index = index + 1)
        {
            dest[limbCount + index] = source[index];
        }
        return 1;
    }
    if (Movie_ZeroFieldGroups(dest, 2, (int*)field) != 0)
    {
        return 1;
    }
    return 0;
}

// Field multiply of left by right through scratch. The kind selects the factor chain.
// Retail: 0x06ac7210
long __stdcall MultiplyFieldLimbs(unsigned int* left, unsigned int* right, int* fieldHolder, unsigned int* scratch)
{
    MovieFieldRecord* record = (MovieFieldRecord*)fieldHolder;
    unsigned int* field = (unsigned int*)fieldHolder[0];
    unsigned int limbCount = field[0];
    unsigned int* leftOnce = left + limbCount;
    unsigned int* leftTwice = left + (limbCount * 2);
    unsigned int* rightOnce = right + limbCount;
    unsigned int* rightTwice = right + (limbCount * 2);
    if (Movie_FieldLimbsAreZero((int)leftTwice, (int*)field) != 0)
    {
        if (Movie_LoadFieldOne(right, fieldHolder, scratch) != 0)
        {
            return 1;
        }
        return 0;
    }
    if ((int)field[2] >= 2)
    {
        unsigned int* scratchOnce = scratch + limbCount;
        unsigned int* scratchTwice = scratch + (limbCount * 2);
        unsigned int* scratchThrice = scratch + (limbCount * 3);
        if (Movie_MultiplyFieldLimbs(left, left, scratch, field) == 0 ||
            Movie_MultiplyFieldLimbs(leftTwice, leftTwice, scratchOnce, field) == 0 ||
            Movie_MultiplyFieldLimbs(scratchOnce, scratchOnce, scratchTwice, field) == 0 ||
            Movie_MultiplyFieldLimbs(scratchTwice, scratchTwice, scratchTwice, field) == 0 ||
            Movie_MultiplyFieldLimbs(record->Right, scratchTwice, scratchTwice, field) == 0 ||
            Movie_MultiplyFieldLimbs(leftOnce, leftTwice, scratchThrice, field) == 0 ||
            Movie_AddFieldLimbs(scratch, scratchThrice, scratchThrice, (int*)field) == 0 ||
            Movie_MultiplyFieldLimbs(left, scratchOnce, rightTwice, field) == 0 ||
            Movie_MultiplyFieldLimbs(scratch, scratch, scratch, field) == 0 ||
            Movie_AddFieldLimbs(scratch, scratchTwice, right, (int*)field) == 0 ||
            Movie_MultiplyFieldLimbs(scratchTwice, rightTwice, scratchTwice, field) == 0 ||
            Movie_MultiplyFieldLimbs(scratchThrice, right, scratchThrice, field) == 0 ||
            Movie_AddFieldLimbs(scratchTwice, scratchThrice, rightOnce, (int*)field) == 0)
        {
            return 0;
        }
        return 1;
    }
    {
        unsigned int* scratchOnce = scratch + limbCount;
        unsigned int* scratchTwice = scratch + (limbCount * 2);
        unsigned int* scratchThrice = scratch + (limbCount * 3);
        unsigned int* scratchFour = scratch + (limbCount * 4);
        unsigned int* factor = (unsigned int*)field[4];
        if (Movie_MultiplyFieldLimbs(left, left, scratch, field) == 0 ||
            Movie_AddFieldLimbs(scratch, scratch, scratchThrice, (int*)field) == 0 ||
            Movie_AddFieldLimbs(scratch, scratchThrice, scratchThrice, (int*)field) == 0 ||
            Movie_MultiplyFieldLimbs(leftTwice, leftTwice, scratchTwice, field) == 0 ||
            Movie_MultiplyFieldLimbs(scratchTwice, scratchTwice, scratchTwice, field) == 0 ||
            Movie_MultiplyFieldLimbs(record->Left, scratchTwice, scratchTwice, field) == 0 ||
            Movie_AddFieldLimbs(scratchThrice, scratchTwice, scratchThrice, (int*)field) == 0 ||
            Movie_AddFieldLimbs(leftOnce, leftOnce, scratchFour, (int*)field) == 0 ||
            Movie_MultiplyFieldLimbs(scratchFour, leftTwice, rightTwice, field) == 0 ||
            Movie_MultiplyFieldLimbs(scratchFour, scratchFour, scratchFour, field) == 0 ||
            Movie_MultiplyFieldLimbs(left, scratchFour, scratchOnce, field) == 0 ||
            Movie_MultiplyFieldLimbs(scratchFour, scratchFour, scratchFour, field) == 0 ||
            Movie_MultiplyFieldLimbs(scratchThrice, scratchThrice, right, field) == 0 ||
            Movie_SubtractFieldLimbs(right, scratchOnce, right, (int*)field) == 0 ||
            Movie_SubtractFieldLimbs(right, scratchOnce, right, (int*)field) == 0 ||
            Movie_SubtractFieldLimbs(scratchOnce, right, scratchOnce, (int*)field) == 0 ||
            Movie_MultiplyFieldLimbs(scratchThrice, scratchOnce, rightOnce, field) == 0)
        {
            return 0;
        }
        Movie_ShiftModulo(scratchFour, -1, scratchFour, factor);
        if (Movie_SubtractFieldLimbs(rightOnce, scratchFour, rightOnce, (int*)field) == 0)
        {
            return 0;
        }
        return 1;
    }
}

// The block CollectSquaredRows allocates. Work receives the five groups SeedFieldWork writes;
// Upper is the scratch of the squarings.
struct MovieRowWorkspace
{
    unsigned int Base[0x40];   // one group: the unary result and the running product
    unsigned int Work[0x140];
    unsigned int Upper[0x280];
};

// For each row, square the work buffer, then keep the row or store the field unit.
// Retail: 0x06ac5d70
long __stdcall CollectSquaredRows(unsigned int* value, int squareSteps, int rowCount, void* table, void* fieldHolder)
{
    unsigned int* field = *(unsigned int**)fieldHolder;
    unsigned int limbCount = field[0];
    void* allocated = Movie_AllocateBlock(sizeof(MovieRowWorkspace));
    MovieRowWorkspace* workspace = (MovieRowWorkspace*)allocated;
    unsigned int* rows = 0;
    unsigned int* work = 0;
    unsigned int* upper = 0;
    long ok = 0;
    unsigned int hits = 0;
    if (g_MovieGraphCode == 0x2b)
    {
        workspace = 0;
    }
    else
    {
        unsigned int rowBytes = limbCount * (unsigned int)rowCount * 8;
        unsigned int* allocatedRows = (unsigned int*)Movie_AllocateBlock(rowBytes);
        if (g_MovieGraphCode == 0x2b)
        {
            rows = 0;
        }
        else
        {
            rows = allocatedRows;
            upper = workspace->Upper;
            work = workspace->Work;
            if (MultiplyByFieldFactors(value, (int*)fieldHolder) != 0 &&
                Movie_CopyFieldGroups(value, (unsigned int*)table, 2, (int*)field) != 0 &&
                SeedFieldWork(value, work, (int*)fieldHolder, upper) != 0)
            {
                ok = 1;
            }
        }
    }
    if ((unsigned int)rowCount >= 1)
    {
        unsigned int byteOne = limbCount * 4;
        unsigned int bytePair = limbCount * 8;
        unsigned int workAddress = (unsigned int)work;
        unsigned char* tableCursor = (unsigned char*)table + bytePair;
        unsigned char* rowCursor = (unsigned char*)rows;
        unsigned int left = (unsigned int)rowCount;
        do
        {
            int squares = squareSteps;
            if (squares != 0)
            {
                do
                {
                    if (ok != 0)
                    {
                        if (MultiplyFieldLimbs(work, work, (int*)fieldHolder, upper) != 0)
                        {
                            ok = 1;
                        }
                        else
                        {
                            ok = 0;
                        }
                    }
                    squares = squares - 1;
                } while (squares != 0);
            }
            if (Movie_FieldLimbsAreZero((int)(workAddress + bytePair), (int*)field) == 0)
            {
                hits = hits + 1;
                if (ok != 0)
                {
                    if (Movie_CopyFieldGroups(work, (unsigned int*)tableCursor, 2, (int*)field) != 0 &&
                        Movie_CopyFieldGroups((unsigned int*)(workAddress + bytePair), (unsigned int*)rowCursor, 1, (int*)field) != 0)
                    {
                        ok = 1;
                    }
                    else
                    {
                        ok = 0;
                    }
                }
            }
            else if (ok != 0)
            {
                if (StoreFieldUnit((unsigned int*)tableCursor, (int*)fieldHolder) != 0)
                {
                    ok = 1;
                }
                else
                {
                    ok = 0;
                }
            }
            rowCursor = rowCursor + byteOne;
            tableCursor = tableCursor + bytePair;
            left = left - 1;
        } while (left != 0);
        if (hits > (unsigned int)rowCount)
        {
            ok = 0;
        }
        else if (hits != 0)
        {
            unsigned int* second = (unsigned int*)((unsigned int)rows + limbCount * (unsigned int)rowCount * 4);
            unsigned int* base = workspace->Base;
            long flag = 0;
            unsigned int back;
            if (ok != 0)
            {
                if (Movie_CopyFieldGroups(rows, second, 1, (int*)field) != 0)
                {
                    flag = 1;
                }
            }
            if (hits != 1)
            {
                unsigned int* rowPtr = (unsigned int*)((unsigned char*)rows + byteOne);
                unsigned int* secondPtr = second;
                unsigned int step = hits - 1;
                unsigned int delta = (unsigned int)second - (unsigned int)rows;
                while (step != 0)
                {
                    if (flag != 0)
                    {
                        unsigned int* mixed = (unsigned int*)((unsigned int)rowPtr + delta);
                        if (Movie_MultiplyFieldLimbs(rowPtr, secondPtr, mixed, field) != 0)
                        {
                            flag = 1;
                        }
                        else
                        {
                            flag = 0;
                        }
                    }
                    rowPtr = (unsigned int*)((unsigned char*)rowPtr + byteOne);
                    secondPtr = (unsigned int*)((unsigned char*)secondPtr + byteOne);
                    step = step - 1;
                }
            }
            if (flag != 0)
            {
                unsigned int* tail = (unsigned int*)((unsigned char*)second + (hits - 1) * byteOne);
                if (Movie_FieldUnaryByKind(tail, base, field) != 0)
                {
                    flag = 1;
                }
                else
                {
                    flag = 0;
                }
            }
            back = hits - 1;
            if (back != 0)
            {
                unsigned int* high = (unsigned int*)((unsigned char*)second + (back - 1) * byteOne);
                unsigned int* low = (unsigned int*)((unsigned char*)rows + back * byteOne);
                unsigned int delta = (unsigned int)second - (unsigned int)rows;
                while (back != 0)
                {
                    if (flag != 0)
                    {
                        unsigned int* sum = (unsigned int*)((unsigned int)low + delta);
                        if (Movie_MultiplyFieldLimbs(base, high, sum, field) != 0 &&
                            Movie_MultiplyFieldLimbs(base, low, base, field) != 0)
                        {
                            flag = 1;
                        }
                        else
                        {
                            flag = 0;
                        }
                    }
                    high = (unsigned int*)((unsigned char*)high - byteOne);
                    low = (unsigned int*)((unsigned char*)low - byteOne);
                    back = back - 1;
                }
            }
            if (flag != 0 && Movie_CopyFieldGroups(base, second, 1, (int*)field) != 0)
            {
                ok = 1;
            }
            else
            {
                ok = 0;
            }
            if (hits != 0)
            {
                unsigned char* outPair = (unsigned char*)table + bytePair;
                unsigned char* outTriple = outPair + byteOne;
                unsigned int* secondCursor = second;
                unsigned int remain = hits;
                while (remain != 0)
                {
                    if (ok != 0)
                    {
                        if (Movie_MultiplyFieldLimbs(secondCursor, secondCursor, base, field) != 0 &&
                            Movie_MultiplyFieldLimbs((unsigned int*)outTriple, secondCursor, (unsigned int*)outTriple, field) != 0 &&
                            Movie_MultiplyFieldLimbs((unsigned int*)outTriple, base, (unsigned int*)outTriple, field) != 0 &&
                            Movie_MultiplyFieldLimbs((unsigned int*)outPair, base, (unsigned int*)outPair, field) != 0)
                        {
                            ok = 1;
                        }
                        else
                        {
                            ok = 0;
                        }
                    }
                    outPair = outPair + bytePair;
                    outTriple = outTriple + bytePair;
                    secondCursor = (unsigned int*)((unsigned char*)secondCursor + byteOne);
                    remain = remain - 1;
                }
            }
        }
    }
    if (workspace != 0)
    {
        Movie_FreeBlock(workspace);
    }
    if (rows != 0)
    {
        Movie_FreeBlock(rows);
    }
    return ok;
}

// Rewrite dest until it compares below source. The top limb comes from Movie_DrawBoundedLimb.
// Retail: 0x06ac8360
long __stdcall ReduceLimbsBelow(int source, unsigned char* dest, unsigned int count)
{
    unsigned int* reference = (unsigned int*)source;
    unsigned int* buffer = (unsigned int*)dest;
    unsigned int top = reference[count - 1];
    unsigned int index;
    if (count == 0 || top == 0)
    {
        g_MovieGraphCode = 0x2e;
        for (index = 0; index < count; index = index + 1)
        {
            buffer[index] = 0;
        }
        return 0;
    }
    for (;;)
    {
        long relation = 0;
        Movie_FillByteBuffer(dest, count * 4 - 4u);
        buffer[count - 1] = Movie_DrawBoundedLimb(0, top);
        index = count;
        while (index != 0)
        {
            unsigned int bufferLimb = buffer[index - 1];
            unsigned int referenceLimb = reference[index - 1];
            index = index - 1;
            if (bufferLimb == referenceLimb)
                continue;

            if (bufferLimb < referenceLimb)
            {
                relation = -1;
            }
            else
            {
                relation = 1;
            }
            break;
        }
        if (relation < 0)
        {
            return relation;
        }
    }
}

// Shift out factors of two and subtract until one window is zero.
// Retail: 0x06aca0f0
long __stdcall BinaryGcdLimbs(unsigned int* left, unsigned int* context, unsigned int* coefficient, unsigned int* result)
{
    unsigned int count = context[0x40];
    unsigned int keep = (coefficient != 0) ? 1u : 0u;
    unsigned int index = 1;
    unsigned int other = 0;
    int sign = 1;
    unsigned int* block = (unsigned int*)Movie_AllocateBlock(0x400);
    unsigned int cursor;
    if (block == 0)
    {
        if (result != 0)
        {
            for (cursor = 0; cursor < count; cursor = cursor + 1)
            {
                result[cursor] = 1;
            }
        }
        if (coefficient != 0)
        {
            for (cursor = 0; cursor < count; cursor = cursor + 1)
            {
                coefficient[cursor] = 0;
            }
        }
        return 0;
    }
    for (cursor = 0; cursor < count; cursor = cursor + 1)
    {
        block[0x40 + cursor] = left[cursor];
    }
    {
        unsigned int length = context[0x450];
        unsigned int* from = context + 0x410;
        for (cursor = 0; cursor < length; cursor = cursor + 1)
        {
            block[cursor] = from[cursor];
        }
        for (cursor = length; cursor < count; cursor = cursor + 1)
        {
            block[cursor] = 0;
        }
    }
    if (keep != 0)
    {
        if (context[0x44] == 0)
        {
            unsigned int* from = context + 0x451;
            for (cursor = 0; cursor < count; cursor = cursor + 1)
            {
                block[0xc0 + cursor] = from[cursor];
            }
        }
        else
        {
            Movie_ReduceModulo(context + 0x451, count, block + 0xc0, context);
        }
        for (cursor = 0; cursor < count; cursor = cursor + 1)
        {
            block[0x80 + cursor] = 0;
        }
    }
    if (count == 0 || ((~context[0] & 1) != 0) || ((~context[0x410] & 1) != 0))
    {
        g_MovieGraphCode = 0x16;
        sign = 0;
    }
    else
    {
        for (;;)
        {
            unsigned int* window = block + (index * 0x40);
            unsigned int leftLimbs = count;
            while (leftLimbs != 0)
            {
                unsigned int limb = window[leftLimbs - 1];
                leftLimbs = leftLimbs - 1;
                if (limb != 0)
                {
                    leftLimbs = leftLimbs + 1;
                    break;
                }
            }
            if (leftLimbs == 0)
            {
                break;
            }
            if ((~window[0] & 1) != 0)
            {
                unsigned int forced = window[0] | 0x80000000;
                unsigned long bit = 0;
                _BitScanForward(&bit, forced);
                if ((bit & 1) != 0)
                {
                    unsigned int probe = block[other * 0x40] + 1;
                    if ((probe & 4) != 0)
                    {
                        sign = -sign;
                    }
                }
                ShiftLimbs(window, 0 - bit, window, (int)count);
                if (keep != 0)
                {
                    unsigned int* coeff = block + ((index + 2) * 0x40u);
                    Movie_ShiftModulo(coeff, -(int)bit, coeff, context);
                }
            }
            else
            {
                unsigned int* otherWindow = block + (other * 0x40);
                long relation = 0;
                unsigned int probe = count;
                while (probe != 0)
                {
                    unsigned int currentLimb = window[probe - 1];
                    unsigned int otherLimb = otherWindow[probe - 1];
                    probe = probe - 1;
                    if (currentLimb == otherLimb)
                        continue;

                    if (currentLimb < otherLimb)
                    {
                        relation = -1;
                    }
                    else
                    {
                        relation = 1;
                    }
                    break;
                }
                if (relation < 0)
                {
                    unsigned int mixed = block[0x40] & block[0];
                    other = 1 - other;
                    index = 1 - index;
                    if ((mixed & 2) != 0)
                    {
                        sign = -sign;
                    }
                }
                {
                    unsigned int* minuend = block + (index * 0x40);
                    unsigned int* subtrahend = block + (other * 0x40);
                    SubtractLimbs(minuend, subtrahend, (int)minuend, (int)count);
                }
                if (keep != 0)
                {
                    unsigned int* leftCoeff = block + ((index + 2) * 0x40u);
                    unsigned int* rightCoeff = block + ((other + 2) * 0x40u);
                    Movie_SubtractModulo(leftCoeff, rightCoeff, leftCoeff, context);
                }
            }
        }
        {
            unsigned int one = 1;
            unsigned int* survivor = block + (other * 0x40);
            if (CompareLimbs((int)survivor, count, (int)&one, 1) != 0)
            {
                sign = 0;
            }
            if (result != 0)
            {
                for (cursor = 0; cursor < count; cursor = cursor + 1)
                {
                    result[cursor] = survivor[cursor];
                }
            }
            if (keep != 0)
            {
                unsigned int* coeff = block + ((other + 2) * 0x40u);
                for (cursor = 0; cursor < count; cursor = cursor + 1)
                {
                    coefficient[cursor] = coeff[cursor];
                }
            }
        }
    }
    Movie_FreeBlock(block);
    return (long)sign;
}

// The kind is the low 3 bits of context[0]. Every path squares output and
// returns 1 when that square equals input.
// Retail: 0x06aca470
unsigned int __stdcall SquareLimbByKind(unsigned int* input, unsigned int* output, unsigned int* context)
{
    unsigned int count = context[0x40];
    unsigned int ok = 1;
    unsigned int flag = 0;
    unsigned int* block = (unsigned int*)Movie_AllocateBlock(0x291c);
    unsigned int significant;
    unsigned int kind;
    if (block == 0)
    {
        unsigned int index;
        for (index = 0; index < count; index = index + 1)
        {
            output[index] = 0;
        }
        return 0;
    }
    significant = count;
    while (significant != 0)
    {
        unsigned int limb = input[significant - 1];
        significant = significant - 1;
        if (limb != 0)
        {
            significant = significant + 1;
            break;
        }
    }
    kind = context[0] & 7;
    if (significant == 0 || kind == 0 || kind == 2 || kind == 4 || kind == 6)
    {
        unsigned int index;
        if (significant != 0)
        {
            unsigned int two = 2;
            if (CompareLimbs((int)context, count, (int)&two, 1) != 0)
            {
                ok = 0;
                Movie_FreeBlock(block);
                return ok;
            }
        }
        for (index = 0; index < count; index = index + 1)
        {
            output[index] = input[index];
        }
    }
    else if (kind == 3 || kind == 7)
    {
        unsigned int* shifted = block + 0x140;
        ShiftLimbs(context, 0xfffffffe, shifted, (int)count);
        if (count != 0)
        {
            if (shifted[0] <= 0xfffffffe)
            {
                shifted[0] = shifted[0] + 1;
            }
            else
            {
                unsigned int one = 1;
                AddLimbs(shifted, (int)count, &one, 1, (int)shifted);
            }
        }
        Movie_ExponentiateByWindow(input, shifted, count, output, context);
    }
    else if (kind == 5)
    {
        unsigned int* shifted = block + 0x140;
        unsigned int* sum = block + 0x40;
        ShiftLimbs(context, 0xfffffffd, shifted, (int)count);
        Movie_AddModulo(input, input, sum, context);
        Movie_ExponentiateByWindow(sum, shifted, count, block, context);
        Movie_MultiplyModulo(input, block, sum, context, block + 0x180);
        Movie_MultiplyModulo(sum, block, block, context, block + 0x180);
        Movie_AddModulo(block, block, block, context);
        Movie_SubtractModulo(block, context + 0x451, block, context);
        Movie_MultiplyModulo(sum, block, output, context, block + 0x180);
    }
    else
    {
        unsigned int index;
        Movie_ShiftModulo(input, -2, block + 0x80, context);
        ShiftLimbs(context, 0xffffffff, block + 0x140, (int)count);
        block[0x140] = block[0x140] | 1;
        for (;;)
        {
            if (flag != 0)
            {
                Movie_FreeBlock(block);
                return ok;
            }
            ReduceLimbsBelow((int)context, (unsigned char*)block, count);
            LadderLucasModulo(block, block + 0x80, block + 0x140, count, block + 0xc0, block + 0x100, context);
            Movie_MultiplyModulo(block + 0x100, block + 0x100, block + 0x40, context, block + 0x180);
            if (g_MovieGraphCode != 0)
            {
                Movie_FreeBlock(block);
                return 0;
            }
            if (CompareLimbs((int)(block + 0x40), count, (int)input, (int)count) == 0)
            {
                for (index = 0; index < count; index = index + 1)
                {
                    output[index] = block[0x100 + index];
                }
                flag = 1;
            }
            else
            {
                Movie_SubtractModulo(context, context + 0x451, block, context);
                if (CompareLimbs((int)(block + 0xc0), count, (int)(context + 0x451), (int)count) != 0 &&
                    CompareLimbs((int)(block + 0xc0), count, (int)block, (int)count) != 0)
                {
                    Movie_FreeBlock(block);
                    return 0;
                }
            }
        }
    }
    Movie_MultiplyModulo(output, output, block + 0x40, context, block + 0x180);
    if (CompareLimbs((int)(block + 0x40), count, (int)input, (int)count) == 0)
    {
        ok = 1;
    }
    else
    {
        ok = 0;
    }
    Movie_FreeBlock(block);
    return ok;
}
