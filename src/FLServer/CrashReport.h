// FLServer.exe crash reporting: an unhandled-exception filter that closes a hosted DirectPlay
// session and hands the crash to Dr. Watson (dw15.exe).
//
// MFC-free header: CrashReport.cpp is a non-MFC translation unit (dalib_net.h,
// common_errorhandler.h).
//
// Retail: FLServer.exe. The same code is in freelancer.exe (the client's copy is in
// src/freelancer/Client/main.cpp); retail links two copies, so does the port.

#pragma once

// Same code as freelancer.exe 005a5390 / 005a54e0 / 005a5910.

// .text:004090f0 — copies AppName to the 0x80-wchar crash name (.data:00426b20), forces its
// last wchar to zero and installs the filter (.text:00408cc0) with SetUnhandledExceptionFilter.
void InstallCrashHandler(const wchar_t* AppName);
