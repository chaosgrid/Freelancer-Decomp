// The CryptoAPI wrappers of gundll.dll: a key container context (provider handle and one key
// exchange key) and a symmetric key derived in that context.
//
// The connection handshake uses them to import the list server's RSA public key, derive the RC4
// session key from two random values and wrap it under the server's key. Results are the
// library's codes or HRESULT_FROM_WIN32(GetLastError()) of the failing call, which is 0 - a
// success - when the last error is 0; the first CryptAcquireContextA failure of Acquire is
// returned as the raw last error.
//
// Retail: gundll.dll, CCryptContext and CCryptKey (0x10007470..0x1000806f).

#pragma once

#include <windows.h>
#include <wincrypt.h>

struct FGunBlob;
class CCryptKey;

// Provider names (.data 0x100501bc / 0x10050194) and the handshake's container (pointer
// 0x10049538 to "Gun2Key" at 0x1005018c).
extern const char GunCryptProviderBase[];     // "Microsoft Base Cryptographic Provider v1.0"
extern const char GunCryptProviderStrong[];   // "Microsoft Strong Cryptographic Provider"
extern const char* const GunCryptContainerName;

// Flags of the session key: 40-bit key length in the upper word, exportable (0x10007e3f).
constexpr DWORD GunSessionKeyFlags = (40 << 16) | CRYPT_EXPORTABLE;

// A key container context, 0x10 bytes. The provider is acquired on first use, of type
// PROV_RSA_FULL; the Base provider when bBaseProvider is set (the only case in the library),
// else the Strong provider. Methods are __stdcall with the context first, the constructor and
// destructor __thiscall, as in the original.
class CCryptContext
{
public:
    // 0x10007470: no container, the Base provider chosen.
    CCryptContext();
    // 0x10007490: destroys the exchange key, releases the provider, frees the name.
    ~CCryptContext();

    // 0x100074c0: names the container (a copy) and chooses the provider. 0xC1120009 when a name
    // is already set; E_OUTOFMEMORY when the copy fails (bBaseProvider is set all the same).
    HRESULT __stdcall SetContainer(const char* Name, bool bBase);
    // 0x10007ac0: acquires the provider for the container unless already done. 0xC1120008 without
    // a container. With bCreate, NTE_BAD_KEYSET is answered by a second call with
    // CRYPT_NEWKEYSET; every other first failure is returned as the raw last error (a positive
    // Win32 code then passes as success with no provider).
    HRESULT __stdcall Acquire(bool bCreate);
    // 0x10007b90: when no exchange key is held, the container's own key exchange key
    // (CryptGetUserKey AT_KEYEXCHANGE).
    HRESULT __stdcall GetExchangeKey();
    // 0x10007730: imports Blob (any CryptoAPI key blob, no import key, no flags) as the exchange
    // key, destroying the previous one.
    HRESULT __stdcall ImportPublicKey(const FGunBlob* Blob);
    // 0x10007830: Length random bytes from the provider.
    HRESULT __stdcall GenRandom(DWORD Length, BYTE* Buffer);
    // 0x10007920: DeriveKeyFromData of the eight bytes ClientRandom, ServerRandom (each as it
    // lies in memory, little-endian).
    HRESULT __stdcall DeriveSessionKey(CCryptKey** Key, DWORD ClientRandom, DWORD ServerRandom);
    // 0x10007950: a new key of this context derived from Data; *Key is written on success only.
    HRESULT __stdcall DeriveKeyFromData(CCryptKey** Key, DWORD Length, const BYTE* Data);

    unsigned char bContainerSet;   // +0x00 set by SetContainer
    unsigned char bBaseProvider;   // +0x01 1 from the constructor
    unsigned char Pad_0x02[2];
    char* ContainerName;           // +0x04 GunAlloc copy
    HCRYPTPROV Provider;           // +0x08
    HCRYPTKEY ExchangeKey;         // +0x0c the imported key, or the container's own
};

static_assert(sizeof(CCryptContext) == 0x10, "CCryptContext footprint");

// A symmetric key of a context, 8 bytes. Methods are __stdcall with the key first, the
// constructor and destructor __thiscall.
class CCryptKey
{
public:
    // 0x10007d70
    explicit CCryptKey(CCryptContext* ContextIn);
    // 0x10007d90: destroys the key.
    ~CCryptKey();

    // 0x10007da0: MD5 of Data (CALG_MD5), then CryptDeriveKey(CALG_RC4, GunSessionKeyFlags).
    HRESULT __stdcall DeriveFromData(const BYTE* Data, DWORD Length);
    // 0x10007ef0: the key as a SIMPLEBLOB under the context's exchange key, at most 0x400
    // bytes, in a new blob.
    HRESULT __stdcall ExportSimpleBlob(FGunBlob** Blob);
    // 0x10007fb0: encrypts Length bytes of Data in place as the final block (no hash); Written
    // receives the length. BufferSize is the size of Data's buffer.
    HRESULT __stdcall Encrypt(BYTE* Data, DWORD Length, DWORD BufferSize, DWORD* Written);

    CCryptContext* Context;        // +0x00
    HCRYPTKEY Key;                 // +0x04
};

static_assert(sizeof(CCryptKey) == 8, "CCryptKey footprint");
