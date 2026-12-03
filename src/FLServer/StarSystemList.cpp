// Star-system name lookup and list filling for the star-system dialogs (declared in
// StarSystemList.h).
//
// Non-MFC translation unit on purpose: SysDB::SysMap needs StarSystem.h, whose closure
// declares Freelancer's CObject (clashes with MFC CObject). So no StdAfx.h and no afx headers
// here.
//
// Retail: FLServer.exe (the resource-strings translation unit).

#include "StarSystemList.h"
#include "IFLListBox.h"
#include "ResourceStrings.h"
#include "Server/StarSystem.h"     // SysDB::SysMap
#include "Server/PlayerDB.h"  // Players
#include "Common/Universe.h"  // Universe::get_system / GetFirstSystem / GetNextSystem

#include <cwchar>

// FLServerApp.cpp; FLServerApp.h cannot be included here (it is MFC).
void LockServer();
void UnlockServer();

// .text:00417700 — retail inlines LoadIDsString; L"???" is .rdata:00425a60. get_system's
// result is used without a null test.
void GetSystemName(unsigned int systemID, wchar_t* buf, int bufChars)
{
	LockServer();
	const Universe::ISystem* system = Universe::GetSystem(systemID);
	if (SysDB::g_SysMap.find(systemID) != SysDB::g_SysMap.end())
	{
		LoadIDsString(nullptr, (unsigned int)system->GetStridName(), buf, bufChars);
	}
	else
	{
		wcscpy(buf, L"???");
	}
	UnlockServer();
}

// .text:004177d0 — retail inlines GetSystemName.
void FillStarSystemList(unsigned int minPlayers, IFLListBox* list)
{
	LockServer();
	Universe::ISystem* system = Universe::GetFirstSystem();
	while (system != nullptr)
	{
		const unsigned int systemID = system->GetID();
		if (SysDB::g_SysMap.find(systemID) != SysDB::g_SysMap.end()
			&& g_Players.CountPlayersInSystem((int)systemID) >= minPlayers)
		{
			wchar_t name[0x400];
			GetSystemName(systemID, name, 0x400);
			list->AddItem(name, systemID);
		}
		system = Universe::GetNextSystem();
	}
	UnlockServer();
}
