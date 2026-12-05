// The writer that serialises a character to a save file (SaveGame_Writer, which prints ini
// sections and keys) and the "FLS1" container that every saved character file is wrapped in.
//
// Vtable and layout evidence is in src/Game/Server/SaveGame.h.
//
// Retail: Server.dll, classes SaveGame and SaveGame_Writer.

#include "SaveGame.h"

#include <windows.h>
#include <cstring>

// .rdata:DAT_06d6b30c. Retail passes its address to fprintf as the bare format
// string: four literal characters, no trailing newline.
char const g_Server_FLS1Magic[5] = "FLS1";

// Constants local to this file.
namespace
{
    // .rdata:06d6b318. The encoder indexes it with `i & 3`, so only "Gene" is ever
    // reachable; the whole literal is kept as the real datum.
    char const* const g_FLS1KeyString =
        "Genesis - In the beginning Yahweh created the heavens and the ea";
} // namespace

void Server_FLS1Transform(char* data, int length) {
    // Retail's length tests are signed, so a negative or zero length does nothing;
    // hence `int`, not size_t.
    if (length <= 0)
        return;

    for (int i = 0; i < length; ++i) {
        unsigned char const keyByte =
            (unsigned char)g_FLS1KeyString[i & 3];
        // 8-bit add that wraps; the forced top bit keeps the mask non-zero.
        unsigned char const mask = (unsigned char)(
            (unsigned char)(keyByte + (unsigned char)i) | 0x80u);
        data[i] = (char)((unsigned char)data[i] ^ mask);
    }
}

// ---------------------------------------------------------------------------
// SaveGame -- the { FILE*, std::string } pair (.?AUSaveGame@@).
// ---------------------------------------------------------------------------

CSaveGame::CSaveGame()
    : m_File(nullptr), m_Contents() {
    // FUN_06d4eac0.
}

void CSaveGame::CloseFile() {
    // FUN_06d4eae0.
    if (m_File != nullptr) {
        fclose(m_File);
        m_File = nullptr;
    }
}

void CSaveGame::ReadTail(long offset) {
    // FUN_06d48960. The two resizes are MSVCP60's resize inlined.
    fseek(m_File, 0, SEEK_END);
    long const size = ftell(m_File) - offset;
    fseek(m_File, offset, SEEK_SET);
    m_Contents.resize((size_t)size);
    size_t const read = fread(&m_Contents[0], 1, (size_t)size, m_File);
    m_Contents.resize(read);
}

void CSaveGame::Encode() {
    // FUN_06d48b60. Retail's COW unshare/freeze is not needed with a non-COW
    // std::string; when empty, the signed length test stops before any access.
    int const length = (int)m_Contents.size();
    Server_FLS1Transform(&m_Contents[0], length);
}

// ---------------------------------------------------------------------------
// SaveGame_Writer
// ---------------------------------------------------------------------------

CSaveGameWriter::CSaveGameWriter()
    : CSaveGame(), ISave(), m_Path() {
    // ISave vptr 06d6b5c0, concrete vptr 06d6b5a0. The path is set in Open().
}

CSaveGameWriter::~CSaveGameWriter() {
    // FUN_06d4c310: if the FILE* is still set, the same encode-and-rewrite as
    // FUN_06d4eb00 (which the inlined copy on PlayerData::SerializeToFile's
    // open-failure exit calls, .text:06d4cfcd).
    Close();
}

bool CSaveGameWriter::Open(char const* inPath) {
    // No null test on InPath; all callers pass a local buffer.
    m_Path = inPath;
    // "w+t" (.rdata:DAT_06d6b598; the listing truncates it to "w"). The "+" lets
    // Close() read the file back through this handle; the "t" means the CRLFs the
    // text write produces collapse on read-back, so the encoded bytes are LF-only --
    // as real retail saves are (newplayer.fl, encoded offline, has CRLF).
    m_File = fopen(inPath, "w+t");
    return m_File != nullptr;
}

bool CSaveGameWriter::HadWriteError() const {
    // Retail inlines ferror() as a test of _IOERR (0x20) in FILE::_flag (+0x0c).
    // No null test; the only caller reaches it after a successful open.
    return ferror(m_File) != 0;
}

void CSaveGameWriter::Close() {
    // FUN_06d4eb00.
    if (m_File == nullptr)
        return;

    // FUN_06d48960 with Offset 0, inlined in retail; ftell's result is not tested.
    // In text mode fread returns fewer bytes than ftell by the CRs swallowed, and the
    // second resize trims to that.
    ReadTail(0);

    Encode();

    CloseFile();

    // Reopen the same path "wb" (.rdata:DAT_06d6b4e4). Retail does not check this
    // fopen, and the fwrite is unconditional.
    RewriteEncoded();
}

void CSaveGameWriter::ReadBackAndEncode() {
    // FUN_06d53b90: FUN_06d48960(0) and FUN_06d48b60 inlined.
    if (m_File == nullptr)
        return;

    fseek(m_File, 0, SEEK_END);
    long const size = ftell(m_File);
    fseek(m_File, 0, SEEK_SET);

    m_Contents.resize((size_t)size);
    size_t const got = fread(&m_Contents[0], 1, (size_t)size, m_File);
    // Text mode ("w+t"): Got is short of Size by the CRs dropped.
    m_Contents.resize(got);

    Server_FLS1Transform(&m_Contents[0], (int)m_Contents.size());
}

void CSaveGameWriter::RewriteEncoded() {
    // PlayerDB::create_restart_file .text:06d5398f (and its copy at .text:06d53a37).
    m_File = fopen(m_Path.c_str(), "wb");
    fprintf(m_File, g_Server_FLS1Magic);                      // magic as the format
    fwrite(m_Contents.data(), 1, m_Contents.size(), m_File);
    fclose(m_File);
    m_File = nullptr;
}

FILE* CSaveGameWriter::GetFile() const {
    // slot +0x00, .text:06ce10f0.
    return m_File;
}

void CSaveGameWriter::WriteSection(char const* name) {
    // slot +0x04, .text:06d4c260. None of the six writer slots (+0x04 .. +0x18) tests
    // the FILE*: both callers only write after a successful Open (FUN_06d4ccd0,
    // FUN_06d4b790).
    fprintf(m_File, "\n[%s]\n", name);
}

void CSaveGameWriter::WriteFloat(char const* key, float value) {
    // slot +0x08, .text:06d4c2e0. Widened to double for %g.
    fprintf(m_File, "%s = %g\n", key, (double)value);
}

void CSaveGameWriter::WriteUInt(char const* key, unsigned int value) {
    // slot +0x0c, .text:06d4c2c0.
    fprintf(m_File, "%s = %u\n", key, value);
}

void CSaveGameWriter::WriteInt(char const* key, int value) {
    // slot +0x10, .text:06d4c2a0.
    fprintf(m_File, "%s = %d\n", key, value);
}

void CSaveGameWriter::WriteString(char const* key, char const* value) {
    // slot +0x14, .text:06d4c280; the slot Server_WriteCostume dispatches.
    fprintf(m_File, "%s = %s\n", key, value);
}

void CSaveGameWriter::WriteLine(char const* text) {
    // slot +0x18, .text:06d4c230. Retail passes the caller's string as the format
    // string (no "%s"), skipped when null, then a newline.
    if (text != nullptr)
        fprintf(m_File, text);
    fprintf(m_File, "\n");
}
