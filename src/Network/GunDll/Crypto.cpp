// The CryptoAPI wrappers: key container context and derived symmetric key.
//
// Retail: gundll.dll, CryptContext and CryptKey (0x10007470..0x1000806f).

#include "Crypto.h"

#include "GunMemory.h"
#include "Text.h"
#include "GunDll/Protocol.h"

#include <new>

const char g_GunCryptProviderBase[] = "Microsoft Base Cryptographic Provider v1.0";
const char g_GunCryptProviderStrong[] = "Microsoft Strong Cryptographic Provider";
const char* const g_GunCryptContainerName = "Gun2Key";

// ---------------------------------------------------------------------------------------------
// CryptContext
// ---------------------------------------------------------------------------------------------

// Retail: 0x10007470
CryptContext::CryptContext()
{
    m_ContainerSet = 0;
    m_BaseProvider = 1;
    m_ContainerName = nullptr;
    m_Provider = 0;
    m_ExchangeKey = 0;
}

// Retail: 0x10007490
CryptContext::~CryptContext()
{
    if (m_ExchangeKey != 0)
        CryptDestroyKey(m_ExchangeKey);
    if (m_Provider != 0)
        CryptReleaseContext(m_Provider, 0);
    GunFree(m_ContainerName);
}

// Retail: 0x100074c0
HRESULT __stdcall CryptContext::SetContainer(const char* name, bool base)
{
    if (m_ContainerName != nullptr)
        return GUN_E_ALREADYINITIALIZED;
    m_BaseProvider = base;
    m_ContainerName = GunStrDupA(name);
    if (m_ContainerName == nullptr)
        return E_OUTOFMEMORY;
    m_ContainerSet = 1;
    return S_OK;
}

// Both calls ask for a PROV_RSA_FULL provider; flags 0, then CRYPT_NEWKEYSET.
// Retail: 0x10007ac0
HRESULT __stdcall CryptContext::Acquire(bool create)
{
    if (!m_ContainerSet)
        return GUN_E_NOTINITIALIZED;
    if (m_Provider != 0)
        return S_OK;
    const char* const providerName = m_BaseProvider ? g_GunCryptProviderBase : g_GunCryptProviderStrong;
    HCRYPTPROV newProvider = 0;
    if (!CryptAcquireContextA(&newProvider, m_ContainerName, providerName, PROV_RSA_FULL, 0))
    {
        const DWORD error = GetLastError();
        if (!create || error != (DWORD)NTE_BAD_KEYSET)
            return (HRESULT)error;
        if (!CryptAcquireContextA(&newProvider, m_ContainerName, providerName, PROV_RSA_FULL, CRYPT_NEWKEYSET))
            return HRESULT_FROM_WIN32(GetLastError());
    }
    m_Provider = newProvider;
    return S_OK;
}

// Retail: 0x10007b90
HRESULT __stdcall CryptContext::GetExchangeKey()
{
    HRESULT result = S_OK;
    if (m_Provider == 0)
    {
        result = Acquire(false);
        if (result < 0)
            return result;
    }
    if (m_ExchangeKey != 0)
        return result;

    HCRYPTKEY userKey = 0;
    if (!CryptGetUserKey(m_Provider, AT_KEYEXCHANGE, &userKey))
        return HRESULT_FROM_WIN32(GetLastError());
    m_ExchangeKey = userKey;
    return result;
}

// Blob must not be null; a received ConnectRes always carries one (a missing RSAKey
// child fails its Parse with 0xC1121C04).
// Retail: 0x10007730
HRESULT __stdcall CryptContext::ImportPublicKey(const GunBlob* blob)
{
    const HRESULT result = Acquire(true);
    if (result < 0)
        return result;
    HCRYPTKEY newKey = 0;
    if (!CryptImportKey(m_Provider, blob->Bytes, blob->Length, 0, 0, &newKey))
        return HRESULT_FROM_WIN32(GetLastError());
    if (m_ExchangeKey != 0)
        CryptDestroyKey(m_ExchangeKey);
    m_ExchangeKey = newKey;
    return result;
}

// Retail: 0x10007830
HRESULT __stdcall CryptContext::GenRandom(DWORD length, BYTE* buffer)
{
    const HRESULT result = Acquire(true);
    if (result < 0 || CryptGenRandom(m_Provider, length, buffer))
        return result;
    return HRESULT_FROM_WIN32(GetLastError());
}

// Retail: 0x10007920
HRESULT __stdcall CryptContext::DeriveSessionKey(CryptKey** key, DWORD clientRandom, DWORD serverRandom)
{
    DWORD data[2];
    data[0] = clientRandom;
    data[1] = serverRandom;
    return DeriveKeyFromData(key, sizeof(data), reinterpret_cast<const BYTE*>(data));
}

// Retail: 0x10007950
HRESULT __stdcall CryptContext::DeriveKeyFromData(CryptKey** key, DWORD length, const BYTE* data)
{
    HRESULT result = Acquire(true);
    if (result < 0)
        return result;
    CryptKey* const newKey = new (std::nothrow) CryptKey(this);
    if (newKey == nullptr)
        return E_OUTOFMEMORY;
    result = newKey->DeriveFromData(data, length);
    if (result >= 0)
    {
        *key = newKey;
        return result;
    }
    delete newKey;
    return result;
}

// ---------------------------------------------------------------------------------------------
// CryptKey
// ---------------------------------------------------------------------------------------------

// Retail: 0x10007d70
CryptKey::CryptKey(CryptContext* contextIn)
{
    m_Context = contextIn;
    m_Key = 0;
}

// Retail: 0x10007d90
CryptKey::~CryptKey()
{
    if (m_Key != 0)
        CryptDestroyKey(m_Key);
}

// No salt flag: the Base provider gives a 40-bit RC4 key 11 zero salt bytes.
// Retail: 0x10007da0
HRESULT __stdcall CryptKey::DeriveFromData(const BYTE* data, DWORD length)
{
    HRESULT result = S_OK;
    HCRYPTHASH hash = 0;
    HCRYPTKEY newKey = 0;
    const HCRYPTPROV provider = m_Context->GetProvider();
    if (CryptCreateHash(provider, CALG_MD5, 0, 0, &hash) && CryptHashData(hash, data, length, 0) &&
        CryptDeriveKey(provider, CALG_RC4, hash, GUN_SESSION_KEY_FLAGS, &newKey))
    {
        m_Key = newKey;
    }
    else
    {
        result = HRESULT_FROM_WIN32(GetLastError());
        if (newKey != 0)
            CryptDestroyKey(newKey);
    }
    if (hash != 0)
        CryptDestroyHash(hash);
    return result;
}

// 0x10007ef0. GetExchangeKey's result is not used (0x10007f0a); the exchange key is read after it.
HRESULT __stdcall CryptKey::ExportSimpleBlob(GunBlob** blob)
{
    CryptContext* const owner = m_Context;
    GunBlob* newBlob = nullptr;
    owner->GetExchangeKey();
    BYTE buffer[0x400];
    DWORD length = sizeof(buffer);
    HRESULT result;
    if (!CryptExportKey(m_Key, owner->GetExchangeKeyHandle(), SIMPLEBLOB, 0, buffer, &length))
    {
        result = HRESULT_FROM_WIN32(GetLastError());
    }
    else
    {
        result = GunCreateBlob(&newBlob, length, buffer);
        if (result >= 0)
        {
            *blob = newBlob;
            newBlob = nullptr;
        }
    }
    GunFree(newBlob);
    return result;
}

// Retail: 0x10007fb0
HRESULT __stdcall CryptKey::Encrypt(BYTE* data, DWORD length, DWORD bufferSize, DWORD* written)
{
    if (!CryptEncrypt(m_Key, 0, TRUE, 0, data, &length, bufferSize))
        return HRESULT_FROM_WIN32(GetLastError());
    *written = length;
    return S_OK;
}
