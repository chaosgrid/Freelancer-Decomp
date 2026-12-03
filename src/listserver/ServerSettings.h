// The list server's settings: the table of limits with their defaults and bounds, read from
// listserver.ini beside the program, and the command-line overrides.
//
// Port-only: the original game has no list server program.

#pragma once

#include <windows.h>

struct ServerSettings
{
    char iniPath[MAX_PATH];             // the ini file read
    char bindAddress[64];               // dotted IPv4 address; empty for every IPv4 adapter
    char logFile[MAX_PATH];             // empty: the console only

    unsigned long port;                 // UDP port of the DirectPlay session
    unsigned long signedSession;        // 1: DirectPlay's fast-signed session; 0: unsigned
    unsigned long maxLogMegabytes;      // size at which the log file is renamed to .old

    // Per source address.
    unsigned long maxConnectionsPerAddress;
    unsigned long maxEntriesPerAddress;
    unsigned long identityHoldSeconds;  // how long a server identity stays with its address; 0: off

    // Per connection.
    unsigned long handshakeSeconds;     // from the connect to the end of the key exchange
    unsigned long idleSeconds;          // without a message, for connections without an entry
    unsigned long maxMessageBytes;      // a received message, its NUL included
    unsigned long windowSeconds;        // the period of the two rate limits below
    unsigned long maxMessagesPerWindow;
    unsigned long maxPagesPerWindow;
    unsigned long maxProperties;        // properties of one host entry
    unsigned long maxPropertyChars;     // UTF-16 characters of one property value
    unsigned long maxSendQueueBytes;    // bytes waiting in DirectPlay for one connection

    // In total.
    unsigned long maxConnections;
    unsigned long maxEntries;
    unsigned long maxQueuedBytes;       // received messages waiting for the main thread

    // Pages.
    unsigned long maxRowsPerPage;
    unsigned long maxPageBytes;
};

// Fills settings from the defaults, the ini file and the command line (-port <n>, -ini <path>).
// False after printing the usage for an argument it does not know, or a message for an ini path
// that is too long.
bool LoadSettings(int argCount, char** args, ServerSettings* settings);

// Writes the settings to the log.
void LogSettings(const ServerSettings& settings);
