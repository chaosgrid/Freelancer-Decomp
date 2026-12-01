// SHA-1 for the movie.dll crypto library: the block compressors, init, update and final.
//
// Declared in MovieCrypto.h.
//
// Retail: movie.dll, the SHA-1 code.

#include "MovieCrypto.h"

#include <stddef.h>
#include <windows.h>

static_assert(sizeof(FSha1Context) == 0x74, "SHA-1 context is 0x74 bytes");
static_assert(offsetof(FSha1Context, State) == 0x18, "SHA-1 state");
static_assert(offsetof(FSha1Context, ByteCountHigh) == 0x2c, "SHA-1 count high");
static_assert(offsetof(FSha1Context, ByteCountLow) == 0x30, "SHA-1 count low");
static_assert(offsetof(FSha1Context, Block) == 0x34, "SHA-1 partial block");

static unsigned int RotateLeft(unsigned int Value, unsigned int Bits)
{
    return (Value << Bits) | (Value >> (32 - Bits));
}

static unsigned int RotateRight(unsigned int Value, unsigned int Bits)
{
    return (Value >> Bits) | (Value << (32 - Bits));
}

// 32 trips, two words each (06acb3b0 / 06acbf05):
// W[i] = ROL1(W[i-16] ^ W[i-14] ^ W[i-8] ^ W[i-3]), i = 16..79.
static void ExpandSchedule(unsigned int* Schedule)
{
    unsigned int Round;
    for (Round = 16; Round < 80; Round = Round + 2)
    {
        unsigned int First = Schedule[Round - 16] ^ Schedule[Round - 14] ^ Schedule[Round - 8] ^ Schedule[Round - 3];
        unsigned int Second = Schedule[Round - 15] ^ Schedule[Round - 13] ^ Schedule[Round - 7] ^ Schedule[Round - 2];
        Schedule[Round] = RotateLeft(First, 1);
        Schedule[Round + 1] = RotateLeft(Second, 1);
    }
}

// Rounds 0..79, fully unrolled in both retail compressors (same body).
// Ch / Parity / Majority and the four K constants change on the phase edges.
// Each round does ROL5(A), ROR2(B) as two ROR1, then A,B,C,D,E rotate.
static void CompressSchedule(unsigned int* State, const unsigned int* Schedule)
{
    unsigned int A = State[0];
    unsigned int B = State[1];
    unsigned int C = State[2];
    unsigned int D = State[3];
    unsigned int E = State[4];
    unsigned int Round;

    for (Round = 0; Round < 20; Round = Round + 1)
    {
        unsigned int Choice = (B & (C ^ D)) ^ D;
        unsigned int Sum = RotateLeft(A, 5) + Choice + E + Schedule[Round] + 0x5A827999;
        E = D;
        D = C;
        C = RotateRight(B, 2);
        B = A;
        A = Sum;
    }
    for (Round = 20; Round < 40; Round = Round + 1)
    {
        unsigned int Parity = B ^ C ^ D;
        unsigned int Sum = RotateLeft(A, 5) + Parity + E + Schedule[Round] + 0x6ED9EBA1;
        E = D;
        D = C;
        C = RotateRight(B, 2);
        B = A;
        A = Sum;
    }
    for (Round = 40; Round < 60; Round = Round + 1)
    {
        unsigned int Majority = (B & C) | ((B | C) & D);
        unsigned int Sum = RotateLeft(A, 5) + Majority + E + Schedule[Round] + 0x8F1BBCDC;
        E = D;
        D = C;
        C = RotateRight(B, 2);
        B = A;
        A = Sum;
    }
    for (Round = 60; Round < 80; Round = Round + 1)
    {
        unsigned int Parity = B ^ C ^ D;
        unsigned int Sum = RotateLeft(A, 5) + Parity + E + Schedule[Round] + 0xCA62C1D6;
        E = D;
        D = C;
        C = RotateRight(B, 2);
        B = A;
        A = Sum;
    }

    State[0] = State[0] + A;
    State[1] = State[1] + B;
    State[2] = State[2] + C;
    State[3] = State[3] + D;
    State[4] = State[4] + E;
}

// 0x06acb360. RET 8.
void __stdcall Sha1CompressSwapped(unsigned int* State, const unsigned int* Block)
{
    unsigned int Schedule[80];
    unsigned int Round;
    for (Round = 0; Round < 16; Round = Round + 1)
    {
        unsigned int Value = Block[Round];
        unsigned int High = Value & 0xff00ff00;
        unsigned int Low = Value & 0x00ff00ff;
        Schedule[Round] = RotateLeft(High, 8) ^ RotateRight(Low, 8);
    }
    ExpandSchedule(Schedule);
    CompressSchedule(State, Schedule);
}

// 0x06acbedd. RET 8.
void __stdcall Sha1CompressUnswapped(unsigned int* State, const unsigned int* Block)
{
    unsigned int Schedule[80];
    unsigned int Round;
    for (Round = 0; Round < 16; Round = Round + 1)
    {
        Schedule[Round] = Block[Round];
    }
    ExpandSchedule(Schedule);
    CompressSchedule(State, Schedule);
}

static void CopyBytes(unsigned char* Dest, const unsigned char* Source, unsigned int Count)
{
    unsigned int Index;
    for (Index = 0; Index < Count; Index = Index + 1)
    {
        Dest[Index] = Source[Index];
    }
}

// x86 MOV dword, including when the address is not 4-aligned.
static void StoreWord(unsigned char* Dest, unsigned int Value)
{
    Dest[0] = (unsigned char)(Value & 0xff);
    Dest[1] = (unsigned char)((Value >> 8) & 0xff);
    Dest[2] = (unsigned char)((Value >> 16) & 0xff);
    Dest[3] = (unsigned char)((Value >> 24) & 0xff);
}

// 0x06ac9250. RET 4.
void __stdcall Sha1Init(FSha1Context* Context)
{
    Context->ByteCountHigh = 0;
    Context->ByteCountLow = 0;
    Context->State[0] = 0x67452301;
    Context->State[1] = 0xefcdab89;
    Context->State[2] = 0x98badcfe;
    Context->State[3] = 0x10325476;
    Context->State[4] = 0xc3d2e1f0;
}

// 0x06ac9290. RET 0xC. The 195-byte body matches 0x06ac9360 except the two
// calls, which are Sha1CompressSwapped (0x06acb360).
void __stdcall Sha1UpdateSwapped(FSha1Context* Context, const unsigned char* Data, unsigned int Length)
{
    unsigned int NewLow = Context->ByteCountLow + Length;
    unsigned int Offset = Context->ByteCountLow & 0x3f;
    Context->ByteCountLow = NewLow;
    if (NewLow < Length)
    {
        Context->ByteCountHigh = Context->ByteCountHigh + 1;
    }

    if (Offset != 0)
    {
        unsigned int Filled = Offset + Length;
        if (Filled >= 0x40)
        {
            unsigned int Need = 0x40 - Offset;
            CopyBytes(Context->Block + Offset, Data, Need);
            Length = Filled - 0x40;
            Data = Data + Need;
            Sha1CompressSwapped(Context->State, reinterpret_cast<const unsigned int*>(Context->Block));
            Offset = 0;
        }
    }

    if (Length >= 0x40)
    {
        unsigned int Blocks = Length >> 6;
        do
        {
            Sha1CompressSwapped(Context->State, reinterpret_cast<const unsigned int*>(Data));
            Data = Data + 0x40;
            Length = Length - 0x40;
            Blocks = Blocks - 1;
        } while (Blocks != 0);
    }

    if (Length != 0)
    {
        CopyBytes(Context->Block + Offset, Data, Length);
    }
}

// 0x06ac9360. RET 0xC. Same body as 0x06ac9290. Both calls are
// Sha1CompressUnswapped (0x06acbedd).
void __stdcall Sha1UpdateUnswapped(FSha1Context* Context, const unsigned char* Data, unsigned int Length)
{
    unsigned int NewLow = Context->ByteCountLow + Length;
    unsigned int Offset = Context->ByteCountLow & 0x3f;
    Context->ByteCountLow = NewLow;
    if (NewLow < Length)
    {
        Context->ByteCountHigh = Context->ByteCountHigh + 1;
    }

    if (Offset != 0)
    {
        unsigned int Filled = Offset + Length;
        if (Filled >= 0x40)
        {
            unsigned int Need = 0x40 - Offset;
            CopyBytes(Context->Block + Offset, Data, Need);
            Length = Filled - 0x40;
            Data = Data + Need;
            Sha1CompressUnswapped(Context->State, reinterpret_cast<const unsigned int*>(Context->Block));
            Offset = 0;
        }
    }

    if (Length >= 0x40)
    {
        unsigned int Blocks = Length >> 6;
        do
        {
            Sha1CompressUnswapped(Context->State, reinterpret_cast<const unsigned int*>(Data));
            Data = Data + 0x40;
            Length = Length - 0x40;
            Blocks = Blocks - 1;
        } while (Blocks != 0);
    }

    if (Length != 0)
    {
        CopyBytes(Context->Block + Offset, Data, Length);
    }
}

// 0x06ac9430. RET 8. The padding block is absorbed by the swapped update.
void __stdcall Sha1Final(FSha1Context* Context, unsigned int* Digest)
{
    unsigned int Low = Context->ByteCountLow;
    unsigned int Index = Low & 0x3f;
    unsigned int PadLength = 0x40 - Index;
    unsigned int ZeroCount;
    unsigned int Zero;
    unsigned char Pad[0x48];
    unsigned int BitHigh;
    unsigned int BitLow;

    if (PadLength <= 8)
    {
        PadLength = PadLength + 0x40;
    }

    ZeroCount = PadLength - 6;
    for (Zero = 0; Zero < ZeroCount; Zero = Zero + 1)
    {
        Pad[Zero] = 0;
    }
    Pad[0] = 0x80;

    BitHigh = (Context->ByteCountHigh << 3) | (Low >> 29);
    BitLow = Low * 8;
    StoreWord(Pad + (PadLength - 8), BitHigh);
    StoreWord(Pad + (PadLength - 4), BitLow);

    Sha1UpdateSwapped(Context, Pad, PadLength);

    Digest[0] = Context->State[0];
    Digest[1] = Context->State[1];
    Digest[2] = Context->State[2];
    Digest[3] = Context->State[3];
    Digest[4] = Context->State[4];

    Sha1Init(Context);
}
