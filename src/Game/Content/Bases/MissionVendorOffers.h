// The mission offers a bar character or a mission vendor makes from random missions. The code is
// in MissionVendorOffers.cpp.
//
// Retail: Content.dll.

#pragma once

struct BaseNpcMission;         // BaseDB.h
struct BarMissionOfferData;    // BarCharacters.h
struct CContentPlayerState;     // ContentPlayerState.h

// A loader for mission->Type into out, then up to five attempts to build a random mission
// for player at baseID for group, each at a new difficulty (PickRmMissionDifficulty); a
// difficulty of 0.0 gives false at once. True when the loader was made and the last
// attempt succeeded. out keeps the loader either way (the caller releases it on false).
// Caller: BaseNpc::ChooseOffer.
bool __cdecl CreateBarMissionOffer(BaseNpcMission const* mission, CContentPlayerState* player,
                                   unsigned int baseID, unsigned int group,
                                   BarMissionOfferData* out);

struct BaseVisit;              // BaseSupport.h
struct CContentBase;            // BaseDB.h

// Callers: BaseSupport BASE_ENTER and RefreshMissionVendorOffers. The mission vendor offers
// of base for state into visit->VendorOffers. The factions of the base that the player is
// not hostile to get num_offers random missions; each becomes a
// pub::GF::MissionVendorOfferCreate offer. The reason of an empty vendor goes to
// pub::GF::ReportWhyMissionVendorEmpty.
void __cdecl BuildMissionVendorOffers(CContentBase* base, BaseVisit* visit,
                                      CContentPlayerState* state);
// Callers: BaseSupport BASE_EXIT and RefreshMissionVendorOffers. Every offer gets
// pub::GF::MissionVendorOfferDestroy and its loader's ReleaseMission (the mission) and
// Release; then the list is emptied.
void __cdecl ClearMissionVendorOffers(BaseVisit* visit);
