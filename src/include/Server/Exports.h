// The SERVER_API macro: dllexport while Server.dll is built, dllimport in every other module that
// includes the Server headers.
//
// Server.vcxproj defines SERVER_EXPORTS; do not define it in freelancer or other DLLs. It also
// suppresses the dll-interface warnings for STL members.
//
// The original has no such header: it is build plumbing for the exports declared in the headers.

#pragma once


#ifdef SERVER_EXPORTS
#define SERVER_API __declspec(dllexport)
#else
#define SERVER_API __declspec(dllimport)
#endif

// Suppress dll-interface warnings for STL members
#pragma warning(disable : 4251)
#pragma warning(disable : 4275)
