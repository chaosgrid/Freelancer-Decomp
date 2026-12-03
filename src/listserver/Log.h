// The list server's log: lines with the local time, on the console and optionally in a file.
// Callable from any thread.
//
// Event lines (connections, entries, refusals) have a budget of EVENT_LINES_PER_SECOND lines a
// second and are cut at MAX_EVENT_LINE_BYTES; the lines over the budget are counted and reported in
// one line a second. Start-up, shutdown and error lines have no budget. When the file reaches its
// size limit it is renamed to <file>.old (an earlier .old is replaced) and a new file is started.
//
// Port-only: the original game has no list server program.

#pragma once

const unsigned long EVENT_LINES_PER_SECOND = 20;
const unsigned long MAX_EVENT_LINE_BYTES = 400;

// Opens the log file for appending; null or empty for the console only. maxBytes is the size at
// which the file is renamed. Lines written before are copied into the file. False when the file
// cannot be opened (the console still works).
bool OpenLog(const char* path, unsigned long long maxBytes);
void CloseLog();

// One line without a budget (start-up, shutdown, errors), printf-style; the text is UTF-8.
void LogLine(const char* format, ...);
// One event line, within the budget and cut at MAX_EVENT_LINE_BYTES.
void LogEvent(const char* format, ...);
// Once a second: reports the event lines left out in the last second.
void FlushLog();
