// The server's message of the day: the GMotd string and SaveMotd, which writes it to motd.dat.
//
// Retail: FLServer.exe.

#include "StdAfx.h"

#include <stdio.h>
#include <string.h>
#include <wchar.h>

#include "server_playerdb.h"   // PlayerDB, Players
#include "Motd.h"

std::wstring GMotd;

void SaveMotd()
{
	char Path[0x400] = "";
	Players.MakeLocalUserPath(Path, "motd.dat");
	FILE* File = fopen(Path, "w");
	if (File == NULL)
	{
		return;
	}
	// Retail copies the text into a zeroed 0x1400-wchar stack buffer, then writes wcslen(copy)
	// characters starting at the string's own buffer.
	wchar_t Copy[0x1400] = L"";
	wcscpy(Copy, GMotd.c_str());
	fwrite(GMotd.c_str(), 2, wcslen(Copy), File);
	fclose(File);
}
