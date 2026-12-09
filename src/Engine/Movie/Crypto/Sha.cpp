// SHA-1 for the movie.dll crypto library: the block compressors, init, update and final.
//
// Declared in Crypto.h.
//
// Retail: movie.dll, the SHA-1 code.

#include "Crypto.h"
#include "Limbs.h"

#include <stddef.h>
#include <windows.h>

static_assert(sizeof(Sha1Context) == 0x74, "SHA-1 context is 0x74 bytes");
static_assert(offsetof(Sha1Context, State) == 0x18, "SHA-1 state");
static_assert(offsetof(Sha1Context, ByteCountHigh) == 0x2c, "SHA-1 count high");
static_assert(offsetof(Sha1Context, ByteCountLow) == 0x30, "SHA-1 count low");
static_assert(offsetof(Sha1Context, Block) == 0x34, "SHA-1 partial block");

// Helpers local to this file.
namespace
{
    unsigned int RotateRight(unsigned int value, unsigned int bits)
    {
        return (value >> bits) | (value << (32 - bits));
    }

    // 32 trips, two words each (06acb3b0 / 06acbf05):
    // W[i] = ROL1(W[i-16] ^ W[i-14] ^ W[i-8] ^ W[i-3]), i = 16..79.
    void ExpandSchedule(unsigned int* schedule)
    {
        unsigned int round;
        for (round = 16; round < 80; round = round + 2)
        {
            unsigned int first = schedule[round - 16] ^ schedule[round - 14] ^ schedule[round - 8] ^ schedule[round - 3];
            unsigned int second = schedule[round - 15] ^ schedule[round - 13] ^ schedule[round - 7] ^ schedule[round - 2];
            schedule[round] = RotateLeft(first, 1);
            schedule[round + 1] = RotateLeft(second, 1);
        }
    }

    // Rounds 0..79, fully unrolled in both retail compressors (same body).
    // Ch / Parity / Majority and the four K constants change on the phase edges.
    // Each round does ROL5(A), ROR2(B) as two ROR1, then A,B,C,D,E rotate.
    void CompressSchedule(unsigned int* state, const unsigned int* schedule)
    {
        unsigned int a = state[0];
        unsigned int b = state[1];
        unsigned int c = state[2];
        unsigned int d = state[3];
        unsigned int e = state[4];
        unsigned int round;

        for (round = 0; round < 20; round = round + 1)
        {
            unsigned int choice = (b & (c ^ d)) ^ d;
            unsigned int sum = RotateLeft(a, 5) + choice + e + schedule[round] + 0x5A827999;
            e = d;
            d = c;
            c = RotateRight(b, 2);
            b = a;
            a = sum;
        }
        for (round = 20; round < 40; round = round + 1)
        {
            unsigned int parity = b ^ c ^ d;
            unsigned int sum = RotateLeft(a, 5) + parity + e + schedule[round] + 0x6ED9EBA1;
            e = d;
            d = c;
            c = RotateRight(b, 2);
            b = a;
            a = sum;
        }
        for (round = 40; round < 60; round = round + 1)
        {
            unsigned int majority = (b & c) | ((b | c) & d);
            unsigned int sum = RotateLeft(a, 5) + majority + e + schedule[round] + 0x8F1BBCDC;
            e = d;
            d = c;
            c = RotateRight(b, 2);
            b = a;
            a = sum;
        }
        for (round = 60; round < 80; round = round + 1)
        {
            unsigned int parity = b ^ c ^ d;
            unsigned int sum = RotateLeft(a, 5) + parity + e + schedule[round] + 0xCA62C1D6;
            e = d;
            d = c;
            c = RotateRight(b, 2);
            b = a;
            a = sum;
        }

        state[0] = state[0] + a;
        state[1] = state[1] + b;
        state[2] = state[2] + c;
        state[3] = state[3] + d;
        state[4] = state[4] + e;
    }
} // namespace

// Retail: 0x06acb360
void __stdcall Sha1CompressSwapped(unsigned int* state, const unsigned int* block)
{
    unsigned int schedule[80];
    unsigned int round;
    for (round = 0; round < 16; round = round + 1)
    {
        unsigned int value = block[round];
        unsigned int high = value & 0xff00ff00;
        unsigned int low = value & 0x00ff00ff;
        schedule[round] = RotateLeft(high, 8) ^ RotateRight(low, 8);
    }
    ExpandSchedule(schedule);
    CompressSchedule(state, schedule);
}

// Retail: 0x06acbedd
void __stdcall Sha1CompressUnswapped(unsigned int* state, const unsigned int* block)
{
    unsigned int schedule[80];
    unsigned int round;
    for (round = 0; round < 16; round = round + 1)
    {
        schedule[round] = block[round];
    }
    ExpandSchedule(schedule);
    CompressSchedule(state, schedule);
}

// Helpers local to this file.
namespace
{
    // x86 MOV dword, including when the address is not 4-aligned.
    void StoreWord(unsigned char* dest, unsigned int value)
    {
        dest[0] = (unsigned char)(value & 0xff);
        dest[1] = (unsigned char)((value >> 8) & 0xff);
        dest[2] = (unsigned char)((value >> 16) & 0xff);
        dest[3] = (unsigned char)((value >> 24) & 0xff);
    }
} // namespace

// Retail: 0x06ac9250
void __stdcall Sha1Init(Sha1Context* context)
{
    context->ByteCountHigh = 0;
    context->ByteCountLow = 0;
    context->State[0] = 0x67452301;
    context->State[1] = 0xefcdab89;
    context->State[2] = 0x98badcfe;
    context->State[3] = 0x10325476;
    context->State[4] = 0xc3d2e1f0;
}

// 0x06ac9290. RET 0xC. The 195-byte body matches 0x06ac9360 except the two
// calls, which are Sha1CompressSwapped (0x06acb360).
void __stdcall Sha1UpdateSwapped(Sha1Context* context, const unsigned char* data, unsigned int length)
{
    unsigned int newLow = context->ByteCountLow + length;
    unsigned int offset = context->ByteCountLow & 0x3f;
    context->ByteCountLow = newLow;
    if (newLow < length)
    {
        context->ByteCountHigh = context->ByteCountHigh + 1;
    }

    if (offset != 0)
    {
        unsigned int filled = offset + length;
        if (filled >= 0x40)
        {
            unsigned int need = 0x40 - offset;
            CopyBytes(context->Block + offset, data, need);
            length = filled - 0x40;
            data = data + need;
            Sha1CompressSwapped(context->State, reinterpret_cast<const unsigned int*>(context->Block));
            offset = 0;
        }
    }

    if (length >= 0x40)
    {
        unsigned int blocks = length >> 6;
        do
        {
            Sha1CompressSwapped(context->State, reinterpret_cast<const unsigned int*>(data));
            data = data + 0x40;
            length = length - 0x40;
            blocks = blocks - 1;
        } while (blocks != 0);
    }

    if (length != 0)
    {
        CopyBytes(context->Block + offset, data, length);
    }
}

// 0x06ac9360. RET 0xC. Same body as 0x06ac9290. Both calls are
// Sha1CompressUnswapped (0x06acbedd).
void __stdcall Sha1UpdateUnswapped(Sha1Context* context, const unsigned char* data, unsigned int length)
{
    unsigned int newLow = context->ByteCountLow + length;
    unsigned int offset = context->ByteCountLow & 0x3f;
    context->ByteCountLow = newLow;
    if (newLow < length)
    {
        context->ByteCountHigh = context->ByteCountHigh + 1;
    }

    if (offset != 0)
    {
        unsigned int filled = offset + length;
        if (filled >= 0x40)
        {
            unsigned int need = 0x40 - offset;
            CopyBytes(context->Block + offset, data, need);
            length = filled - 0x40;
            data = data + need;
            Sha1CompressUnswapped(context->State, reinterpret_cast<const unsigned int*>(context->Block));
            offset = 0;
        }
    }

    if (length >= 0x40)
    {
        unsigned int blocks = length >> 6;
        do
        {
            Sha1CompressUnswapped(context->State, reinterpret_cast<const unsigned int*>(data));
            data = data + 0x40;
            length = length - 0x40;
            blocks = blocks - 1;
        } while (blocks != 0);
    }

    if (length != 0)
    {
        CopyBytes(context->Block + offset, data, length);
    }
}

// RET 8. The padding block is absorbed by the swapped update.
// Retail: 0x06ac9430
void __stdcall Sha1Final(Sha1Context* context, unsigned int* digest)
{
    unsigned int low = context->ByteCountLow;
    unsigned int index = low & 0x3f;
    unsigned int padLength = 0x40 - index;
    unsigned int zeroCount;
    unsigned int zero;
    unsigned char pad[0x48];
    unsigned int bitHigh;
    unsigned int bitLow;

    if (padLength <= 8)
    {
        padLength = padLength + 0x40;
    }

    zeroCount = padLength - 6;
    for (zero = 0; zero < zeroCount; zero = zero + 1)
    {
        pad[zero] = 0;
    }
    pad[0] = 0x80;

    bitHigh = (context->ByteCountHigh << 3) | (low >> 29);
    bitLow = low * 8;
    StoreWord(pad + (padLength - 8), bitHigh);
    StoreWord(pad + (padLength - 4), bitLow);

    Sha1UpdateSwapped(context, pad, padLength);

    digest[0] = context->State[0];
    digest[1] = context->State[1];
    digest[2] = context->State[2];
    digest[3] = context->State[3];
    digest[4] = context->State[4];

    Sha1Init(context);
}
