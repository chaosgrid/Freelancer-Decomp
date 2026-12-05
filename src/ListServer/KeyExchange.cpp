// The list server's side of the key exchange.
//
// The context is acquired with CRYPT_VERIFYCONTEXT: the key pair lives in memory only and nothing
// is written to the user's key containers. The Base provider imports the client's SIMPLEBLOB (an
// RC4 key of 40 bits, to which it adds the same eleven zero bytes of salt as the client's
// provider) under such a key pair.
//
// Port-only: the original game has no list server program.

#include "KeyExchange.h"

#include "Text.h"

#include <stdio.h>
#include <string.h>

// Helpers local to this file.
namespace
{
    const unsigned char g_KeyName[] = "CD-KEY";      // with its NUL: 7 bytes

    std::string Failure(const char* step)
    {
        char text[128];
        _snprintf_s(text, _TRUNCATE, "%s failed (0x%08lx)", step, GetLastError());
        return text;
    }
} // namespace

KeyExchange::~KeyExchange()
{
    Stop();
}

bool KeyExchange::Start(std::string* error)
{
    if (!CryptAcquireContextA(&m_Provider, nullptr, MS_DEF_PROV_A, PROV_RSA_FULL, CRYPT_VERIFYCONTEXT))
    {
        m_Provider = 0;
        *error = Failure("CryptAcquireContext");
        return false;
    }
    if (!CryptGenKey(m_Provider, AT_KEYEXCHANGE, RSA_KEY_BITS << 16, &m_KeyPair))
    {
        m_KeyPair = 0;
        *error = Failure("CryptGenKey");
        return false;
    }
    DWORD size = 0;
    if (!CryptExportKey(m_KeyPair, 0, PUBLICKEYBLOB, 0, nullptr, &size))
    {
        *error = Failure("CryptExportKey");
        return false;
    }
    std::vector<unsigned char> blob(size);
    if (!CryptExportKey(m_KeyPair, 0, PUBLICKEYBLOB, 0, blob.data(), &size))
    {
        *error = Failure("CryptExportKey");
        return false;
    }
    // BLOBHEADER {PUBLICKEYBLOB, 2, 0, CALG_RSA_KEYX}, RSAPUBKEY {"RSA1", bit length, exponent},
    // then the modulus, least significant byte first.
    const BLOBHEADER* const header = reinterpret_cast<const BLOBHEADER*>(blob.data());
    const RSAPUBKEY* const key = reinterpret_cast<const RSAPUBKEY*>(blob.data() + sizeof(BLOBHEADER));
    if (size != sizeof(BLOBHEADER) + sizeof(RSAPUBKEY) + RSA_KEY_BITS / 8 || header->bType != PUBLICKEYBLOB ||
        header->aiKeyAlg != CALG_RSA_KEYX || key->bitlen != RSA_KEY_BITS)
    {
        *error = "the exported public key has an unexpected form";
        return false;
    }
    m_PublicKeyText.clear();
    Encode64(blob.data(), size, &m_PublicKeyText);
    return true;
}

void KeyExchange::Stop()
{
    if (m_KeyPair != 0)
        CryptDestroyKey(m_KeyPair);
    if (m_Provider != 0)
        CryptReleaseContext(m_Provider, 0);
    m_KeyPair = 0;
    m_Provider = 0;
}

long KeyExchange::GetRandom() const
{
    unsigned long value = 0;
    if (!CryptGenRandom(m_Provider, sizeof(value), reinterpret_cast<BYTE*>(&value)))
        value = GetTickCount() * 2654435761u;
    return (long)value;
}

bool KeyExchange::CheckKeyName(const std::vector<unsigned char>& wrappedKey, const std::vector<unsigned char>& cdKey, const char** why) const
{
    // BLOBHEADER {SIMPLEBLOB, 2, 0, CALG_RC4}, the ALG_ID of the wrapping key, the RSA cipher text.
    if (wrappedKey.size() != WRAPPED_KEY_BYTES)
    {
        *why = "wrapped key of the wrong size";
        return false;
    }
    const BLOBHEADER* const header = reinterpret_cast<const BLOBHEADER*>(wrappedKey.data());
    ALG_ID wrapping = 0;
    memcpy(&wrapping, wrappedKey.data() + sizeof(BLOBHEADER), sizeof(wrapping));
    if (header->bType != SIMPLEBLOB || header->aiKeyAlg != CALG_RC4 || wrapping != CALG_RSA_KEYX)
    {
        *why = "wrapped key of another kind";
        return false;
    }
    if (cdKey.empty() || cdKey.size() > MAX_CD_KEY_BYTES)
    {
        *why = "key name of the wrong size";
        return false;
    }
    HCRYPTKEY session = 0;
    if (!CryptImportKey(m_Provider, wrappedKey.data(), (DWORD)wrappedKey.size(), m_KeyPair, 0, &session))
    {
        *why = "session key not unwrapped";
        return false;
    }
    unsigned char plain[MAX_CD_KEY_BYTES];
    memcpy(plain, cdKey.data(), cdKey.size());
    DWORD length = (DWORD)cdKey.size();
    const BOOL decrypted = CryptDecrypt(session, 0, TRUE, 0, plain, &length);
    CryptDestroyKey(session);
    if (!decrypted)
    {
        *why = "key name not decrypted";
        return false;
    }
    if (length != sizeof(g_KeyName) || memcmp(plain, g_KeyName, sizeof(g_KeyName)) != 0)
    {
        *why = "key name is not CD-KEY";
        return false;
    }
    return true;
}
