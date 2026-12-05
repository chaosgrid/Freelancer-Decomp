// CPlayerAccount: the MD5-hashed player account kept in the registry, and its text key.
//
// CMD5Hash is in DALib (src/Engine/DALib/MD5Hash.cpp), not duplicated here.
//
// Retail: Common.dll, class CPlayerAccount.

#pragma comment(lib, "winmm.lib")  // For timeGetTime() (also used by PhysicalSystem.cpp)
#pragma comment(lib, "rpcrt4.lib") // For UuidCreate() in SeedMachineHash

#include "Common/PlayerAccount.h"
#include "DALib/MD5Hash.h" // CMD5Hash for CPlayerAccount
#include "DACOM/FdumpSeverity.h" // FormatFdumpText

#include <windows.h>
#include <mmsystem.h> // timeGetTime -- SeedMachineHash
#include <rpc.h>      // UUID / UuidCreate for SeedMachineHash's fallback
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cwchar>
#include <string>

// Helpers local to this file.
namespace
{
    const char g_AccountKeyPath[] = "Software\\Microsoft\\Microsoft Games\\Freelancer\\1.0";

    // The tail the text-key checksum uses: Str + strlen(Str) - 4, the last four characters
    // of an MD5 text (inlined at 06306f6d, 063070a5, 063073cf).
    const char* LastFourChars(const char* str)
    {
        return str + strlen(str) - 4;
    }

    bool IsAllZero(const unsigned char* data, unsigned long size)
    {
        for (unsigned long index = 0; index < size; ++index)
        {
            if (data[index] != 0)
                return false;
        }
        return true;
    }

    // FUN_06306720: seeds Hash with the machine's DigitalProductId (Windows 9x key first,
    // then the NT key; a UuidCreate fallback when neither has a usable one) and the user name
    // (timeGetTime as text when GetUserNameA fails). Always returns true.
    bool SeedMachineHash(CMD5Hash& hash)
    {
        HKEY key9X = nullptr;
        HKEY keyNT = nullptr;
        RegOpenKeyExA(HKEY_LOCAL_MACHINE, "Software\\Microsoft\\Windows\\CurrentVersion\\",
                      0, KEY_QUERY_VALUE, &key9X);
        RegOpenKeyExA(HKEY_LOCAL_MACHINE, "Software\\Microsoft\\Windows NT\\CurrentVersion\\",
                      0, KEY_QUERY_VALUE, &keyNT);

        // One size variable for both queries: it is set to 0x400 once and the NT query reuses
        // whatever the 9x query left in it.
        bool gotProductID = false;
        unsigned char productID[0x400];
        DWORD productIDSize = sizeof(productID);
        if (key9X != nullptr)
        {
            if (RegQueryValueExA(key9X, "DigitalProductId", nullptr, nullptr, productID,
                                 &productIDSize) == ERROR_SUCCESS)
                gotProductID = true;
            RegCloseKey(key9X);
        }
        if (keyNT != nullptr)
        {
            if (!gotProductID &&
                RegQueryValueExA(keyNT, "DigitalProductId", nullptr, nullptr, productID,
                                 &productIDSize) == ERROR_SUCCESS)
                gotProductID = true;
            RegCloseKey(keyNT);
        }
        // Wine sets DigitalProductId to zero bytes only. Such a value identifies no machine:
        // every Wine installation with the same user name would get the same account and the
        // same server signature. It counts as missing. The original uses it as it is.
        if (gotProductID && IsAllZero(productID, productIDSize))
            gotProductID = false;
        if (!gotProductID)
        {
            UuidCreate(reinterpret_cast<UUID*>(productID));
            productIDSize = 0x10;
        }
        hash.AddData(productID, productIDSize);

        char userName[0x104];
        DWORD userNameSize = 0x101;
        if (!GetUserNameA(userName, &userNameSize))
            sprintf(userName, "%u", timeGetTime());
        hash.AddData(userName, (unsigned long)strlen(userName));
        return true;
    }

    // The widening tail shared by 0xa6940 / 0xa6ad0 / 0xa6c40: strlen+1 wide characters are
    // malloc'd, mbstowcs converts the whole string including its terminator, wcslen of the
    // result is what gets assigned, and the buffer is freed.
    void AssignWidenedHash(std::wstring& out, const char* source)
    {
        const size_t count = strlen(source) + 1;
        wchar_t* wide = static_cast<wchar_t*>(malloc(count * sizeof(wchar_t)));
        mbstowcs(wide, source, count);
        out.assign(wide, wcslen(wide));
        free(wide);
    }
} // namespace

// ===========================================================================
// CPlayerAccount
// ===========================================================================

unsigned long CPlayerAccount::s_AccountIndex = 0;

CPlayerAccount::CPlayerAccount()
    : m_HashName(nullptr)
    , m_HashVerify(nullptr)
{
}

CPlayerAccount::CPlayerAccount(const CPlayerAccount& other)
    : m_HashName(other.m_HashName)
    , m_HashVerify(other.m_HashVerify)
{
}

CPlayerAccount::~CPlayerAccount()
{
    TossHashes();
}

void CPlayerAccount::SetAcctIndex(unsigned long index)
{
    // 0x062a8920 (empty): retail ignores Index and leaves g_dwAccountIndex untouched.
    (void)index;
}

void CPlayerAccount::TossHashes()
{
    // 0x063065a0
    if (m_HashName != nullptr)
    {
        delete m_HashName;
        m_HashName = nullptr;
    }
    if (m_HashVerify != nullptr)
    {
        delete m_HashVerify;
        m_HashVerify = nullptr;
    }
}

void CPlayerAccount::GenerateAccount(const char* name)
{
    // 0x063065d0. AsString is called twice (length, then pointer), as retail does.
    TossHashes();
    m_HashName = new CMD5Hash();
    m_HashVerify = new CMD5Hash();

    if (!SeedMachineHash(*m_HashName))
    {
        TossHashes();
        return;
    }

    if (name != nullptr)
        m_HashName->AddData((void*)name, (unsigned long)strlen(name));
    m_HashName->CalcValue();

    const unsigned long nameLength = (unsigned long)strlen(m_HashName->AsString());
    m_HashVerify->AddData((void*)m_HashName->AsString(), nameLength);
    m_HashVerify->CalcValue();
}

bool CPlayerAccount::LoadAccount()
{
    // 0x063063a0: true once the key opened, whether or not the values were there.
    TossHashes();
    m_HashName = new CMD5Hash();
    m_HashVerify = new CMD5Hash();

    HKEY key = nullptr;
    if (RegOpenKeyA(HKEY_CURRENT_USER, g_AccountKeyPath, &key) != ERROR_SUCCESS)
        return false;

    char buffer[0x400];
    DWORD bufSize = sizeof(buffer);
    if (RegQueryValueExA(key, "MPAccountName", nullptr, nullptr, (LPBYTE)buffer, &bufSize) ==
        ERROR_SUCCESS)
        m_HashName->FromString(buffer);

    bufSize = sizeof(buffer);
    if (RegQueryValueExA(key, "MPAccountNameSig", nullptr, nullptr, (LPBYTE)buffer, &bufSize) ==
        ERROR_SUCCESS)
        m_HashVerify->FromString(buffer);

    RegCloseKey(key);
    return true;
}

bool CPlayerAccount::LoadAccountFromStrings(const char* nameHash, const char* verifyHash)
{
    // 0x063062c0
    TossHashes();
    m_HashName = new CMD5Hash();
    m_HashVerify = new CMD5Hash();
    m_HashName->FromString(nameHash);
    m_HashVerify->FromString(verifyHash);
    return true;
}

bool CPlayerAccount::VerifyAccount()
{
    // 0x06306870
    if (m_HashName == nullptr || m_HashVerify == nullptr)
        return false;

    const char* nameStr = m_HashName->AsString();
    CMD5Hash tempHash;
    tempHash.AddData((void*)nameStr, (unsigned long)strlen(nameStr));
    tempHash.CalcValue();
    return m_HashVerify->Compare(tempHash);
}

bool CPlayerAccount::GenerateTextKey(char* outKey)
{
    // 0x06306df0: OutKey = MD5(machine seed [+ account index]) text + "-" + the last four
    // characters of the MD5 of that text. The three debug lines are retail's own.
    char debugLine[0x2000];
    CMD5Hash keyHash;
    if (!SeedMachineHash(keyHash))
        return false;

    if (s_AccountIndex != 0)
        keyHash.AddData(&s_AccountIndex, 4);
    keyHash.CalcValue();

    const char* rawKey = keyHash.AsString();
    OutputDebugStringA(FormatFdumpText(debugLine, "Raw key: %s\n", rawKey));

    CMD5Hash verifyHash;
    OutputDebugStringA(FormatFdumpText(debugLine, "Raw key length: %d\n", (int)strlen(rawKey)));
    verifyHash.AddData((void*)rawKey, (unsigned long)strlen(rawKey));
    verifyHash.CalcValue();

    strcpy(outKey, rawKey);
    strcat(outKey, "-");

    const char* verifyStr = verifyHash.AsString();
    OutputDebugStringA(FormatFdumpText(debugLine, "Verify hash: %s\n", verifyStr));
    strcat(outKey, LastFourChars(verifyStr));
    return true;
}

bool CPlayerAccount::SetTextKey(char* key)
{
    // 0x06307010. Key's first 0x23 bytes are MD5-hashed; the last four characters of that
    // text must equal the string at Key+0x24, or nothing is written. Then, under HKCU,
    // "InstallKey" = Key, "MPAccountName" = MD5(Key) text and "MPAccountNameSig" = MD5 of
    // that text -- the two values LoadAccount reads back.
    char debugLine[0x2000];
    CMD5Hash keyHash;
    OutputDebugStringA(FormatFdumpText(debugLine, "Key length: %d\n", 0x23));
    keyHash.AddData(key, 0x23);
    keyHash.CalcValue();
    if (strcmp(LastFourChars(keyHash.AsString()), key + 0x24) != 0)
        return false;

    HKEY regKey = nullptr;
    DWORD disposition = 0;
    if (RegCreateKeyExA(HKEY_CURRENT_USER, g_AccountKeyPath, 0, nullptr, 0,
                        KEY_QUERY_VALUE | KEY_SET_VALUE, nullptr, &regKey, &disposition) !=
        ERROR_SUCCESS)
        return false;

    RegSetValueExA(regKey, "InstallKey", 0, REG_SZ, reinterpret_cast<const BYTE*>(key), (DWORD)strlen(key));

    CMD5Hash nameHash;
    nameHash.AddData(key, (unsigned long)strlen(key));
    nameHash.CalcValue();
    const char* nameHashStr = nameHash.AsString();
    RegSetValueExA(regKey, "MPAccountName", 0, REG_SZ, reinterpret_cast<const BYTE*>(nameHashStr),
                   (DWORD)strlen(nameHashStr));

    CMD5Hash sigHash;
    sigHash.AddData((void*)nameHashStr, (unsigned long)strlen(nameHashStr));
    sigHash.CalcValue();
    const char* sigHashStr = sigHash.AsString();
    RegSetValueExA(regKey, "MPAccountNameSig", 0, REG_SZ, reinterpret_cast<const BYTE*>(sigHashStr),
                   (DWORD)strlen(sigHashStr));

    RegCloseKey(regKey);
    return true;
}

bool CPlayerAccount::GetTextKey(char* outKey)
{
    // 0x06307310. Reads "InstallKey" (up to 0x29 bytes) and, when the same checksum as
    // SetTextKey holds, copies it into OutKey. RegCloseKey runs on every path, the failed
    // open included (with the handle still 0).
    HKEY key = nullptr;
    bool result = false;
    // Retail's stack buffer is 0x2c bytes and uninitialised; the port zeroes it.
    char buffer[0x2c] = {};
    if (RegOpenKeyExA(HKEY_CURRENT_USER, g_AccountKeyPath, 0, KEY_QUERY_VALUE, &key) ==
        ERROR_SUCCESS)
    {
        DWORD bufSize = 0x29;
        if (RegQueryValueExA(key, "InstallKey", nullptr, nullptr, (LPBYTE)buffer, &bufSize) ==
            ERROR_SUCCESS)
        {
            CMD5Hash keyHash;
            keyHash.AddData(buffer, 0x23);
            keyHash.CalcValue();
            if (strcmp(LastFourChars(keyHash.AsString()), buffer + 0x24) == 0)
            {
                strcpy(outKey, buffer);
                result = true;
            }
        }
    }
    RegCloseKey(key);
    return result;
}

const char* CPlayerAccount::GetAccountNameChar()
{
    // 0x06306920
    if (m_HashName != nullptr)
        return m_HashName->AsString();
    return "";
}

const char* CPlayerAccount::GetAccountNameSigChar()
{
    // 0x06306ab0
    if (m_HashVerify != nullptr)
        return m_HashVerify->AsString();
    return "";
}

std::wstring CPlayerAccount::GetAccountName()
{
    // RVA 0xa6940
    std::wstring result(L"");
    if (m_HashName != nullptr)
        AssignWidenedHash(result, m_HashName->AsString());
    return result;
}

std::wstring CPlayerAccount::GetAccountNameSig()
{
    // RVA 0xa6ad0
    std::wstring result(L"");
    if (m_HashVerify != nullptr)
        AssignWidenedHash(result, m_HashVerify->AsString());
    return result;
}

std::wstring CPlayerAccount::GetServerSignature(const char* text)
{
    // RVA 0xa6c40. The digest of Text is XORed with m_HashVerify's digest taken backwards.
    std::wstring result(L"");
    if (m_HashVerify != nullptr)
    {
        CMD5Hash signature;
        signature.FromString(text);
        unsigned char* signatureBytes = signature.GetStatePtr();
        unsigned char* verifyBytes = m_HashVerify->GetStatePtr();
        for (int index = 0; index < 0x10; ++index)
            signatureBytes[index] ^= verifyBytes[0x0f - index];
        AssignWidenedHash(result, signature.AsString());
    }
    return result;
}
