// The mission offers a bar character or a mission vendor makes from random missions. The code is
// in MissionVendorOffers.cpp.
//
// Retail: Content.dll, TU35 (06f041c0-06f04be0).

#pragma once

struct BaseNpcMission;         // BaseDB.h
struct BarMissionOfferData;    // BarCharacters.h
struct CContentPlayerState;     // ContentPlayerState.h

// FUN_06f041c0 (cdecl): a loader for Mission->Type into Out, then up to five attempts to
// build a random mission for Player at BaseId for Group, each at a new difficulty
// (FUN_06f4ad60); a difficulty of 0.0 gives false at once. True when the loader was made
// and the last attempt succeeded. Out keeps the loader either way (the caller releases it
// on false). Caller BaseNpc::ChooseOffer (FUN_06ea8370 06ea8714).
bool __cdecl CreateBarMissionOffer(BaseNpcMission const* mission, CContentPlayerState* player,
                                   unsigned int baseID, unsigned int group,
                                   BarMissionOfferData* out);

struct BaseVisit;              // BaseSupport.h
struct CContentBase;            // BaseDB.h

// FUN_06f047e0 (cdecl; callers BaseSupport msg 1 06eb4e4c, FUN_06eb55c0 06eb561e): the
// mission vendor offers of Base for State into Visit->vendorOffers. The factions of the
// base that the player is not hostile to (FUN_06f042d0) get num_offers random missions
// (FUN_06f04450); each becomes a pub::GF::MissionVendorOfferCreate offer. The reason of
// an empty vendor goes to pub::GF::ReportWhyMissionVendorEmpty.
void __cdecl BuildMissionVendorOffers(CContentBase* base, BaseVisit* visit,
                                      CContentPlayerState* state);
// FUN_06f04a40 (cdecl; callers BaseSupport msg 2 06eb4d9e, FUN_06eb55c0 06eb560c): every
// offer gets pub::GF::MissionVendorOfferDestroy and its loader slot 5 (the mission) and
// Release; then the list is emptied.
void __cdecl ClearMissionVendorOffers(BaseVisit* visit);
