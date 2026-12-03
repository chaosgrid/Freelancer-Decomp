// The BaseSupport controller and the news table (missions\news.ini, [NewsItem]).
//
// BaseSupport is the controller that answers the base's messages: mission offers accepted at
// the bar, news items, base visits and vendor offers. Its code is in BaseSupport.cpp.
//
// Retail: Content.dll, TU19 (06eb3ec0-06eb6c00).

#pragma once

#include "BaseDB.h"             // BarMissionOfferData
#include "Common/Archetype.h"   // CacheString
#include "Common/BaseProperties.h"       // NewsBroadcastDescription

#include <list>
#include <map>
#include <vector>

class INIReader;
struct CContentPlayerState;     // ContentPlayerState.h

// One [NewsItem] record, 0x80 bytes (element of vector DAT_06fcef24..DAT_06fcef30).
// Default state is set by the loader FUN_06eb44c0; copy is the
// member-wise FUN_06eb68a0, destruction FUN_06eb4680.
struct NewsItem
{
    NewsItem();
    NewsItem(NewsItem const& other) = default;          // FUN_06eb68a0
    NewsItem& operator=(NewsItem const& other) = default;
    ~NewsItem();                                          // FUN_06eb4680

    std::vector<unsigned int> bases;                       // +0x00 "base", unique ids
    int fromStage;                                         // +0x10 "rank"[0], default 0
    int toStage;                                           // +0x14 "rank"[1], default 0x2a
    CacheString audio;                                     // +0x18 "audio" (StringAlloc)
    CacheString logo;                                      // +0x1c "logo" (StringAlloc)
    // +0x20. "category" goes to Desc.CategoryName (+0x2c), "headline" to Desc.Headline
    // (+0x44), "text" to Desc.Text (+0x5c); "breaking" -> bBreaking, "autoselect" ->
    // bAutoselect, "icon" -> Icon, "logo" -> LogoTexture (+0x74), "audio" -> audioName (+0x78).
    NewsBroadcastDescription desc;
};

// DAT_06fcef24: constructed by LAB_06eb4440, destroyed by the atexit FUN_06eb4470.
extern std::vector<NewsItem> g_NewsItems;

// FUN_06eb44c0: one record per [NewsItem] section, appended to g_NewsItems.
void __cdecl LoadNewsItems(INIReader* reader);

// BaseSupport message 0x2c (mission offer accepted), 0x10 bytes. Read by LAB_06eb4ba0
// 06eb5087; sent with Kind 0 by BarOffer::Accept (06ea8ec2) and re-sent as is to the
// new mission controller (06eb51dc).
struct MissionOfferAcceptMsg
{
    unsigned int offerID;           // +0x00 controller id / bar character id / vendor offer id
    unsigned int kind;              // +0x04 pub::Controller::MissionOfferKind
    unsigned char accepted;        // +0x08 raw message byte, forwarded unchanged
    unsigned int playerID;          // +0x0c
};

// A mission vendor offer of a docked player (list element, node +8). Built by TU35
// FUN_06f047e0 from pub::GF::MissionVendorOfferCreate and the generated mission (copied
// with FUN_06eb2060, the loader reference moves in); released by FUN_06f04a40 or by an
// accepted offer (BaseSupport msg 0x2c).
struct BaseVendorOffer
{
    unsigned long vendorHandle;             // +0x00 MissionVendorOfferCreate
    unsigned int offerID;                   // +0x04 the description's id after Create;
                                            // matched with BaseSupport msg 0x2c +0
    BarMissionOfferData data;              // +0x08 loader, mission, type
};

// The per-player record of a base visit (map value, node +0x10, 0x1c bytes): built by
// BaseSupport msg 1, dropped by msg 2.
struct BaseVisit
{
    std::vector<unsigned long> newsHandles;         // +0x00 pub::GF::NewsBroadcastCreate
    std::list<BaseVendorOffer> vendorOffers;       // +0x10
};

// DAT_06fcef10: player id -> visit (map; find FUN_06f7b0f0, insert FUN_06eb5940, erase
// FUN_06eb5b50).
extern std::map<unsigned int, BaseVisit> g_BaseVisits;

// FUN_06eb55c0 (cdecl; caller BarOffer::Accept FUN_06ea8d50 06ea8f55, bribe): rebuild the
// player's mission vendor offers -- release them (FUN_06f04a40), then FUN_06f047e0 for the
// player's base.
void __cdecl RefreshMissionVendorOffers(CContentPlayerState* state);
