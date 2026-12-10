// The list server's settings: the table of limits with their defaults and bounds, read from
// listserver.ini beside the program, and the command-line overrides.
//
// Port-only: the original game has no list server program.

#pragma once

#include <windows.h>

struct ServerSettings
{
    char INIPath[MAX_PATH];             // the ini file read
    char BindAddress[64];               // dotted IPv4 address; empty for every IPv4 adapter
    char LogFile[MAX_PATH];             // empty: the console only

    unsigned long Port;                 // UDP port of the DirectPlay session
    unsigned long SignedSession;        // 1: DirectPlay's fast-signed session; 0: unsigned
    unsigned long MaxLogMegabytes;      // size at which the log file is renamed to .old

    // Per source address.
    unsigned long MaxConnectionsPerAddress;
    unsigned long MaxEntriesPerAddress;
    unsigned long IdentityHoldSeconds;  // how long a server identity stays with its address; 0: off

    // Per connection.
    unsigned long HandshakeSeconds;     // from the connect to the end of the key exchange
    unsigned long IdleSeconds;          // without a message, for connections without an entry
    unsigned long MaxMessageBytes;      // a received message, its NUL included
    unsigned long WindowSeconds;        // the period of the two rate limits below
    unsigned long MaxMessagesPerWindow;
    unsigned long MaxPagesPerWindow;
    unsigned long MaxProperties;        // properties of one host entry
    unsigned long MaxPropertyChars;     // UTF-16 characters of one property value
    unsigned long MaxSendQueueBytes;    // bytes waiting in DirectPlay for one connection

    // In total.
    unsigned long MaxConnections;
    unsigned long MaxEntries;
    unsigned long MaxQueuedBytes;       // received messages waiting for the main thread

    // Pages.
    unsigned long MaxRowsPerPage;
    unsigned long MaxPageBytes;
};

// Fills settings from the defaults, the ini file and the command line (-port <n>, -ini <path>).
// False after printing the usage for an argument it does not know, or a message for an ini path
// that is too long or names no file.
bool LoadSettings(int argCount, char** args, ServerSettings* settings);

// Writes the settings to the log.
void LogSettings(const ServerSettings& settings);
