// The [Developer] key of freelancer.ini that Content.dll reads: missions_cannot_fail, the value
// the FMissionScript constructor stores to bIgnoreFail. The file is the freelancer.ini next to
// the process's exe, the one Freelancer.exe and FLServer.exe start with. It is read from memory,
// so the read draws no loading screen frame.
//
// Port-only: no retail counterpart; without the key the value is retail's 0.

#include "ContentInternal.h"

#include "Common/INIReader.h"
#include "DACOM/DACOM.h" // FDUMP

#include <stdlib.h>
#include <windows.h>

// Helpers local to this file.
namespace
{
    bool g_ContentDeveloperRead = false;
    unsigned char g_ContentMissionsCannotFail = 0;

    // Freelancer.exe opens "Freelancer.ini" in its exe folder (WinMain makes it the current
    // directory); FLServer.exe builds the path from its module path (FServerControl::SetIniPath).
    void ReadContentDeveloperSection()
    {
        char modulePath[MAX_PATH];
        if (GetModuleFileNameA(nullptr, modulePath, MAX_PATH) == 0)
            return;
        char drive[_MAX_DRIVE];
        char dir[_MAX_DIR];
        _splitpath(modulePath, drive, dir, nullptr, nullptr);
        char iniPath[MAX_PATH];
        _makepath(iniPath, drive, dir, "freelancer.ini", nullptr);

        // The file is read into memory and parsed with INI_Reader::open_memory (0630fc50).
        // INI_Reader::open (0630f9b0) calls RefreshLoadingProgress, which can draw a loading
        // screen frame; the original's FMissionScript constructor (06eb75a0) opens no file.
        HANDLE const file = CreateFileA(iniPath, GENERIC_READ, FILE_SHARE_READ, nullptr,
                                        OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (file == INVALID_HANDLE_VALUE)
            return;
        DWORD const bytes = GetFileSize(file, nullptr);
        char* const buffer = (bytes != INVALID_FILE_SIZE && bytes != 0)
                                 ? static_cast<char*>(malloc(bytes))
                                 : nullptr;
        DWORD bytesRead = 0;
        bool const read = buffer != nullptr &&
                           ReadFile(file, buffer, bytes, &bytesRead, nullptr) != FALSE &&
                           bytesRead == bytes;
        CloseHandle(file);

        // open_memory keeps its own copy of the text.
        INIReader reader;
        bool const open = read && reader.OpenMemory(buffer, bytes);
        free(buffer);
        if (!open)
            return;
        if (!reader.ReadHeader())
            return;
        do
        {
            if (!reader.IsHeader("Developer"))
                continue;
            while (reader.ReadValue())
            {
                if (reader.IsValue("missions_cannot_fail"))
                    g_ContentMissionsCannotFail = reader.GetValueBool(0) ? 1 : 0;
            }
        } while (reader.ReadHeader());

        if (g_ContentMissionsCannotFail != 0)
        {
            g_Fdump(FDUMP_NOTICE, "%s(%d) : NOTICE:General:Developer: missions_cannot_fail is on\n",
                  "Developer.cpp", __LINE__);
        }
    }
} // namespace

unsigned char ContentMissionsCannotFail()
{
    // The file is read at the first call: the first mission script constructed.
    if (!g_ContentDeveloperRead)
    {
        g_ContentDeveloperRead = true;
        ReadContentDeveloperSection();
    }
    return g_ContentMissionsCannotFail;
}
