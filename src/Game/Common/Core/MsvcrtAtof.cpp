// MsvcrtAtof: converts decimal text to a double exactly as the MSVCRT atof does, using integer
// mantissa arithmetic.
//
// Common's ini parsing depends on the old CRT's rounding. This version needs neither an old CRT
// nor the x87 precision settings. See MsvcrtAtof.h.
//
// Port-only: replaces a call into the old MSVCRT so that ini values parse identically.

#include "MsvcrtAtof.h"
#include "Port/BitCast.h"  // BitCast

#include <cctype>
#include <cstdint>
#include <cstring>
#include <locale.h>

// Types and helpers local to this file.
namespace
{
    struct ExtendedDecimal
    {
        unsigned short Mantissa[5]; // Explicit 80-bit significand, least significant word first.
        int Exponent;              // Bias 0x3fff; sign is applied after conversion.
    };

    // MSVCRT's 12-byte decimal power tables (SysWOW64 file RVAs 0xb5410/0xb5570).
    // Five words of mantissa followed by the biased exponent. The table is indexed
    // in groups of seven: 10^(1..7), 10^(8,16..56), then powers of 64,512,4096.
    static unsigned short const g_PositivePowers[29][6] = {
        {0x0000, 0x0000, 0x0000, 0x0000, 0xa000, 0x4002},
        {0x0000, 0x0000, 0x0000, 0x0000, 0xc800, 0x4005},
        {0x0000, 0x0000, 0x0000, 0x0000, 0xfa00, 0x4008},
        {0x0000, 0x0000, 0x0000, 0x0000, 0x9c40, 0x400c},
        {0x0000, 0x0000, 0x0000, 0x0000, 0xc350, 0x400f},
        {0x0000, 0x0000, 0x0000, 0x0000, 0xf424, 0x4012},
        {0x0000, 0x0000, 0x0000, 0x8000, 0x9896, 0x4016},
        {0x0000, 0x0000, 0x0000, 0x2000, 0xbebc, 0x4019},
        {0x0000, 0x0000, 0x0400, 0xc9bf, 0x8e1b, 0x4034},
        {0x0000, 0xa100, 0xcced, 0x1bce, 0xd3c2, 0x404e},
        {0xf020, 0xb59e, 0x2b70, 0xada8, 0x9dc5, 0x4069},
        {0x5dd0, 0x25fd, 0x1ae5, 0x4f8e, 0xeb19, 0x4083},
        {0x9671, 0x95d7, 0x0e43, 0x8d05, 0xaf29, 0x409e},
        {0xbff9, 0x44a0, 0x81ed, 0x8f12, 0x8281, 0x40b9},
        {0x3cbf, 0xa6d5, 0xffcf, 0x1f49, 0xc278, 0x40d3},
        {0xc66f, 0x8ce0, 0x80e9, 0x47c9, 0x93ba, 0x41a8},
        {0x85bc, 0x556b, 0x3927, 0xf78d, 0xe070, 0x427c},
        {0xddbc, 0xde8e, 0x9df9, 0xebfb, 0xaa7e, 0x4351},
        {0xe6a1, 0xe376, 0xf2cc, 0x2f29, 0x8184, 0x4426},
        {0x1028, 0xaa17, 0xaef8, 0xe310, 0xc4c5, 0x44fa},
        {0xa7eb, 0xf3d4, 0xebf7, 0x4ae1, 0x957a, 0x45cf},
        {0xcc65, 0x91c7, 0xa60e, 0xa0ae, 0xe319, 0x46a3},
        {0x650d, 0x0c17, 0x8175, 0x7586, 0xc976, 0x4d48},
        {0x4258, 0xa7e4, 0x3993, 0x353b, 0xb2b8, 0x53ed},
        {0xa74d, 0x5de5, 0xc53d, 0x3b5d, 0x9e8b, 0x5a92},
        {0x5dff, 0xf0a6, 0x20a1, 0x54c0, 0x8ca5, 0x6137},
        {0xfdd1, 0x5a8b, 0xd88b, 0x5d25, 0xf989, 0x67db},
        {0x95aa, 0xf3f8, 0xbf27, 0xc8a2, 0xdd5d, 0x6e80},
        {0xc94c, 0x979b, 0x8a20, 0x5202, 0xc460, 0x7525},
    };

    static unsigned short const g_NegativePowers[29][6] = {
        {0xcccd, 0xcccd, 0xcccc, 0xcccc, 0xcccc, 0x3ffb},
        {0x3d71, 0xd70a, 0x70a3, 0x0a3d, 0xa3d7, 0x3ff8},
        {0x645a, 0xdf3b, 0x8d4f, 0x6e97, 0x8312, 0x3ff5},
        {0xd3c3, 0x652c, 0xe219, 0x1758, 0xd1b7, 0x3ff1},
        {0x0fd0, 0x8423, 0x1b47, 0xac47, 0xa7c5, 0x3fee},
        {0xa640, 0x69b6, 0xaf6c, 0xbd05, 0x8637, 0x3feb},
        {0x3d33, 0x42bc, 0xe57a, 0x94d5, 0xd6bf, 0x3fe7},
        {0xfdc2, 0xcefd, 0x8461, 0x7711, 0xabcc, 0x3fe4},
        {0x4c2f, 0xe15b, 0xc44d, 0x94be, 0xe695, 0x3fc9},
        {0xc492, 0x3b53, 0x4475, 0x14cd, 0x9abe, 0x3faf},
        {0x67de, 0x94ba, 0x4539, 0x1ead, 0xcfb1, 0x3f94},
        {0x2324, 0xe2c6, 0xbabc, 0x313b, 0x8b61, 0x3f7a},
        {0x5561, 0xc159, 0xb17e, 0x7c53, 0xbb12, 0x3f5f},
        {0xeed7, 0x8d2f, 0xbe06, 0x8592, 0xfb15, 0x3f44},
        {0x3f24, 0xe9a5, 0xa539, 0xea27, 0xa87f, 0x3f2a},
        {0xac7d, 0xe4a1, 0x64bc, 0x467c, 0xddd0, 0x3e55},
        {0x7b63, 0xcc06, 0x5423, 0x8377, 0x91ff, 0x3d81},
        {0xfa91, 0x193a, 0x637a, 0x4325, 0xc031, 0x3cac},
        {0x8921, 0x38d1, 0x4782, 0xb897, 0xfd00, 0x3bd7},
        {0x88dc, 0x0858, 0xb11b, 0xe3e8, 0xa686, 0x3b03},
        {0x84c6, 0x4245, 0xb607, 0x7599, 0xdb37, 0x3a2e},
        {0x7133, 0xd21c, 0xdb23, 0xee32, 0x9049, 0x395a},
        {0x87a6, 0xc0be, 0xda57, 0x82a5, 0xa2a6, 0x32b5},
        {0x68e2, 0x11b2, 0x52a7, 0x449f, 0xb759, 0x2c10},
        {0x4925, 0x2de4, 0x3436, 0x534f, 0xceae, 0x256b},
        {0x598f, 0xa404, 0xdec0, 0x7dc2, 0xe8fb, 0x1ec6},
        {0xe79e, 0x5a88, 0x9157, 0xbf3c, 0x8350, 0x1822},
        {0x4b4e, 0x6265, 0x83fd, 0xaf8f, 0x9406, 0x117d},
        {0x2de4, 0x9fde, 0xd2ce, 0x04c8, 0xa6dd, 0x0ad8},
    };

    void ShiftLeft(unsigned short* words, unsigned int count)
    {
        unsigned int carry = 0;
        for (unsigned int index = 0; index < count; ++index)
        {
            unsigned int value = (words[index] << 1) | carry;
            words[index] = (unsigned short)value; // keep the low 16 bits; bit 16 is the carry
            carry = value >> 16;
        }
    }

    void Multiply(ExtendedDecimal& left, ExtendedDecimal const& right)
    {
        int exponent = left.Exponent + right.Exponent - 0x3ffe;
        if (left.Exponent >= 0x7fff || right.Exponent >= 0x7fff || exponent >= 0x7fff)
        {
            memset(left.Mantissa, 0, sizeof(left.Mantissa));
            left.Exponent = 0x7fff;
            return;
        }
        if (exponent <= -63)
        {
            memset(left.Mantissa, 0, sizeof(left.Mantissa));
            left.Exponent = 0;
            return;
        }

        // Preserve the legacy convolution: products below bit64 are not summed.
        // Rounding and the 16-bit carry increment follow the captured CRT algorithm.
        unsigned short product[6] = {};
        for (unsigned int column = 0; column < 5; ++column)
        {
            for (unsigned int index = column; index < 5; ++index)
            {
                // 16x16 -> 32-bit unsigned product (as int it could overflow).
                unsigned int term =
                    (unsigned int)left.Mantissa[index] * right.Mantissa[column + 4 - index];
                // Word pair as one dword; the high word is widened before the shift.
                unsigned int previous = product[column] | ((unsigned int)product[column + 1] << 16);
                unsigned int sum = previous + term;
                product[column] = (unsigned short)sum; // low word
                product[column + 1] = sum >> 16;
                if (sum < previous)
                    ++product[column + 2];
            }
        }
        while (exponent > 0 && (product[5] & 0x8000) == 0)
        {
            ShiftLeft(product, 6);
            --exponent;
        }
        if (exponent <= 0)
        {
            // Such extended subnormals are already below the double range.
            memset(left.Mantissa, 0, sizeof(left.Mantissa));
            left.Exponent = 0;
            return;
        }
        if (product[0] > 0x8000u || (product[0] == 0x8000 && (product[1] & 1)))
        {
            unsigned int index = 1;
            while (index < 6 && ++product[index] == 0)
                ++index;
            if (index == 6)
            {
                product[5] = 0x8000;
                ++exponent;
            }
        }
        for (unsigned int index = 0; index < 5; ++index)
            left.Mantissa[index] = product[index + 1];
        left.Exponent = exponent;
    }

    void MultiplyPower(ExtendedDecimal& value, int power)
    {
        bool const negative = power < 0;
        unsigned int remaining = negative ? -power : power;
        unsigned int group = 0;
        while (remaining != 0)
        {
            unsigned int digit = remaining & 7;
            remaining >>= 3;
            if (digit != 0)
            {
                unsigned short const* row = negative ? g_NegativePowers[group + digit - 1] :
                    g_PositivePowers[group + digit - 1];
                ExtendedDecimal factor;
                memcpy(factor.Mantissa, row, sizeof(factor.Mantissa));
                factor.Exponent = row[5];
                if (factor.Mantissa[0] >= 0x8000u)
                {
                    // Words 1..2 as one dword (high word widened before the shift), minus 1.
                    unsigned int low =
                        factor.Mantissa[1] | ((unsigned int)factor.Mantissa[2] << 16);
                    --low;
                    factor.Mantissa[1] = (unsigned short)low; // low word
                    factor.Mantissa[2] = low >> 16;
                }
                Multiply(value, factor);
            }
            group += 7;
        }
    }

    double ToDouble(ExtendedDecimal const& value, bool negative)
    {
        uint64_t bits = negative ? UINT64_C(0x8000000000000000) : 0;
        // Words 1..4 as one qword; each word is widened to 64 bits before its shift.
        uint64_t high = value.Mantissa[1] |
            ((uint64_t)value.Mantissa[2] << 16) |
            ((uint64_t)value.Mantissa[3] << 32) |
            ((uint64_t)value.Mantissa[4] << 48);
        int exponent = value.Exponent - 0x3fff;
        if (value.Exponent >= 0x7fff)
        {
            bits |= UINT64_C(0x7ff0000000000000);
        }
        else if (high != 0)
        {
            uint64_t significand = high >> 11;
            uint64_t const tail = high & 0x7ff;
            // _ld12tod rounds strictly greater than halfway; an exact midpoint
            // is truncated even when its retained low bit is odd.
            if (tail > 0x400 || (tail == 0x400 && value.Mantissa[0] != 0))
                ++significand;
            if (significand == (UINT64_C(1) << 53))
            {
                significand >>= 1;
                ++exponent;
            }
            if (exponent >= 1024)
            {
                bits |= UINT64_C(0x7ff0000000000000);
            }
            else if (exponent >= -1022)
                bits |= ((uint64_t)(exponent + 1023) << 52) | // widened before the shift
                    (significand & UINT64_C(0xfffffffffffff));
            else
            {
                // 10162f37 restores the original mantissa, shifts relative to
                // -1023, rounds to 53 bits, then packs with a 12-bit shift. The
                // final extra bit is discarded rather than rounded again.
                unsigned int shift = -1023 - (value.Exponent - 0x3fff);
                uint64_t fraction = 0;
                if (shift < 64)
                {
                    uint64_t shifted = high >> shift;
                    // The word shifted out below the 64 kept bits (only its low 16 bits).
                    unsigned short extra = shift == 0 ? value.Mantissa[0] :
                        (shift < 16 ? (unsigned short)((high << (16 - shift)) |
                            (value.Mantissa[0] >> shift)) :
                            (unsigned short)(high >> (shift - 16)));
                    uint64_t rounded = shifted >> 11;
                    uint64_t const remainder = shifted & 0x7ff;
                    if (remainder > 0x400 || (remainder == 0x400 && extra != 0))
                        ++rounded;
                    fraction = rounded >> 1;
                }
                bits |= fraction;
            }
        }
        return BitCast<double>(bits);
    }
} // namespace

double MsvcrtAtof(char const* text)
{
    char const* cursor = text;
    while (isspace((unsigned char)*cursor)) // ctype takes the byte value, not a negative char
        ++cursor;
    bool const negative = *cursor == '-';
    if (*cursor == '+' || *cursor == '-')
        ++cursor;
    unsigned char digits[24] = {};
    int stored = 0;
    int significant = 0;
    int fractional = 0;
    bool pointFlag = false;
    bool anyDigit = false;
    unsigned int roundDigit = 0;
    unsigned char const point = localeconv()->decimal_point[0];
    for (;; ++cursor)
    {
        unsigned char c = *cursor;
        if (c >= '0' && c <= '9')
        {
            anyDigit = true;
            if (pointFlag)
                ++fractional;
            if (significant != 0 || c != '0')
            {
                ++significant;
                if (stored < 24)
                    digits[stored++] = c - '0';
                else if (significant == 25)
                    roundDigit = c - '0';
            }
        }
        else if (!pointFlag && c == point)
            pointFlag = true;
        else
            break;
    }
    if (!anyDigit)
        return 0.0;

    int explicitExponent = 0;
    if (*cursor == 'e' || *cursor == 'E' || *cursor == 'd' || *cursor == 'D')
    {
        ++cursor;
        bool const exponentNegative = *cursor == '-';
        if (*cursor == '+' || *cursor == '-')
            ++cursor;
        while (*cursor >= '0' && *cursor <= '9')
        {
            if (explicitExponent < 10000)
                explicitExponent = explicitExponent * 10 + (*cursor - '0');
            ++cursor;
        }
        if (exponentNegative)
            explicitExponent = -explicitExponent;
    }
    if (stored == 0)
    {
        uint64_t bits = negative ? UINT64_C(0x8000000000000000) : 0;
        return BitCast<double>(bits);
    }

    int power = explicitExponent - fractional + significant - stored;
    if (roundDigit >= 5)
        ++digits[stored - 1];
    ExtendedDecimal value = {};
    for (int index = 0; index < stored; ++index)
    {
        unsigned int carry = digits[index];
        for (unsigned int word = 0; word < 5; ++word)
        {
            unsigned int product = value.Mantissa[word] * 10u + carry;
            value.Mantissa[word] = (unsigned short)product; // low word; the rest carries on
            carry = product >> 16;
        }
    }
    value.Exponent = 0x3fff + 79;
    while ((value.Mantissa[4] & 0x8000) == 0)
    {
        ShiftLeft(value.Mantissa, 5);
        --value.Exponent;
    }
    if (power > 5200)
        value.Exponent = 0x7fff;
    else if (power < -5200)
    {
        memset(value.Mantissa, 0, sizeof(value.Mantissa));
        value.Exponent = 0;
    }
    else
        MultiplyPower(value, power);
    // The default (non-12-byte) parser path rounds the temporary to 64 bits
    // before _ld12tod. Exact halfway values are truncated at this stage too.
    if (value.Mantissa[0] > 0x8000u)
    {
        unsigned int word = 1;
        while (word < 5 && ++value.Mantissa[word] == 0)
            ++word;
        if (word == 5)
        {
            value.Mantissa[4] = 0x8000;
            ++value.Exponent;
        }
    }
    value.Mantissa[0] = 0;
    return ToDouble(value, negative);
}
