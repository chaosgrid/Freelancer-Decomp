// The CryptoAPI wrappers of gundll.dll: a key container context (provider handle and one key
// exchange key) and a symmetric key derived in that context.
//
// The connection handshake uses them to import the list server's RSA public key, derive the RC4
// session key from two random values and wrap it under the server's key. Results are the
// library's codes or HRESULT_FROM_WIN32(GetLastError()) of the failing call, which is 0 - a
// success - when the last error is 0; the first CryptAcquireContextA failure of Acquire is
// returned as the raw last error.
//
// Retail: gundll.dll, CryptContext and CryptKey.

#pragma once

#include <windows.h>
#include <wincrypt.h>

struct GunBlob;
class CryptKey;

// Provider names and the handshake's container ("Gun2Key").
extern const char g_GunCryptProviderBase[];     // "Microsoft Base Cryptographic Provider v1.0"
extern const char g_GunCryptProviderStrong[];   // "Microsoft Strong Cryptographic Provider"
extern const char* const g_GunCryptContainerName;

// Flags of the session key: 40-bit key length in the upper word, exportable.
constexpr DWORD GUN_SESSION_KEY_FLAGS = (40 << 16) | CRYPT_EXPORTABLE;

// A key container context. The provider is acquired on first use, of type PROV_RSA_FULL; the
// Base provider when m_BaseProvider is set (the only case in the library), else the Strong
// provider.
class CryptContext
{
public:
    // No container, the Base provider chosen.
    CryptContext();
    // Destroys the exchange key, releases the provider, frees the name.
    ~CryptContext();

    // Names the container (a copy) and chooses the provider. GUN_E_ALREADYINITIALIZED when a
    // name is already set; E_OUTOFMEMORY when the copy fails (m_BaseProvider is set all the same).
    HRESULT __stdcall SetContainer(const char* name, bool base);
    // Acquires the provider for the container unless already done. GUN_E_NOTINITIALIZED without
    // a container. With create, NTE_BAD_KEYSET is answered by a second call with
    // CRYPT_NEWKEYSET; every other first failure is returned as the raw last error (a positive
    // Win32 code then passes as success with no provider).
    HRESULT __stdcall Acquire(bool create);
    // When no exchange key is held, the container's own key exchange key
    // (CryptGetUserKey AT_KEYEXCHANGE).
    HRESULT __stdcall GetExchangeKey();
    // Imports blob (any CryptoAPI key blob, no import key, no flags) as the exchange
    // key, destroying the previous one.
    HRESULT __stdcall ImportPublicKey(const GunBlob* blob);
    // length random bytes from the provider.
    HRESULT __stdcall GenRandom(DWORD length, BYTE* buffer);
    // DeriveKeyFromData of the eight bytes clientRandom, serverRandom (each as it
    // lies in memory, little-endian).
    HRESULT __stdcall DeriveSessionKey(CryptKey** key, DWORD clientRandom, DWORD serverRandom);
    // A new key of this context derived from data; *key is written on success only.
    HRESULT __stdcall DeriveKeyFromData(CryptKey** key, DWORD length, const BYTE* data);

    HCRYPTPROV GetProvider() const { return m_Provider; }
    // GetExchangeKey is the operation that fetches the container's key.
    HCRYPTKEY GetExchangeKeyHandle() const { return m_ExchangeKey; }

private:
    unsigned char m_ContainerSet;   // set by SetContainer
    unsigned char m_BaseProvider;   // 1 from the constructor
    char* m_ContainerName;           // GunAlloc copy
    HCRYPTPROV m_Provider;
    HCRYPTKEY m_ExchangeKey;         // the imported key, or the container's own
};

// A symmetric key of a context.
class CryptKey
{
public:
    explicit CryptKey(CryptContext* contextIn);
    // Destroys the key.
    ~CryptKey();

    // MD5 of data (CALG_MD5), then CryptDeriveKey(CALG_RC4, GUN_SESSION_KEY_FLAGS).
    HRESULT __stdcall DeriveFromData(const BYTE* data, DWORD length);
    // The key as a SIMPLEBLOB under the context's exchange key, at most 0x400 bytes, in a new
    // blob.
    HRESULT __stdcall ExportSimpleBlob(GunBlob** blob);
    // Encrypts length bytes of data in place as the final block (no hash); written
    // receives the length. bufferSize is the size of data's buffer.
    HRESULT __stdcall Encrypt(BYTE* data, DWORD length, DWORD bufferSize, DWORD* written);

private:
    CryptContext* m_Context;
    HCRYPTKEY m_Key;
};
