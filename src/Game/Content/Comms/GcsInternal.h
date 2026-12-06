// The GCS line classes the conversations speak and the conversation classes QueueConversation
// builds; their bases CGcsLine and CGcsConversation are in Gcs.h.
//
// Private to Gcs.cpp, GcsLines.cpp and GcsConversations.cpp.
//
// Retail: Content.dll, TU25 (06ed5a70-06eeea30).

#pragma once

#include "Gcs.h"

#include <vector>

class CContentGuide;

// The guide of an NPC ship (FUN_06f34ca0), for the lines and conversations that test its guide
// type first. In GcsLines.cpp.
CContentGuide* GetShipGuide(CContentSpaceObj* ship);

// vtable 06fb66ec, ctor FUN_06ed9330 (RET 0x10): the dock hails a launching ship (speaker:
// the dock, listener: the ship); needs voice role 0x40 (dockrequest_dock). Texts: the
// listener's faction prefix + "_short", its formation designation, number, "gcs_misc_dash",
// number-, "gcs_misc_thisis+", the dock's own prefix-, the clearance for TerminalType and
// "gcs_misc_wellwish". Caller CGcsLaunchConversation.
class CGcsLineLaunchClearance : public CGcsLine
{
public:
    CGcsLineLaunchClearance(CSystemInfo* inSystem, unsigned int inSpeaker,
                            unsigned int inListener, unsigned int terminalType);
};

// vtable 06fb6fa0, ctor FUN_06edf7a0 (RET 0xc): "gcs_misc_ack"; needs voice role 0x200
// (misc_chatter). Callers 06ee3419, 06ee3a75, 06ee3f37, 06ee471e, CGcsLaunchConversation.
class CGcsLineAck : public CGcsLine
{
public:
    CGcsLineAck(CSystemInfo* inSystem, unsigned int inSpeaker, unsigned int inListener);
};

// The dock conversation's lines (CGcsDockConversation). Voice role 0x80 (dockrequest_docker)
// for the ship's lines, 0x40 (dockrequest_dock) for the dock's.

// vtable 06fb635c, ctor FUN_06ed6dd0 (RET 0x10): the ship (speaker) asks the dock
// (listener) to dock: "gcs_misc_thisis+", its faction prefix + "_short", designation,
// number, dash, number, "gcs_misc_to", the dock's place-, "gcs_dockrequest_request+" and
// the approach for DockType ("-").
class CGcsLineDockRequest : public CGcsLine
{
public:
    CGcsLineDockRequest(CSystemInfo* inSystem, unsigned int inSpeaker, unsigned int inListener,
                        unsigned int dockType);
};

// vtable 06fb6390, ctor FUN_06ed72e0 (RET 0xc): the dock refuses a hostile ship
// ("gcs_dockrequest_responsehostile"). Response 0.
class CGcsLineDockHostile : public CGcsLine
{
public:
    CGcsLineDockHostile(CSystemInfo* inSystem, unsigned int inSpeaker, unsigned int inListener);
};

// vtable 06fb6454, ctor FUN_06ed74d0 (RET 0x14): the dock grants the request (response 4);
// three shapes: landing (dock type 6), a terminal up to 20 and one above 20 (its number
// spoken digit by digit).
class CGcsLineDockGranted : public CGcsLine
{
public:
    CGcsLineDockGranted(CSystemInfo* inSystem, unsigned int inSpeaker, unsigned int inListener,
                        unsigned int dockType, int dockIndex);
};

// vtable 06fb64c0, ctor FUN_06ed7dc0 (RET 0xc): "stand by", response 3.
class CGcsLineDockStandby : public CGcsLine
{
public:
    CGcsLineDockStandby(CSystemInfo* inSystem, unsigned int inSpeaker, unsigned int inListener);
};

// vtable 06fb6504, ctor FUN_06ed80d0 (RET 0x10): "denied, no fit", response 2.
class CGcsLineDockDenied : public CGcsLine
{
public:
    CGcsLineDockDenied(CSystemInfo* inSystem, unsigned int inSpeaker, unsigned int inListener,
                       unsigned int dockType);
};

// vtable 06fb6534, ctor FUN_06ed8450 (RET 0x10): the dock calls a ship that waited in the
// queue ("gcs_dockrequest_nowcleared").
class CGcsLineDockNowCleared : public CGcsLine
{
public:
    CGcsLineDockNowCleared(CSystemInfo* inSystem, unsigned int inSpeaker,
                           unsigned int inListener, unsigned int dockType);
};

// vtable 06fb6580, ctor FUN_06ed8810 (RET 0x10): a formation leader at a jump gate / hole:
// "jumpgateopen", "goingto", the target system's prefix.
class CGcsLineJumpGateOpen : public CGcsLine
{
public:
    CGcsLineJumpGateOpen(CSystemInfo* inSystem, unsigned int inSpeaker, unsigned int inListener,
                         unsigned int targetSystem);
};

// vtable 06fb65b4, ctor FUN_06ed8ac0 (RET 0x10): "jumpgatedelayed", the target system.
class CGcsLineJumpGateDelayed : public CGcsLine
{
public:
    CGcsLineJumpGateDelayed(CSystemInfo* inSystem, unsigned int inSpeaker,
                            unsigned int inListener, unsigned int targetSystem);
};

// vtable 06fb65f0, ctor FUN_06ed8d20 (RET 0xc): "jumpgateopenafterdelay".
class CGcsLineJumpGateOpenAfterDelay : public CGcsLine
{
public:
    CGcsLineJumpGateOpenAfterDelay(CSystemInfo* inSystem, unsigned int inSpeaker,
                                   unsigned int inListener);
};

// vtable 06fb6624, ctor FUN_06ed8f10 (RET 0xc): a formation leader at a trade lane ring.
class CGcsLineTradeLaneStart : public CGcsLine
{
public:
    CGcsLineTradeLaneStart(CSystemInfo* inSystem, unsigned int inSpeaker,
                           unsigned int inListener);
};

// vtable 06fb6670, ctor FUN_06ed9100 (RET 0xc): a formation leader at its dock: "this our
// stop", "thanks for the help".
class CGcsLineThisOurStop : public CGcsLine
{
public:
    CGcsLineThisOurStop(CSystemInfo* inSystem, unsigned int inSpeaker, unsigned int inListener);
};

// The dock hail conversation's lines (CGcsDockHailConversation). The station (voice role 0x20,
// hail_dock) hails the ship; the ship answers with role 0x10 (hail_hailee).

// vtable 06fb676c, ctor FUN_06ed97e0 (RET 0x10): the hail. Attitude (the station's
// reputation towards the ship) at or below -0.6 refuses ("gcs_dhail_nopermission"); otherwise
// one of two identification requests (rand).
class CGcsLineDockHail : public CGcsLine
{
public:
    CGcsLineDockHail(CSystemInfo* inSystem, unsigned int inSpeaker, unsigned int inListener,
                     float attitude);
};

// vtable 06fb67c0, ctor FUN_06ed9f70 (RET 0xc): the station acknowledges the ship's data and
// asks where it is headed.
class CGcsLineDockHailReceived : public CGcsLine
{
public:
    CGcsLineDockHailReceived(CSystemInfo* inSystem, unsigned int inSpeaker,
                             unsigned int inListener);
};

// vtable 06fb67f4, ctor FUN_06eda290 (RET 0xc): the ship identifies itself and submits its
// data.
class CGcsLineHaileeDataSubmit : public CGcsLine
{
public:
    CGcsLineHaileeDataSubmit(CSystemInfo* inSystem, unsigned int inSpeaker,
                             unsigned int inListener);
};

// vtable 06fb6824, ctor FUN_06eda5a0 (RET 0xc): the refused ship's angry answer.
class CGcsLineHaileeAngry : public CGcsLine
{
public:
    CGcsLineHaileeAngry(CSystemInfo* inSystem, unsigned int inSpeaker, unsigned int inListener);
};

// vtable 06fb685c, ctor FUN_06eda790 (RET 0xc; callers types 1 and 5): "gcs_misc_goingto"
// (_p with formation wingmen, else _s) and the place of the guide's second target.
class CGcsLineGoingTo : public CGcsLine
{
public:
    CGcsLineGoingTo(CSystemInfo* inSystem, unsigned int inSpeaker, unsigned int inListener);
};

// vtable 06fb6884, ctor FUN_06edab00 (RET 0xc; callers types 1 and 5): "gcs_patrol_idhome"
// (_p / _s) and the place of the guide's first target.
class CGcsLinePatrolIDHome : public CGcsLine
{
public:
    CGcsLinePatrolIDHome(CSystemInfo* inSystem, unsigned int inSpeaker,
                         unsigned int inListener);
};

// vtable 06fb6934, ctor FUN_06edae70 (RET 0xc; callers types 1 and 5): the patrol's progress
// read from slot +0x4c of the type-3 guide (CPatrolGuide::GetPathPointsToGo, LAB_06f0b2d0):
// 0 -> "gcs_patrol_finished" (_p / _s); n -> "gcs_patrol_(i|we)have(only)+", the number n,
// "gcs_patrol_morewp(s)togo-".
class CGcsLinePatrolStatus : public CGcsLine
{
public:
    CGcsLinePatrolStatus(CSystemInfo* inSystem, unsigned int inSpeaker,
                         unsigned int inListener);
};

// vtable 06fb6980, ctor FUN_06edb260 (RET 0xc): a trader tells what it carries (the trade
// guide's trade good, "gcs_misc_to") or wants to get (its return good, "gcs_misc_from") and
// the place of the guide's second target.
class CGcsLineTradeStatus : public CGcsLine
{
public:
    CGcsLineTradeStatus(CSystemInfo* inSystem, unsigned int inSpeaker, unsigned int inListener);
};

// vtable 06fb69a8, ctor FUN_06edb720 (RET 0xc): "gcs_trade_idhome" (_p / _s) and the place
// of the guide's first target.
class CGcsLineTradeIDHome : public CGcsLine
{
public:
    CGcsLineTradeIDHome(CSystemInfo* inSystem, unsigned int inSpeaker, unsigned int inListener);
};

// The player hail conversation's lines (CGcsPlayerHailConversation): the hailed NPC (voice
// role 0x10, hail_hailee) answers the player's ship.

// vtable 06fb71f0, ctor FUN_06ee11c0 (RET 0xc): "gcs_phail_blowoff" -- the same player hailed
// again within 15 s.
class CGcsLinePlayerHailBlowOff : public CGcsLine
{
public:
    CGcsLinePlayerHailBlowOff(CSystemInfo* inSystem, unsigned int inSpeaker,
                              unsigned int inListener);
};

// vtable 06fb721c, ctor FUN_06ee13b0 (RET 0xc): "gcs_phail_combatblowoff" -- the hailed ship
// is busy (CContentShipBase slot 2, byte +0x11c).
class CGcsLinePlayerHailCombatBlowOff : public CGcsLine
{
public:
    CGcsLinePlayerHailCombatBlowOff(CSystemInfo* inSystem, unsigned int inSpeaker,
                                    unsigned int inListener);
};

// vtable 06fb7230, ctor FUN_06ee15a0 (RET 0xc): the hailed ship names itself:
// "gcs_misc_thisis+", its faction prefix + "_short", its designation and its number-.
class CGcsLinePlayerHailIdentify : public CGcsLine
{
public:
    CGcsLinePlayerHailIdentify(CSystemInfo* inSystem, unsigned int inSpeaker,
                               unsigned int inListener);
};

// The combat conversation's lines (CGcsCombatConversation). Every ctor takes (system, speaker,
// listener) and, where noted, a fourth value; the callers pass listener 0 unless noted. Voice
// roles: 0x4000 combat_chatter, 0x4 combat_order (0xc004 with the wingman roles), 0x800 the
// station's.

// vtable 06fb69d8, ctor FUN_06edba90 (RET 0xc): "gcs_combat_deathsympathy" (the listener
// argument is ignored: +0x08 = 0).
class CGcsLineCombatDeathSympathy : public CGcsLine
{
public:
    CGcsLineCombatDeathSympathy(CSystemInfo* inSystem, unsigned int inSpeaker,
                                unsigned int unused);
};

// vtable 06fb6a04, ctor FUN_06edbc80 (RET 0xc): role 0x4; "gcs_misc_thisis+", designation,
// number, dash, number-, "gcs_combat_takinglead" (the listener argument is ignored:
// +0x08 = 0).
class CGcsLineCombatTakingLead : public CGcsLine
{
public:
    CGcsLineCombatTakingLead(CSystemInfo* inSystem, unsigned int inSpeaker,
                             unsigned int unused);
};

// vtable 06fb6a2c, ctor FUN_06edbf60 (RET 0xc): "gcs_combat_scream"; role 0x4000 for a ship
// (type & 0x7f0000), 0x800 otherwise.
class CGcsLineCombatScream : public CGcsLine
{
public:
    CGcsLineCombatScream(CSystemInfo* inSystem, unsigned int inSpeaker, unsigned int inListener);
};

// vtable 06fb6a50, ctor FUN_06edc180 (RET 0xc): "gcs_combat_brag".
class CGcsLineCombatBrag : public CGcsLine
{
public:
    CGcsLineCombatBrag(CSystemInfo* inSystem, unsigned int inSpeaker, unsigned int inListener);
};

// vtable 06fb6aa8, ctor FUN_06edc370 (RET 0x10): "gcs_combat_taking_damage" ("_worst" below
// 0.49 relative health); role as CGcsLineCombatScream.
class CGcsLineCombatTakingDamage : public CGcsLine
{
public:
    CGcsLineCombatTakingDamage(CSystemInfo* inSystem, unsigned int inSpeaker,
                               unsigned int inListener, float health);
};

// vtable 06fb6b08, ctor FUN_06edc5d0 (RET 0x10): "gcs_combat_inflicting_damage" ("_worst"
// below 0.33 relative health of the victim).
class CGcsLineCombatInflictingDamage : public CGcsLine
{
public:
    CGcsLineCombatInflictingDamage(CSystemInfo* inSystem, unsigned int inSpeaker,
                                   unsigned int inListener, float health);
};

// vtable 06fb6b30, ctor FUN_06edc800 (RET 0xc): "gcs_combat_insights".
class CGcsLineCombatInSights : public CGcsLine
{
public:
    CGcsLineCombatInSights(CSystemInfo* inSystem, unsigned int inSpeaker,
                           unsigned int inListener);
};

// vtable 06fb6b5c, ctor FUN_06edc9f0 (RET 0xc): "gcs_combat_hasinsights".
class CGcsLineCombatHasInSights : public CGcsLine
{
public:
    CGcsLineCombatHasInSights(CSystemInfo* inSystem, unsigned int inSpeaker,
                              unsigned int inListener);
};

// vtable 06fb6b8c, ctor FUN_06edcbe0 (RET 0xc): "gcs_combat_rejoiningform".
class CGcsLineCombatRejoiningForm : public CGcsLine
{
public:
    CGcsLineCombatRejoiningForm(CSystemInfo* inSystem, unsigned int inSpeaker,
                                unsigned int inListener);
};

// vtable 06fb6bdc, ctor FUN_06edcdd0 (RET 0xc): "gcs_combat_order_disengage",
// "gcs_combat_announce_allclear".
class CGcsLineCombatOrderDisengage : public CGcsLine
{
public:
    CGcsLineCombatOrderDisengage(CSystemInfo* inSystem, unsigned int inSpeaker,
                                 unsigned int inListener);
};

// vtable 06fb6bf0, ctor FUN_06edd000 (RET 0xc): "gcs_combat_announce_allclear".
class CGcsLineCombatAllClear : public CGcsLine
{
public:
    CGcsLineCombatAllClear(CSystemInfo* inSystem, unsigned int inSpeaker,
                           unsigned int inListener);
};

// vtable 06fb6c1c, ctor FUN_06edd1f0 (RET 0xc): role 0xc004; "gcs_combat_resume_trade+",
// "gcs_misc_to", the place of the guide's first target.
class CGcsLineCombatResumeTrade : public CGcsLine
{
public:
    CGcsLineCombatResumeTrade(CSystemInfo* inSystem, unsigned int inSpeaker,
                              unsigned int inListener);
};

// vtable 06fb6c4c, ctor FUN_06edd500 (RET 0xc): role 0x4; "gcs_combat_resume_patrol".
class CGcsLineCombatResumePatrol : public CGcsLine
{
public:
    CGcsLineCombatResumePatrol(CSystemInfo* inSystem, unsigned int inSpeaker,
                               unsigned int inListener);
};

// vtable 06fb6c74, ctor FUN_06edd6f0 (RET 0xc): role 0x4; "gcs_combat_engaging+" and the
// target's faction + "_short", designation and number-; a text id of 0 makes the line
// unplayable. The third argument is the TARGET only, never the listener: +0x08 = 0, so the
// comm is wing chatter addressed to nobody (the client plays it without the talking head).
class CGcsLineCombatEngaging : public CGcsLine
{
public:
    CGcsLineCombatEngaging(CSystemInfo* inSystem, unsigned int inSpeaker,
                           unsigned int inTarget);
};

// vtable 06fb6cf0, ctor FUN_06edda20 (RET 0x10): role 0x4; "gcs_combat_noengaging+" and
// "gcs_combat_noengagereason_tootough_01-" (Reason 2) / "..._toofar_01-".
class CGcsLineCombatNoEngaging : public CGcsLine
{
public:
    CGcsLineCombatNoEngaging(CSystemInfo* inSystem, unsigned int inSpeaker,
                             unsigned int inListener, int reason);
};

// vtable 06fb6d1c, ctor FUN_06eddc10 (RET 0xc): role 0x4; "gcs_combat_askengage".
class CGcsLineCombatAskEngage : public CGcsLine
{
public:
    CGcsLineCombatAskEngage(CSystemInfo* inSystem, unsigned int inSpeaker,
                            unsigned int inListener);
};

// vtable 06fb6d48, ctor FUN_06edde00 (RET 0xc): "gcs_combat_order_engage".
class CGcsLineCombatOrderEngage : public CGcsLine
{
public:
    CGcsLineCombatOrderEngage(CSystemInfo* inSystem, unsigned int inSpeaker,
                              unsigned int inListener);
};

// vtable 06fb6d78, ctor FUN_06eddff0 (RET 0x10): role 0x4; "gcs_combat_order_noengage-" and
// the reason as CGcsLineCombatNoEngaging.
class CGcsLineCombatOrderNoEngage : public CGcsLine
{
public:
    CGcsLineCombatOrderNoEngage(CSystemInfo* inSystem, unsigned int inSpeaker,
                                unsigned int inListener, int reason);
};

// vtable 06fb6db0, ctor FUN_06ede1e0 (RET 0xc): "gcs_combat_announce_enemysighted".
class CGcsLineCombatEnemySighted : public CGcsLine
{
public:
    CGcsLineCombatEnemySighted(CSystemInfo* inSystem, unsigned int inSpeaker,
                               unsigned int inListener);
};

// vtable 06fb6ddc, ctor FUN_06ede3d0 (RET 0xc): role 0x4; the listener's faction + "_short",
// designation, number-, "gcs_combat_askforhelp".
class CGcsLineCombatAskForHelp : public CGcsLine
{
public:
    CGcsLineCombatAskForHelp(CSystemInfo* inSystem, unsigned int inSpeaker,
                             unsigned int inListener);
};

// vtable 06fb6e04, ctor FUN_06ede6c0 (RET 0xc): role 0x4; "gcs_misc_ack",
// "gcs_combat_comingin" (_p / _s).
class CGcsLineCombatComingIn : public CGcsLine
{
public:
    CGcsLineCombatComingIn(CSystemInfo* inSystem, unsigned int inSpeaker,
                           unsigned int inListener);
};

// vtable 06fb6e30, ctor FUN_06ede9b0 (RET 0xc): role 0x4; "this is" the speaker (faction,
// designation, number) "to" the listener (faction, designation, number-),
// "gcs_combat_offerhelp".
class CGcsLineCombatOfferHelp : public CGcsLine
{
public:
    CGcsLineCombatOfferHelp(CSystemInfo* inSystem, unsigned int inSpeaker,
                            unsigned int inListener);
};

// vtable 06fb6e84, ctor FUN_06ededd0 (RET 0x10): role 0xc004;
// "gcs_misc_attentionallwingmen+", "gcs_combat_order_retreattowards+", the place of the
// guide's first target, the flee reason.
class CGcsLineCombatRetreatTowards : public CGcsLine
{
public:
    CGcsLineCombatRetreatTowards(CSystemInfo* inSystem, unsigned int inSpeaker,
                                 unsigned int inListener, int reason);
};

// vtable 06fb6f2c, ctor FUN_06edf160 (RET 0x10): role 0x4; "gcs_combat_announce_flee", the
// flee reason.
class CGcsLineCombatAnnounceFlee : public CGcsLine
{
public:
    CGcsLineCombatAnnounceFlee(CSystemInfo* inSystem, unsigned int inSpeaker,
                               unsigned int inListener, int reason);
};

// vtable 06fb6f58, ctor FUN_06edf3c0 (RET 0xc): "gcs_combat_announce_ff".
class CGcsLineCombatFriendlyFire : public CGcsLine
{
public:
    CGcsLineCombatFriendlyFire(CSystemInfo* inSystem, unsigned int inSpeaker,
                               unsigned int inListener);
};

// vtable 06fb6f8c, ctor FUN_06edf5b0 (RET 0xc): "gcs_combat_announce_combatdrift".
class CGcsLineCombatDrift : public CGcsLine
{
public:
    CGcsLineCombatDrift(CSystemInfo* inSystem, unsigned int inSpeaker, unsigned int inListener);
};

// vtable 06fb7264, ctor FUN_06ee1830 (RET 0xc): a station (role 0x800):
// "gcs_combat_attentionallunits", "gcs_misc_thisis+", its place, "gcs_combat_announce_allclear".
class CGcsLineStationAllClear : public CGcsLine
{
public:
    CGcsLineStationAllClear(CSystemInfo* inSystem, unsigned int inSpeaker,
                            unsigned int inListener);
};

// vtable 06fb72ac, ctor FUN_06ee1b50 (RET 0xc): a station (role 0x800) under attack: without
// a place name nothing; else (rand) "gcs_combat_attentionallunits", "gcs_misc_thisis+", its
// place, "gcs_combat_announce_engage" -- or "gcs_combat_manturrets".
class CGcsLineStationEngage : public CGcsLine
{
public:
    CGcsLineStationEngage(CSystemInfo* inSystem, unsigned int inSpeaker, unsigned int inListener);
};

// The scan conversation's lines (CGcsScanConversation), voice role 0x8. Except
// CGcsLineScanAnnounce they are the one-name template (CGcsLine::BuildSingleVoiceLine).

// vtable 06fb7324, ctor FUN_06ee5c20 (RET 0xc): "this is" the patrol (faction, designation,
// number) "to" the scanned ship (faction, designation, number, dash, number-),
// "gcs_scan_announce".
class CGcsLineScanAnnounce : public CGcsLine
{
public:
    CGcsLineScanAnnounce(CSystemInfo* inSystem, unsigned int inSpeaker, unsigned int inListener);
};

// vtable 06fb7350, ctor FUN_06ee6090 (RET 0xc): "gcs_scan_nothingfound".
class CGcsLineScanNothingFound : public CGcsLine
{
public:
    CGcsLineScanNothingFound(CSystemInfo* inSystem, unsigned int inSpeaker,
                             unsigned int inListener);
};

// vtable 06fb7378, ctor FUN_06ee6280 (RET 0xc): "gcs_scan_orderdrop".
class CGcsLineScanOrderDrop : public CGcsLine
{
public:
    CGcsLineScanOrderDrop(CSystemInfo* inSystem, unsigned int inSpeaker, unsigned int inListener);
};

// vtable 06fb739c, ctor FUN_06ee6470 (RET 0xc): "gcs_scan_refuse".
class CGcsLineScanRefuse : public CGcsLine
{
public:
    CGcsLineScanRefuse(CSystemInfo* inSystem, unsigned int inSpeaker, unsigned int inListener);
};

// vtable 06fb73c0, ctor FUN_06ee6660 (RET 0xc): "gcs_scan_comply".
class CGcsLineScanComply : public CGcsLine
{
public:
    CGcsLineScanComply(CSystemInfo* inSystem, unsigned int inSpeaker, unsigned int inListener);
};

// vtable 06fb73e4, ctor FUN_06ee6850 (RET 0xc): "gcs_scan_angry".
class CGcsLineScanAngry : public CGcsLine
{
public:
    CGcsLineScanAngry(CSystemInfo* inSystem, unsigned int inSpeaker, unsigned int inListener);
};

// vtable 06fb7408, ctor FUN_06ee6a40 (RET 0xc): "gcs_scan_happy".
class CGcsLineScanHappy : public CGcsLine
{
public:
    CGcsLineScanHappy(CSystemInfo* inSystem, unsigned int inSpeaker, unsigned int inListener);
};

// vtable 06fb7434, ctor FUN_06ee6c30 (RET 0xc): "gcs_scan_lootdestroyed" (the third argument
// is the loot taker, not the scanned ship).
class CGcsLineScanLootDestroyed : public CGcsLine
{
public:
    CGcsLineScanLootDestroyed(CSystemInfo* inSystem, unsigned int inSpeaker,
                              unsigned int inListener);
};

// The fidget conversation's lines (CGcsFidgetConversation), voice role 0x400 (fidget). Every
// ctor takes (system, speaker, listener); the conversation passes listener 0 unless noted.

// vtable 06fb6fcc, ctor FUN_06edf950 (RET 0xc): "gcs_fidget_traderumor" (one-name template).
class CGcsLineFidgetTradeRumor : public CGcsLine
{
public:
    CGcsLineFidgetTradeRumor(CSystemInfo* inSystem, unsigned int inSpeaker,
                             unsigned int inListener);
};

// vtable 06fb7010, ctor FUN_06edfb40 (RET 0x10): a trader tells what it heard about Good:
// "gcs_fidget_trade_ihear+", the good's prefix, "gcs_fidget_talkcargo-".
class CGcsLineFidgetTradeIHear : public CGcsLine
{
public:
    CGcsLineFidgetTradeIHear(CSystemInfo* inSystem, unsigned int inSpeaker,
                             unsigned int inListener, unsigned int good);
};

// vtable 06fb703c, ctor FUN_06edfde0 (RET 0xc): "gcs_fidget_trade_simple" (one-name template).
class CGcsLineFidgetTradeSimple : public CGcsLine
{
public:
    CGcsLineFidgetTradeSimple(CSystemInfo* inSystem, unsigned int inSpeaker,
                              unsigned int inListener);
};

// vtable 06fb7068, ctor FUN_06edffd0 (RET 0xc): the formation leader asks its wingmen for
// their status: "gcs_misc_attentionallwingmen+", "gcs_misc_thisis+", its faction prefix +
// "_short", designation, number, dash, number-, "gcs_fidget_whatstatus-".
class CGcsLineFidgetStatusQuery : public CGcsLine
{
public:
    CGcsLineFidgetStatusQuery(CSystemInfo* inSystem, unsigned int inSpeaker,
                              unsigned int inListener);
};

// vtable 06fb7128, ctor FUN_06ee0390 (RET 0xc; the listener is the leader): a wingman
// answers: "gcs_misc_thisis+", designation, number, dash, number-, and its damage by relative
// health (below 0.3 large, 0.75 medium, 1.0 small, else none).
class CGcsLineFidgetStatusReport : public CGcsLine
{
public:
    CGcsLineFidgetStatusReport(CSystemInfo* inSystem, unsigned int inSpeaker,
                               unsigned int inListener);
};

// vtable 06fb7154, ctor FUN_06ee06d0 (RET 0xc): "gcs_fidget_patrolrumor" (one-name template).
class CGcsLineFidgetPatrolRumor : public CGcsLine
{
public:
    CGcsLineFidgetPatrolRumor(CSystemInfo* inSystem, unsigned int inSpeaker,
                              unsigned int inListener);
};

// vtable 06fb7180, ctor FUN_06ee08c0 (RET 0xc): "gcs_fidget_patrolsimple" (one-name template).
class CGcsLineFidgetPatrolSimple : public CGcsLine
{
public:
    CGcsLineFidgetPatrolSimple(CSystemInfo* inSystem, unsigned int inSpeaker,
                               unsigned int inListener);
};

// vtable 06fb71b4, ctor FUN_06ee0ab0 (RET 0xc; speaker a wingman, listener its leader): "gcs_
// misc_thisis+", its faction prefix + "_short", designation, number, dash, number-,
// "gcs_fidget_patrol_wpremainquery-".
class CGcsLineFidgetWaypointQuery : public CGcsLine
{
public:
    CGcsLineFidgetWaypointQuery(CSystemInfo* inSystem, unsigned int inSpeaker,
                                unsigned int inListener);
};

// vtable 06fb71c8, ctor FUN_06ee0e10 (RET 0xc; speaker the leader, listener the wingman): the
// patrol guide's points to go (slot +0x4c): 0 -> "gcs_patrol_finished" (_p / _s); n ->
// "gcs_patrol_wehave(only)+", the number n, "gcs_patrol_morewp(s)togo-". A twin of
// CGcsLinePatrolStatus (role 0x400, the ship looked up before the voice test, a rand() test
// in the n branch, always "we").
class CGcsLineFidgetPatrolStatus : public CGcsLine
{
public:
    CGcsLineFidgetPatrolStatus(CSystemInfo* inSystem, unsigned int inSpeaker,
                               unsigned int inListener);
};

// Type 1 (0x24 bytes, vtable 06fb72c0: IsValid FUN_06ee6e20), ctor FUN_06ee2000 (RET 4): the
// station hails a SpacePop ship (CGcsDockHailEvent). The hail first; a hostile attitude
// (<= -0.6) gets the ship's angry answer, otherwise the ship submits its data, the station
// acknowledges, and the ship's guide type adds what it is doing (2 trade, 3 patrol, 4 wander).
class CGcsDockHailConversation : public CGcsConversation
{
public:
    // Reads the event's +0x04..+0x0c only (any type-1 event).
    explicit CGcsDockHailConversation(CGcsObjectEvent const* event);
    // FUN_06ee6e20 (shared with type 2).
    bool IsValid() override;

private:
    CSystemInfo* m_System;                // +0x18 event +0x04
    unsigned int m_Speaker;               // +0x1c event +0x08 (the station)
    unsigned int m_Listener;              // +0x20 event +0x0c (the ship)
};

// Type 2 (0x34 bytes, vtable 06fb7448: IsValid FUN_06ee6e20), ctor FUN_06ee6e60 (RET 4): a
// ship at a dock target (the event's speaker; listener the ship). By the target's type:
// 0x400 no line; 0x40 / 0x800 (jump gate / hole) and 0x80 (trade lane ring) a line of the
// formation leader of a SpacePop formation; anything else the dock request (unless the ship
// waited in the queue) and the dock's answer by Response. A line that cannot play clears
// System.
class CGcsDockConversation : public CGcsConversation
{
public:
    explicit CGcsDockConversation(CGcsDockGrantedEvent const* event);
    // FUN_06ee6e20: System, the listener's ship (FindShip) and the speaker (FindShipOrSolar).
    bool IsValid() override;

private:
    CSystemInfo* m_System;                // +0x18 event +0x04
    unsigned int m_Speaker;               // +0x1c event +0x08 (the dock target)
    unsigned int m_Listener;              // +0x20 event +0x0c (the ship)
    int m_DockIndex;                      // +0x24 event +0x10
    unsigned int m_DockType;              // +0x28 event +0x14
    int m_Response;                       // +0x2c event +0x18 (0 hostile, 2 denied, 3 stand by,
                                        //        4 granted; 1 and others no answer)
    // +0x30 event +0x1c (byte): the ship waited in the dock queue -- only the dock's
    // "now cleared" line is spoken.
    bool m_WaitedInQueue;
};

// Type 3 (0x2c bytes, vtable 06fb7470: IsValid LAB_06ee8870), ctor FUN_06ee8880 (RET 4): a
// ship leaves a terminal. The dock clears it (CGcsLineLaunchClearance); a ship that is no
// player's answers with CGcsLineAck. Either line failing to play clears System.
class CGcsLaunchConversation : public CGcsConversation
{
public:
    explicit CGcsLaunchConversation(CGcsLaunchEvent const* event);
    // LAB_06ee8870: System != null.
    bool IsValid() override;

private:
    CSystemInfo* m_System;                // +0x18 event +0x04
    unsigned int m_Speaker;               // +0x1c event +0x08 (the dock)
    unsigned int m_Listener;              // +0x20 event +0x0c (the ship)
    int m_DockIndex;                      // +0x24 event +0x10
    unsigned int m_TerminalType;          // +0x28 event +0x14
};

// Type 5 (0x24 bytes, vtable 06fb72e8: IsValid LAB_06ee8870), ctor FUN_06ee4cd0 (RET 4): a
// player hails an NPC (CGcsHandlerSet message 0x1f). The object's formation leader (the
// object itself outside a formation) answers when its attitude towards the player is at
// least -0.6 and it is a SpacePop ship: busy -> combat blow-off; the same player within 15 s
// -> blow-off; otherwise it names itself and its guide type adds what it is doing (2 trade,
// 3 patrol, 4 wander).
class CGcsPlayerHailConversation : public CGcsConversation
{
public:
    explicit CGcsPlayerHailConversation(CGcsPlayerObjectEvent const* event);
    // LAB_06ee8870 (shared with type 3): System != null.
    bool IsValid() override;

private:
    CSystemInfo* m_System;                // +0x18 event +0x04
    CContentPlayerState* m_Player;        // +0x1c event +0x08
    CContentSpaceObj* m_Object;           // +0x20 event +0x0c
};

// Types 0x11..0x18 (0x24 bytes, vtable 06fb72fc: IsValid LAB_06ee8870), ctor FUN_06ee55f0
// (RET 4): a patrol scans a ship. One line per type (0x14: a scanned NPC complies first; 0x15
// the scanned NPC refuses); a line that cannot play is deleted and clears System. Type 0x17
// (and 0x15 with a player listener) reaches the common tail with no line: retail calls
// through a null pointer there (the scan worker never sends them).
class CGcsScanConversation : public CGcsConversation
{
public:
    explicit CGcsScanConversation(CGcsScanEvent const* event);
    // LAB_06ee8870: System != null.
    bool IsValid() override;

private:
    CSystemInfo* m_System;                // +0x18 event +0x04
    unsigned int m_Speaker;               // +0x1c event +0x0c (the patrol)
    unsigned int m_Listener;              // +0x20 event +0x10 (the scanned ship)
};

// Types 6..0x10 (0x1c bytes, vtable 06fb72d4: IsValid LAB_06ee8870), ctor FUN_06ee2c20 (RET
// 4): combat chatter, one case per event type (see the ctor). Only the event's system is
// kept; lines that cannot play are deleted and clear it.
class CGcsCombatConversation : public CGcsConversation
{
public:
    explicit CGcsCombatConversation(CGcsCombatEvent const* event);
    // LAB_06ee8870: System != null.
    bool IsValid() override;

private:
    CSystemInfo* m_System;                // +0x18 event +0x04

private:
    // The ctor's cases, one member per event type (the cases of FUN_06ee2c20).
    // Case 6: inflicting or taking damage; both types are read, B first.
    void AddDamagedLines(unsigned int objectA, unsigned int objectB, float health);
    // Case 7: the killer brags, the victim screams, or its leader mourns it.
    void AddKilledLines(unsigned int objectA, unsigned int objectB);
    // Case 8: who is in whose sights.
    void AddInSightsLines(unsigned int objectA, unsigned int objectB);
    // Case 9: a station or a ship engages ObjectB; a leader may order the engagement.
    void AddEngageLines(unsigned int objectA, unsigned int objectB);
    // Case 0xa: all clear, rejoining the formation, or the leader's disengage order.
    void AddCombatOverLines(CGcsCombatOverEvent const* event, unsigned int objectA);
    // Case 0xb: a ship does not engage; a leader may order it.
    void AddNoEngageLines(CGcsCombatNoEngageEvent const* event, unsigned int objectA);
    // Case 0xc: A offers B help, or B asks A and A comes in.
    void AddHelpLines(unsigned int objectA, unsigned int objectB);
    // Case 0xe: a ship flees; a leader orders the retreat.
    void AddFleeLines(CGcsCombatFleeEvent const* event, unsigned int objectA);
    // The ctor's common tail (e.g. 06ee2d40): a line that can play is appended (true);
    // otherwise it is deleted and System = null (false).
    bool AddLineOrClear(CGcsLine* line);
    // The "the formation acknowledges" loop of cases 9, 0xa, 0xb, 0xe (e.g. 06ee3370): the
    // formation of Ship is collected again (FUN_06f66220) and every member after the first
    // that is no player's (FUN_06f49bc0) acknowledges Ship with CGcsLineAck; the first line
    // that cannot play stops it (deleted, System = null).
    void AddFormationAcks(CContentShipBase* ship);
    // Cases 9 / 0xb, leader with an id divisible by 5 (e.g. 06ee3103): on the rand
    // pick the first member after the first that is no player's asks to engage, else (or
    // with none) Ship announces the enemy. False when that line could not play.
    bool AddEnemySightedLine(CContentShipBase* ship);
};

// Type 0x19 (0x24 bytes, vtable 06fb745c: the base's deleting dtor 06ed6db0, IsValid
// LAB_06ee8870), ctor FUN_06ee7b00 (RET 4): an NPC near a player chatters
// (CGcsFidgetHandler). By the ship's guide type (slot +0x28: 2 trade, 3 patrol, 4 wander) and the event's Kind (0
// simple, 1 formation status, 2 rumour) one line, or the leader's status query and the
// wingmen's answers. A line that cannot play is deleted and clears System.
class CGcsFidgetConversation : public CGcsConversation
{
public:
    explicit CGcsFidgetConversation(CGcsFidgetEvent const* event);
    // LAB_06ee8870: System != null.
    bool IsValid() override;

private:
    CSystemInfo* m_System;                // +0x18 event +0x04
    CContentSpaceObj* m_Ship;             // +0x1c event +0x08 (an NPC ship, not null-tested)
    int m_Kind;                           // +0x20 event +0x0c

private:
    // The status query of Kind 1 with more than one member (e.g. 06ee7c72): the
    // leader's CGcsLineFidgetStatusQuery, then every member after the first answers
    // (CGcsLineFidgetStatusReport, listener the leader). The first line that cannot play is
    // deleted, System = null, and false is returned.
    bool AddStatusQuery(std::vector<CContentShipBase*> const& members);
};
