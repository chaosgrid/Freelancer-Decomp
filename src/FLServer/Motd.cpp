// The server's message of the day: the g_Motd string and SaveMotd, which writes it to motd.dat.
//
// Retail: FLServer.exe.

#include "StdAfx.h"

#include <stdio.h>
#include <string.h>
#include <wchar.h>

#include "Server/PlayerDB.h"   // PlayerDB, Players
#include "Motd.h"

std::wstring g_Motd;

// Retail: 0x0040ac80
void SaveMotd()
{
	char path[0x400] = "";
	g_Players.MakeLocalUserPath(path, "motd.dat");
	FILE* file = fopen(path, "w");
	if (file == NULL)
	{
		return;
	}
	// Retail copies the text into a zeroed 0x1400-wchar stack buffer, then writes wcslen(copy)
	// characters starting at the string's own buffer.
	wchar_t copy[0x1400] = L"";
	wcscpy(copy, g_Motd.c_str());
	fwrite(g_Motd.c_str(), 2, wcslen(copy), file);
	fclose(file);
}
