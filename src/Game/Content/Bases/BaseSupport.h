// The BaseSupport controller and the news table (missions\news.ini, [NewsItem]).
//
// BaseSupport is the controller that answers the base's messages: mission offers accepted at
// the bar, news items, base visits and vendor offers. Its code is in BaseSupport.cpp.
//
// Retail: Content.dll.

#pragma once

#include "BaseDB.h"
#include "Common/Archetype.h"
#include "Common/BaseProperties.h"

#include <list>
#include <map>
#include <vector>

class INIReader;
struct CContentPlayerState;     // ContentPlayerState.h

// One [NewsItem] record of missions\news.ini.
struct NewsItem
{
    NewsItem();
    NewsItem(NewsItem const& other) = default;
    NewsItem& operator=(NewsItem const& other) = default;
    ~NewsItem();

    std::vector<unsigned int> Bases;                       // "base", unique ids
    int FromStage;                                         // "rank"[0], default 0
    int ToStage;                                           // "rank"[1], default 0x2a
    CacheString Audio;                                     // "audio" (StringAlloc)
    CacheString Logo;                                      // "logo" (StringAlloc)
    // "category" goes to Desc.CategoryName, "headline" to Desc.Headline, "text" to
    // Desc.Text; "breaking" -> Breaking, "autoselect" -> Autoselect, "icon" -> Icon,
    // "logo" -> LogoTexture, "audio" -> AudioName.
    NewsBroadcastDescription Desc;
};

// The [NewsItem] records of missions\news.ini.
extern std::vector<NewsItem> g_NewsItems;

// One record per [NewsItem] section, appended to g_NewsItems.
void __cdecl LoadNewsItems(INIReader* reader);

// A mission vendor offer of a docked player. Built by BuildMissionVendorOffers from
// pub::GF::MissionVendorOfferCreate and the generated mission (the loader reference moves
// in); released by ClearMissionVendorOffers or by an accepted offer (BaseSupport
// MISSION_RESPONSE).
struct BaseVendorOffer
{
    unsigned long VendorHandle;             // MissionVendorOfferCreate
    // The description's id after Create; matched with MissionResponseMessage::OfferID.
    unsigned int OfferID;
    BarMissionOfferData Data;              // loader, mission, type
};

// The per-player record of a base visit: built by BaseSupport BASE_ENTER, dropped by
// BASE_EXIT.
struct BaseVisit
{
    std::vector<unsigned long> NewsHandles;         // pub::GF::NewsBroadcastCreate
    std::list<BaseVendorOffer> VendorOffers;
};

// Player id -> visit.
extern std::map<unsigned int, BaseVisit> g_BaseVisits;

// Called by BarOffer::Accept for a bribe: rebuild the player's mission vendor offers --
// ClearMissionVendorOffers, then BuildMissionVendorOffers for the player's base.
void __cdecl RefreshMissionVendorOffers(CContentPlayerState* state);
