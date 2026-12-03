// Command-line parser for FLServer.exe, handed to ParseCommandLine by InitInstance.
//
// Switches (first character, either case) fill g_App->m_ServerControl; anything else is logged as
// unknown and passed to MFC.
//
// Retail: FLServer.exe, class CFLServerCommandLineInfo.

#pragma once

// Retail: vtable .rdata:0041d1b8, ParseParam .text:00413880, dtor 0040bed0 / scalar 0040bee0
// (both compiler-generated).
class CFLServerCommandLineInfo : public CCommandLineInfo
{
public:
	virtual void ParseParam(const TCHAR* param, BOOL flag, BOOL last);
};
