// The random byte stream and the Lucas ladder of the movie.dll crypto library.
//
// GenerateRngBytes fills a buffer with random bytes, collecting entropy from system information
// (OS version, user and computer names, performance counters) and from the kernel's random
// device. LadderLucasModulo is the multiply-and-square ladder that evaluates a Lucas sequence
// modulo a number. Declared in Crypto.h.
//
// Retail: movie.dll, the random stream and Lucas ladder code.

#include "Crypto.h"
#include "Limbs.h"


#include <stddef.h>
#include <windows.h>
#include <winternl.h>

static_assert(sizeof(OSVERSIONINFOA) == 0x94, "version info");
static_assert(offsetof(OSVERSIONINFOA, dwPlatformId) == 0x10, "platform id");
static_assert(sizeof(SYSTEM_PROCESSOR_PERFORMANCE_INFORMATION) == 0x30 && sizeof(SYSTEM_PERFORMANCE_INFORMATION) == 0x138, "NtQuerySystemInformation buffer sizes");
static_assert(sizeof(SYSTEM_EXCEPTION_INFORMATION) == 0x10 && sizeof(SYSTEM_LOOKASIDE_INFORMATION) == 0x20, "NtQuerySystemInformation buffer sizes");

// Variables local to this file.
namespace
{
    // DAT_06add3c0, DAT_06add3c4, DAT_06add3c8, with their retail initial bytes.
    unsigned int g_PoolCapacity = 0x200;
    unsigned int g_PoolIndex = 0x4000;
    unsigned int g_PlatformNt = 1;

    // DAT_06ae0ad8, DAT_06ae0ae0 (0x50 bytes), DAT_06ae0b30 (RC4 box, indices at +0x100).
    unsigned int g_UserNameLength = 0;
    unsigned char g_RngSeed[0x50];
    unsigned char g_Rc4Box[0x102];

    // DAT_06ae0c34, DAT_06ae0c38, DAT_06ae0d58 (0x10), DAT_06ae0d68 (0x101).
    unsigned int g_ComputerNameLength = 0;
    RngState g_RngState;
    unsigned char g_ComputerName[0x10];
    unsigned char g_UserName[0x101];
} // namespace

typedef long (__stdcall* NtQuerySystemInformationFn)(unsigned int classValue, void* buffer, unsigned int length, unsigned int* returned);
typedef long (__stdcall* NtOpenFileFn)(void** handle, unsigned int access, void* attributes, void* ioStatus, unsigned int share, unsigned int options);
typedef void (__stdcall* RtlInitUnicodeStringFn)(void* destination, const wchar_t* source);
typedef int (__stdcall* GetCursorPosFn)(void* point);
typedef long (__stdcall* GetMessageTimeFn)();

// Variables local to this file.
namespace
{
    // DAT_06ae0e6c, DAT_06ae0e70, DAT_06ae0e74, DAT_06ae0e78, DAT_06ae0e7c.
    NtQuerySystemInformationFn g_NtQuerySystemInformation = 0;
    NtOpenFileFn g_NtOpenFile = 0;
    RtlInitUnicodeStringFn g_RtlInitUnicodeString = 0;
    GetCursorPosFn g_GetCursorPos = 0;
    GetMessageTimeFn g_GetMessageTime = 0;

    // DAT_06ae0e80, DAT_06ae0e84.
    unsigned int g_RngReady = 0;
    unsigned int g_PlatformReady = 0;
} // namespace

// 16-byte request at 0x06acca22. Magic 0x10 lives in the first dword.
// Retail size 0x10.
struct RngRequest
{
    unsigned int magic;
    unsigned int flags;
    unsigned int data;
    unsigned int length;
};

// OBJECT_ATTRIBUTES is 0x18 bytes in the 0x06acd11d frame. UNICODE_STRING is 8.
struct KernelUnicodeString
{
    unsigned short length;
    unsigned short maximumLength;
    wchar_t* buffer;
};

struct KernelObjectAttributes
{
    unsigned int length;
    void* rootDirectory;
    KernelUnicodeString* objectName;
    unsigned int attributes;
    void* securityDescriptor;
    void* securityQualityOfService;
};

static_assert(sizeof(KernelUnicodeString) == 8, "UNICODE_STRING");
static_assert(sizeof(KernelObjectAttributes) == 0x18, "OBJECT_ATTRIBUTES");

// Helpers local to this file.
namespace
{
    // (address & 3) + Payload. JA skips the advance. Equal still advances.
    bool Commit(unsigned char*& cursor, unsigned int& remaining, unsigned int payload)
    {
        unsigned int stride = (reinterpret_cast<unsigned int>(cursor) & 3) + payload;
        if (stride > remaining)
        {
            return false;
        }
        remaining = remaining - stride;
        cursor = cursor + stride;
        return true;
    }

    // Same stride. The cursor register is replaced by the stride and is not written back.
    void AccountTail(unsigned char* cursor, unsigned int& remaining, unsigned int payload)
    {
        unsigned int stride = (reinterpret_cast<unsigned int>(cursor) & 3) + payload;
        if (stride <= remaining)
        {
            remaining = remaining - stride;
        }
    }

    bool AppendDword(unsigned char*& cursor, unsigned int& remaining, unsigned int value)
    {
        *reinterpret_cast<unsigned int*>(cursor) = value;
        return Commit(cursor, remaining, 4);
    }

    // Fixed-size NtQuerySystemInformation. Status < 0 leaves the cursor where it is.
    // A stride that does not fit aborts the gather.
    bool AppendSystemInfo(unsigned char*& cursor, unsigned int& remaining, unsigned int classValue, unsigned int want)
    {
        unsigned int returned = 0;
        long status;
        if (remaining < want)
        {
            return false;
        }
        status = g_NtQuerySystemInformation(classValue, cursor, want, &returned);
        if (status < 0)
        {
            return true;
        }
        return Commit(cursor, remaining, returned);
    }

    // 0x06acd1bf. RET 0. Cached after the first call. 1 means the NT branch.
    unsigned int __stdcall QueryRngPlatform()
    {
        OSVERSIONINFOA version;
        unsigned int* words;
        unsigned int index;
        HMODULE module;
        if (g_PlatformReady != 0)
        {
            return g_PlatformNt;
        }
        words = reinterpret_cast<unsigned int*>(&version);
        for (index = 0; index < 0x25; index = index + 1)
        {
            words[index] = 0;
        }
        version.dwOSVersionInfoSize = 0x94;
#pragma warning(suppress: 4996)
        if (GetVersionExA(&version) != 0)
        {
            if (version.dwPlatformId == 2)
            {
                g_PlatformNt = 1;
            }
            else
            {
                g_PlatformNt = 0;
            }
            if (g_PlatformNt != 0)
            {
                module = GetModuleHandleW(L"ntdll.dll");
                if (module != 0)
                {
                    g_NtQuerySystemInformation = reinterpret_cast<NtQuerySystemInformationFn>(GetProcAddress(module, "NtQuerySystemInformation"));
                    if (g_NtQuerySystemInformation != 0)
                    {
                        g_PoolCapacity = 0x4000;
                    }
                    g_NtOpenFile = reinterpret_cast<NtOpenFileFn>(GetProcAddress(module, "NtOpenFile"));
                    g_RtlInitUnicodeString = reinterpret_cast<RtlInitUnicodeStringFn>(GetProcAddress(module, "RtlInitUnicodeString"));
                }
            }
            else
            {
                module = LoadLibraryA("user32.dll");
                if (module != 0)
                {
                    g_GetCursorPos = reinterpret_cast<GetCursorPosFn>(GetProcAddress(module, "GetCursorPos"));
                    g_GetMessageTime = reinterpret_cast<GetMessageTimeFn>(GetProcAddress(module, "GetMessageTime"));
                }
            }
        }
        g_PlatformReady = 1;
        return g_PlatformNt;
    }

    // 0x06acd11d. RET 0x10. Opens \Device\KsecDD and issues IOCTL 0x390008.
    // Returns the DeviceIoControl result. Every miss returns 0.
    int __stdcall ReadKsecRandom(void* input, unsigned int inputLength, void* output, unsigned int* outputLength)
    {
        KernelUnicodeString name;
        KernelObjectAttributes attributes;
        unsigned int ioStatus[2];
        void* handle;
        long status;
        int control;
        if (QueryRngPlatform() == 0 || g_NtOpenFile == 0 || g_RtlInitUnicodeString == 0)
        {
            return 0;
        }
        g_RtlInitUnicodeString(&name, L"\\Device\\KsecDD");
        attributes.length = 0x18;
        attributes.rootDirectory = 0;
        attributes.objectName = &name;
        attributes.attributes = 0x40;
        attributes.securityDescriptor = 0;
        attributes.securityQualityOfService = 0;
        status = g_NtOpenFile(&handle, 0x100001u, &attributes, ioStatus, 7u, 0x10u);
        if (status < 0)
        {
            return 0;
        }
        control = DeviceIoControl(handle, 0x390008, input, inputLength, output, *outputLength, reinterpret_cast<LPDWORD>(outputLength), 0);
        CloseHandle(handle);
        return control;
    }

    // Bytes actually consumed in the 0xE00 gather buffer. An early exit keeps the
    // remaining count as it was at the exit.
    unsigned int CollectEntropy(unsigned char* entropy, const unsigned char* seed, unsigned int seedLength)
    {
        unsigned int remaining = 0xE00;
        unsigned int bound;
        unsigned char* cursor;
        unsigned int nameSize;
        unsigned int userSize;
        unsigned int returned;
        long status;
        if (seedLength > 0xE00)
        {
            return remaining;
        }
        CopyBytes(entropy, seed, seedLength);
        bound = (reinterpret_cast<unsigned int>(entropy) & 3) + seedLength;
        if (bound > 0xE00)
        {
            return remaining;
        }
        cursor = entropy + bound;
        remaining = 0xE00 - bound;
        if (!AppendDword(cursor, remaining, GetCurrentProcessId()))
        {
            return remaining;
        }
        if (!AppendDword(cursor, remaining, GetCurrentThreadId()))
        {
            return remaining;
        }
        if (!AppendDword(cursor, remaining, GetTickCount()))
        {
            return remaining;
        }
        if (remaining < 0x10)
        {
            return remaining;
        }
        GetLocalTime(reinterpret_cast<LPSYSTEMTIME>(cursor));
        if (!Commit(cursor, remaining, 0x10))
        {
            return remaining;
        }
        if (remaining < 8)
        {
            return remaining;
        }
        QueryPerformanceCounter(reinterpret_cast<LARGE_INTEGER*>(cursor));
        if (!Commit(cursor, remaining, 8))
        {
            return remaining;
        }
        if (remaining < 0x20)
        {
            return remaining;
        }
        *reinterpret_cast<unsigned int*>(cursor) = 0x20;
        GlobalMemoryStatus(reinterpret_cast<LPMEMORYSTATUS>(cursor));
        if (!Commit(cursor, remaining, 0x20))
        {
            return remaining;
        }
        if (remaining < 0x10)
        {
            return remaining;
        }
        GetDiskFreeSpaceA(0,
            reinterpret_cast<LPDWORD>(cursor),
            reinterpret_cast<LPDWORD>(cursor + 4),
            reinterpret_cast<LPDWORD>(cursor + 8),
            reinterpret_cast<LPDWORD>(cursor + 12));
        if (!Commit(cursor, remaining, 0x10))
        {
            return remaining;
        }
        if (g_ComputerNameLength == 0)
        {
            nameSize = 0x10;
            if (GetComputerNameA(reinterpret_cast<LPSTR>(g_ComputerName), reinterpret_cast<LPDWORD>(&nameSize)) != 0)
            {
                g_ComputerNameLength = nameSize;
            }
        }
        if (g_ComputerNameLength != 0)
        {
            if (remaining < g_ComputerNameLength)
            {
                return remaining;
            }
            CopyBytes(cursor, g_ComputerName, g_ComputerNameLength);
            if (!Commit(cursor, remaining, g_ComputerNameLength))
            {
                return remaining;
            }
        }
        if (g_UserNameLength == 0)
        {
            userSize = 0x101;
            if (GetUserNameA(reinterpret_cast<LPSTR>(g_UserName), reinterpret_cast<LPDWORD>(&userSize)) != 0)
            {
                g_UserNameLength = userSize - 1;
            }
        }
        if (g_UserNameLength != 0)
        {
            if (remaining < g_UserNameLength)
            {
                return remaining;
            }
            CopyBytes(cursor, g_UserName, g_UserNameLength);
            if (!Commit(cursor, remaining, g_UserNameLength))
            {
                return remaining;
            }
        }
        if (QueryRngPlatform() == 0)
        {
            if (remaining < 8)
            {
                return remaining;
            }
            g_GetCursorPos(cursor);
            if (!Commit(cursor, remaining, 8))
            {
                return remaining;
            }
            if (remaining < 4)
            {
                return remaining;
            }
            *reinterpret_cast<unsigned int*>(cursor) = (unsigned int)g_GetMessageTime();
            AccountTail(cursor, remaining, 4);
            return remaining;
        }
        returned = 0x40;
        if (remaining < 0x40)
        {
            return remaining;
        }
        if (RngTryReadBlock(cursor, &returned) != 0)
        {
            if (!Commit(cursor, remaining, returned))
            {
                return remaining;
            }
        }
        if (g_NtQuerySystemInformation == 0 || remaining < 0x30)
        {
            return remaining;
        }
        if (!AppendSystemInfo(cursor, remaining, SystemProcessorPerformanceInformation, sizeof(SYSTEM_PROCESSOR_PERFORMANCE_INFORMATION)))
        {
            return remaining;
        }
        if (!AppendSystemInfo(cursor, remaining, SystemPerformanceInformation, sizeof(SYSTEM_PERFORMANCE_INFORMATION)))
        {
            return remaining;
        }
        if (!AppendSystemInfo(cursor, remaining, SystemExceptionInformation, sizeof(SYSTEM_EXCEPTION_INFORMATION)))
        {
            return remaining;
        }
        if (!AppendSystemInfo(cursor, remaining, SystemLookasideInformation, sizeof(SYSTEM_LOOKASIDE_INFORMATION)))
        {
            return remaining;
        }
        returned = remaining;
        status = g_NtQuerySystemInformation(SystemInterruptInformation, cursor, remaining, &returned);
        if (status >= 0)
        {
            if (!Commit(cursor, remaining, returned))
            {
                return remaining;
            }
        }
        returned = remaining;
        status = g_NtQuerySystemInformation(SystemProcessInformation, cursor, remaining, &returned);
        if (status < 0)
        {
            return remaining;
        }
        AccountTail(cursor, remaining, returned);
        return remaining;
    }

    // 0x06accca6. RET 0x10.
    // Ksec success returns 1. Otherwise the 0xE00 buffer is mixed into the seed,
    // the previous seed keys RC4 over the new seed, and that ciphertext is written
    // back. The output is then RC4'd under the new seed. The box is cleared
    // (0x40 dwords and one word).
    int __stdcall GatherRngBytes(const unsigned char* seed, unsigned int seedLength, unsigned char* output, unsigned int* outputLength)
    {
        unsigned char scratch[0xE04];
        unsigned char box[0x102];
        unsigned char folded[0x50];
        unsigned int remaining;
        int mixed;
        if (ReadKsecRandom(const_cast<unsigned char*>(seed), seedLength, output, outputLength) != 0)
        {
            return 1;
        }
        remaining = CollectEntropy(scratch, seed, seedLength);
        Rc4Init(box, 0x50, g_RngSeed);
        mixed = MixShaBlocks(scratch, 0xE00 - remaining, g_RngSeed);
        CopyBytes(folded, g_RngSeed, 0x50);
        Rc4Crypt(box, 0x50, folded);
        RngWriteSeed(folded, 0x50);
        Rc4Init(box, 0x50, g_RngSeed);
        Rc4Crypt(box, *outputLength, output);
        ZeroBytes(box, 0x102);
        return mixed;
    }

    // 0x06accbd0. RET 8.
    // Stirs Data into the pool. When the cursor is not below the capacity, refills
    // the RC4 box from 0x100 gathered bytes and clears those bytes. Returns the
    // byte count written, 0 on a failed stir or refill, or 1 after forcing the
    // caller's count to 0 when the unsigned remainder exceeds the capacity.
    unsigned int __stdcall ReadRngChunk(unsigned char* data, unsigned int* count)
    {
        unsigned char* pool = 0;
        unsigned int poolSize = 0;
        unsigned int chunk = 0x100;
        unsigned char temp[0x100];
        unsigned int available;
        if (RngStir(&g_RngState, data, *count) == 0)
        {
            return 0;
        }
        if (g_PoolIndex >= g_PoolCapacity)
        {
            if (RngQueryBuffer(&g_RngState, &pool, &poolSize) == 0)
            {
                return 0;
            }
            if (GatherRngBytes(pool, poolSize, temp, &chunk) == 0)
            {
                return 0;
            }
            Rc4Init(g_Rc4Box, chunk, temp);
            g_PoolIndex = 0;
            ZeroBytes(temp, chunk);
        }
        available = g_PoolCapacity - g_PoolIndex;
        if (available > g_PoolCapacity)
        {
            *count = 0;
            return 1;
        }
        if (*count > available)
        {
            *count = available;
        }
        Rc4Crypt(g_Rc4Box, *count, data);
        g_PoolIndex = g_PoolIndex + *count;
        return *count;
    }

    // 0x06accb95. RET 0xC. The first argument is unread.
    int __stdcall ReadRngStream(unsigned int, unsigned char* output, unsigned int length)
    {
        unsigned int done = 0;
        if (length == 0)
            return 1;

        do
        {
            unsigned int chunk = length - done;
            if (ReadRngChunk(output + done, &chunk) == 0)
            {
                return 0;
            }
            done = done + chunk;
        }
        while (done < length);
        return 1;
    }

    // 0x06accb47. RET 8. Always returns 1. Copies min(Count, pool size) bytes
    // from the pool when both arguments are non-zero and the pool query succeeds.
    int __stdcall CopyRngPrefix(void* dest, unsigned int count)
    {
        unsigned char* pool = 0;
        unsigned int available = 0;
        unsigned int amount;
        if (dest == 0 || count == 0)
        {
            return 1;
        }
        if (RngQueryBuffer(&g_RngState, &pool, &available) == 0)
        {
            return 1;
        }
        amount = available;
        if (count <= available)
        {
            amount = count;
        }
        CopyBytes(reinterpret_cast<unsigned char*>(dest), pool, amount);
        return 1;
    }

    // 0x06accaf0. RET 8. Always returns 1.
    // The first call inits the global pool (step 7, mode 1, flags 0) and reads
    // 0x50 seed bytes. A following call only stirs when both slots are present
    // and the length dword is non-zero.
    int __stdcall StirRngSeed(unsigned int* dataSlot, unsigned int* lengthSlot)
    {
        if (g_RngReady == 0)
        {
            RngInitState(&g_RngState, 7, 1, 0);
            RngReadSeed(g_RngSeed, 0x50);
            g_RngReady = 1;
        }
        if (dataSlot != 0 && lengthSlot != 0 && *lengthSlot != 0)
        {
            RngStir(&g_RngState, reinterpret_cast<void*>(*dataSlot), *lengthSlot);
        }
        return 1;
    }

    // 0x06acca22. RET 0xC. Magic other than 0x10 returns 0.
    // Bit 0 of Flags selects GatherRngBytes; otherwise the pool stream is used.
    // When Data and Length are both non-zero they are stirred in and then the
    // pool prefix is copied over that buffer. The return is the fill result.
    int __stdcall FillRngBuffer(RngRequest* request, unsigned char* output, unsigned int length)
    {
        unsigned int* dataSlot = 0;
        unsigned int* lengthSlot = 0;
        int result;
        if (request->magic != 0x10)
        {
            return 0;
        }
        if (request->data != 0 && request->length != 0)
        {
            dataSlot = &request->data;
            lengthSlot = &request->length;
        }
        StirRngSeed(dataSlot, lengthSlot);
        if ((request->flags & 1) == 0)
        {
            result = ReadRngStream(0, output, length);
        }
        else
        {
            result = GatherRngBytes(0, 0, output, &length);
        }
        if (dataSlot != 0 && lengthSlot != 0)
        {
            CopyRngPrefix(reinterpret_cast<void*>(*dataSlot), *lengthSlot);
        }
        return result;
    }
} // namespace

// 0x06acca95. RET 0x10.
void __stdcall GenerateRngBytes(unsigned int* seed, unsigned int* seedLength, unsigned char* output, unsigned int length)
{
    RngRequest request;
    request.magic = 0;
    request.flags = 0;
    request.data = 0;
    request.length = 0;
    request.magic = 0x10;
    if (seed == 0 || seedLength == 0)
    {
        FillRngBuffer(&request, output, length);
        return;
    }
    request.data = *seed;
    request.length = *seedLength;
    FillRngBuffer(&request, output, length);
    *seedLength = request.length;
}

// 0x06acd2b0. RET 0x1C.
// Work is 0x251c bytes: the square at +0, the shift slot at +0x100, the product scratch at +0x200.
// Square becomes P*P - (Q<<2). The loop walks exponent bits from (bit length - 2) down to 0.
void __stdcall LadderLucasModulo(unsigned int* first, unsigned int* second, unsigned int* third, unsigned int count, unsigned int* fourth, unsigned int* fifth, unsigned int* context)
{
    int bitLength = LimbBitLength(reinterpret_cast<int>(third), (int)count);
    unsigned int limbCount = context[0x40];
    unsigned char* work = reinterpret_cast<unsigned char*>(Movie_AllocateBlock(0x251c));
    unsigned int byteCount;
    unsigned int* square;
    unsigned int* shifted;
    unsigned int* product;
    int bitIndex;
    if (work == 0)
    {
        byteCount = limbCount * 4;
        ZeroBytes(reinterpret_cast<unsigned char*>(fourth), byteCount);
        ZeroBytes(reinterpret_cast<unsigned char*>(fifth), byteCount);
        return;
    }
    if (bitLength == 0)
    {
        Movie_AddModulo(context + 0x451, context + 0x451, fifth, context);
        ZeroLimbs(fourth, limbCount);
        Movie_FreeBlock(work);
        return;
    }
    byteCount = limbCount * 4;
    CopyBytes(reinterpret_cast<unsigned char*>(fifth), reinterpret_cast<unsigned char*>(first), byteCount);
    CopyBytes(reinterpret_cast<unsigned char*>(fourth), reinterpret_cast<unsigned char*>(context + 0x451), byteCount);
    square = reinterpret_cast<unsigned int*>(work);
    shifted = reinterpret_cast<unsigned int*>(work + 0x100);
    product = reinterpret_cast<unsigned int*>(work + 0x200);
    Movie_ShiftModulo(second, 2, shifted, context);
    Movie_MultiplyModulo(first, first, square, context, product);
    Movie_SubtractModulo(square, shifted, square, context);
    bitIndex = bitLength - 1;
    if (bitIndex != 0)
    {
        do
        {
            unsigned int index;
            unsigned int bitWord;
            bitIndex = bitIndex - 1;
            index = (unsigned int)bitIndex;
            Movie_MultiplyModulo(fourth, fourth, shifted, context, product);
            Movie_MultiplyModulo(shifted, square, shifted, context, product);
            Movie_MultiplyModulo(fourth, fifth, fourth, context, product);
            Movie_MultiplyModulo(fifth, fifth, fifth, context, product);
            Movie_AddModulo(fifth, shifted, fifth, context);
            Movie_ShiftModulo(fifth, -1, fifth, context);
            bitWord = third[index >> 5];
            if (((bitWord >> (index & 0x1f)) & 1) == 0)
                continue;

            Movie_MultiplyModulo(square, fourth, shifted, context, product);
            Movie_MultiplyModulo(first, fourth, fourth, context, product);
            Movie_AddModulo(fourth, fifth, fourth, context);
            Movie_ShiftModulo(fourth, -1, fourth, context);
            Movie_MultiplyModulo(first, fifth, fifth, context, product);
            Movie_AddModulo(fifth, shifted, fifth, context);
            Movie_ShiftModulo(fifth, -1, fifth, context);
        }
        while (bitIndex != 0);
    }
    Movie_FreeBlock(work);
}
