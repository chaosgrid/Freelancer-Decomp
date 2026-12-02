// CPlayerAccount, the player account record with its MD5 name and verification hashes.
//
// Implemented in Core/common_playeraccount.cpp.
//
// Retail: Common.dll, class CPlayerAccount.

#pragma once

#include "common_exports.h"
#include "common_marshalbuffer.h" // MarshalBuffer

#include <cstddef>

// ---------------------------------------------------------------------------
// CPlayerAccount — player authentication/account hash manager
// Layout: vtable+0, HashNamePtr+4, HashVerifyPtr+8 → sizeof == 0x0C
// HashNamePtr and HashVerifyPtr point to heap-allocated CMD5Hash objects (sizeof 0xDC each)
// Static: g_dwAccountIndex at RVA 0x19CEB4
// ---------------------------------------------------------------------------

class CMD5Hash; // md5hash.h (DALib)

class COMMON_API CPlayerAccount
{
public:
    virtual ~CPlayerAccount();

    CPlayerAccount();
    CPlayerAccount(const CPlayerAccount& other);

    void GenerateAccount(const char* name);
    bool LoadAccount();
    bool LoadAccountFromStrings(const char* nameHash, const char* verifyHash);
    bool VerifyAccount();

    // Text key management (static methods)
    static bool GenerateTextKey(char* outKey);
    static bool GetTextKey(char* outKey);
    static bool SetTextKey(char* key);
    // 0x062a8920 ?SetAcctIndex@CPlayerAccount@@SAXK@Z: retail body is a bare RET (ICF-folded
    // with other empty functions); it does not store into g_dwAccountIndex.
    static void SetAcctIndex(unsigned long index);

    // Account name accessors
    const char* GetAccountNameChar();
    const char* GetAccountNameSigChar();

    // Retail returns VC6 basic_string<unsigned short> (G = VC6 wchar_t) by value; ours is
    // the same function returning std::wstring:
    //   0xa6940 ?GetAccountName@CPlayerAccount@@QAE?AV?$basic_string@G...@std@@XZ
    //   0xa6ad0 ?GetAccountNameSig@CPlayerAccount@@QAE?AV?$basic_string@G...@std@@XZ
    //   0xa6c40 ?GetServerSignature@CPlayerAccount@@QAE?AV?$basic_string@G...@std@@PBD@Z
    std::wstring GetAccountName();
    std::wstring GetAccountNameSig();
    std::wstring GetServerSignature(const char* text);

protected:
    void TossHashes();

    CMD5Hash* m_HashName;      // +0x04 (heap, sizeof 0xDC)
    CMD5Hash* m_HashVerify;    // +0x08 (heap, sizeof 0xDC)

    static unsigned long s_AccountIndex;  // retail: g_dwAccountIndex
};

static_assert(sizeof(CPlayerAccount) == 0x0C, "CPlayerAccount size");
