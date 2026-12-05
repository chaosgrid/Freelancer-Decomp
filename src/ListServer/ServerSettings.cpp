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
        const char* section;
        const char* key;
        unsigned long defaultValue;
        unsigned long lowest;
        unsigned long highest;
        size_t offset;      // of the unsigned long in ServerSettings
    };

#define SETTING_ROW(section, key, field, defaultValue, lowest, highest) \
    {section, key, defaultValue, lowest, highest, offsetof(ServerSettings, field)}

    // The port first: the command line's -port refers to it.
    const SettingDesc g_SettingTable[] = {
        SETTING_ROW("Server", "port", port, 2300, 1, 65535),
        SETTING_ROW("Server", "signed_session", signedSession, 1, 0, 1),
        SETTING_ROW("Server", "max_log_megabytes", maxLogMegabytes, 64, 1, 4096),
        SETTING_ROW("Limits", "max_connections", maxConnections, 1000, 1, 100000),
        SETTING_ROW("Limits", "max_connections_per_address", maxConnectionsPerAddress, 16, 1, 100000),
        SETTING_ROW("Limits", "max_entries", maxEntries, 1000, 1, 100000),
        SETTING_ROW("Limits", "max_entries_per_address", maxEntriesPerAddress, 10, 1, 100000),
        SETTING_ROW("Limits", "identity_hold_seconds", identityHoldSeconds, 900, 0, 86400),
        SETTING_ROW("Limits", "handshake_seconds", handshakeSeconds, 20, 2, 600),
        SETTING_ROW("Limits", "idle_seconds", idleSeconds, 120, 5, 86400),
        SETTING_ROW("Limits", "max_message_bytes", maxMessageBytes, 8192, 4096, 65000),
        SETTING_ROW("Limits", "window_seconds", windowSeconds, 10, 1, 3600),
        SETTING_ROW("Limits", "max_messages_per_window", maxMessagesPerWindow, 100, 5, 1000000),
        SETTING_ROW("Limits", "max_pages_per_window", maxPagesPerWindow, 60, 1, 1000000),
        SETTING_ROW("Limits", "max_properties", maxProperties, 16, 6, 62),
        SETTING_ROW("Limits", "max_property_chars", maxPropertyChars, 127, 16, 127),
        SETTING_ROW("Limits", "max_send_queue_bytes", maxSendQueueBytes, 65536, 16384, 16777216),
        SETTING_ROW("Limits", "max_queued_bytes", maxQueuedBytes, 16777216, 65536, 268435456),
        SETTING_ROW("Pages", "max_rows_per_page", maxRowsPerPage, 40, 1, 500),
        SETTING_ROW("Pages", "max_page_bytes", maxPageBytes, 16000, 8192, 60000),
    };

#undef SETTING_ROW

    unsigned long* FieldOf(ServerSettings* settings, const SettingDesc& desc)
    {
        return reinterpret_cast<unsigned long*>(reinterpret_cast<char*>(settings) + desc.offset);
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
            LogLine("settings: %s %s = \"%s\" is not a number; %lu used", origin, desc.key, text, *FieldOf(settings, desc));
            return;
        }
        if (value < desc.lowest || value > desc.highest)
        {
            const unsigned long clamped = value < desc.lowest ? desc.lowest : desc.highest;
            LogLine("settings: %s %s = %lu is outside %lu..%lu; %lu used", origin, desc.key, value, desc.lowest, desc.highest, clamped);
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
        *FieldOf(settings, desc) = desc.defaultValue;

    // The program's folder, with its backslash.
    char folder[MAX_PATH] = "";
    const DWORD length = GetModuleFileNameA(nullptr, folder, MAX_PATH);
    if (length == 0 || length >= MAX_PATH)
        folder[0] = 0;
    char* const slash = strrchr(folder, '\\');
    if (slash != nullptr)
        slash[1] = 0;
    _snprintf_s(settings->iniPath, _TRUNCATE, "%slistserver.ini", folder);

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
            const DWORD fullLength = GetFullPathNameA(args[index], MAX_PATH, settings->iniPath, nullptr);
            if (fullLength == 0 || fullLength >= MAX_PATH)
            {
                printf("listserver: the settings file path is too long or invalid: %s\n", args[index]);
                return false;
            }
            // A file named on the command line must exist: its defaults would listen on every
            // adapter and the default port.
            if (GetFileAttributesA(settings->iniPath) == INVALID_FILE_ATTRIBUTES)
            {
                printf("listserver: the settings file does not exist: %s\n", settings->iniPath);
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
        GetPrivateProfileStringA(desc.section, desc.key, "", value, sizeof(value), settings->iniPath);
        Trim(value);
        if (value[0] != 0)
            SetNumber(settings, desc, value, "ini");
    }
    GetPrivateProfileStringA("Server", "bind", "", value, sizeof(value), settings->iniPath);
    Trim(value);
    strncpy_s(settings->bindAddress, value, _TRUNCATE);
    // A relative log path is taken from the program's folder.
    GetPrivateProfileStringA("Server", "log", "", value, sizeof(value), settings->iniPath);
    Trim(value);
    if (value[0] != 0 && strchr(value, ':') == nullptr && value[0] != '\\')
        _snprintf_s(settings->logFile, _TRUNCATE, "%s%s", folder, value);
    else
        strncpy_s(settings->logFile, value, _TRUNCATE);

    if (portArgument != nullptr)
        SetNumber(settings, g_SettingTable[0], portArgument, "command line");
    return true;
}

void LogSettings(const ServerSettings& settings)
{
    const DWORD attributes = GetFileAttributesA(settings.iniPath);
    LogLine("settings: %s%s", settings.iniPath, attributes == INVALID_FILE_ATTRIBUTES ? " (not found: defaults used)" : "");
    LogLine("settings: port %lu, bind %s, log %s, max_log_megabytes %lu, signed_session %lu", settings.port,
            settings.bindAddress[0] != 0 ? settings.bindAddress : "(every IPv4 adapter)", settings.logFile[0] != 0 ? settings.logFile : "(console only)",
            settings.maxLogMegabytes, settings.signedSession);
    char line[1024] = "";
    size_t used = 0;
    for (const SettingDesc& desc : g_SettingTable)
    {
        if (strcmp(desc.section, "Server") == 0)
            continue;
        const unsigned long number = *FieldOf(const_cast<ServerSettings*>(&settings), desc);
        const int written = _snprintf_s(line + used, sizeof(line) - used, _TRUNCATE, "%s%s %lu", used != 0 ? ", " : "", desc.key, number);
        if (written > 0)
            used += (size_t)written;
    }
    LogLine("settings: %s", line);
}
