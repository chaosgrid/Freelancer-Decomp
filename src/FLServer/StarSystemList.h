// Star-system name and list helpers for the star-system dialogs. Implemented in
// StarSystemList.cpp, a non-MFC translation unit (see the note there).
//
// Retail: FLServer.exe (the resource-strings translation unit).

#pragma once

class IFLListBox;

// The system's display name (strid_name through the resource DLLs)
// into Buf, or L"???" when Server.dll's SysDB has no such system. Under the server lock.
void GetSystemName(unsigned int SystemId, wchar_t* Buf, int BufChars);

// Walks the Universe systems and adds the name of every system that
// SysDB knows and whose Players.CountPlayersInSystem is >= MinPlayers to List (item data = the
// system id).
void FillStarSystemList(unsigned int MinPlayers, IFLListBox* List);
