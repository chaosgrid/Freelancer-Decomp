// FLServer.exe crash reporting: an unhandled-exception filter that closes a hosted DirectPlay
// session and hands the crash to Dr. Watson (dw15.exe).
//
// MFC-free header: CrashReport.cpp is a non-MFC translation unit (Net.h,
// ErrorHandler.h).
//
// Retail: FLServer.exe. The same code is in freelancer.exe (the client's copy is in
// src/Freelancer/Client/Core/Main.cpp); retail links two copies, so does the port.

#pragma once

// Copies appName to the 0x80-wchar crash name, forces its last wchar to zero and installs the
// crash filter with SetUnhandledExceptionFilter.
void InstallCrashHandler(const wchar_t* appName);
