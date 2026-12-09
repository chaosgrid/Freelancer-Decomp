// MD5 message digest (class CMD5Hash): feed data with AddData, finish with CalcValue, read the
// result as a string of four dash-separated hex words, and compare two digests.
//
// Retail: DALib.dll, class MD5Hash.

#include "DALib/MD5Hash.h"

#include <stdio.h>
#include <string.h>

// Helpers local to this file.
namespace
{
    inline unsigned long RotateLeft(unsigned long value, unsigned long bits)
    {
        return (value << bits) | (value >> (32 - bits));
    }

    inline unsigned long F(unsigned long x, unsigned long y, unsigned long z)
    {
        return (x & y) | (~x & z);
    }

    inline unsigned long G(unsigned long x, unsigned long y, unsigned long z)
    {
        return (x & z) | (y & ~z);
    }

    inline unsigned long H(unsigned long x, unsigned long y, unsigned long z)
    {
        return x ^ y ^ z;
    }

    inline unsigned long I(unsigned long x, unsigned long y, unsigned long z)
    {
        return y ^ (x | ~z);
    }
} // namespace

CMD5Hash::CMD5Hash()
{
    m_State[0] = 0x67452301;
    m_State[1] = 0xEFCDAB89;
    m_State[2] = 0x98BADCFE;
    m_State[3] = 0x10325476;
    m_BitCountLow = 0;
    m_BitCountHigh = 0;
    m_StringValue[0] = '\0';
}

// Header-defined copy members and GetStatePtr are emitted by the exported class.

CMD5Hash::~CMD5Hash() = default;

// Length is a BYTE count. A length that is not a multiple of 4 still writes the
// whole last word, as retail does.
// Retail: 0x065c67d0
void CMD5Hash::Encode(unsigned char* output, unsigned long* input, unsigned long length)
{
    for (unsigned long offset = 0; offset < length; offset += 4)
    {
        const unsigned long word = input[offset / 4];
        output[offset] = (unsigned char)(word & 0xFF);
        output[offset + 1] = (unsigned char)((word >> 8) & 0xFF);
        output[offset + 2] = (unsigned char)((word >> 16) & 0xFF);
        output[offset + 3] = (unsigned char)((word >> 24) & 0xFF);
    }
}

// Length is a BYTE count, same loop shape as Encode.
// Retail: 0x065c6820
void CMD5Hash::Decode(unsigned long* output, unsigned char* input, unsigned long length)
{
    for (unsigned long offset = 0; offset < length; offset += 4)
    {
        output[offset / 4] = (unsigned long)(input[offset]) |
                             ((unsigned long)(input[offset + 1]) << 8) |
                             ((unsigned long)(input[offset + 2]) << 16) |
                             ((unsigned long)(input[offset + 3]) << 24);
    }
}

// Decode one 64-byte block, mix all MD5 rounds and accumulate the four state words.
void CMD5Hash::Transform(unsigned char* block)
{
    unsigned long a = m_State[0];
    unsigned long b = m_State[1];
    unsigned long c = m_State[2];
    unsigned long d = m_State[3];
    unsigned long x[16];
    Decode(x, block, 64);

#define STEP(Func, ARef, BRef, CRef, DRef, XIndex, Sin, Shift) \
    ARef += Func(BRef, CRef, DRef) + x[XIndex] + Sin;         \
    ARef = RotateLeft(ARef, Shift) + BRef

    STEP(F, a, b, c, d, 0, 0xD76AA478, 7);
    STEP(F, d, a, b, c, 1, 0xE8C7B756, 12);
    STEP(F, c, d, a, b, 2, 0x242070DB, 17);
    STEP(F, b, c, d, a, 3, 0xC1BDCEEE, 22);
    STEP(F, a, b, c, d, 4, 0xF57C0FAF, 7);
    STEP(F, d, a, b, c, 5, 0x4787C62A, 12);
    STEP(F, c, d, a, b, 6, 0xA8304613, 17);
    STEP(F, b, c, d, a, 7, 0xFD469501, 22);
    STEP(F, a, b, c, d, 8, 0x698098D8, 7);
    STEP(F, d, a, b, c, 9, 0x8B44F7AF, 12);
    STEP(F, c, d, a, b, 10, 0xFFFF5BB1, 17);
    STEP(F, b, c, d, a, 11, 0x895CD7BE, 22);
    STEP(F, a, b, c, d, 12, 0x6B901122, 7);
    STEP(F, d, a, b, c, 13, 0xFD987193, 12);
    STEP(F, c, d, a, b, 14, 0xA679438E, 17);
    STEP(F, b, c, d, a, 15, 0x49B40821, 22);

    STEP(G, a, b, c, d, 1, 0xF61E2562, 5);
    STEP(G, d, a, b, c, 6, 0xC040B340, 9);
    STEP(G, c, d, a, b, 11, 0x265E5A51, 14);
    STEP(G, b, c, d, a, 0, 0xE9B6C7AA, 20);
    STEP(G, a, b, c, d, 5, 0xD62F105D, 5);
    STEP(G, d, a, b, c, 10, 0x02441453, 9);
    STEP(G, c, d, a, b, 15, 0xD8A1E681, 14);
    STEP(G, b, c, d, a, 4, 0xE7D3FBC8, 20);
    STEP(G, a, b, c, d, 9, 0x21E1CDE6, 5);
    STEP(G, d, a, b, c, 14, 0xC33707D6, 9);
    STEP(G, c, d, a, b, 3, 0xF4D50D87, 14);
    STEP(G, b, c, d, a, 8, 0x455A14ED, 20);
    STEP(G, a, b, c, d, 13, 0xA9E3E905, 5);
    STEP(G, d, a, b, c, 2, 0xFCEFA3F8, 9);
    STEP(G, c, d, a, b, 7, 0x676F02D9, 14);
    STEP(G, b, c, d, a, 12, 0x8D2A4C8A, 20);

    STEP(H, a, b, c, d, 5, 0xFFFA3942, 4);
    STEP(H, d, a, b, c, 8, 0x8771F681, 11);
    STEP(H, c, d, a, b, 11, 0x6D9D6122, 16);
    STEP(H, b, c, d, a, 14, 0xFDE5380C, 23);
    STEP(H, a, b, c, d, 1, 0xA4BEEA44, 4);
    STEP(H, d, a, b, c, 4, 0x4BDECFA9, 11);
    STEP(H, c, d, a, b, 7, 0xF6BB4B60, 16);
    STEP(H, b, c, d, a, 10, 0xBEBFBC70, 23);
    STEP(H, a, b, c, d, 13, 0x289B7EC6, 4);
    STEP(H, d, a, b, c, 0, 0xEAA127FA, 11);
    STEP(H, c, d, a, b, 3, 0xD4EF3085, 16);
    STEP(H, b, c, d, a, 6, 0x04881D05, 23);
    STEP(H, a, b, c, d, 9, 0xD9D4D039, 4);
    STEP(H, d, a, b, c, 12, 0xE6DB99E5, 11);
    STEP(H, c, d, a, b, 15, 0x1FA27CF8, 16);
    STEP(H, b, c, d, a, 2, 0xC4AC5665, 23);

    STEP(I, a, b, c, d, 0, 0xF4292244, 6);
    STEP(I, d, a, b, c, 7, 0x432AFF97, 10);
    STEP(I, c, d, a, b, 14, 0xAB9423A7, 15);
    STEP(I, b, c, d, a, 5, 0xFC93A039, 21);
    STEP(I, a, b, c, d, 12, 0x655B59C3, 6);
    STEP(I, d, a, b, c, 3, 0x8F0CCC92, 10);
    STEP(I, c, d, a, b, 10, 0xFFEFF47D, 15);
    STEP(I, b, c, d, a, 1, 0x85845DD1, 21);
    STEP(I, a, b, c, d, 8, 0x6FA87E4F, 6);
    STEP(I, d, a, b, c, 15, 0xFE2CE6E0, 10);
    STEP(I, c, d, a, b, 6, 0xA3014314, 15);
    STEP(I, b, c, d, a, 13, 0x4E0811A1, 21);
    STEP(I, a, b, c, d, 4, 0xF7537E82, 6);
    STEP(I, d, a, b, c, 11, 0xBD3AF235, 10);
    STEP(I, c, d, a, b, 2, 0x2AD7D2BB, 15);
    STEP(I, b, c, d, a, 9, 0xEB86D391, 21);

#undef STEP

    m_State[0] += a;
    m_State[1] += b;
    m_State[2] += c;
    m_State[3] += d;
}

// No null/zero-length early-out: retail runs the counter update and a
// zero-byte copy for length 0, and would fault on a null data.
// Retail: 0x065c6870
bool CMD5Hash::AddData(void* const data, unsigned long length)
{
    unsigned char* const input = (unsigned char*)data;
    unsigned long previousBitCountLow = m_BitCountLow;
    m_BitCountLow += length << 3;
    if (m_BitCountLow < previousBitCountLow)
        m_BitCountHigh += 1;
    m_BitCountHigh += length >> 29;

    unsigned long bufferIndex = (previousBitCountLow >> 3) & 0x3F;
    const unsigned long partLength = 64 - bufferIndex;
    // Bytes already consumed from input.
    unsigned long index = 0;
    if (length >= partLength)
    {
        memcpy(m_Buffer + bufferIndex, input, partLength);
        Transform(m_Buffer);
        for (index = partLength; index + 63 < length; index += 64)
            Transform(input + index);
        bufferIndex = 0;
    }

    // The tail starts at input + index (after the whole 64-byte blocks), not at input + partLength.
    memcpy(m_Buffer + bufferIndex, input + index, length - index);
    return true;
}

// Variables local to this file.
namespace
{
    // DAT_065ca068: initialised .data, 0x80 then zeros (the only reader is CalcValue).
    unsigned char g_Md5Padding[64] = {0x80};
} // namespace

// Append padding and the original 64-bit bit count.
bool CMD5Hash::CalcValue()
{
    unsigned char bits[8];
    Encode(bits, &m_BitCountLow, 8);

    const unsigned long bufferIndex = (m_BitCountLow >> 3) & 0x3F;
    const unsigned long padLength = (bufferIndex < 56) ? (56 - bufferIndex) : (120 - bufferIndex);
    AddData(g_Md5Padding, padLength);
    AddData(bits, 8);
    return true;
}

// Retail .text:065c69b0 (m_StringValue at +0x5c, m_State at +4..+0x10).
const char* CMD5Hash::AsString()
{
    sprintf(m_StringValue, "%08x-%08x-%08x-%08x", m_State[0], m_State[1], m_State[2], m_State[3]);
    return m_StringValue;
}

// No NULL check.
// Retail: 0x065c69e0
void CMD5Hash::FromString(const char* text)
{
    sscanf(text, "%x-%x-%x-%x", &m_State[0], &m_State[1], &m_State[2], &m_State[3]);
}

// Retail: 0x065c6a10
bool CMD5Hash::Compare(CMD5Hash& other)
{
    return m_State[0] == other.m_State[0] && m_State[1] == other.m_State[1] &&
           m_State[2] == other.m_State[2] && m_State[3] == other.m_State[3];
}
