// The CryptoAPI wrappers: key container context and derived symmetric key.
//
// Retail: gundll.dll, CCryptContext and CCryptKey (0x10007470..0x1000806f).

#include "GunCrypto.h"

#include "GunMemory.h"
#include "GunText.h"
#include "gun_protocol.h"

#include <new>

const char GunCryptProviderBase[] = "Microsoft Base Cryptographic Provider v1.0";
const char GunCryptProviderStrong[] = "Microsoft Strong Cryptographic Provider";
const char* const GunCryptContainerName = "Gun2Key";

// ---------------------------------------------------------------------------------------------
// CCryptContext
// ---------------------------------------------------------------------------------------------

// 0x10007470
CCryptContext::CCryptContext()
{
    bContainerSet = 0;
    bBaseProvider = 1;
    ContainerName = nullptr;
    Provider = 0;
    ExchangeKey = 0;
}

// 0x10007490
CCryptContext::~CCryptContext()
{
    if (ExchangeKey != 0)
        CryptDestroyKey(ExchangeKey);
    if (Provider != 0)
        CryptReleaseContext(Provider, 0);
    GunFree(ContainerName);
}

// 0x100074c0
HRESULT __stdcall CCryptContext::SetContainer(const char* Name, bool bBase)
{
    if (ContainerName != nullptr)
        return GUN_E_ALREADYINITIALIZED;
    bBaseProvider = bBase;
    ContainerName = GunStrDupA(Name);
    if (ContainerName == nullptr)
        return E_OUTOFMEMORY;
    bContainerSet = 1;
    return S_OK;
}

// 0x10007ac0. Both calls ask for a PROV_RSA_FULL provider; flags 0, then CRYPT_NEWKEYSET.
HRESULT __stdcall CCryptContext::Acquire(bool bCreate)
{
    if (!bContainerSet)
        return GUN_E_NOTINITIALIZED;
    if (Provider != 0)
        return S_OK;
    const char* const ProviderName = bBaseProvider ? GunCryptProviderBase : GunCryptProviderStrong;
    HCRYPTPROV NewProvider = 0;
    if (!CryptAcquireContextA(&NewProvider, ContainerName, ProviderName, PROV_RSA_FULL, 0))
    {
        const DWORD Error = GetLastError();
        if (!bCreate || Error != static_cast<DWORD>(NTE_BAD_KEYSET))
            return static_cast<HRESULT>(Error);
        if (!CryptAcquireContextA(&NewProvider, ContainerName, ProviderName, PROV_RSA_FULL, CRYPT_NEWKEYSET))
            return HRESULT_FROM_WIN32(GetLastError());
    }
    Provider = NewProvider;
    return S_OK;
}

// 0x10007b90
HRESULT __stdcall CCryptContext::GetExchangeKey()
{
    HRESULT Result = S_OK;
    if (Provider == 0)
    {
        Result = Acquire(false);
        if (Result < 0)
            return Result;
    }
    if (ExchangeKey == 0)
    {
        HCRYPTKEY UserKey = 0;
        if (!CryptGetUserKey(Provider, AT_KEYEXCHANGE, &UserKey))
            return HRESULT_FROM_WIN32(GetLastError());
        ExchangeKey = UserKey;
    }
    return Result;
}

// 0x10007730. Blob must not be null; a received ConnectRes always carries one (a missing RSAKey
// child fails its Parse with 0xC1121C04).
HRESULT __stdcall CCryptContext::ImportPublicKey(const FGunBlob* Blob)
{
    const HRESULT Result = Acquire(true);
    if (Result < 0)
        return Result;
    HCRYPTKEY NewKey = 0;
    if (!CryptImportKey(Provider, Blob->Bytes, Blob->Length, 0, 0, &NewKey))
        return HRESULT_FROM_WIN32(GetLastError());
    if (ExchangeKey != 0)
        CryptDestroyKey(ExchangeKey);
    ExchangeKey = NewKey;
    return Result;
}

// 0x10007830
HRESULT __stdcall CCryptContext::GenRandom(DWORD Length, BYTE* Buffer)
{
    const HRESULT Result = Acquire(true);
    if (Result < 0 || CryptGenRandom(Provider, Length, Buffer))
        return Result;
    return HRESULT_FROM_WIN32(GetLastError());
}

// 0x10007920
HRESULT __stdcall CCryptContext::DeriveSessionKey(CCryptKey** Key, DWORD ClientRandom, DWORD ServerRandom)
{
    DWORD Data[2];
    Data[0] = ClientRandom;
    Data[1] = ServerRandom;
    return DeriveKeyFromData(Key, sizeof(Data), reinterpret_cast<const BYTE*>(Data));
}

// 0x10007950
HRESULT __stdcall CCryptContext::DeriveKeyFromData(CCryptKey** Key, DWORD Length, const BYTE* Data)
{
    HRESULT Result = Acquire(true);
    if (Result < 0)
        return Result;
    CCryptKey* const NewKey = new (std::nothrow) CCryptKey(this);
    if (NewKey == nullptr)
        return E_OUTOFMEMORY;
    Result = NewKey->DeriveFromData(Data, Length);
    if (Result >= 0)
    {
        *Key = NewKey;
        return Result;
    }
    delete NewKey;
    return Result;
}

// ---------------------------------------------------------------------------------------------
// CCryptKey
// ---------------------------------------------------------------------------------------------

// 0x10007d70
CCryptKey::CCryptKey(CCryptContext* ContextIn)
{
    Context = ContextIn;
    Key = 0;
}

// 0x10007d90
CCryptKey::~CCryptKey()
{
    if (Key != 0)
        CryptDestroyKey(Key);
}

// 0x10007da0. No salt flag: the Base provider gives a 40-bit RC4 key 11 zero salt bytes.
HRESULT __stdcall CCryptKey::DeriveFromData(const BYTE* Data, DWORD Length)
{
    HRESULT Result = S_OK;
    HCRYPTHASH Hash = 0;
    HCRYPTKEY NewKey = 0;
    const HCRYPTPROV Provider = Context->Provider;
    if (CryptCreateHash(Provider, CALG_MD5, 0, 0, &Hash) && CryptHashData(Hash, Data, Length, 0) &&
        CryptDeriveKey(Provider, CALG_RC4, Hash, GunSessionKeyFlags, &NewKey))
    {
        Key = NewKey;
    }
    else
    {
        Result = HRESULT_FROM_WIN32(GetLastError());
        if (NewKey != 0)
            CryptDestroyKey(NewKey);
    }
    if (Hash != 0)
        CryptDestroyHash(Hash);
    return Result;
}

// 0x10007ef0. GetExchangeKey's result is not used (0x10007f0a); the exchange key is read after it.
HRESULT __stdcall CCryptKey::ExportSimpleBlob(FGunBlob** Blob)
{
    CCryptContext* const Owner = Context;
    FGunBlob* NewBlob = nullptr;
    Owner->GetExchangeKey();
    BYTE Buffer[0x400];
    DWORD Length = sizeof(Buffer);
    HRESULT Result;
    if (!CryptExportKey(Key, Owner->ExchangeKey, SIMPLEBLOB, 0, Buffer, &Length))
    {
        Result = HRESULT_FROM_WIN32(GetLastError());
    }
    else
    {
        Result = GunCreateBlob(&NewBlob, Length, Buffer);
        if (Result >= 0)
        {
            *Blob = NewBlob;
            NewBlob = nullptr;
        }
    }
    GunFree(NewBlob);
    return Result;
}

// 0x10007fb0
HRESULT __stdcall CCryptKey::Encrypt(BYTE* Data, DWORD Length, DWORD BufferSize, DWORD* Written)
{
    if (!CryptEncrypt(Key, 0, TRUE, 0, Data, &Length, BufferSize))
        return HRESULT_FROM_WIN32(GetLastError());
    *Written = Length;
    return S_OK;
}
