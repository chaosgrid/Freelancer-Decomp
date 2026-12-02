// The random-number pool, RC4 and MD4 code of the movie.dll crypto library.
//
// The pool code initializes and stirs the pool and reads and writes the RNG seed that Windows
// keeps in the registry; the RC4 cipher and the MD4 hash are used alongside. Declared in
// MovieCrypto.h.
//
// Retail: movie.dll, the RNG, RC4 and MD4 block (06ace800..06acef00).

#include "MovieCrypto.h"


#include <stddef.h>
#include <windows.h>

static_assert(offsetof(RngState, buffer) == 0x20, "rng pool");
static_assert(offsetof(RngState, mode) == 0x14, "rng mode");
static_assert(offsetof(Md4Context, buffer) == 0x18, "md4 buffer");
static_assert(offsetof(Md4Context, digest) == 0x58, "md4 digest");
static_assert(sizeof(Sha1Context) == 0x74, "sha context scrubbed as 29 dwords");

// 0x06ada920 through 0x06ada95f. First byte 0x80, the other 63 bytes are 0.
// Md4Final copies at most 0x40 of these.
static const unsigned char g_Md4Padding[64] = { 0x80 };

static unsigned int RotateLeft(unsigned int value, unsigned int bits)
{
    return (value << bits) | (value >> (32 - bits));
}

// Forward copy, dwords then bytes (REP MOVSD / MOVSB), as in 0x06acedc0.
static void CopyDwordsThenBytes(unsigned char* dest, const unsigned char* source, unsigned int count)
{
    unsigned int words = count >> 2;
    unsigned int tail = count & 3;
    unsigned int index;
    for (index = 0; index < words; index = index + 1)
    {
        *reinterpret_cast<unsigned int*>(dest + index * 4) = *reinterpret_cast<const unsigned int*>(source + index * 4);
    }
    for (index = 0; index < tail; index = index + 1)
    {
        dest[words * 4 + index] = source[words * 4 + index];
    }
}

static unsigned int Md4F(unsigned int b, unsigned int c, unsigned int d)
{
    return ((c ^ d) & b) ^ d;
}

static unsigned int Md4G(unsigned int b, unsigned int c, unsigned int d)
{
    return ((b | c) & d) | (b & c);
}

static unsigned int Md4H(unsigned int b, unsigned int c, unsigned int d)
{
    return b ^ c ^ d;
}

// One unrolled step. After it, A holds the previous D and B holds the rotated sum.
static void Md4Step(unsigned int& a, unsigned int& b, unsigned int& c, unsigned int& d, unsigned int sum, unsigned int shift)
{
    unsigned int nextA = d;
    unsigned int updated = RotateLeft(a + sum, shift);
    d = c;
    c = b;
    b = updated;
    a = nextA;
}

// 0x06acef00. Straight-line MD4 block (retail is fully unrolled). Round 1 has
// no constant, round 2 adds 0x5A827999, round 3 adds 0x6ED9EBA1; the four state
// words are added back at the end.
void __stdcall Md4Transform(unsigned int* state, const unsigned int* block)
{
    static const unsigned int round2Index[16] = {
        0u, 4u, 8u, 12u, 1u, 5u, 9u, 13u, 2u, 6u, 10u, 14u, 3u, 7u, 11u, 15u
    };
    static const unsigned int round3Index[16] = {
        0u, 8u, 4u, 12u, 2u, 10u, 6u, 14u, 1u, 9u, 5u, 13u, 3u, 11u, 7u, 15u
    };
    static const unsigned int round1Shift[4] = { 3u, 7u, 11u, 19u };
    static const unsigned int round2Shift[4] = { 3u, 5u, 9u, 13u };
    static const unsigned int round3Shift[4] = { 3u, 9u, 11u, 15u };
    unsigned int a = state[0];
    unsigned int b = state[1];
    unsigned int c = state[2];
    unsigned int d = state[3];
    unsigned int step;

    for (step = 0; step < 16; step = step + 1)
    {
        Md4Step(a, b, c, d, Md4F(b, c, d) + block[step], round1Shift[step & 3]);
    }
    for (step = 0; step < 16; step = step + 1)
    {
        Md4Step(a, b, c, d, Md4G(b, c, d) + block[round2Index[step]] + 0x5a827999, round2Shift[step & 3]);
    }
    for (step = 0; step < 16; step = step + 1)
    {
        Md4Step(a, b, c, d, Md4H(b, c, d) + block[round3Index[step]] + 0x6ed9eba1, round3Shift[step & 3]);
    }

    state[0] = state[0] + a;
    state[1] = state[1] + b;
    state[2] = state[2] + c;
    state[3] = state[3] + d;
}

// 0x06aced90.
void __stdcall Md4Init(Md4Context* context)
{
    context->bitCountLow = 0;
    context->bitCountHigh = 0;
    context->state[0] = 0x67452301;
    context->state[1] = 0xefcdab89;
    context->state[2] = 0x98badcfe;
    context->state[3] = 0x10325476;
}

// 0x06acedc0. Index is (old bit count >> 3) & 0x3f. The high count increments
// when the low count wraps, then Length>>29 is added either way.
void __stdcall Md4Update(Md4Context* context, const unsigned char* data, unsigned int length)
{
    unsigned int countLow = context->bitCountLow;
    unsigned int index = (countLow >> 3) & 0x3f;
    unsigned int lengthBits = length * 8;
    unsigned int sum = countLow + lengthBits;
    const unsigned char* cursor = data;
    unsigned int remaining = length;

    context->bitCountLow = sum;
    if (sum < lengthBits)
    {
        context->bitCountHigh = context->bitCountHigh + 1;
    }
    context->bitCountHigh = context->bitCountHigh + (length >> 29);

    if (index != 0)
    {
        unsigned int filled = index + length;
        if (filled >= 0x40)
        {
            unsigned int need = 0x40 - index;
            CopyDwordsThenBytes(context->buffer + index, cursor, need);
            remaining = filled - 0x40;
            cursor = cursor + need;
            Md4Transform(context->state, reinterpret_cast<const unsigned int*>(context->buffer));
            index = 0;
        }
    }

    while (remaining >= 0x40)
    {
        Md4Transform(context->state, reinterpret_cast<const unsigned int*>(cursor));
        cursor = cursor + 0x40;
        remaining = remaining - 0x40;
    }

    if (remaining != 0)
    {
        CopyDwordsThenBytes(context->buffer + index, cursor, remaining);
    }
}

// 0x06aceea0. Pad length is 0x38-index, or 0x78-index when index >= 0x38.
// The 64-bit bit count is appended, then the four state words land at +0x58.
void __stdcall Md4Final(Md4Context* context)
{
    unsigned int index = (context->bitCountLow >> 3) & 0x3f;
    unsigned int padLength = 0x38;
    unsigned int* tail = reinterpret_cast<unsigned int*>(context->digest);

    if (index >= 0x38)
    {
        padLength = 0x78;
    }
    padLength = padLength - index;

    tail[0] = context->bitCountLow;
    tail[1] = context->bitCountHigh;
    Md4Update(context, g_Md4Padding, padLength);
    Md4Update(context, context->digest, 8);
    tail[0] = context->state[0];
    tail[1] = context->state[1];
    tail[2] = context->state[2];
    tail[3] = context->state[3];
}

// 0x06ace800.
int __stdcall RngInitState(RngState* state, unsigned int step, unsigned int mode, unsigned int flags)
{
    if (state == 0)
    {
        return 0;
    }
    state->index = 0;
    state->flags = flags;
    state->step = step;
    state->magic = 0x1423;
    state->size = 0x100;
    state->mode = mode;
    return 1;
}

// 0x06ace834. Does not test Buffer or Size for null.
int __stdcall RngQueryBuffer(RngState* state, unsigned char** buffer, unsigned int* size)
{
    if (state == 0 || state->magic != 0x1423)
    {
        return 0;
    }
    *buffer = state->buffer;
    *size = state->size;
    return 1;
}

// 0x06ace860. Bit 0 of the flags byte also absorbs the pool into the digest.
// The stored index is (Step + old index) mod Size, not the cursor used for the XOR.
int __stdcall RngStir(RngState* state, const void* data, unsigned int length)
{
    unsigned int savedIndex;
    unsigned int size;
    unsigned int digestLength;
    unsigned int running;
    unsigned int byteIndex;
    const unsigned char* digestBytes;
    Md4Context md4;
    Sha1Context sha;
    unsigned int shaDigest[5];

    if (state == 0 || state->magic != 0x1423)
    {
        return 0;
    }

    savedIndex = state->index;
    size = state->size;
    if (state->mode == 1)
    {
        digestLength = 0x10;
        Md4Init(&md4);
        Md4Update(&md4, static_cast<const unsigned char*>(data), length);
        if ((state->flags & 1) != 0)
        {
            Md4Update(&md4, state->buffer, state->size);
        }
        Md4Final(&md4);
        digestBytes = md4.digest;
    }
    else
    {
        digestLength = 0x14;
        Sha1Init(&sha);
        Sha1UpdateUnswapped(&sha, static_cast<const unsigned char*>(data), length);
        if ((state->flags & 1) != 0)
        {
            Sha1UpdateUnswapped(&sha, state->buffer, state->size);
        }
        Sha1Final(&sha, shaDigest);
        digestBytes = reinterpret_cast<const unsigned char*>(shaDigest);
    }

    running = savedIndex;
    byteIndex = 0;
    if (digestLength != 0)
    {
        do
        {
            if (running >= size)
            {
                running = 0;
            }
            state->buffer[running] = (unsigned char)(state->buffer[running] ^ digestBytes[byteIndex]);
            running = running + 1;
            byteIndex = byteIndex + 1;
        } while (byteIndex < digestLength);
    }

    state->index = (state->step + savedIndex) % size;
    return 1;
}

// 0x06ace9f8. lpdwDisposition is a local; retail points it at the PHKEY slot.
int __stdcall RngOpenKey(unsigned int access, void** key)
{
    DWORD disposition = 0;
    LSTATUS status = RegCreateKeyExA(
        HKEY_LOCAL_MACHINE,
        "SOFTWARE\\Microsoft\\Cryptography\\RNG",
        0,
        0,
        0,
        access,
        0,
        reinterpret_cast<PHKEY>(key),
        &disposition);
    if (status == 0)
    {
        return 1;
    }
    return 0;
}

// 0x06ace96e. Access is 1 (KEY_QUERY_VALUE). Value name is "Seed".
int __stdcall RngReadSeed(unsigned char* data, unsigned int size)
{
    HKEY key = 0;
    int opened = RngOpenKey(1, reinterpret_cast<void**>(&key));
    DWORD type = 0;
    LSTATUS status;
    if (opened == 0)
    {
        return 0;
    }
    status = RegQueryValueExA(key, "Seed", 0, &type, data, reinterpret_cast<LPDWORD>(&size));
    RegCloseKey(key);
    if (status == 0)
    {
        return 1;
    }
    return 0;
}

// 0x06ace9b5. Access is 2 (KEY_SET_VALUE). Type immediate is 3.
int __stdcall RngWriteSeed(const unsigned char* data, unsigned int size)
{
    HKEY key = 0;
    int opened = RngOpenKey(2, reinterpret_cast<void**>(&key));
    LSTATUS status;
    if (opened == 0)
    {
        return 0;
    }
    status = RegSetValueExA(key, "Seed", 0, REG_BINARY, data, size);
    RegCloseKey(key);
    if (status == 0)
    {
        return 1;
    }
    return 0;
}

// 0x06acea30.
void __stdcall Rc4Crypt(unsigned char* box, unsigned int length, unsigned char* data)
{
    unsigned int indexI = box[0x100];
    unsigned int indexJ = box[0x101];
    while (length != 0)
    {
        unsigned int swap;
        unsigned int other;
        unsigned int mix;
        indexI = (indexI + 1) & 0xffu;
        swap = box[indexI];
        indexJ = (indexJ + swap) & 0xff;
        other = box[indexJ];
        box[indexI] = (unsigned char)other;
        box[indexJ] = (unsigned char)swap;
        mix = (swap + other) & 0xff;
        *data = (unsigned char)(*data ^ box[mix]);
        data = data + 1;
        length = length - 1;
    }
    box[0x100] = (unsigned char)indexI;
    box[0x101] = (unsigned char)indexJ;
}

// 0x06acea91. The 0x40 dwords are 0x03020100, then +0x04040404 each.
void __stdcall Rc4Init(unsigned char* box, unsigned int keyLength, const unsigned char* key)
{
    unsigned int pattern = 0x03020100;
    unsigned int group;
    unsigned char* cursor = box;
    unsigned int accumulator = 0;
    unsigned int keyIndex = 0;
    unsigned int index;

    for (group = 0; group < 0x40; group = group + 1)
    {
        *reinterpret_cast<unsigned int*>(cursor) = pattern;
        cursor = cursor + 4;
        pattern = pattern + 0x04040404;
    }
    box[0x100] = 0;
    box[0x101] = 0;

    for (index = 0; index < 0x100; index = index + 1)
    {
        unsigned int swap = box[index];
        accumulator = (accumulator + key[keyIndex] + swap) & 0xff;
        keyIndex = keyIndex + 1;
        box[index] = box[accumulator];
        box[accumulator] = (unsigned char)swap;
        if (keyIndex == keyLength)
        {
            keyIndex = 0;
        }
    }
}

// 0x06aceb0f. Quarter is Length>>2 bytes. Returns 0 when Blocks, Data, or Quarter is 0.
// Each of the eight hashes is SHA-1 init / update-unswapped / final (0x06ac9250, 0x06ac9360, 0x06ac9430).
// After the fold, 29 dwords of the SHA context and 20 dwords of the intermediate digests are cleared.
int __stdcall MixShaBlocks(const unsigned char* data, unsigned int length, unsigned char* blocks)
{
    unsigned int quarter;
    const unsigned char* slice0;
    const unsigned char* slice1;
    const unsigned char* slice2;
    const unsigned char* slice3;
    unsigned char* block0;
    unsigned char* block1;
    unsigned char* block2;
    unsigned char* block3;
    Sha1Context sha;
    unsigned int folded[20];
    unsigned int* fold0;
    unsigned int* fold1;
    unsigned int* fold2;
    unsigned int* fold3;
    unsigned int word;
    unsigned int* contextWords;

    if (blocks == 0 || data == 0)
    {
        return 0;
    }
    quarter = length >> 2;
    if (quarter == 0)
    {
        return 0;
    }

    slice0 = data;
    slice1 = data + quarter;
    slice2 = slice1 + quarter;
    slice3 = slice2 + quarter;
    block0 = blocks;
    block1 = blocks + 0x14;
    block2 = blocks + 0x28;
    block3 = blocks + 0x3c;
    fold0 = folded;
    fold1 = folded + 5;
    fold2 = folded + 10;
    fold3 = folded + 15;

    Sha1Init(&sha);
    Sha1UpdateUnswapped(&sha, block0, 0x14);
    Sha1UpdateUnswapped(&sha, slice0, quarter);
    Sha1UpdateUnswapped(&sha, block1, 0x14);
    Sha1UpdateUnswapped(&sha, slice1, quarter);
    Sha1Final(&sha, fold0);

    Sha1Init(&sha);
    Sha1UpdateUnswapped(&sha, block1, 0x14);
    Sha1UpdateUnswapped(&sha, slice1, quarter);
    Sha1UpdateUnswapped(&sha, block0, 0x14);
    Sha1UpdateUnswapped(&sha, slice0, quarter);
    Sha1Final(&sha, fold1);

    Sha1Init(&sha);
    Sha1UpdateUnswapped(&sha, block2, 0x14);
    Sha1UpdateUnswapped(&sha, slice2, quarter);
    Sha1UpdateUnswapped(&sha, block3, 0x14);
    Sha1UpdateUnswapped(&sha, slice3, quarter);
    Sha1Final(&sha, fold2);

    Sha1Init(&sha);
    Sha1UpdateUnswapped(&sha, block3, 0x14);
    Sha1UpdateUnswapped(&sha, slice3, quarter);
    Sha1UpdateUnswapped(&sha, block2, 0x14);
    Sha1UpdateUnswapped(&sha, slice2, quarter);
    Sha1Final(&sha, fold3);

    Sha1Init(&sha);
    Sha1UpdateUnswapped(&sha, reinterpret_cast<const unsigned char*>(fold0), 0x14);
    Sha1UpdateUnswapped(&sha, reinterpret_cast<const unsigned char*>(fold2), 0x14);
    Sha1Final(&sha, reinterpret_cast<unsigned int*>(block0));

    Sha1Init(&sha);
    Sha1UpdateUnswapped(&sha, reinterpret_cast<const unsigned char*>(fold1), 0x14);
    Sha1UpdateUnswapped(&sha, reinterpret_cast<const unsigned char*>(fold3), 0x14);
    Sha1Final(&sha, reinterpret_cast<unsigned int*>(block1));

    Sha1Init(&sha);
    Sha1UpdateUnswapped(&sha, reinterpret_cast<const unsigned char*>(fold2), 0x14);
    Sha1UpdateUnswapped(&sha, reinterpret_cast<const unsigned char*>(fold0), 0x14);
    Sha1Final(&sha, reinterpret_cast<unsigned int*>(block2));

    Sha1Init(&sha);
    Sha1UpdateUnswapped(&sha, reinterpret_cast<const unsigned char*>(fold3), 0x14);
    Sha1UpdateUnswapped(&sha, reinterpret_cast<const unsigned char*>(fold1), 0x14);
    Sha1Final(&sha, reinterpret_cast<unsigned int*>(block3));

    contextWords = reinterpret_cast<unsigned int*>(&sha);
    for (word = 0; word < 0x1d; word = word + 1)
    {
        contextWords[word] = 0;
    }
    for (word = 0; word < 20; word = word + 1)
    {
        folded[word] = 0;
    }
    return 1;
}

// 0x06aced89. Stub in retail: always 0. Its caller passes a buffer and a DWORD* (0x40).
int __stdcall RngTryReadBlock(void*, unsigned int*)
{
    return 0;
}
