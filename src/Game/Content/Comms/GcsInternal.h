// The GCS line classes the conversations speak and the conversation classes QueueConversation
// builds; their bases CGcsLine and CGcsConversation are in Gcs.h.
//
// Private to Gcs.cpp, GcsLines.cpp and GcsConversations.cpp.
//
// Retail: Content.dll.

#pragma once

#include "Gcs.h"

#include <vector>

class CContentGuide;

// The guide of an NPC ship, for the lines and conversations that test its guide type first.
// In GcsLines.cpp.
CContentGuide* GetShipGuide(CContentSpaceObj* ship);

// The dock hails a launching ship (speaker: the dock, listener: the ship); needs
// VOICE_ROLE_DOCKREQUEST_DOCK. Texts: the listener's faction prefix + "_short", its formation
// designation, number, "gcs_misc_dash", number-, "gcs_misc_thisis+", the dock's own prefix-,
// the clearance for terminalType and "gcs_misc_wellwish". Caller CGcsLaunchConversation.
class CGcsLineLaunchClearance : public CGcsLine
{
public:
    CGcsLineLaunchClearance(CSystemInfo* inSystem, unsigned int inSpeaker,
                            unsigned int inListener, unsigned int terminalType);
};

// "gcs_misc_ack"; needs VOICE_ROLE_MISC_CHATTER. Callers CGcsCombatConversation and
// CGcsLaunchConversation.
class CGcsLineAck : public CGcsLine
{
public:
    CGcsLineAck(CSystemInfo* inSystem, unsigned int inSpeaker, unsigned int inListener);
};

// The dock conversation's lines (CGcsDockConversation). VOICE_ROLE_DOCKREQUEST_DOCKER for
// the ship's lines, VOICE_ROLE_DOCKREQUEST_DOCK for the dock's.

// The ship (speaker) asks the dock (listener) to dock: "gcs_misc_thisis+", its faction prefix + "_short", designation,
// number, dash, number, "gcs_misc_to", the dock's place-, "gcs_dockrequest_request+" and
// the approach for dockType ("-").
class CGcsLineDockRequest : public CGcsLine
{
public:
    CGcsLineDockRequest(CSystemInfo* inSystem, unsigned int inSpeaker, unsigned int inListener,
                        unsigned int dockType);
};

// The dock refuses a hostile ship ("gcs_dockrequest_responsehostile"),
// DOCK_HOST_RESPONSE_DENIED_HOSTILE.
class CGcsLineDockHostile : public CGcsLine
{
public:
    CGcsLineDockHostile(CSystemInfo* inSystem, unsigned int inSpeaker, unsigned int inListener);
};

// The dock grants the request (DOCK_HOST_RESPONSE_PROCEED); three shapes: landing
// (TERM_RING), a terminal up to 20 and one above 20 (its number spoken digit by digit).
class CGcsLineDockGranted : public CGcsLine
{
public:
    CGcsLineDockGranted(CSystemInfo* inSystem, unsigned int inSpeaker, unsigned int inListener,
                        unsigned int dockType, int dockIndex);
};

// "Stand by", DOCK_HOST_RESPONSE_BUSY.
class CGcsLineDockStandby : public CGcsLine
{
public:
    CGcsLineDockStandby(CSystemInfo* inSystem, unsigned int inSpeaker, unsigned int inListener);
};

// "Denied, no fit", DOCK_HOST_RESPONSE_NO_FITTING_TERMINAL.
class CGcsLineDockDenied : public CGcsLine
{
public:
    CGcsLineDockDenied(CSystemInfo* inSystem, unsigned int inSpeaker, unsigned int inListener,
                       unsigned int dockType);
};

// The dock calls a ship that waited in the queue ("gcs_dockrequest_nowcleared").
class CGcsLineDockNowCleared : public CGcsLine
{
public:
    CGcsLineDockNowCleared(CSystemInfo* inSystem, unsigned int inSpeaker,
                           unsigned int inListener, unsigned int dockType);
};

// A formation leader at a jump gate / hole: "jumpgateopen", "goingto", the target system's
// prefix.
class CGcsLineJumpGateOpen : public CGcsLine
{
public:
    CGcsLineJumpGateOpen(CSystemInfo* inSystem, unsigned int inSpeaker, unsigned int inListener,
                         unsigned int targetSystem);
};

// "jumpgatedelayed", the target system.
class CGcsLineJumpGateDelayed : public CGcsLine
{
public:
    CGcsLineJumpGateDelayed(CSystemInfo* inSystem, unsigned int inSpeaker,
                            unsigned int inListener, unsigned int targetSystem);
};

// "jumpgateopenafterdelay".
class CGcsLineJumpGateOpenAfterDelay : public CGcsLine
{
public:
    CGcsLineJumpGateOpenAfterDelay(CSystemInfo* inSystem, unsigned int inSpeaker,
                                   unsigned int inListener);
};

// A formation leader at a trade lane ring.
class CGcsLineTradeLaneStart : public CGcsLine
{
public:
    CGcsLineTradeLaneStart(CSystemInfo* inSystem, unsigned int inSpeaker,
                           unsigned int inListener);
};

// A formation leader at its dock: "this our stop", "thanks for the help".
class CGcsLineThisOurStop : public CGcsLine
{
public:
    CGcsLineThisOurStop(CSystemInfo* inSystem, unsigned int inSpeaker, unsigned int inListener);
};

// The dock hail conversation's lines (CGcsDockHailConversation). The station
// (VOICE_ROLE_HAIL_DOCK) hails the ship; the ship answers with VOICE_ROLE_HAIL_HAILEE.

// The hail. An attitude (the station's reputation towards the ship) at or below -0.6 refuses ("gcs_dhail_nopermission"); otherwise
// one of two identification requests (rand).
class CGcsLineDockHail : public CGcsLine
{
public:
    CGcsLineDockHail(CSystemInfo* inSystem, unsigned int inSpeaker, unsigned int inListener,
                     float attitude);
};

// The station acknowledges the ship's data and asks where it is headed.
class CGcsLineDockHailReceived : public CGcsLine
{
public:
    CGcsLineDockHailReceived(CSystemInfo* inSystem, unsigned int inSpeaker,
                             unsigned int inListener);
};

// The ship identifies itself and submits its data.
class CGcsLineHaileeDataSubmit : public CGcsLine
{
public:
    CGcsLineHaileeDataSubmit(CSystemInfo* inSystem, unsigned int inSpeaker,
                             unsigned int inListener);
};

// The refused ship's angry answer.
class CGcsLineHaileeAngry : public CGcsLine
{
public:
    CGcsLineHaileeAngry(CSystemInfo* inSystem, unsigned int inSpeaker, unsigned int inListener);
};

// "gcs_misc_goingto" (_p with formation wingmen, else _s) and the place of the guide's
// second target. Callers the dock hail and player hail conversations.
class CGcsLineGoingTo : public CGcsLine
{
public:
    CGcsLineGoingTo(CSystemInfo* inSystem, unsigned int inSpeaker, unsigned int inListener);
};

// "gcs_patrol_idhome" (_p / _s) and the place of the guide's first target. Callers the dock
// hail and player hail conversations.
class CGcsLinePatrolIDHome : public CGcsLine
{
public:
    CGcsLinePatrolIDHome(CSystemInfo* inSystem, unsigned int inSpeaker,
                         unsigned int inListener);
};

// The patrol's progress read from the patrol path guide (CPatrolGuide::GetPathPointsToGo):
// 0 -> "gcs_patrol_finished" (_p / _s); n -> "gcs_patrol_(i|we)have(only)+", the number n,
// "gcs_patrol_morewp(s)togo-". Callers the dock hail and player hail conversations.
class CGcsLinePatrolStatus : public CGcsLine
{
public:
    CGcsLinePatrolStatus(CSystemInfo* inSystem, unsigned int inSpeaker,
                         unsigned int inListener);
};

// A trader tells what it carries (the trade
// guide's trade good, "gcs_misc_to") or wants to get (its return good, "gcs_misc_from") and
// the place of the guide's second target.
class CGcsLineTradeStatus : public CGcsLine
{
public:
    CGcsLineTradeStatus(CSystemInfo* inSystem, unsigned int inSpeaker, unsigned int inListener);
};

// "gcs_trade_idhome" (_p / _s) and the place of the guide's first target.
class CGcsLineTradeIDHome : public CGcsLine
{
public:
    CGcsLineTradeIDHome(CSystemInfo* inSystem, unsigned int inSpeaker, unsigned int inListener);
};

// The player hail conversation's lines (CGcsPlayerHailConversation): the hailed NPC
// (VOICE_ROLE_HAIL_HAILEE) answers the player's ship.

// "gcs_phail_blowoff" -- the same player hailed again within 15 s.
class CGcsLinePlayerHailBlowOff : public CGcsLine
{
public:
    CGcsLinePlayerHailBlowOff(CSystemInfo* inSystem, unsigned int inSpeaker,
                              unsigned int inListener);
};

// "gcs_phail_combatblowoff" -- the hailed ship is busy (CContentShipBase::IsInCombat).
class CGcsLinePlayerHailCombatBlowOff : public CGcsLine
{
public:
    CGcsLinePlayerHailCombatBlowOff(CSystemInfo* inSystem, unsigned int inSpeaker,
                                    unsigned int inListener);
};

// The hailed ship names itself:
// "gcs_misc_thisis+", its faction prefix + "_short", its designation and its number-.
class CGcsLinePlayerHailIdentify : public CGcsLine
{
public:
    CGcsLinePlayerHailIdentify(CSystemInfo* inSystem, unsigned int inSpeaker,
                               unsigned int inListener);
};

// The combat conversation's lines (CGcsCombatConversation). Every ctor takes (system, speaker,
// listener) and, where noted, a fourth value; the callers pass listener 0 unless noted. Voice
// roles: VOICE_ROLE_COMBAT_LEV_1 the chatter, VOICE_ROLE_COMBAT_LEV_2 the orders
// (VOICE_ROLE_COMBAT_LEV_3 with the wingman roles), VOICE_ROLE_COMBAT_DOCK the station's.

// "gcs_combat_deathsympathy" (the listener argument is ignored: Listener = 0).
class CGcsLineCombatDeathSympathy : public CGcsLine
{
public:
    CGcsLineCombatDeathSympathy(CSystemInfo* inSystem, unsigned int inSpeaker,
                                unsigned int unused);
};

// VOICE_ROLE_COMBAT_LEV_2; "gcs_misc_thisis+", designation, number, dash, number-,
// "gcs_combat_takinglead" (the listener argument is ignored: Listener = 0).
class CGcsLineCombatTakingLead : public CGcsLine
{
public:
    CGcsLineCombatTakingLead(CSystemInfo* inSystem, unsigned int inSpeaker,
                             unsigned int unused);
};

// "gcs_combat_scream"; VOICE_ROLE_COMBAT_LEV_1 for a ship, VOICE_ROLE_COMBAT_DOCK otherwise.
class CGcsLineCombatScream : public CGcsLine
{
public:
    CGcsLineCombatScream(CSystemInfo* inSystem, unsigned int inSpeaker, unsigned int inListener);
};

// "gcs_combat_brag".
class CGcsLineCombatBrag : public CGcsLine
{
public:
    CGcsLineCombatBrag(CSystemInfo* inSystem, unsigned int inSpeaker, unsigned int inListener);
};

// "gcs_combat_taking_damage" ("_worst" below
// 0.49 relative health); role as CGcsLineCombatScream.
class CGcsLineCombatTakingDamage : public CGcsLine
{
public:
    CGcsLineCombatTakingDamage(CSystemInfo* inSystem, unsigned int inSpeaker,
                               unsigned int inListener, float health);
};

// "gcs_combat_inflicting_damage" ("_worst" below 0.33 relative health of the victim).
class CGcsLineCombatInflictingDamage : public CGcsLine
{
public:
    CGcsLineCombatInflictingDamage(CSystemInfo* inSystem, unsigned int inSpeaker,
                                   unsigned int inListener, float health);
};

// "gcs_combat_insights".
class CGcsLineCombatInSights : public CGcsLine
{
public:
    CGcsLineCombatInSights(CSystemInfo* inSystem, unsigned int inSpeaker,
                           unsigned int inListener);
};

// "gcs_combat_hasinsights".
class CGcsLineCombatHasInSights : public CGcsLine
{
public:
    CGcsLineCombatHasInSights(CSystemInfo* inSystem, unsigned int inSpeaker,
                              unsigned int inListener);
};

// "gcs_combat_rejoiningform".
class CGcsLineCombatRejoiningForm : public CGcsLine
{
public:
    CGcsLineCombatRejoiningForm(CSystemInfo* inSystem, unsigned int inSpeaker,
                                unsigned int inListener);
};

// "gcs_combat_order_disengage",
// "gcs_combat_announce_allclear".
class CGcsLineCombatOrderDisengage : public CGcsLine
{
public:
    CGcsLineCombatOrderDisengage(CSystemInfo* inSystem, unsigned int inSpeaker,
                                 unsigned int inListener);
};

// "gcs_combat_announce_allclear".
class CGcsLineCombatAllClear : public CGcsLine
{
public:
    CGcsLineCombatAllClear(CSystemInfo* inSystem, unsigned int inSpeaker,
                           unsigned int inListener);
};

// VOICE_ROLE_COMBAT_LEV_3; "gcs_combat_resume_trade+",
// "gcs_misc_to", the place of the guide's first target.
class CGcsLineCombatResumeTrade : public CGcsLine
{
public:
    CGcsLineCombatResumeTrade(CSystemInfo* inSystem, unsigned int inSpeaker,
                              unsigned int inListener);
};

// VOICE_ROLE_COMBAT_LEV_2; "gcs_combat_resume_patrol".
class CGcsLineCombatResumePatrol : public CGcsLine
{
public:
    CGcsLineCombatResumePatrol(CSystemInfo* inSystem, unsigned int inSpeaker,
                               unsigned int inListener);
};

// VOICE_ROLE_COMBAT_LEV_2; "gcs_combat_engaging+" and the target's faction + "_short",
// designation and number-; a text id of 0 makes the line unplayable. The third argument is
// the target only, never the listener: Listener = 0, so the comm is wing chatter addressed
// to nobody (the client plays it without the talking head).
class CGcsLineCombatEngaging : public CGcsLine
{
public:
    CGcsLineCombatEngaging(CSystemInfo* inSystem, unsigned int inSpeaker,
                           unsigned int inTarget);
};

// VOICE_ROLE_COMBAT_LEV_2; "gcs_combat_noengaging+" and
// "gcs_combat_noengagereason_tootough_01-" (reason CSN_NO_ENGAGE) / "..._toofar_01-".
class CGcsLineCombatNoEngaging : public CGcsLine
{
public:
    CGcsLineCombatNoEngaging(CSystemInfo* inSystem, unsigned int inSpeaker,
                             unsigned int inListener, int reason);
};

// VOICE_ROLE_COMBAT_LEV_2; "gcs_combat_askengage".
class CGcsLineCombatAskEngage : public CGcsLine
{
public:
    CGcsLineCombatAskEngage(CSystemInfo* inSystem, unsigned int inSpeaker,
                            unsigned int inListener);
};

// "gcs_combat_order_engage".
class CGcsLineCombatOrderEngage : public CGcsLine
{
public:
    CGcsLineCombatOrderEngage(CSystemInfo* inSystem, unsigned int inSpeaker,
                              unsigned int inListener);
};

// VOICE_ROLE_COMBAT_LEV_2; "gcs_combat_order_noengage-" and
// the reason as CGcsLineCombatNoEngaging.
class CGcsLineCombatOrderNoEngage : public CGcsLine
{
public:
    CGcsLineCombatOrderNoEngage(CSystemInfo* inSystem, unsigned int inSpeaker,
                                unsigned int inListener, int reason);
};

// "gcs_combat_announce_enemysighted".
class CGcsLineCombatEnemySighted : public CGcsLine
{
public:
    CGcsLineCombatEnemySighted(CSystemInfo* inSystem, unsigned int inSpeaker,
                               unsigned int inListener);
};

// VOICE_ROLE_COMBAT_LEV_2; the listener's faction + "_short",
// designation, number-, "gcs_combat_askforhelp".
class CGcsLineCombatAskForHelp : public CGcsLine
{
public:
    CGcsLineCombatAskForHelp(CSystemInfo* inSystem, unsigned int inSpeaker,
                             unsigned int inListener);
};

// VOICE_ROLE_COMBAT_LEV_2; "gcs_misc_ack",
// "gcs_combat_comingin" (_p / _s).
class CGcsLineCombatComingIn : public CGcsLine
{
public:
    CGcsLineCombatComingIn(CSystemInfo* inSystem, unsigned int inSpeaker,
                           unsigned int inListener);
};

// VOICE_ROLE_COMBAT_LEV_2; "this is" the speaker (faction,
// designation, number) "to" the listener (faction, designation, number-),
// "gcs_combat_offerhelp".
class CGcsLineCombatOfferHelp : public CGcsLine
{
public:
    CGcsLineCombatOfferHelp(CSystemInfo* inSystem, unsigned int inSpeaker,
                            unsigned int inListener);
};

// VOICE_ROLE_COMBAT_LEV_3;
// "gcs_misc_attentionallwingmen+", "gcs_combat_order_retreattowards+", the place of the
// guide's first target, the flee reason.
class CGcsLineCombatRetreatTowards : public CGcsLine
{
public:
    CGcsLineCombatRetreatTowards(CSystemInfo* inSystem, unsigned int inSpeaker,
                                 unsigned int inListener, int reason);
};

// VOICE_ROLE_COMBAT_LEV_2; "gcs_combat_announce_flee", the
// flee reason.
class CGcsLineCombatAnnounceFlee : public CGcsLine
{
public:
    CGcsLineCombatAnnounceFlee(CSystemInfo* inSystem, unsigned int inSpeaker,
                               unsigned int inListener, int reason);
};

// "gcs_combat_announce_ff".
class CGcsLineCombatFriendlyFire : public CGcsLine
{
public:
    CGcsLineCombatFriendlyFire(CSystemInfo* inSystem, unsigned int inSpeaker,
                               unsigned int inListener);
};

// "gcs_combat_announce_combatdrift".
class CGcsLineCombatDrift : public CGcsLine
{
public:
    CGcsLineCombatDrift(CSystemInfo* inSystem, unsigned int inSpeaker, unsigned int inListener);
};

// A station (VOICE_ROLE_COMBAT_DOCK):
// "gcs_combat_attentionallunits", "gcs_misc_thisis+", its place, "gcs_combat_announce_allclear".
class CGcsLineStationAllClear : public CGcsLine
{
public:
    CGcsLineStationAllClear(CSystemInfo* inSystem, unsigned int inSpeaker,
                            unsigned int inListener);
};

// A station (VOICE_ROLE_COMBAT_DOCK) under attack: without a place name nothing; else (rand) "gcs_combat_attentionallunits", "gcs_misc_thisis+", its
// place, "gcs_combat_announce_engage" -- or "gcs_combat_manturrets".
class CGcsLineStationEngage : public CGcsLine
{
public:
    CGcsLineStationEngage(CSystemInfo* inSystem, unsigned int inSpeaker, unsigned int inListener);
};

// The scan conversation's lines (CGcsScanConversation), VOICE_ROLE_SCAN. Except
// CGcsLineScanAnnounce they are the one-name template (CGcsLine::BuildSingleVoiceLine).

// "This is" the patrol (faction, designation,
// number) "to" the scanned ship (faction, designation, number, dash, number-),
// "gcs_scan_announce".
class CGcsLineScanAnnounce : public CGcsLine
{
public:
    CGcsLineScanAnnounce(CSystemInfo* inSystem, unsigned int inSpeaker, unsigned int inListener);
};

// "gcs_scan_nothingfound".
class CGcsLineScanNothingFound : public CGcsLine
{
public:
    CGcsLineScanNothingFound(CSystemInfo* inSystem, unsigned int inSpeaker,
                             unsigned int inListener);
};

// "gcs_scan_orderdrop".
class CGcsLineScanOrderDrop : public CGcsLine
{
public:
    CGcsLineScanOrderDrop(CSystemInfo* inSystem, unsigned int inSpeaker, unsigned int inListener);
};

// "gcs_scan_refuse".
class CGcsLineScanRefuse : public CGcsLine
{
public:
    CGcsLineScanRefuse(CSystemInfo* inSystem, unsigned int inSpeaker, unsigned int inListener);
};

// "gcs_scan_comply".
class CGcsLineScanComply : public CGcsLine
{
public:
    CGcsLineScanComply(CSystemInfo* inSystem, unsigned int inSpeaker, unsigned int inListener);
};

// "gcs_scan_angry".
class CGcsLineScanAngry : public CGcsLine
{
public:
    CGcsLineScanAngry(CSystemInfo* inSystem, unsigned int inSpeaker, unsigned int inListener);
};

// "gcs_scan_happy".
class CGcsLineScanHappy : public CGcsLine
{
public:
    CGcsLineScanHappy(CSystemInfo* inSystem, unsigned int inSpeaker, unsigned int inListener);
};

// "gcs_scan_lootdestroyed" (the third argument is the loot taker, not the scanned ship).
class CGcsLineScanLootDestroyed : public CGcsLine
{
public:
    CGcsLineScanLootDestroyed(CSystemInfo* inSystem, unsigned int inSpeaker,
                              unsigned int inListener);
};

// The fidget conversation's lines (CGcsFidgetConversation), VOICE_ROLE_FIDGET. Every ctor
// takes (system, speaker, listener); the conversation passes listener 0 unless noted.

// "gcs_fidget_traderumor" (one-name template).
class CGcsLineFidgetTradeRumor : public CGcsLine
{
public:
    CGcsLineFidgetTradeRumor(CSystemInfo* inSystem, unsigned int inSpeaker,
                             unsigned int inListener);
};

// A trader tells what it heard about good:
// "gcs_fidget_trade_ihear+", the good's prefix, "gcs_fidget_talkcargo-".
class CGcsLineFidgetTradeIHear : public CGcsLine
{
public:
    CGcsLineFidgetTradeIHear(CSystemInfo* inSystem, unsigned int inSpeaker,
                             unsigned int inListener, unsigned int good);
};

// "gcs_fidget_trade_simple" (one-name template).
class CGcsLineFidgetTradeSimple : public CGcsLine
{
public:
    CGcsLineFidgetTradeSimple(CSystemInfo* inSystem, unsigned int inSpeaker,
                              unsigned int inListener);
};

// The formation leader asks its wingmen for their status: "gcs_misc_attentionallwingmen+", "gcs_misc_thisis+", its faction prefix +
// "_short", designation, number, dash, number-, "gcs_fidget_whatstatus-".
class CGcsLineFidgetStatusQuery : public CGcsLine
{
public:
    CGcsLineFidgetStatusQuery(CSystemInfo* inSystem, unsigned int inSpeaker,
                              unsigned int inListener);
};

// A wingman answers its leader (the listener): "gcs_misc_thisis+", designation, number, dash, number-, and its damage by relative
// health (below 0.3 large, 0.75 medium, 1.0 small, else none).
class CGcsLineFidgetStatusReport : public CGcsLine
{
public:
    CGcsLineFidgetStatusReport(CSystemInfo* inSystem, unsigned int inSpeaker,
                               unsigned int inListener);
};

// "gcs_fidget_patrolrumor" (one-name template).
class CGcsLineFidgetPatrolRumor : public CGcsLine
{
public:
    CGcsLineFidgetPatrolRumor(CSystemInfo* inSystem, unsigned int inSpeaker,
                              unsigned int inListener);
};

// "gcs_fidget_patrolsimple" (one-name template).
class CGcsLineFidgetPatrolSimple : public CGcsLine
{
public:
    CGcsLineFidgetPatrolSimple(CSystemInfo* inSystem, unsigned int inSpeaker,
                               unsigned int inListener);
};

// Speaker a wingman, listener its leader: "gcs_misc_thisis+", its faction prefix + "_short",
// designation, number, dash, number-, "gcs_fidget_patrol_wpremainquery-".
class CGcsLineFidgetWaypointQuery : public CGcsLine
{
public:
    CGcsLineFidgetWaypointQuery(CSystemInfo* inSystem, unsigned int inSpeaker,
                                unsigned int inListener);
};

// Speaker the leader, listener the wingman: the patrol guide's points to go
// (GetPathPointsToGo): 0 -> "gcs_patrol_finished" (_p / _s); n ->
// "gcs_patrol_wehave(only)+", the number n, "gcs_patrol_morewp(s)togo-". A twin of
// CGcsLinePatrolStatus (VOICE_ROLE_FIDGET, the ship looked up before the voice test, a
// rand() test in the n branch, always "we").
class CGcsLineFidgetPatrolStatus : public CGcsLine
{
public:
    CGcsLineFidgetPatrolStatus(CSystemInfo* inSystem, unsigned int inSpeaker,
                               unsigned int inListener);
};

// GCS_EVENT_DOCK_HAIL: the station hails a SpacePop ship (CGcsDockHailEvent). The hail
// first; a hostile attitude (<= -0.6) gets the ship's angry answer, otherwise the ship
// submits its data, the station acknowledges, and the ship's guide type adds what it is
// doing (trade, patrol path, wander).
class CGcsDockHailConversation : public CGcsConversation
{
public:
    // Reads the event's System, Speaker and Listener only (any CGcsObjectEvent).
    explicit CGcsDockHailConversation(CGcsObjectEvent const* event);
    // Same test as CGcsDockConversation::IsValid.
    bool IsValid() override;

private:
    CSystemInfo* m_System;
    unsigned int m_Speaker;               // the station
    unsigned int m_Listener;              // the ship
};

// GCS_EVENT_DOCK_GRANTED: a ship at a dock target (the event's speaker; listener the ship).
// By the target's type: OBJ_AIRLOCK_GATE no line; OBJ_JUMP_GATE / OBJ_JUMP_HOLE and
// OBJ_TRADELANE_RING a line of the formation leader of a SpacePop formation; anything else
// the dock request (unless the ship waited in the queue) and the dock's answer by Response.
// A line that cannot play clears System.
class CGcsDockConversation : public CGcsConversation
{
public:
    explicit CGcsDockConversation(CGcsDockGrantedEvent const* event);
    // System, the listener's ship (FindShip) and the speaker (FindShipOrSolar).
    bool IsValid() override;

private:
    CSystemInfo* m_System;
    unsigned int m_Speaker;               // the dock target
    unsigned int m_Listener;              // the ship
    int m_DockIndex;
    unsigned int m_DockType;
    // DockHostResponse: DENIED_HOSTILE, NO_FITTING_TERMINAL, BUSY and PROCEED get an
    // answer, the others none.
    int m_Response;
    // The ship waited in the dock queue -- only the dock's "now cleared" line is spoken.
    bool m_WaitedInQueue;
};

// GCS_EVENT_LAUNCH: a ship leaves a terminal. The dock clears it (CGcsLineLaunchClearance);
// a ship that is no player's answers with CGcsLineAck. Either line failing to play clears
// System.
class CGcsLaunchConversation : public CGcsConversation
{
public:
    explicit CGcsLaunchConversation(CGcsLaunchEvent const* event);
    // System != null.
    bool IsValid() override;

private:
    CSystemInfo* m_System;
    unsigned int m_Speaker;               // the dock
    unsigned int m_Listener;              // the ship
    int m_DockIndex;
    unsigned int m_TerminalType;
};

// GCS_EVENT_PLAYER_HAIL: a player hails an NPC (CGcsHandlerSet, HAIL). The object's
// formation leader (the object itself outside a formation) answers when its attitude towards
// the player is at least -0.6 and it is a SpacePop ship: busy -> combat blow-off; the same
// player within 15 s -> blow-off; otherwise it names itself and its guide type adds what it
// is doing (trade, patrol path, wander).
class CGcsPlayerHailConversation : public CGcsConversation
{
public:
    explicit CGcsPlayerHailConversation(CGcsPlayerObjectEvent const* event);
    // System != null.
    bool IsValid() override;

private:
    CSystemInfo* m_System;
    CContentPlayerState* m_Player;
    CContentSpaceObj* m_Object;
};

// GCS_EVENT_SCAN_ANNOUNCE..GCS_EVENT_SCAN_LOOT_TAKEN: a patrol scans a ship. One line per
// type (GCS_EVENT_SCAN_JETTISONED: a scanned NPC complies first; GCS_EVENT_SCAN_RESPONSE the
// scanned NPC refuses); a line that cannot play is deleted and clears System.
// GCS_EVENT_SCAN_UNUSED_17 (and GCS_EVENT_SCAN_RESPONSE with a player listener) reaches the
// common tail with no line: retail calls through a null pointer there (the scan worker never
// sends them).
class CGcsScanConversation : public CGcsConversation
{
public:
    explicit CGcsScanConversation(CGcsScanEvent const* event);
    // System != null.
    bool IsValid() override;

private:
    CSystemInfo* m_System;
    unsigned int m_Speaker;               // the patrol
    unsigned int m_Listener;              // the scanned ship
};

// GCS_EVENT_DAMAGED..GCS_EVENT_LEADER_CHANGED: combat chatter, one case per event type (see
// the ctor). Only the event's system is kept; lines that cannot play are deleted and clear
// it.
class CGcsCombatConversation : public CGcsConversation
{
public:
    explicit CGcsCombatConversation(CGcsCombatEvent const* event);
    // System != null.
    bool IsValid() override;

private:
    CSystemInfo* m_System;

private:
    // The ctor's cases, one member per event type.
    // GCS_EVENT_DAMAGED: inflicting or taking damage; both types are read, B first.
    void AddDamagedLines(unsigned int objectA, unsigned int objectB, float health);
    // GCS_EVENT_KILLED: the killer brags, the victim screams, or its leader mourns it.
    void AddKilledLines(unsigned int objectA, unsigned int objectB);
    // GCS_EVENT_IN_SIGHTS: who is in whose sights.
    void AddInSightsLines(unsigned int objectA, unsigned int objectB);
    // GCS_EVENT_ENGAGE: a station or a ship engages objectB; a leader may order the
    // engagement.
    void AddEngageLines(unsigned int objectA, unsigned int objectB);
    // GCS_EVENT_COMBAT_OVER: all clear, rejoining the formation, or the leader's disengage
    // order.
    void AddCombatOverLines(CGcsCombatOverEvent const* event, unsigned int objectA);
    // GCS_EVENT_NO_ENGAGE: a ship does not engage; a leader may order it.
    void AddNoEngageLines(CGcsCombatNoEngageEvent const* event, unsigned int objectA);
    // GCS_EVENT_HELP: A offers B help, or B asks A and A comes in.
    void AddHelpLines(unsigned int objectA, unsigned int objectB);
    // GCS_EVENT_FLEE: a ship flees; a leader orders the retreat.
    void AddFleeLines(CGcsCombatFleeEvent const* event, unsigned int objectA);
    // The ctor's common tail: a line that can play is appended (true); otherwise it is
    // deleted and System = null (false).
    bool AddLineOrClear(CGcsLine* line);
    // The "the formation acknowledges" loop of the engage, combat over, no engage and flee
    // cases: the formation of ship is collected again (CollectFormationMembers) and every
    // member after the first that is no player's acknowledges ship with CGcsLineAck; the
    // first line that cannot play stops it (deleted, System = null).
    void AddFormationAcks(CContentShipBase* ship);
    // The engage / no engage cases, leader with an id divisible by 5: on the rand pick the
    // first member after the first that is no player's asks to engage, else (or with none)
    // ship announces the enemy. False when that line could not play.
    bool AddEnemySightedLine(CContentShipBase* ship);
};

// GCS_EVENT_FIDGET: an NPC near a player chatters (CGcsFidgetHandler). By the ship's guide
// type (trade, patrol path, wander) and the event's Kind (GcsFidgetKind) one line, or the
// leader's status query and the wingmen's answers. A line that cannot play is deleted and
// clears System.
class CGcsFidgetConversation : public CGcsConversation
{
public:
    explicit CGcsFidgetConversation(CGcsFidgetEvent const* event);
    // System != null.
    bool IsValid() override;

private:
    CSystemInfo* m_System;
    CContentSpaceObj* m_Ship;             // an NPC ship, not null-tested
    int m_Kind;

private:
    // The status query of GCS_FIDGET_FORMATION_STATUS with more than one member: the
    // leader's CGcsLineFidgetStatusQuery, then every member after the first answers
    // (CGcsLineFidgetStatusReport, listener the leader). The first line that cannot play is
    // deleted, System = null, and false is returned.
    bool AddStatusQuery(std::vector<CContentShipBase*> const& members);
};
