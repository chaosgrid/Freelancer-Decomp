// The [Developer] key of freelancer.ini that Content.dll reads: missions_cannot_fail, the value
// the FMissionScript constructor stores to bIgnoreFail. The file is the freelancer.ini next to
// the process's exe, the one Freelancer.exe and FLServer.exe start with. It is read from memory,
// so the read draws no loading screen frame.
//
// Port-only: no retail counterpart; without the key the value is retail's 0.

#include "Core/ContentInternal.h"

#include "common_ini.h"
#include "dacom.h" // FDUMP

#include <stdlib.h>
#include <windows.h>

namespace
{
    bool G_bContentDeveloperRead = false;
    unsigned char G_bContentMissionsCannotFail = 0;

    // Freelancer.exe opens "Freelancer.ini" in its exe folder (WinMain makes it the current
    // directory); FLServer.exe builds the path from its module path (FServerControl::SetIniPath).
    void ReadContentDeveloperSection()
    {
        char ModulePath[MAX_PATH];
        if (GetModuleFileNameA(nullptr, ModulePath, MAX_PATH) == 0)
            return;
        char Drive[_MAX_DRIVE];
        char Dir[_MAX_DIR];
        _splitpath(ModulePath, Drive, Dir, nullptr, nullptr);
        char IniPath[MAX_PATH];
        _makepath(IniPath, Drive, Dir, "freelancer.ini", nullptr);

        // The file is read into memory and parsed with INI_Reader::open_memory (0630fc50).
        // INI_Reader::open (0630f9b0) calls RefreshLoadingProgress, which can draw a loading
        // screen frame; the original's FMissionScript constructor (06eb75a0) opens no file.
        HANDLE const File = CreateFileA(IniPath, GENERIC_READ, FILE_SHARE_READ, nullptr,
                                        OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (File == INVALID_HANDLE_VALUE)
            return;
        DWORD const Bytes = GetFileSize(File, nullptr);
        char* const Buffer = (Bytes != INVALID_FILE_SIZE && Bytes != 0)
                                 ? static_cast<char*>(malloc(Bytes))
                                 : nullptr;
        DWORD BytesRead = 0;
        bool const bRead = Buffer != nullptr &&
                           ReadFile(File, Buffer, Bytes, &BytesRead, nullptr) != FALSE &&
                           BytesRead == Bytes;
        CloseHandle(File);

        // open_memory keeps its own copy of the text.
        INI_Reader Reader;
        bool const bOpen = bRead && Reader.open_memory(Buffer, Bytes);
        free(Buffer);
        if (!bOpen)
            return;
        if (!Reader.read_header())
            return;
        do
        {
            if (!Reader.is_header("Developer"))
                continue;
            while (Reader.read_value())
            {
                if (Reader.is_value("missions_cannot_fail"))
                    G_bContentMissionsCannotFail = Reader.get_value_bool(0) ? 1 : 0;
            }
        } while (Reader.read_header());

        if (G_bContentMissionsCannotFail != 0)
        {
            FDUMP(kFdumpNotice, "%s(%d) : NOTICE:General:Developer: missions_cannot_fail is on\n",
                  "ContentDeveloper.cpp", __LINE__);
        }
    }
}

unsigned char ContentMissionsCannotFail()
{
    // The file is read at the first call: the first mission script constructed.
    if (!G_bContentDeveloperRead)
    {
        G_bContentDeveloperRead = true;
        ReadContentDeveloperSection();
    }
    return G_bContentMissionsCannotFail;
}
