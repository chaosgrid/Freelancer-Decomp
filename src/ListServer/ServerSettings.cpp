// The list server's settings. Every number has a default and bounds in g_SettingTable; a value of
// the ini file or the command line outside the bounds is clamped and reported, a value that is not
// a number is ignored and reported.
//
// Port-only: the original game has no list server program.

#include "ServerSettings.h"

#include "Log.h"

#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// Types and helpers local to this file.
namespace
{
    struct SettingDesc
    {
        const char* Section;
        const char* Key;
        unsigned long DefaultValue;
        unsigned long Lowest;
        unsigned long Highest;
        size_t Offset;      // of the unsigned long in ServerSettings
    };

#define SETTING_ROW(section, key, field, defaultValue, lowest, highest) \
    {section, key, defaultValue, lowest, highest, offsetof(ServerSettings, field)}

    // The port first: the command line's -port refers to it.
    const SettingDesc g_SettingTable[] = {
        SETTING_ROW("Server", "port", Port, 2300, 1, 65535),
        SETTING_ROW("Server", "signed_session", SignedSession, 1, 0, 1),
        SETTING_ROW("Server", "max_log_megabytes", MaxLogMegabytes, 64, 1, 4096),
        SETTING_ROW("Limits", "max_connections", MaxConnections, 1000, 1, 100000),
        SETTING_ROW("Limits", "max_connections_per_address", MaxConnectionsPerAddress, 16, 1, 100000),
        SETTING_ROW("Limits", "max_entries", MaxEntries, 1000, 1, 100000),
        SETTING_ROW("Limits", "max_entries_per_address", MaxEntriesPerAddress, 10, 1, 100000),
        SETTING_ROW("Limits", "identity_hold_seconds", IdentityHoldSeconds, 900, 0, 86400),
        SETTING_ROW("Limits", "handshake_seconds", HandshakeSeconds, 20, 2, 600),
        SETTING_ROW("Limits", "idle_seconds", IdleSeconds, 120, 5, 86400),
        SETTING_ROW("Limits", "max_message_bytes", MaxMessageBytes, 8192, 4096, 65000),
        SETTING_ROW("Limits", "window_seconds", WindowSeconds, 10, 1, 3600),
        SETTING_ROW("Limits", "max_messages_per_window", MaxMessagesPerWindow, 100, 5, 1000000),
        SETTING_ROW("Limits", "max_pages_per_window", MaxPagesPerWindow, 60, 1, 1000000),
        SETTING_ROW("Limits", "max_properties", MaxProperties, 16, 6, 62),
        SETTING_ROW("Limits", "max_property_chars", MaxPropertyChars, 127, 16, 127),
        SETTING_ROW("Limits", "max_send_queue_bytes", MaxSendQueueBytes, 65536, 16384, 16777216),
        SETTING_ROW("Limits", "max_queued_bytes", MaxQueuedBytes, 16777216, 65536, 268435456),
        SETTING_ROW("Pages", "max_rows_per_page", MaxRowsPerPage, 40, 1, 500),
        SETTING_ROW("Pages", "max_page_bytes", MaxPageBytes, 16000, 8192, 60000),
    };

#undef SETTING_ROW

    unsigned long* FieldOf(ServerSettings* settings, const SettingDesc& desc)
    {
        return reinterpret_cast<unsigned long*>(reinterpret_cast<char*>(settings) + desc.Offset);
    }

    // A decimal number of at most nine digits; false for anything else.
    bool ParseCount(const char* text, unsigned long* value)
    {
        const size_t length = strlen(text);
        if (length == 0 || length > 9)
            return false;
        for (size_t index = 0; index < length; ++index)
        {
            if (text[index] < '0' || text[index] > '9')
                return false;
        }
        *value = strtoul(text, nullptr, 10);
        return true;
    }

    // Sets a number from text, clamped to its bounds. origin names the source in the report.
    void SetNumber(ServerSettings* settings, const SettingDesc& desc, const char* text, const char* origin)
    {
        unsigned long value = 0;
        if (!ParseCount(text, &value))
        {
            LogLine("settings: %s %s = \"%s\" is not a number; %lu used", origin, desc.Key, text, *FieldOf(settings, desc));
            return;
        }
        if (value < desc.Lowest || value > desc.Highest)
        {
            const unsigned long clamped = value < desc.Lowest ? desc.Lowest : desc.Highest;
            LogLine("settings: %s %s = %lu is outside %lu..%lu; %lu used", origin, desc.Key, value, desc.Lowest, desc.Highest, clamped);
            value = clamped;
        }
        *FieldOf(settings, desc) = value;
    }

    // value with a trailing comment (';') and surrounding blanks removed.
    void Trim(char* value)
    {
        char* const comment = strchr(value, ';');
        if (comment != nullptr)
            *comment = 0;
        size_t length = strlen(value);
        while (length > 0 && (value[length - 1] == ' ' || value[length - 1] == '\t'))
            value[--length] = 0;
        size_t start = 0;
        while (value[start] == ' ' || value[start] == '\t')
            ++start;
        memmove(value, value + start, length - start + 1);
    }

    void PrintUsage()
    {
        printf("usage: listserver [-port <udp port>] [-ini <settings file>]\n"
               "  Settings are read from listserver.ini beside the program unless -ini names another file.\n");
    }
} // namespace

bool LoadSettings(int argCount, char** args, ServerSettings* settings)
{
    memset(settings, 0, sizeof(*settings));
    for (const SettingDesc& desc : g_SettingTable)
        *FieldOf(settings, desc) = desc.DefaultValue;

    // The program's folder, with its backslash.
    char folder[MAX_PATH] = "";
    const DWORD length = GetModuleFileNameA(nullptr, folder, MAX_PATH);
    if (length == 0 || length >= MAX_PATH)
        folder[0] = 0;
    char* const slash = strrchr(folder, '\\');
    if (slash != nullptr)
        slash[1] = 0;
    _snprintf_s(settings->INIPath, _TRUNCATE, "%slistserver.ini", folder);

    const char* portArgument = nullptr;
    for (int index = 1; index < argCount; ++index)
    {
        if (_stricmp(args[index], "-port") == 0 && index + 1 < argCount)
        {
            portArgument = args[++index];
        }
        else if (_stricmp(args[index], "-ini") == 0 && index + 1 < argCount)
        {
            // GetPrivateProfileString looks for a relative name in the Windows folder.
            ++index;
            const DWORD fullLength = GetFullPathNameA(args[index], MAX_PATH, settings->INIPath, nullptr);
            if (fullLength == 0 || fullLength >= MAX_PATH)
            {
                printf("listserver: the settings file path is too long or invalid: %s\n", args[index]);
                return false;
            }
            // A file named on the command line must exist: its defaults would listen on every
            // adapter and the default port.
            if (GetFileAttributesA(settings->INIPath) == INVALID_FILE_ATTRIBUTES)
            {
                printf("listserver: the settings file does not exist: %s\n", settings->INIPath);
                return false;
            }
        }
        else
        {
            PrintUsage();
            return false;
        }
    }

    char value[MAX_PATH];
    for (const SettingDesc& desc : g_SettingTable)
    {
        GetPrivateProfileStringA(desc.Section, desc.Key, "", value, sizeof(value), settings->INIPath);
        Trim(value);
        if (value[0] != 0)
            SetNumber(settings, desc, value, "ini");
    }
    GetPrivateProfileStringA("Server", "bind", "", value, sizeof(value), settings->INIPath);
    Trim(value);
    strncpy_s(settings->BindAddress, value, _TRUNCATE);
    // A relative log path is taken from the program's folder.
    GetPrivateProfileStringA("Server", "log", "", value, sizeof(value), settings->INIPath);
    Trim(value);
    if (value[0] != 0 && strchr(value, ':') == nullptr && value[0] != '\\')
        _snprintf_s(settings->LogFile, _TRUNCATE, "%s%s", folder, value);
    else
        strncpy_s(settings->LogFile, value, _TRUNCATE);

    if (portArgument != nullptr)
        SetNumber(settings, g_SettingTable[0], portArgument, "command line");
    return true;
}

void LogSettings(const ServerSettings& settings)
{
    const DWORD attributes = GetFileAttributesA(settings.INIPath);
    LogLine("settings: %s%s", settings.INIPath, attributes == INVALID_FILE_ATTRIBUTES ? " (not found: defaults used)" : "");
    LogLine("settings: port %lu, bind %s, log %s, max_log_megabytes %lu, signed_session %lu", settings.Port,
            settings.BindAddress[0] != 0 ? settings.BindAddress : "(every IPv4 adapter)", settings.LogFile[0] != 0 ? settings.LogFile : "(console only)",
            settings.MaxLogMegabytes, settings.SignedSession);
    char line[1024] = "";
    size_t used = 0;
    for (const SettingDesc& desc : g_SettingTable)
    {
        if (strcmp(desc.Section, "Server") == 0)
            continue;
        const unsigned long number = *FieldOf(const_cast<ServerSettings*>(&settings), desc);
        const int written = _snprintf_s(line + used, sizeof(line) - used, _TRUNCATE, "%s%s %lu", used != 0 ? ", " : "", desc.Key, number);
        if (written > 0)
            used += (size_t)written;
    }
    LogLine("settings: %s", line);
}
