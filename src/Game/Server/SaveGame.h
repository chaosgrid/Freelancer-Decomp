// The ini-writer object that the character serializer builds on its stack (CSaveGameWriter,
// an ISave) and the "FLS1" container that every saved character file is wrapped in.
//
// The writer derives from CSaveGame first and ISave second, as in the original. Nothing
// outside Server.dll sees these classes (Common's Reputation::Save takes the ISave* only),
// so their layout is not ABI.
//
// Retail: Server.dll, classes SaveGame and SaveGame_Writer.

#pragma once

#include <cstdio>
#include <string>

#include "Server/ISave.h"

// ---------------------------------------------------------------------------
// CSaveGame: the { FILE*, std::string } pair every character-file reader and writer
// works on. Non-polymorphic.
//
// It has no user destructor: destroying it frees the string and leaves the file open.
// The closing destructor belongs to CSaveFileBuffer below.
// ---------------------------------------------------------------------------
struct CSaveGame {  // retail: SaveGame
    // An empty buffer and no file.
    CSaveGame();

    // `if (File) { fclose(File); File = 0; }`.
    void CloseFile();

    // fseek end, size = ftell - offset, fseek(offset), resize(size), fread through the
    // writable pointer, resize(read).
    void ReadTail(long offset);

    // The FLS1 cipher over the buffer (Server_FLS1Transform).
    void Encode();

    FILE* File;
    std::string Contents;
};

// ---------------------------------------------------------------------------
// CSaveGameWriter: the concrete writer, an ISave over a CSaveGame.
// ---------------------------------------------------------------------------
struct CSaveGameWriter : public CSaveGame, public ISave {  // retail: SaveGame_Writer
public:
    CSaveGameWriter();

    // Runs Close(), then frees the path and the CSaveGame part.
    ~CSaveGameWriter();

    // fopen(path, "w+t"), read/write text. It has to be readable: Close() reads the
    // file back through this same handle before encoding it.
    bool Open(char const* inPath);

    // Reads the whole file back, encodes it in place, then rewrites the same path as
    // "FLS1" + ciphertext. A second call with no open file does nothing.
    void Close();

    // The first half of Close() as a function of its own: with the FILE* set, the
    // whole file read back through the same handle, then the FLS1 cipher over it. It
    // neither closes nor rewrites. PlayerDB::CreateRestartFile calls it.
    void ReadBackAndEncode();

    // The closeout PlayerDB::CreateRestartFile runs twice after ReadBackAndEncode +
    // CloseFile: fopen(path, "wb"), fprintf(f, "FLS1") with the magic as the whole
    // format, fwrite(buffer, 1, size, f), fclose, FILE* = 0. No test of the fopen
    // result, as in the original. The original inlines it.
    void RewriteEncoded();

    // ferror() on the open file. The serializer tests it once, right before the
    // closeout, and FDUMPs "*** WARNING: Error writing ..." when it is set.
    bool HadWriteError() const;

    FILE* GetFile() const override;
    void WriteSection(char const* name) override;
    void WriteFloat(char const* key, float value) override;
    void WriteUInt(char const* key, unsigned int value) override;
    void WriteInt(char const* key, int value) override;
    void WriteString(char const* key, char const* value) override;
    void WriteLine(char const* text) override;

private:
    std::string m_Path;

    CSaveGameWriter(CSaveGameWriter const&);
    CSaveGameWriter& operator=(CSaveGameWriter const&);
};

// ---------------------------------------------------------------------------
// The "FLS1" container.
//
// Every saved character file is wrapped, not just multiplayer ones.
//
// The magic is passed to fprintf as the whole format string, with no arguments.
// ---------------------------------------------------------------------------
extern char const g_Server_FLS1Magic[5];   // "FLS1"

// The stand-alone reading pair that the character-file readers keep on their stack
// (PlayerData::LoadSaveRecord, PlayerDB::ReadCharacterName, PlayerData::SelectCharacter,
// PlayerData::CreateNewCharacter's template, PlayerDB::CreateRestartFile's template).
//
// Unlike a plain CSaveGame, its destructor closes the file. It leaves no RTTI, so its
// original name is not known; CSaveFileBuffer is the port's name for it.
struct CSaveFileBuffer : public CSaveGame {
    // Closes the file, then the base frees the string.
    ~CSaveFileBuffer() {
        CloseFile();
    }
};

// Per byte: data[i] ^= (key[i & 3] + (unsigned char)i) | 0x80, the add wrapping at 8 bits.
// XOR, so the same routine encodes and decodes.
void Server_FLS1Transform(char* data, int length);

// ---------------------------------------------------------------------------
// The account-path helpers and the last-written-path global (PlayerDB.cpp), used by
// the serializer and the save wrappers (CharacterFile.cpp).
// ---------------------------------------------------------------------------

// GetUserDataPath + "Accts" / "Accts\MultiPlayer" into a global 0x104 buffer, whose
// address it returns.
char const* Server_GetAccountsRoot();

// The MP account directory name, "%02x-%08x".
void Server_AccountDirName(char* out, wchar_t const* accountName);

// A CRC with width 31, poly 0x8005, reflected, XorIn/XorOut 0, over byteCount bytes.
// Used for account directory names, character-ID file names and the account/password
// file XOR keys (low 16 bits of the result).
unsigned int Server_AccountCRC(unsigned char const* bytes, unsigned int byteCount);

// The path PlayerData::SerializeToFile last opened for writing;
// PlayerData::MissionSave copies it to AutoSave.fl.
extern char g_ServerLastSavePath[0x104];
