// The fixed-size limb multiplication kernels of the movie.dll crypto library: multiply (or
// square) a run of one, two, three, four, six, eight or twelve limb numbers pair by pair.
//
// The carry helpers below reproduce the retail MUL, ADD and SBB sequences. Declared in
// Crypto.h.
//
// Retail: movie.dll, the limb multiply kernels.

#include "Crypto.h"
#include "Limbs.h"

// Carry helpers. A 32x32 unsigned MUL is the retail MUL; the high half is EDX.

// Helpers local to this file.
namespace
{
    unsigned int AddCarry(unsigned int left, unsigned int right, unsigned int carry, unsigned int* sum)
    {
        unsigned long long wide = (unsigned long long)left + (unsigned long long)right + (unsigned long long)carry;
        *sum = (unsigned int)wide;
        return (unsigned int)(wide >> 32);
    }

    void Product32(unsigned int left, unsigned int right, unsigned int* lo, unsigned int* hi)
    {
        unsigned long long wide = (unsigned long long)left * (unsigned long long)right;
        *lo = (unsigned int)wide;
        *hi = (unsigned int)(wide >> 32);
    }

    // SUB; SBB reg,reg; ADD; XOR. Sign is 0, or 0xFFFFFFFF when Left < Right.
    unsigned int AbsoluteWord(unsigned int left, unsigned int right, unsigned int* sign)
    {
        unsigned int difference;
        unsigned int borrow = SubBorrow(left, right, 0, &difference);
        unsigned int mask = 0 - borrow;
        unsigned int adjusted;
        AddCarry(difference, mask, 0, &adjusted);
        *sign = mask;
        return adjusted ^ mask;
    }

    // 1 when (LowA, HighA) < (LowB, HighB) as a little-endian 64-bit value.
    // Retail compares the high words first, then the low words (0x06acdd18, 0x06acdaf0).
    unsigned int HalfLess(unsigned int lowA, unsigned int highA, unsigned int lowB, unsigned int highB)
    {
        if (highA != highB)
        {
            return (highA < highB) ? 1u : 0u;
        }
        return (lowA < lowB) ? 1u : 0u;
    }
} // namespace

// 0x06acd4c0. Square body 0x06acd4cf, multiply body 0x06acd503.
void __stdcall MultiplyOneLimbPairs(unsigned int* left, unsigned int* right, unsigned int* product, unsigned int count)
{
    unsigned int index;
    unsigned int lo;
    unsigned int hi;
    if (left == right)
    {
        if (count == 0)
        {
            return;
        }
        for (index = 0; index < count; index = index + 1)
        {
            Product32(left[index], left[index], &lo, &hi);
            product[index * 2] = lo;
            product[index * 2 + 1u] = hi;
        }
        return;
    }
    if (count == 0)
    {
        return;
    }
    for (index = 0; index < count; index = index + 1)
    {
        Product32(left[index], right[index], &lo, &hi);
        product[index * 2] = lo;
        product[index * 2 + 1u] = hi;
    }
}

// Helpers local to this file.
namespace
{
    // Both limbs are loaded before the first store.
    // Retail: 0x06acd574
    void SquareTwoLimbs(unsigned int a0, unsigned int a1, unsigned int* product)
    {
        unsigned int lo00;
        unsigned int hi00;
        unsigned int lo01;
        unsigned int hi01;
        unsigned int mid;
        unsigned int carry;
        unsigned int crossHi;
        unsigned int out1;
        unsigned int hiCross;
        unsigned int lo11;
        unsigned int hi11;
        unsigned int sum;
        unsigned int high;
        unsigned int out2;
        unsigned int out3;
        Product32(a0, a0, &lo00, &hi00);
        Product32(a1, a0, &lo01, &hi01);
        carry = AddCarry(hi00, lo01, 0, &mid);
        AddCarry(hi01, 0, carry, &crossHi);
        carry = AddCarry(lo01, mid, 0, &out1);
        AddCarry(hi01, 0, carry, &hiCross);
        Product32(a1, a1, &lo11, &hi11);
        carry = AddCarry(lo11, hiCross, 0, &sum);
        AddCarry(hi11, 0, carry, &high);
        carry = AddCarry(sum, crossHi, 0, &out2);
        AddCarry(high, 0, carry, &out3);
        product[0] = lo00;
        product[1] = out1;
        product[2] = out2;
        product[3] = out3;
    }

    // b0*a0, b1*a0, b0*a1, b1*a1, folded into four limbs.
    // Retail: 0x06acd5f8
    void MultiplyTwoLimbs(unsigned int a0, unsigned int a1, unsigned int b0, unsigned int b1, unsigned int* product)
    {
        unsigned int lo00;
        unsigned int hi00;
        unsigned int loB1A0;
        unsigned int hiB1A0;
        unsigned int mixed;
        unsigned int carry;
        unsigned int crossHi;
        unsigned int loB0A1;
        unsigned int hiB0A1;
        unsigned int out1;
        unsigned int midHi;
        unsigned int lo11;
        unsigned int hi11;
        unsigned int sum;
        unsigned int high;
        unsigned int out2;
        unsigned int out3;
        Product32(b0, a0, &lo00, &hi00);
        Product32(b1, a0, &loB1A0, &hiB1A0);
        carry = AddCarry(loB1A0, hi00, 0, &mixed);
        AddCarry(hiB1A0, 0, carry, &crossHi);
        Product32(b0, a1, &loB0A1, &hiB0A1);
        carry = AddCarry(loB0A1, mixed, 0, &out1);
        AddCarry(hiB0A1, 0, carry, &midHi);
        Product32(b1, a1, &lo11, &hi11);
        carry = AddCarry(lo11, crossHi, 0, &sum);
        AddCarry(hi11, 0, carry, &high);
        carry = AddCarry(sum, midHi, 0, &out2);
        AddCarry(high, 0, carry, &out3);
        product[0] = lo00;
        product[1] = out1;
        product[2] = out2;
        product[3] = out3;
    }
} // namespace

// Retail: 0x06acd540
void __stdcall MultiplyTwoLimbPairs(unsigned int* left, unsigned int* right, unsigned int* product, unsigned int count)
{
    unsigned int index;
    if (left == right)
    {
        if (count == 0)
        {
            return;
        }
        for (index = 0; index < count; index = index + 1)
        {
            SquareTwoLimbs(left[index * 2], left[index * 2 + 1u], product + index * 4);
        }
        return;
    }
    if (count == 0)
    {
        return;
    }
    for (index = 0; index < count; index = index + 1)
    {
        MultiplyTwoLimbs(left[index * 2], left[index * 2 + 1u], right[index * 2], right[index * 2 + 1u], product + index * 4);
    }
}

// Helpers local to this file.
namespace
{
    // Reads are repeated after stores so an overlapping product sees them.
    // Retail: 0x06acd72c
    void SquareThreeLimbs(unsigned int* value, unsigned int* product)
    {
        unsigned int lo;
        unsigned int hi;
        unsigned int limb1;
        unsigned int limb2;
        unsigned int limb3;
        unsigned int carry;
        unsigned int a0;
        unsigned int a1;
        unsigned int a2;
        a0 = value[0];
        Product32(a0, a0, &lo, &hi);
        product[0] = lo;
        limb1 = hi;
        a1 = value[1];
        Product32(a1, a1, &lo, &hi);
        limb2 = lo;
        limb3 = hi;
        a0 = value[0];
        a1 = value[1];
        Product32(a0, a1, &lo, &hi);
        carry = AddCarry(limb1, lo, 0, &limb1);
        carry = AddCarry(limb2, hi, carry, &limb2);
        carry = AddCarry(limb3, 0, carry, &limb3);
        carry = AddCarry(limb1, lo, 0, &limb1);
        carry = AddCarry(limb2, hi, carry, &limb2);
        carry = AddCarry(limb3, 0, carry, &limb3);
        a2 = value[2];
        a0 = value[0];
        Product32(a2, a0, &lo, &hi);
        carry = AddCarry(limb2, lo, 0, &limb2);
        carry = AddCarry(limb3, hi, carry, &limb3);
        product[1] = limb1;
        limb1 = carry;
        carry = AddCarry(limb2, lo, 0, &limb2);
        carry = AddCarry(limb3, hi, carry, &limb3);
        carry = AddCarry(limb1, 0, carry, &limb1);
        a2 = value[2];
        a1 = value[1];
        Product32(a1, a2, &lo, &hi);
        carry = AddCarry(limb3, lo, 0, &limb3);
        carry = AddCarry(limb1, hi, carry, &limb1);
        product[2] = limb2;
        limb2 = carry;
        carry = AddCarry(limb3, lo, 0, &limb3);
        carry = AddCarry(limb1, hi, carry, &limb1);
        carry = AddCarry(limb2, 0, carry, &limb2);
        a2 = value[2];
        Product32(a2, a2, &lo, &hi);
        product[3] = limb3;
        carry = AddCarry(limb1, lo, 0, &limb1);
        carry = AddCarry(limb2, hi, carry, &limb2);
        product[4] = limb1;
        product[5] = limb2;
    }

    // 0x06acd7c8. Diagonal products, then (ai-aj)*(bi-bj).
    // ADC EAX, ESP at 0x06acd908 and SBB EAX, ESP at 0x06acd92a cancel, so each is a carry of 0.
    void MultiplyThreeLimbs(unsigned int* left, unsigned int* right, unsigned int* product)
    {
        unsigned int a0;
        unsigned int a1;
        unsigned int a2;
        unsigned int b0;
        unsigned int b1;
        unsigned int b2;
        unsigned int lo;
        unsigned int hi;
        unsigned int savedHi;
        unsigned int acc;
        unsigned int carry;
        unsigned int signA;
        unsigned int signB;
        unsigned int sign01;
        unsigned int sign12;
        unsigned int sign20;
        unsigned int p01Lo;
        unsigned int p01Hi;
        unsigned int p12Lo;
        unsigned int p12Hi;
        unsigned int p20Lo;
        unsigned int p20Hi;
        unsigned int absA;
        unsigned int absB;
        unsigned int borrow;
        unsigned int extension;
        unsigned int r1;
        unsigned int r2;
        unsigned int r3;
        unsigned int r4;
        unsigned int r5;
        a0 = left[0];
        b0 = right[0];
        Product32(a0, b0, &lo, &hi);
        product[0] = lo;
        acc = hi;
        a1 = left[1];
        b1 = right[1];
        Product32(a1, b1, &lo, &hi);
        carry = AddCarry(acc, lo, 0, &acc);
        savedHi = hi;
        a2 = left[2];
        b2 = right[2];
        carry = AddCarry(savedHi, 0, carry, &savedHi);
        product[3] = acc;
        Product32(a2, b2, &lo, &hi);
        carry = AddCarry(savedHi, lo, 0, &savedHi);
        r1 = product[0];
        carry = AddCarry(hi, 0, carry, &hi);
        carry = AddCarry(r1, acc, 0, &r1);
        carry = AddCarry(acc, savedHi, carry, &acc);
        product[4] = savedHi;
        carry = AddCarry(savedHi, hi, carry, &savedHi);
        product[5] = hi;
        product[1] = r1;
        r1 = product[0];
        carry = AddCarry(hi, 0, carry, &hi);
        carry = AddCarry(acc, r1, 0, &acc);
        r1 = product[3];
        product[2] = acc;
        carry = AddCarry(savedHi, r1, carry, &savedHi);
        r1 = product[4];
        r5 = product[5];
        product[3] = savedHi;
        carry = AddCarry(hi, r1, carry, &hi);
        a1 = left[1];
        carry = AddCarry(r5, 0, carry, &r5);
        a0 = left[0];
        product[4] = hi;
        product[5] = r5;

        b1 = right[1];
        b0 = right[0];
        absA = AbsoluteWord(a1, a0, &signA);
        absB = AbsoluteWord(b1, b0, &signB);
        sign01 = signA ^ signB;
        Product32(absA, absB, &p01Lo, &p01Hi);
        p01Lo ^= sign01;
        p01Hi ^= sign01;

        a2 = left[2];
        a1 = left[1];
        b2 = right[2];
        b1 = right[1];
        absA = AbsoluteWord(a2, a1, &signA);
        absB = AbsoluteWord(b2, b1, &signB);
        sign12 = signA ^ signB;
        Product32(absA, absB, &p12Lo, &p12Hi);
        p12Lo ^= sign12;
        p12Hi ^= sign12;

        a0 = left[0];
        a2 = left[2];
        b0 = right[0];
        b2 = right[2];
        r2 = product[2];
        absA = AbsoluteWord(a2, a0, &signA);
        absB = AbsoluteWord(b2, b0, &signB);
        sign20 = signA ^ signB;
        Product32(absA, absB, &p20Lo, &p20Hi);
        p20Lo ^= sign20;
        p20Hi ^= sign20;
        r3 = product[3];
        borrow = SubBorrow(p20Lo, sign20, 0, &p20Lo);
        borrow = SubBorrow(p20Hi, sign20, borrow, &p20Hi);
        r4 = product[4];
        extension = 0 - borrow;
        borrow = SubBorrow(r2, p20Lo, 0, &r2);
        borrow = SubBorrow(r3, p20Hi, borrow, &r3);
        r5 = product[5];
        borrow = SubBorrow(r4, extension, borrow, &r4);
        r1 = product[1];
        borrow = SubBorrow(r5, extension, borrow, &r5);

        carry = AddCarry(r1, sign01, 0, &r1);
        carry = AddCarry(r2, sign01, carry, &r2);
        carry = AddCarry(r3, sign12, carry, &r3);
        carry = AddCarry(r4, sign12, carry, &r4);
        AddCarry(r5, 0, carry, &r5);

        borrow = SubBorrow(r1, p01Lo, 0, &r1);
        borrow = SubBorrow(r2, p01Hi, borrow, &r2);
        product[1] = r1;
        borrow = SubBorrow(r3, p12Lo, borrow, &r3);
        product[2] = r2;
        borrow = SubBorrow(r4, p12Hi, borrow, &r4);
        SubBorrow(r5, 0, borrow, &r5);
        product[3] = r3;
        product[4] = r4;
        product[5] = r5;
    }
} // namespace

// Retail: 0x06acd6e0
void __stdcall MultiplyThreeLimbPairs(unsigned int* left, unsigned int* right, unsigned int* product, unsigned int count)
{
    unsigned int index;
    if (count == 0)
    {
        return;
    }
    if (left == right)
    {
        for (index = 0; index < count; index = index + 1)
        {
            SquareThreeLimbs(left + index * 3, product + index * 6);
        }
        return;
    }
    for (index = 0; index < count; index = index + 1)
    {
        MultiplyThreeLimbs(left + index * 3, right + index * 3, product + index * 6);
    }
}

// Helpers local to this file.
namespace
{
    // Square four limbs into eight.
    // Retail: 0x06acd9a9
    void SquareFourLimbs(unsigned int* value, unsigned int* product)
    {
        unsigned int lo;
        unsigned int hi;
        unsigned int acc0;
        unsigned int acc1;
        unsigned int acc2;
        unsigned int acc3;
        unsigned int carry;
        unsigned int a0;
        unsigned int a1;
        unsigned int a2;
        unsigned int a3;
        unsigned int savedA3;
        unsigned int r6;
        unsigned int r7;
        unsigned int diffLo;
        unsigned int diffHi;
        unsigned int sign;
        unsigned int borrow;
        unsigned int sq0;
        unsigned int sq1;
        unsigned int sq2;
        unsigned int sq3;
        unsigned int crossLo;
        unsigned int crossHi;
        a0 = value[0];
        Product32(a0, a0, &lo, &hi);
        product[0] = lo;
        acc1 = hi;
        acc0 = 0;
        a0 = value[0];
        a1 = value[1];
        Product32(a0, a1, &lo, &hi);
        carry = AddCarry(acc1, lo, 0, &acc1);
        carry = AddCarry(acc0, hi, carry, &acc0);
        carry = AddCarry(acc1, lo, 0, &acc1);
        carry = AddCarry(acc0, hi, carry, &acc0);
        product[1] = acc1;
        acc2 = carry;
        a1 = value[1];
        Product32(a1, a1, &lo, &hi);
        carry = AddCarry(acc0, lo, 0, &acc0);
        a2 = value[2];
        carry = AddCarry(acc2, hi, carry, &acc2);
        acc3 = 0;
        Product32(a2, a2, &lo, &hi);
        carry = AddCarry(acc0, lo, 0, &acc0);
        a2 = value[2];
        carry = AddCarry(acc2, hi, carry, &acc2);
        a3 = value[3];
        acc3 = carry;
        savedA3 = a3;
        Product32(a2, a3, &lo, &hi);
        carry = AddCarry(acc2, lo, 0, &acc2);
        carry = AddCarry(acc3, hi, carry, &acc3);
        carry = AddCarry(acc2, lo, 0, &acc2);
        carry = AddCarry(acc3, hi, carry, &acc3);
        acc1 = carry;
        Product32(savedA3, savedA3, &lo, &hi);
        carry = AddCarry(lo, acc3, 0, &lo);
        acc3 = product[0];
        carry = AddCarry(hi, acc1, carry, &hi);
        carry = AddCarry(acc3, acc0, 0, &acc3);
        product[2] = acc3;
        acc3 = product[1];
        carry = AddCarry(acc3, acc2, carry, &acc3);
        carry = AddCarry(acc0, lo, carry, &acc0);
        product[3] = acc3;
        carry = AddCarry(acc2, hi, carry, &acc2);
        product[4] = acc0;
        carry = AddCarry(lo, 0, carry, &lo);
        product[5] = acc2;
        carry = AddCarry(hi, 0, carry, &hi);
        r6 = lo;
        r7 = hi;
        a0 = value[0];
        a2 = value[2];
        a1 = value[1];
        a3 = value[3];
        borrow = SubBorrow(a0, a2, 0, &diffLo);
        borrow = SubBorrow(a1, a3, borrow, &diffHi);
        product[7] = r7;
        sign = 0 - borrow;
        product[6] = r6;
        diffLo ^= sign;
        diffHi ^= sign;
        borrow = SubBorrow(diffLo, sign, 0, &diffLo);
        borrow = SubBorrow(diffHi, sign, borrow, &diffHi);
        Product32(diffLo, diffLo, &sq0, &sq1);
        Product32(diffLo, diffHi, &crossLo, &crossHi);
        carry = AddCarry(sq1, crossLo, 0, &sq1);
        sq2 = 0;
        carry = AddCarry(sq2, crossHi, carry, &sq2);
        carry = AddCarry(sq1, crossLo, 0, &sq1);
        carry = AddCarry(sq2, crossHi, carry, &sq2);
        sq3 = carry;
        Product32(diffHi, diffHi, &lo, &hi);
        carry = AddCarry(sq2, lo, 0, &sq2);
        carry = AddCarry(sq3, hi, carry, &sq3);
        a0 = product[2];
        borrow = SubBorrow(a0, sq0, 0, &a0);
        a1 = product[3];
        product[2] = a0;
        borrow = SubBorrow(a1, sq1, borrow, &a1);
        a2 = product[4];
        borrow = SubBorrow(a2, sq2, borrow, &a2);
        product[3] = a1;
        a3 = product[5];
        product[4] = a2;
        borrow = SubBorrow(a3, sq3, borrow, &a3);
        r6 = product[6];
        r7 = product[7];
        borrow = SubBorrow(r6, 0, borrow, &r6);
        borrow = SubBorrow(r7, 0, borrow, &r7);
        product[5] = a3;
        product[6] = r6;
        product[7] = r7;
    }

    // 0x06acdb14 and 0x06acdd72. Product of two positive 64-bit halves, then the
    // absolute (hi-lo) cross is subtracted out of limbs 1..3. EDI on that subtract
    // is added back by the following ADC, so it contributes only a carry.
    void ProductOfHalves(unsigned int diffA0, unsigned int diffA1, unsigned int diffB0, unsigned int diffB1, unsigned int* piece0, unsigned int* piece1, unsigned int* piece2, unsigned int* piece3)
    {
        unsigned int lo;
        unsigned int hi;
        unsigned int lo2;
        unsigned int hi2;
        unsigned int sum;
        unsigned int carry;
        unsigned int p0;
        unsigned int p1;
        unsigned int p2;
        unsigned int p3;
        unsigned int signA;
        unsigned int signB;
        unsigned int sign;
        unsigned int absA;
        unsigned int absB;
        unsigned int crossLo;
        unsigned int crossHi;
        unsigned int borrow;
        unsigned int adjusted;
        Product32(diffB0, diffA0, &lo, &hi);
        p0 = lo;
        Product32(diffB1, diffA1, &lo2, &hi2);
        carry = AddCarry(lo2, hi, 0, &sum);
        carry = AddCarry(hi2, 0, carry, &hi);
        carry = AddCarry(p0, sum, 0, &p1);
        carry = AddCarry(sum, hi, carry, &p2);
        AddCarry(hi, 0, carry, &p3);
        absA = AbsoluteWord(diffA1, diffA0, &signA);
        absB = AbsoluteWord(diffB1, diffB0, &signB);
        sign = signA ^ signB;
        Product32(absA, absB, &crossLo, &crossHi);
        crossLo ^= sign;
        crossHi ^= sign;
        borrow = SubBorrow(p1, crossLo, 0, &p1);
        borrow = SubBorrow(p2, crossHi, borrow, &adjusted);
        borrow = SubBorrow(p3, 0, borrow, &p3);
        carry = AddCarry(p1, sign, 0, &p1);
        carry = AddCarry(sign, adjusted, carry, &p2);
        AddCarry(p3, 0, carry, &p3);
        *piece0 = p0;
        *piece1 = p1;
        *piece2 = p2;
        *piece3 = p3;
    }

    // 0x06acdb00 adds the half product at limb 2. 0x06acdd5e subtracts it.
    void ApplyHalfProduct(unsigned int* product, unsigned int diffA0, unsigned int diffA1, unsigned int diffB0, unsigned int diffB1, unsigned int subtract)
    {
        unsigned int piece0;
        unsigned int piece1;
        unsigned int piece2;
        unsigned int piece3;
        unsigned int limb2;
        unsigned int limb3;
        unsigned int limb4;
        unsigned int limb5;
        unsigned int limb6;
        unsigned int limb7;
        unsigned int carry;
        ProductOfHalves(diffA0, diffA1, diffB0, diffB1, &piece0, &piece1, &piece2, &piece3);
        limb2 = product[2];
        limb3 = product[3];
        if (subtract != 0)
        {
            carry = SubBorrow(limb2, piece0, 0, &limb2);
            carry = SubBorrow(limb3, piece1, carry, &limb3);
            limb4 = product[4];
            product[2] = limb2;
            product[3] = limb3;
            carry = SubBorrow(limb4, piece2, carry, &limb4);
            limb5 = product[5];
            carry = SubBorrow(limb5, piece3, carry, &limb5);
            limb6 = product[6];
            limb7 = product[7];
            product[4] = limb4;
            carry = SubBorrow(limb6, 0, carry, &limb6);
            carry = SubBorrow(limb7, 0, carry, &limb7);
            product[5] = limb5;
            product[6] = limb6;
            product[7] = limb7;
            return;
        }
        carry = AddCarry(limb2, piece0, 0, &limb2);
        carry = AddCarry(limb3, piece1, carry, &limb3);
        limb4 = product[4];
        product[2] = limb2;
        product[3] = limb3;
        carry = AddCarry(limb4, piece2, carry, &limb4);
        limb5 = product[5];
        limb6 = product[6];
        limb7 = product[7];
        product[4] = limb4;
        carry = AddCarry(limb5, piece3, carry, &limb5);
        carry = AddCarry(limb6, 0, carry, &limb6);
        carry = AddCarry(limb7, 0, carry, &limb7);
        product[5] = limb5;
        product[6] = limb6;
        product[7] = limb7;
    }

    // One 2-limb product used inside the 4-limb multiply. Stores are interleaved
    // with the second read of each limb (0x06acdbcf and 0x06acdc50).
    void PlaceTwoByTwo(unsigned int* left, unsigned int* right, unsigned int* product)
    {
        unsigned int lo;
        unsigned int hi;
        unsigned int a0;
        unsigned int a1;
        unsigned int b0;
        unsigned int b1;
        unsigned int sum;
        unsigned int carry;
        unsigned int limb3;
        unsigned int signA;
        unsigned int signB;
        unsigned int sign;
        unsigned int absA;
        unsigned int absB;
        unsigned int crossLo;
        unsigned int crossHi;
        unsigned int borrow;
        unsigned int mid;
        a0 = left[0];
        b0 = right[0];
        Product32(a0, b0, &lo, &hi);
        a1 = left[1];
        b1 = right[1];
        Product32(a1, b1, &crossLo, &crossHi);
        carry = AddCarry(crossLo, hi, 0, &sum);
        product[0] = lo;
        carry = AddCarry(crossHi, 0, carry, &crossHi);
        carry = AddCarry(lo, sum, 0, &mid);
        carry = AddCarry(sum, crossHi, carry, &sum);
        product[1] = mid;
        carry = AddCarry(crossHi, 0, carry, &limb3);
        product[2] = sum;
        b1 = right[1];
        b0 = right[0];
        product[3] = limb3;
        absB = AbsoluteWord(b1, b0, &signB);
        a0 = left[0];
        a1 = left[1];
        absA = AbsoluteWord(a1, a0, &signA);
        sign = signA ^ signB;
        Product32(absB, absA, &crossLo, &crossHi);
        crossLo ^= sign;
        crossHi ^= sign;
        mid = product[1];
        borrow = SubBorrow(mid, crossLo, 0, &mid);
        sum = product[2];
        borrow = SubBorrow(sum, crossHi, borrow, &sum);
        limb3 = product[3];
        borrow = SubBorrow(limb3, 0, borrow, &limb3);
        carry = AddCarry(mid, sign, 0, &mid);
        carry = AddCarry(sign, sum, carry, &sum);
        carry = AddCarry(limb3, 0, carry, &limb3);
        product[1] = mid;
        product[2] = sum;
        product[3] = limb3;
    }

    // Low pair, high pair folded into it, then the half-difference product.
    // Retail: 0x06acdbcf
    void MultiplyFourLimbs(unsigned int* left, unsigned int* right, unsigned int* product)
    {
        unsigned int a0;
        unsigned int a1;
        unsigned int a2;
        unsigned int a3;
        unsigned int b0;
        unsigned int b1;
        unsigned int b2;
        unsigned int b3;
        unsigned int lo;
        unsigned int hi;
        unsigned int sum;
        unsigned int carry;
        unsigned int limb3;
        unsigned int signA;
        unsigned int signB;
        unsigned int sign;
        unsigned int absA;
        unsigned int absB;
        unsigned int crossLo;
        unsigned int crossHi;
        unsigned int borrow;
        unsigned int mid;
        unsigned int r4;
        unsigned int fold0;
        unsigned int fold1;
        unsigned int highLess;
        unsigned int diffA0;
        unsigned int diffA1;
        unsigned int diffB0;
        unsigned int diffB1;
        PlaceTwoByTwo(left, right, product);

        a2 = left[2];
        b2 = right[2];
        Product32(a2, b2, &lo, &hi);
        a3 = left[3];
        b3 = right[3];
        Product32(a3, b3, &crossLo, &crossHi);
        carry = AddCarry(crossLo, hi, 0, &sum);
        product[4] = lo;
        carry = AddCarry(crossHi, 0, carry, &crossHi);
        carry = AddCarry(lo, sum, 0, &mid);
        carry = AddCarry(sum, crossHi, carry, &sum);
        product[5] = mid;
        carry = AddCarry(crossHi, 0, carry, &limb3);
        product[6] = sum;
        b3 = right[3];
        b2 = right[2];
        product[7] = limb3;
        absB = AbsoluteWord(b3, b2, &signB);
        a2 = left[2];
        a3 = left[3];
        absA = AbsoluteWord(a3, a2, &signA);
        sign = signA ^ signB;
        Product32(absB, absA, &crossLo, &crossHi);
        crossLo ^= sign;
        crossHi ^= sign;
        mid = product[5];
        borrow = SubBorrow(mid, crossLo, 0, &mid);
        sum = product[6];
        borrow = SubBorrow(sum, crossHi, borrow, &sum);
        limb3 = product[7];
        borrow = SubBorrow(limb3, 0, borrow, &limb3);
        carry = AddCarry(mid, sign, 0, &mid);
        carry = AddCarry(sign, sum, carry, &sum);
        r4 = product[4];
        carry = AddCarry(limb3, 0, carry, &limb3);

        fold0 = product[2];
        carry = AddCarry(r4, fold0, 0, &r4);
        fold0 = product[3];
        carry = AddCarry(mid, fold0, carry, &mid);
        fold0 = product[0];
        carry = AddCarry(sum, 0, carry, &sum);
        fold1 = product[1];
        carry = AddCarry(limb3, 0, carry, &limb3);
        carry = AddCarry(fold0, r4, 0, &fold0);
        carry = AddCarry(fold1, mid, carry, &fold1);
        product[2] = fold0;
        carry = AddCarry(r4, sum, carry, &r4);
        product[3] = fold1;
        carry = AddCarry(mid, limb3, carry, &mid);
        carry = AddCarry(sum, 0, carry, &sum);
        product[4] = r4;
        product[5] = mid;
        carry = AddCarry(limb3, 0, carry, &limb3);
        product[6] = sum;

        a1 = left[1];
        a3 = left[3];
        product[7] = limb3;
        a2 = left[2];
        a0 = left[0];
        highLess = HalfLess(a2, a3, a0, a1);
        b0 = right[0];
        b1 = right[1];
        b2 = right[2];
        b3 = right[3];
        if (highLess != 0)
        {
            borrow = SubBorrow(a0, a2, 0, &diffA0);
            SubBorrow(a1, a3, borrow, &diffA1);
            if (HalfLess(b0, b1, b2, b3) == 0)
            {
                borrow = SubBorrow(b0, b2, 0, &diffB0);
                SubBorrow(b1, b3, borrow, &diffB1);
                ApplyHalfProduct(product, diffA0, diffA1, diffB0, diffB1, 1);
            }
            else
            {
                borrow = SubBorrow(b2, b0, 0, &diffB0);
                SubBorrow(b3, b1, borrow, &diffB1);
                ApplyHalfProduct(product, diffA0, diffA1, diffB0, diffB1, 0);
            }
            return;
        }
        borrow = SubBorrow(a2, a0, 0, &diffA0);
        SubBorrow(a3, a1, borrow, &diffA1);
        if (HalfLess(b2, b3, b0, b1) != 0)
        {
            borrow = SubBorrow(b0, b2, 0, &diffB0);
            SubBorrow(b1, b3, borrow, &diffB1);
            ApplyHalfProduct(product, diffA0, diffA1, diffB0, diffB1, 0);
            return;
        }
        borrow = SubBorrow(b2, b0, 0, &diffB0);
        SubBorrow(b3, b1, borrow, &diffB1);
        ApplyHalfProduct(product, diffA0, diffA1, diffB0, diffB1, 1);
    }
} // namespace

// ADD EAX,EAX / JZ skips Count 0 and Count 0x80000000.
// Retail: 0x06acd960
void __stdcall MultiplyFourLimbPairs(unsigned int* left, unsigned int* right, unsigned int* product, unsigned int count)
{
    unsigned int index;
    if ((count << 1) == 0)
    {
        return;
    }
    if (left == right)
    {
        for (index = 0; index < count; index = index + 1)
        {
            SquareFourLimbs(left + index * 4, product + index * 8);
        }
        return;
    }
    for (index = 0; index < count; index = index + 1)
    {
        MultiplyFourLimbs(left + index * 4, right + index * 4, product + index * 8);
    }
}

// Helpers local to this file.
namespace
{
    // One source limb times Factor. The high half of the last MUL is stored at Dest[Count].
    // First multiply row: 0x06acde92, 0x06ace162, 0x06ace482.
    void MultiplyByLimb(unsigned int* dest, unsigned int* source, unsigned int count, unsigned int factor)
    {
        unsigned int index;
        unsigned int lo;
        unsigned int hi;
        unsigned int carry;
        unsigned int overflow;
        carry = 0;
        for (index = 0; index < count; index = index + 1)
        {
            Product32(source[index], factor, &lo, &hi);
            overflow = AddCarry(lo, carry, 0, &dest[index]);
            carry = hi + overflow;
        }
        dest[count] = carry;
    }

    // Same product added into Dest[0..Count-1]. Dest[Count] is the outgoing high half, stored.
    // Later multiply rows: 0x06acdef1, 0x06ace1df, 0x06ace53b.
    void AddMultiplyByLimb(unsigned int* dest, unsigned int* source, unsigned int count, unsigned int factor)
    {
        unsigned int index;
        unsigned int lo;
        unsigned int hi;
        unsigned int sum;
        unsigned int carry;
        unsigned int overflow;
        carry = 0;
        for (index = 0; index < count; index = index + 1)
        {
            Product32(source[index], factor, &lo, &hi);
            overflow = AddCarry(lo, dest[index], 0, &sum);
            overflow = AddCarry(hi, 0, overflow, &hi);
            overflow = AddCarry(sum, carry, 0, &dest[index]);
            carry = hi + overflow;
        }
        dest[count] = carry;
    }

    // Schoolbook product. Right[0] is written with MultiplyByLimb; each later limb is added.
    void MultiplyEqualLimbs(unsigned int* left, unsigned int* right, unsigned int* product, unsigned int width)
    {
        unsigned int row;
        MultiplyByLimb(product, left, width, right[0]);
        for (row = 1; row < width; row = row + 1)
        {
            AddMultiplyByLimb(product + row, left, width, right[row]);
        }
    }

    // Square at 0x06acdfa2 / 0x06ace2be / 0x06ace676.
    // Cross terms are a[0]*a[1..] at Product[1], then a[k]*a[k+1..] added two limbs higher.
    // Just before a[0]*a[0] (0x06ace091, 0x06ace3ad, 0x06ace765) every limb matches that
    // walk except limb 0 and the top limb, which retail has not stored yet. The diagonal
    // replaces both. Clearing the product first is that zero cross term, then the bytes
    // double the cross terms and add a[i]*a[i] at limb 2*i.
    void SquareEqualLimbs(unsigned int* value, unsigned int* product, unsigned int width)
    {
        unsigned int index;
        unsigned int maximum;
        unsigned int step;
        unsigned int steps;
        unsigned int here;
        unsigned int from;
        unsigned int run;
        unsigned int lo;
        unsigned int hi;
        unsigned int carry;
        maximum = width * 2;
        for (index = 0; index < maximum; index = index + 1)
        {
            product[index] = 0;
        }
        MultiplyByLimb(product + 1, value + 1, width - 1, value[0]);
        steps = width - 2;
        for (step = 0; step < steps; step = step + 1)
        {
            here = 3u + step * 2;
            from = 2 + step;
            run = steps - step;
            AddMultiplyByLimb(product + here, value + from, run, value[from - 1]);
        }
        carry = 0;
        for (index = 0; index < maximum; index = index + 1)
        {
            carry = AddCarry(product[index], product[index], carry, &product[index]);
        }
        carry = 0;
        for (index = 0; index < width; index = index + 1)
        {
            Product32(value[index], value[index], &lo, &hi);
            carry = AddCarry(product[index * 2], lo, carry, &product[index * 2]);
            carry = AddCarry(product[index * 2 + 1u], hi, carry, &product[index * 2 + 1u]);
        }
    }

    // StrideBytes is the IMUL immediate: the byte length of one 2*Width-limb product.
    // The pair walk is LEA end,[product+bytecount] / ADD product,stride / CMP, so a
    // Count whose unsigned Count*stride wraps still runs bytecount/stride pairs.
    void WalkLimbPairs(unsigned int* left, unsigned int* right, unsigned int* product, unsigned int count, unsigned int width, unsigned int strideBytes)
    {
        unsigned int byteCount;
        unsigned int pairs;
        unsigned int index;
        byteCount = count * strideBytes;
        if (byteCount == 0)
        {
            return;
        }
        pairs = byteCount / strideBytes;
        if (left == right)
        {
            for (index = 0; index < pairs; index = index + 1)
            {
                SquareEqualLimbs(left + index * width, product + index * (width * 2), width);
            }
            return;
        }
        for (index = 0; index < pairs; index = index + 1)
        {
            MultiplyEqualLimbs(left + index * width, right + index * width, product + index * (width * 2), width);
        }
    }
} // namespace

// IMUL EAX,EAX,0x30.
// Retail: 0x06acde50
void __stdcall MultiplySixLimbPairs(unsigned int* left, unsigned int* right, unsigned int* product, unsigned int count)
{
    WalkLimbPairs(left, right, product, count, 6, 0x30);
}

// IMUL EAX,EAX,0x40.
// Retail: 0x06ace120
void __stdcall MultiplyEightLimbPairs(unsigned int* left, unsigned int* right, unsigned int* product, unsigned int count)
{
    WalkLimbPairs(left, right, product, count, 8, 0x40);
}

// IMUL EAX,EAX,0x60.
// Retail: 0x06ace440
void __stdcall MultiplyTwelveLimbPairs(unsigned int* left, unsigned int* right, unsigned int* product, unsigned int count)
{
    WalkLimbPairs(left, right, product, count, 12, 0x60);
}
