// Command-line parser for FLServer.exe, handed to ParseCommandLine by InitInstance.
//
// Switches (first character, either case) fill g_App->m_ServerControl; anything else is logged as
// unknown and passed to MFC.
//
// Retail: FLServer.exe, class CFLServerCommandLineInfo.

#pragma once

class CFLServerCommandLineInfo : public CCommandLineInfo
{
public:
	virtual void ParseParam(const TCHAR* param, BOOL flag, BOOL last);
};
