// CMD5Hash: the MD5 digest class (used by CPlayerAccount, among others).
//
// The class is exported by DALib; the macro below keeps per-module exports of the header-defined
// members, as retail has them.
//
// Retail: DALib.dll, class MD5Hash.

#pragma once

#if defined(DALIB_EXPORTS) || defined(COMMON_EXPORTS) || defined(SERVER_EXPORTS) || defined(FREELANCER_EXPORTS)
#define MD5HASH_API __declspec(dllexport)
#else
#define MD5HASH_API __declspec(dllimport)
#endif

class MD5HASH_API CMD5Hash  // retail: MD5Hash
{
public:
    CMD5Hash();
    virtual ~CMD5Hash();

    // Retail mangling ?AddData@MD5Hash@@QAE_NQAXK@Z = `void* const` (const pointer to mutable
    // data). The body only reads data; callers holding const data cast it, as retail's did.
    bool AddData(void* const data, unsigned long length);
    bool CalcValue();
    const char* AsString();
    void FromString(const char* text);
    bool Compare(CMD5Hash& other);

    // Server .text:06ce14e0: LEA EAX,[this + 0x4]; RET.
    unsigned char* GetStatePtr()
    {
        return (unsigned char*)m_State;
    }

protected:
    void Transform(unsigned char* block);
    void Encode(unsigned char* output, unsigned long* input, unsigned long length);
    void Decode(unsigned long* output, unsigned char* input, unsigned long length);

    unsigned long m_State[4];         // +0x04
    unsigned long m_BitCountLow;      // +0x14
    unsigned long m_BitCountHigh;     // +0x18
    unsigned char m_Buffer[64];       // +0x1c
    char m_StringValue[128];          // +0x5c
};

// Server .text:06ce15da: PUSH 0xdc is the element size its vector deleting
// destructor hands the array helper.
static_assert(sizeof(CMD5Hash) == 0xdc, "CMD5Hash sizeof 0xdc");
