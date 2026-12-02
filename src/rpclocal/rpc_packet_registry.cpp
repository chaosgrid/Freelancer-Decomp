// The 162 packet classes of rpclocal (constructor, destructor, factory and vtable slots of each
// packet type) and the three registrators that add them to the packet factory's registry.
//
// Retail: rpclocal.dll, the CDAPacket classes.

#include "rpc_transport.h"
#include "rpc_containers.h"
#include "rpc_payloads.h"
#include "Common/CmnMisc.h"        // SUBOBJ_ID_NONE, the default of three word fields

#include <cstdlib>
#include <new>
#include <ostream>

#include "rpc_packet_classes.h"

// Transcribed from the rpclocal.dll disassembly and maintained as source; every number
// below is an instruction operand, quoted with its address.
//
// THE HIERARCHY (from the .rdata vtables):
//   * the refcounted root, vtable 06db3c54 = { LAB_06d8f4d0 }       -> CRPCRefObject
//   * CDAPacket, vtable 06db4fbc = { 06d9c5d0, 06da13d0, 06da1470,
//     no-op dump }                                                  -> CDAPacket
//   * an abstract create-object class, vtable 06db3fb4, slot 0 the purecall stub
//     LAB_06db1dd0; its dtor part is inlined into CREATESHIP's and CREATESOLAR's
//                                                                   -> CRPCCreateObjectPacket
//   * an equipment-list class, vtable 06db5e54, dtor FUN_06da21d0, under the five
//     classes whose own dtor is `vptr store ; JMP FUN_06da21d0`     -> CRPCEquipListPacket
//   * the 162 concrete classes, one vtable each                     -> C<Channel><Name>Packet
//
// FACTORIES. All 162 have the same body (e.g. FUN_06d9af70): clear *outPacket, operator new,
// return 5 on failure, construct, store, return 0 -- __cdecl, one argument, no null test
// on it. RPCPacketFactory<T> below is that body.
//
// CONSTRUCTORS store exactly what the retail ctor stores and nothing else: retail's
// operator new does not zero, so neither does the port. The CDAPacket stores (+0x04 = 1,
// +0x08, +0x10, +0x1c = 0, +0x0c = id) are CRPCRefObject's and CDAPacket's; the rest
// is listed per class in the order the listing makes them. A byte the listing copies out
// of an uninitialised stack slot -- the empty allocator object of an MSVCP60 container,
// or the top byte of a pushed register -- is stored as 0; nothing ever reads it.
//
// DESTRUCTORS are the retail bodies, offset for offset; the implicit call to
// ~CDAPacket at the end is retail's closing jump to FUN_06da1370. A class without one
// shares retail's scalar dtor 06d9af50, whose dtor is the thunk 06da11e0 -> 06da1370.
//
// ENCODE / DECODE / DUMP are the class's own vtable slots, forwarding to the codec bodies
// in rpc_wire_*.cpp / rpc_containers.cpp / rpc_packet_dump.cpp. Five classes keep
// CDAPacket's own 06da13d0 / 06da1470, and 150 keep the no-op dump.

// Retail FUN_06d9ace0, __cdecl, one argument. A null packet factory returns 4; otherwise
// every RegisterType result is ignored and the function returns 0.
int RPCRegisterCommonPackets(CPacketFactory* packetFactory) {
    if (packetFactory == nullptr) {
        return 4;
    }
    packetFactory->RegisterType(FLPACKET_COMMON_FIREWEAPON, "FLPACKET_COMMON_FIREWEAPON",   // 06d9aced
                             &RPCPacketFactory<CCommonFireWeaponPacket>);
    packetFactory->RegisterType(FLPACKET_COMMON_UPDATEOBJECT, "FLPACKET_COMMON_UPDATEOBJECT",   // 06d9ad03
                             &RPCPacketFactory<CCommonUpdateObjectPacket>);
    packetFactory->RegisterType(FLPACKET_COMMON_CHATMSG, "FLPACKET_COMMON_CHATMSG",   // 06d9ad19
                             &RPCPacketFactory<CCommonChatMsgPacket>);
    packetFactory->RegisterType(FLPACKET_COMMON_ACTIVATEEQUIP, "FLPACKET_COMMON_ACTIVATEEQUIP",   // 06d9ad2f
                             &RPCPacketFactory<CCommonActivateEquipPacket>);
    packetFactory->RegisterType(FLPACKET_COMMON_SETTARGET, "FLPACKET_COMMON_SETTARGET",   // 06d9ad45
                             &RPCPacketFactory<CCommonSetTargetPacket>);
    packetFactory->RegisterType(FLPACKET_COMMON_ACTIVATECRUISE, "FLPACKET_COMMON_ACTIVATECRUISE",   // 06d9ad5b
                             &RPCPacketFactory<CCommonActivateCruisePacket>);
    packetFactory->RegisterType(FLPACKET_COMMON_ACTIVATETHRUSTERS, "FLPACKET_COMMON_ACTIVATETHRUSTERS",   // 06d9ad71
                             &RPCPacketFactory<CCommonActivateThrustersPacket>);
    packetFactory->RegisterType(FLPACKET_COMMON_GOTRADELANE, "FLPACKET_COMMON_GOTRADELANE",   // 06d9ad87
                             &RPCPacketFactory<CCommonGoTradeLanePacket>);
    packetFactory->RegisterType(FLPACKET_COMMON_STOPTRADELANE, "FLPACKET_COMMON_STOPTRADELANE",   // 06d9ad9d
                             &RPCPacketFactory<CCommonStopTradeLanePacket>);
    packetFactory->RegisterType(FLPACKET_COMMON_SET_WEAPON_GROUP, "FLPACKET_COMMON_SET_WEAPON_GROUP",   // 06d9adb3
                             &RPCPacketFactory<CCommonSetWeaponGroupPacket>);
    packetFactory->RegisterType(FLPACKET_COMMON_PLAYER_TRADE, "FLPACKET_COMMON_PLAYER_TRADE",   // 06d9adc9
                             &RPCPacketFactory<CCommonPlayerTradePacket>);
    packetFactory->RegisterType(FLPACKET_COMMON_SET_VISITED_STATE, "FLPACKET_COMMON_SET_VISITED_STATE",   // 06d9addf
                             &RPCPacketFactory<CCommonSetVisitedStatePacket>);
    packetFactory->RegisterType(FLPACKET_COMMON_JETTISONCARGO, "FLPACKET_COMMON_JETTISONCARGO",   // 06d9adf5
                             &RPCPacketFactory<CCommonJettisonCargoPacket>);
    packetFactory->RegisterType(FLPACKET_COMMON_REQUEST_BEST_PATH, "FLPACKET_COMMON_REQUEST_BEST_PATH",   // 06d9ae0b
                             &RPCPacketFactory<CCommonRequestBestPathPacket>);
    packetFactory->RegisterType(FLPACKET_COMMON_REQUEST_PLAYER_STATS, "FLPACKET_COMMON_REQUEST_PLAYER_STATS",   // 06d9ae21
                             &RPCPacketFactory<CCommonRequestPlayerStatsPacket>);
    packetFactory->RegisterType(FLPACKET_COMMON_POP_UP_DIALOG, "FLPACKET_COMMON_POP_UP_DIALOG",   // 06d9ae37
                             &RPCPacketFactory<CCommonPopUpDialogPacket>);
    packetFactory->RegisterType(FLPACKET_COMMON_REQUEST_GROUP_POSITIONS, "FLPACKET_COMMON_REQUEST_GROUP_POSITIONS",   // 06d9ae4d
                             &RPCPacketFactory<CCommonRequestGroupPositionsPacket>);
    packetFactory->RegisterType(FLPACKET_COMMON_SET_MISSION_LOG, "FLPACKET_COMMON_SET_MISSION_LOG",   // 06d9ae63
                             &RPCPacketFactory<CCommonSetMissionLogPacket>);
    packetFactory->RegisterType(FLPACKET_COMMON_REQUEST_RANK_LEVEL, "FLPACKET_COMMON_REQUEST_RANK_LEVEL",   // 06d9ae79
                             &RPCPacketFactory<CCommonRequestRankLevelPacket>);
    packetFactory->RegisterType(FLPACKET_COMMON_SET_INTERFACE_STATE, "FLPACKET_COMMON_SET_INTERFACE_STATE",   // 06d9ae8f
                             &RPCPacketFactory<CCommonSetInterfaceStatePacket>);
    packetFactory->RegisterType(FLPACKET_COMMON_TRACTOROBJECTS, "FLPACKET_COMMON_TRACTOROBJECTS",   // 06d9aea5
                             &RPCPacketFactory<CCommonTractorObjectsPacket>);
    return 0;
}

// Retail FUN_06d9bc80, __cdecl, one argument. A null packet factory returns 4; otherwise
// every RegisterType result is ignored and the function returns 0.
int RPCRegisterServerPackets(CPacketFactory* packetFactory) {
    if (packetFactory == nullptr) {
        return 4;
    }
    packetFactory->RegisterType(FLPACKET_SERVER_CONNECTRESPONSE, "FLPACKET_SERVER_CONNECTRESPONSE",   // 06d9bc8d
                             &RPCPacketFactory<CServerConnectResponsePacket>);
    packetFactory->RegisterType(FLPACKET_SERVER_LOGINRESPONSE, "FLPACKET_SERVER_LOGINRESPONSE",   // 06d9bca3
                             &RPCPacketFactory<CServerLoginResponsePacket>);
    packetFactory->RegisterType(FLPACKET_SERVER_DAMAGEOBJECT, "FLPACKET_SERVER_DAMAGEOBJECT",   // 06d9bcb9
                             &RPCPacketFactory<CDAPDamageSpaceObj>);
    packetFactory->RegisterType(FLPACKET_SERVER_DESTROYOBJECT, "FLPACKET_SERVER_DESTROYOBJECT",   // 06d9bccf
                             &RPCPacketFactory<CServerDestroyObjectPacket>);
    packetFactory->RegisterType(FLPACKET_SERVER_CREATESHIP, "FLPACKET_SERVER_CREATESHIP",   // 06d9bce5
                             &RPCPacketFactory<CServerCreateShipPacket>);
    packetFactory->RegisterType(FLPACKET_SERVER_REQUEST_RETURNED, "FLPACKET_SERVER_REQUEST_RETURNED",   // 06d9bcfb
                             &RPCPacketFactory<CServerRequestReturnedPacket>);
    packetFactory->RegisterType(FLPACKET_SERVER_CHARACTERINFO, "FLPACKET_SERVER_CHARACTERINFO",   // 06d9bd11
                             &RPCPacketFactory<CDAPCharacterInfo>);
    packetFactory->RegisterType(FLPACKET_SERVER_LAUNCH, "FLPACKET_SERVER_LAUNCH",   // 06d9bd27
                             &RPCPacketFactory<CServerLaunchPacket>);
    packetFactory->RegisterType(FLPACKET_SERVER_CHARSELECTVERIFIED, "FLPACKET_SERVER_CHARSELECTVERIFIED",   // 06d9bd3d
                             &RPCPacketFactory<CServerCharSelectVerifiedPacket>);
    packetFactory->RegisterType(FLPACKET_SERVER_ACTIVATEOBJECT, "FLPACKET_SERVER_ACTIVATEOBJECT",   // 06d9bd53
                             &RPCPacketFactory<CServerActivateObjectPacket>);
    packetFactory->RegisterType(FLPACKET_SERVER_LAND, "FLPACKET_SERVER_LAND",   // 06d9bd69
                             &RPCPacketFactory<CServerLandPacket>);
    packetFactory->RegisterType(FLPACKET_SERVER_GFCOMPLETENEWSBROADCASTLIST, "FLPACKET_SERVER_GFCOMPLETENEWSBROADCASTLIST",   // 06d9bd7f
                             &RPCPacketFactory<CServerGFCompleteNewsBroadcastListPacket>);
    packetFactory->RegisterType(FLPACKET_SERVER_GFCOMPLETEMISSIONCOMPUTERLIST, "FLPACKET_SERVER_GFCOMPLETEMISSIONCOMPUTERLIST",   // 06d9bd95
                             &RPCPacketFactory<CServerGFCompleteMissionComputerListPacket>);
    packetFactory->RegisterType(FLPACKET_SERVER_GFCOMPLETECHARLIST, "FLPACKET_SERVER_GFCOMPLETECHARLIST",   // 06d9bdab
                             &RPCPacketFactory<CServerGFCompleteCharListPacket>);
    packetFactory->RegisterType(FLPACKET_SERVER_GFCOMPLETESCRIPTBEHAVIORLIST, "FLPACKET_SERVER_GFCOMPLETESCRIPTBEHAVIORLIST",   // 06d9bdc1
                             &RPCPacketFactory<CServerGFCompleteScriptBehaviorListPacket>);
    packetFactory->RegisterType(FLPACKET_SERVER_GFCOMPLETEAMBIENTSCRIPTLIST, "FLPACKET_SERVER_GFCOMPLETEAMBIENTSCRIPTLIST",   // 06d9bdd7
                             &RPCPacketFactory<CServerGFCompleteAmbientScriptListPacket>);
    packetFactory->RegisterType(FLPACKET_SERVER_SYSTEM_SWITCH_OUT, "FLPACKET_SERVER_SYSTEM_SWITCH_OUT",   // 06d9bded
                             &RPCPacketFactory<CServerSystemSwitchOutPacket>);
    packetFactory->RegisterType(FLPACKET_SERVER_SYSTEM_SWITCH_IN, "FLPACKET_SERVER_SYSTEM_SWITCH_IN",   // 06d9be03
                             &RPCPacketFactory<CServerSystemSwitchInPacket>);
    packetFactory->RegisterType(FLPACKET_SERVER_SETSHIPARCH, "FLPACKET_SERVER_SETSHIPARCH",   // 06d9be19
                             &RPCPacketFactory<CServerSetShipArchPacket>);
    packetFactory->RegisterType(FLPACKET_SERVER_SETEQUIPMENT, "FLPACKET_SERVER_SETEQUIPMENT",   // 06d9be2f
                             &RPCPacketFactory<CServerSetEquipmentPacket>);
    packetFactory->RegisterType(FLPACKET_SERVER_SETCARGO, "FLPACKET_SERVER_SETCARGO",   // 06d9be45
                             &RPCPacketFactory<CServerSetCargoPacket>);
    packetFactory->RegisterType(FLPACKET_SERVER_REQUESTCREATESHIPRESP, "FLPACKET_SERVER_REQUESTCREATESHIPRESP",   // 06d9be5b
                             &RPCPacketFactory<CServerRequestCreateShipRespPacket>);
    packetFactory->RegisterType(FLPACKET_SERVER_SETSTARTROOM, "FLPACKET_SERVER_SETSTARTROOM",   // 06d9be71
                             &RPCPacketFactory<CServerSetStartRoomPacket>);
    packetFactory->RegisterType(FLPACKET_SERVER_GFDESTROYCHARACTER, "FLPACKET_SERVER_GFDESTROYCHARACTER",   // 06d9be87
                             &RPCPacketFactory<CServerGFDestroyCharacterPacket>);
    packetFactory->RegisterType(FLPACKET_SERVER_GFDESTROYNEWSBROADCAST, "FLPACKET_SERVER_GFDESTROYNEWSBROADCAST",   // 06d9be9d
                             &RPCPacketFactory<CServerGFDestroyNewsBroadcastPacket>);
    packetFactory->RegisterType(FLPACKET_SERVER_GFDESTROYMISSIONCOMPUTER, "FLPACKET_SERVER_GFDESTROYMISSIONCOMPUTER",   // 06d9beb3
                             &RPCPacketFactory<CServerGFDestroyMissionComputerPacket>);
    packetFactory->RegisterType(FLPACKET_SERVER_GFDESTROYSCRIPTBEHAVIOR, "FLPACKET_SERVER_GFDESTROYSCRIPTBEHAVIOR",   // 06d9bec9
                             &RPCPacketFactory<CServerGFDestroyScriptBehaviorPacket>);
    packetFactory->RegisterType(FLPACKET_SERVER_GFDESTROYAMBIENTSCRIPT, "FLPACKET_SERVER_GFDESTROYAMBIENTSCRIPT",   // 06d9bedf
                             &RPCPacketFactory<CServerGFDestroyAmbientScriptPacket>);
    packetFactory->RegisterType(FLPACKET_SERVER_GFSCRIPTBEHAVIOR, "FLPACKET_SERVER_GFSCRIPTBEHAVIOR",   // 06d9bef5
                             &RPCPacketFactory<CServerGFScriptBehaviorPacket>);
    packetFactory->RegisterType(FLPACKET_SERVER_GFUPDATEAMBIENTSCRIPT, "FLPACKET_SERVER_GFUPDATEAMBIENTSCRIPT",   // 06d9bf0b
                             &RPCPacketFactory<CServerGFUpdateAmbientScriptPacket>);
    packetFactory->RegisterType(FLPACKET_SERVER_MISSIONSAVEA, "FLPACKET_SERVER_MISSIONSAVEA",   // 06d9bf21
                             &RPCPacketFactory<CServerMissionSaveAPacket>);
    packetFactory->RegisterType(FLPACKET_SERVER_GFUPDATEMISSIONCOMPUTER, "FLPACKET_SERVER_GFUPDATEMISSIONCOMPUTER",   // 06d9bf37
                             &RPCPacketFactory<CServerGFUpdateMissionComputerPacket>);
    packetFactory->RegisterType(FLPACKET_SERVER_GFUPDATENEWSBROADCAST, "FLPACKET_SERVER_GFUPDATENEWSBROADCAST",   // 06d9bf4d
                             &RPCPacketFactory<CServerGFUpdateNewsBroadcastPacket>);
    packetFactory->RegisterType(FLPACKET_SERVER_GFMISSIONVENDORACCEPTANCE, "FLPACKET_SERVER_GFMISSIONVENDORACCEPTANCE",   // 06d9bf63
                             &RPCPacketFactory<CServerGFMissionVendorAcceptancePacket>);
    packetFactory->RegisterType(FLPACKET_SERVER_GFMISSIONVENDORWHYEMPTY, "FLPACKET_SERVER_GFMISSIONVENDORWHYEMPTY",   // 06d9bf79
                             &RPCPacketFactory<CServerGFMissionVendorWhyEmptyPacket>);
    packetFactory->RegisterType(FLPACKET_SERVER_GFUPDATECHAR, "FLPACKET_SERVER_GFUPDATECHAR",   // 06d9bf8f
                             &RPCPacketFactory<CServerGFUpdateCharPacket>);
    packetFactory->RegisterType(FLPACKET_SERVER_CREATELOOT, "FLPACKET_SERVER_CREATELOOT",   // 06d9bfa5
                             &RPCPacketFactory<CServerCreateLootPacket>);
    packetFactory->RegisterType(FLPACKET_SERVER_SETREPUTATION, "FLPACKET_SERVER_SETREPUTATION",   // 06d9bfbb
                             &RPCPacketFactory<CServerSetReputationPacket>);
    packetFactory->RegisterType(FLPACKET_SERVER_ADJUSTATTITUDE, "FLPACKET_SERVER_ADJUSTATTITUDE",   // 06d9bfd1
                             &RPCPacketFactory<CServerAdjustAttitudePacket>);
    packetFactory->RegisterType(FLPACKET_SERVER_SETGROUPFEELINGS, "FLPACKET_SERVER_SETGROUPFEELINGS",   // 06d9bfe7
                             &RPCPacketFactory<CServerSetGroupFeelingsPacket>);
    packetFactory->RegisterType(FLPACKET_SERVER_CREATEMINE, "FLPACKET_SERVER_CREATEMINE",   // 06d9bffd
                             &RPCPacketFactory<CServerCreateMinePacket>);
    packetFactory->RegisterType(FLPACKET_SERVER_CREATECOUNTER, "FLPACKET_SERVER_CREATECOUNTER",   // 06d9c013
                             &RPCPacketFactory<CServerCreateCounterPacket>);
    packetFactory->RegisterType(FLPACKET_SERVER_EXPLODEASTEROIDMINE, "FLPACKET_SERVER_EXPLODEASTEROIDMINE",   // 06d9c029
                             &RPCPacketFactory<CServerExplodeAsteroidMinePacket>);
    packetFactory->RegisterType(FLPACKET_SERVER_LOADHINT, "FLPACKET_SERVER_LOADHINT",   // 06d9c03f
                             &RPCPacketFactory<CServerLoadHintPacket>);
    packetFactory->RegisterType(FLPACKET_SERVER_SETDIRECTIVE, "FLPACKET_SERVER_SETDIRECTIVE",   // 06d9c055
                             &RPCPacketFactory<CServerSetDirectivePacket>);
    packetFactory->RegisterType(FLPACKET_SERVER_CREATEGUIDED, "FLPACKET_SERVER_CREATEGUIDED",   // 06d9c06b
                             &RPCPacketFactory<CServerCreateGuidedPacket>);
    packetFactory->RegisterType(FLPACKET_SERVER_ITEMTRACTORED, "FLPACKET_SERVER_ITEMTRACTORED",   // 06d9c081
                             &RPCPacketFactory<CServerItemTractoredPacket>);
    packetFactory->RegisterType(FLPACKET_SERVER_SETREMOVEITEM, "FLPACKET_SERVER_SETREMOVEITEM",   // 06d9c097
                             &RPCPacketFactory<CServerSetRemoveItemPacket>);
    packetFactory->RegisterType(FLPACKET_SERVER_SETADDITEM, "FLPACKET_SERVER_SETADDITEM",   // 06d9c0ad
                             &RPCPacketFactory<CServerSetAddItemPacket>);
    packetFactory->RegisterType(FLPACKET_SERVER_SETCASH, "FLPACKET_SERVER_SETCASH",   // 06d9c0c3
                             &RPCPacketFactory<CServerSetCashPacket>);
    packetFactory->RegisterType(FLPACKET_SERVER_REQUESTSPACESCRIPT, "FLPACKET_SERVER_REQUESTSPACESCRIPT",   // 06d9c0d9
                             &RPCPacketFactory<CServerRequestSpaceScriptPacket>);
    packetFactory->RegisterType(FLPACKET_SERVER_SETMISSIONOBJECTIVESTATE, "FLPACKET_SERVER_SETMISSIONOBJECTIVESTATE",   // 06d9c0ef
                             &RPCPacketFactory<CServerSetMissionObjectiveStatePacket>);
    packetFactory->RegisterType(FLPACKET_SERVER_CFGINTERFACENOTIFICATION, "FLPACKET_SERVER_CFGINTERFACENOTIFICATION",   // 06d9c105
                             &RPCPacketFactory<CServerCfgInterfaceNotificationPacket>);
    packetFactory->RegisterType(FLPACKET_SERVER_MARKOBJ, "FLPACKET_SERVER_MARKOBJ",   // 06d9c11b
                             &RPCPacketFactory<CServerMarkObjPacket>);
    packetFactory->RegisterType(FLPACKET_SERVER_SETMISSIONOBJECTIVES, "FLPACKET_SERVER_SETMISSIONOBJECTIVES",   // 06d9c131
                             &RPCPacketFactory<CServerSetMissionObjectivesPacket>);
    packetFactory->RegisterType(FLPACKET_SERVER_REPLACEMISSIONOBJECTIVE, "FLPACKET_SERVER_REPLACEMISSIONOBJECTIVE",   // 06d9c147
                             &RPCPacketFactory<CServerReplaceMissionObjectivePacket>);
    packetFactory->RegisterType(FLPACKET_SERVER_SET_STORY_CUE, "FLPACKET_SERVER_SET_STORY_CUE",   // 06d9c15d
                             &RPCPacketFactory<CServerSetStoryCuePacket>);
    packetFactory->RegisterType(FLPACKET_SERVER_SET_CAMERA, "FLPACKET_SERVER_SET_CAMERA",   // 06d9c173
                             &RPCPacketFactory<CServerSetCameraPacket>);
    packetFactory->RegisterType(FLPACKET_SERVER_REVERT_CAMERA, "FLPACKET_SERVER_REVERT_CAMERA",   // 06d9c189
                             &RPCPacketFactory<CServerRevertCameraPacket>);
    packetFactory->RegisterType(FLPACKET_SERVER_SET_MISSION_MESSAGE, "FLPACKET_SERVER_SET_MISSION_MESSAGE",   // 06d9c19f
                             &RPCPacketFactory<CServerSetMissionMessagePacket>);
    packetFactory->RegisterType(FLPACKET_SERVER_REPAIROBJECT, "FLPACKET_SERVER_REPAIROBJECT",   // 06d9c1b5
                             &RPCPacketFactory<CServerRepairObjectPacket>);
    packetFactory->RegisterType(FLPACKET_SERVER_SETNUMKILLS, "FLPACKET_SERVER_SETNUMKILLS",   // 06d9c1cb
                             &RPCPacketFactory<CServerSetNumKillsPacket>);
    packetFactory->RegisterType(FLPACKET_SERVER_SETMISSIONSUCCESSES, "FLPACKET_SERVER_SETMISSIONSUCCESSES",   // 06d9c1e1
                             &RPCPacketFactory<CServerSetMissionSuccessesPacket>);
    packetFactory->RegisterType(FLPACKET_SERVER_SETMISSIONFAILURES, "FLPACKET_SERVER_SETMISSIONFAILURES",   // 06d9c1f7
                             &RPCPacketFactory<CServerSetMissionFailuresPacket>);
    packetFactory->RegisterType(FLPACKET_SERVER_BURNFUSE, "FLPACKET_SERVER_BURNFUSE",   // 06d9c20d
                             &RPCPacketFactory<CServerBurnFusePacket>);
    packetFactory->RegisterType(FLPACKET_SERVER_CREATESOLAR, "FLPACKET_SERVER_CREATESOLAR",   // 06d9c223
                             &RPCPacketFactory<CServerCreateSolarPacket>);
    packetFactory->RegisterType(FLPACKET_SERVER_SETCOLLISIONGROUPS, "FLPACKET_SERVER_SETCOLLISIONGROUPS",   // 06d9c239
                             &RPCPacketFactory<CServerSetCollisionGroupsPacket>);
    packetFactory->RegisterType(FLPACKET_SERVER_SETHULLSTATUS, "FLPACKET_SERVER_SETHULLSTATUS",   // 06d9c24f
                             &RPCPacketFactory<CServerSetHullStatusPacket>);
    packetFactory->RegisterType(FLPACKET_SERVER_SETGUIDEDTARGET, "FLPACKET_SERVER_SETGUIDEDTARGET",   // 06d9c265
                             &RPCPacketFactory<CServerSetGuidedTargetPacket>);
    packetFactory->RegisterType(FLPACKET_SERVER_SENDCOMM, "FLPACKET_SERVER_SENDCOMM",   // 06d9c27b
                             &RPCPacketFactory<CServerSendCommPacket>);
    packetFactory->RegisterType(FLPACKET_SERVER_USE_ITEM, "FLPACKET_SERVER_USE_ITEM",   // 06d9c291
                             &RPCPacketFactory<CServerUseItemPacket>);
    packetFactory->RegisterType(FLPACKET_SERVER_SCANNOTIFY, "FLPACKET_SERVER_SCANNOTIFY",   // 06d9c2a7
                             &RPCPacketFactory<CServerScanNotifyPacket>);
    packetFactory->RegisterType(FLPACKET_SERVER_PLAYERLIST, "FLPACKET_SERVER_PLAYERLIST",   // 06d9c2bd
                             &RPCPacketFactory<CServerPlayerListPacket>);
    packetFactory->RegisterType(FLPACKET_SERVER_REMOTEOBJECTCARGOUPDATE, "FLPACKET_SERVER_REMOTEOBJECTCARGOUPDATE",   // 06d9c2d3
                             &RPCPacketFactory<CServerRemoteObjectCargoUpdatePacket>);
    packetFactory->RegisterType(FLPACKET_SERVER_MISCOBJUPDATE, "FLPACKET_SERVER_MISCOBJUPDATE",   // 06d9c2e9
                             &RPCPacketFactory<CServerMiscObjUpdatePacket>);
    packetFactory->RegisterType(FLPACKET_SERVER_FORMATION_UPDATE, "FLPACKET_SERVER_FORMATION_UPDATE",   // 06d9c2ff
                             &RPCPacketFactory<CServerFormationUpdatePacket>);
    packetFactory->RegisterType(FLPACKET_SERVER_OBJECTCARGOUPDATE, "FLPACKET_SERVER_OBJECTCARGOUPDATE",   // 06d9c315
                             &RPCPacketFactory<CServerObjectCargoUpdatePacket>);
    packetFactory->RegisterType(FLPACKET_SERVER_SENDNNMESSAGE, "FLPACKET_SERVER_SENDNNMESSAGE",   // 06d9c32b
                             &RPCPacketFactory<CServerSendNNMessagePacket>);
    packetFactory->RegisterType(FLPACKET_SERVER_SET_MUSIC, "FLPACKET_SERVER_SET_MUSIC",   // 06d9c341
                             &RPCPacketFactory<CServerSetMusicPacket>);
    packetFactory->RegisterType(FLPACKET_SERVER_CANCEL_MUSIC, "FLPACKET_SERVER_CANCEL_MUSIC",   // 06d9c357
                             &RPCPacketFactory<CServerCancelMusicPacket>);
    packetFactory->RegisterType(FLPACKET_SERVER_PLAY_SOUND_EFFECT, "FLPACKET_SERVER_PLAY_SOUND_EFFECT",   // 06d9c36d
                             &RPCPacketFactory<CServerPlaySoundEffectPacket>);
    return 0;
}

// Retail FUN_06d9f100, __cdecl, one argument. A null packet factory returns 4; otherwise
// every RegisterType result is ignored and the function returns 0.
int RPCRegisterClientPackets(CPacketFactory* packetFactory) {
    if (packetFactory == nullptr) {
        return 4;
    }
    packetFactory->RegisterType(FLPACKET_CLIENT_REQCHANGECASH, "FLPACKET_CLIENT_REQCHANGECASH",   // 06d9f10d
                             &RPCPacketFactory<CClientRequestChangeCashPacket>);
    packetFactory->RegisterType(FLPACKET_CLIENT_REQSETCASH, "FLPACKET_CLIENT_REQSETCASH",   // 06d9f123
                             &RPCPacketFactory<CClientRequestSetCashPacket>);
    packetFactory->RegisterType(FLPACKET_CLIENT_REQREMOVEITEM, "FLPACKET_CLIENT_REQREMOVEITEM",   // 06d9f139
                             &RPCPacketFactory<CClientRequestRemoveItemPacket>);
    packetFactory->RegisterType(FLPACKET_CLIENT_REQMODIFYITEM, "FLPACKET_CLIENT_REQMODIFYITEM",   // 06d9f14f
                             &RPCPacketFactory<CClientRequestModifyItemPacket>);
    packetFactory->RegisterType(FLPACKET_CLIENT_REQCARGO, "FLPACKET_CLIENT_REQCARGO",   // 06d9f165
                             &RPCPacketFactory<CClientRequestCargoPacket>);
    packetFactory->RegisterType(FLPACKET_CLIENT_REQADDITEM, "FLPACKET_CLIENT_REQADDITEM",   // 06d9f17b
                             &RPCPacketFactory<CClientRequestAddItemPacket>);
    packetFactory->RegisterType(FLPACKET_CLIENT_REQSHIPARCH, "FLPACKET_CLIENT_REQSHIPARCH",   // 06d9f191
                             &RPCPacketFactory<CClientRequestShipArchPacket>);
    packetFactory->RegisterType(FLPACKET_CLIENT_REQEQUIPMENT, "FLPACKET_CLIENT_REQEQUIPMENT",   // 06d9f1a7
                             &RPCPacketFactory<CClientRequestEquipmentPacket>);
    packetFactory->RegisterType(FLPACKET_CLIENT_MUNCOLLISION, "FLPACKET_CLIENT_MUNCOLLISION",   // 06d9f1bd
                             &RPCPacketFactory<CClientMunitionCollisionPacket>);
    packetFactory->RegisterType(FLPACKET_CLIENT_BADLANDSOBJCOLLISION, "FLPACKET_CLIENT_BADLANDSOBJCOLLISION",   // 06d9f1d3
                             &RPCPacketFactory<CClientBadlandsObjectCollisionPacket>);
    packetFactory->RegisterType(FLPACKET_CLIENT_OBJCOLLISION, "FLPACKET_CLIENT_OBJCOLLISION",   // 06d9f1e9
                             &RPCPacketFactory<CClientObjectCollisionPacket>);
    packetFactory->RegisterType(FLPACKET_CLIENT_REQUEST_EVENT, "FLPACKET_CLIENT_REQUEST_EVENT",   // 06d9f1ff
                             &RPCPacketFactory<CClientRequestEventPacket>);
    packetFactory->RegisterType(FLPACKET_CLIENT_REQUEST_CANCEL, "FLPACKET_CLIENT_REQUEST_CANCEL",   // 06d9f215
                             &RPCPacketFactory<CClientRequestCancelPacket>);
    packetFactory->RegisterType(FLPACKET_CLIENT_CARGOSCAN, "FLPACKET_CLIENT_CARGOSCAN",   // 06d9f22b
                             &RPCPacketFactory<CClientCargoScanPacket>);
    packetFactory->RegisterType(FLPACKET_CLIENT_REQUESTLAUNCH, "FLPACKET_CLIENT_REQUESTLAUNCH",   // 06d9f241
                             &RPCPacketFactory<CClientRequestLaunchPacket>);
    packetFactory->RegisterType(FLPACKET_CLIENT_REQUESTCHARINFO, "FLPACKET_CLIENT_REQUESTCHARINFO",   // 06d9f257
                             &RPCPacketFactory<CClientRequestCharInfoPacket>);
    packetFactory->RegisterType(FLPACKET_CLIENT_SKIP_AUTOSAVE, "FLPACKET_CLIENT_SKIP_AUTOSAVE",   // 06d9f26d
                             &RPCPacketFactory<CClientSkipAutosavePacket>);
    packetFactory->RegisterType(FLPACKET_CLIENT_SELECTCHARACTER, "FLPACKET_CLIENT_SELECTCHARACTER",   // 06d9f283
                             &RPCPacketFactory<CClientSelectCharacterPacket>);
    packetFactory->RegisterType(FLPACKET_CLIENT_COMMCOMPLETE, "FLPACKET_CLIENT_COMMCOMPLETE",   // 06d9f299
                             &RPCPacketFactory<CClientCommCompletePacket>);
    packetFactory->RegisterType(FLPACKET_CLIENT_REQUESTNEWCHARINFO, "FLPACKET_CLIENT_REQUESTNEWCHARINFO",   // 06d9f2af
                             &RPCPacketFactory<CClientRequestNewCharInfoPacket>);
    packetFactory->RegisterType(FLPACKET_CLIENT_CREATENEWCHAR, "FLPACKET_CLIENT_CREATENEWCHAR",   // 06d9f2c5
                             &RPCPacketFactory<CClientCreateNewCharacterPacket>);
    packetFactory->RegisterType(FLPACKET_CLIENT_DESTROYCHAR, "FLPACKET_CLIENT_DESTROYCHAR",   // 06d9f2db
                             &RPCPacketFactory<CClientDestroyCharacterPacket>);
    packetFactory->RegisterType(FLPACKET_CLIENT_LOGIN, "FLPACKET_CLIENT_LOGIN",   // 06d9f2f1
                             &RPCPacketFactory<CClientLoginPacket>);
    packetFactory->RegisterType(FLPACKET_CLIENT_ENTERBASE, "FLPACKET_CLIENT_ENTERBASE",   // 06d9f307
                             &RPCPacketFactory<CClientEnterBasePacket>);
    packetFactory->RegisterType(FLPACKET_CLIENT_REQUESTBASEINFO, "FLPACKET_CLIENT_REQUESTBASEINFO",   // 06d9f31d
                             &RPCPacketFactory<CClientRequestBaseInfoPacket>);
    packetFactory->RegisterType(FLPACKET_CLIENT_REQUESTLOCATIONINFO, "FLPACKET_CLIENT_REQUESTLOCATIONINFO",   // 06d9f333
                             &RPCPacketFactory<CClientRequestLocationInfoPacket>);
    packetFactory->RegisterType(FLPACKET_CLIENT_GFREQUESTSHIPINFO, "FLPACKET_CLIENT_GFREQUESTSHIPINFO",   // 06d9f349
                             &RPCPacketFactory<CClientGFRequestShipInfoPacket>);
    packetFactory->RegisterType(FLPACKET_CLIENT_SYSTEM_SWITCH_OUT_COMPLETE, "FLPACKET_CLIENT_SYSTEM_SWITCH_OUT_COMPLETE",   // 06d9f35f
                             &RPCPacketFactory<CClientSystemSwitchOutCompletePacket>);
    packetFactory->RegisterType(FLPACKET_CLIENT_EXITBASE, "FLPACKET_CLIENT_EXITBASE",   // 06d9f375
                             &RPCPacketFactory<CClientExitBasePacket>);
    packetFactory->RegisterType(FLPACKET_CLIENT_ENTERLOCATION, "FLPACKET_CLIENT_ENTERLOCATION",   // 06d9f38b
                             &RPCPacketFactory<CClientEnterLocationPacket>);
    packetFactory->RegisterType(FLPACKET_CLIENT_EXITLOCATION, "FLPACKET_CLIENT_EXITLOCATION",   // 06d9f3a1
                             &RPCPacketFactory<CClientExitLocationPacket>);
    packetFactory->RegisterType(FLPACKET_CLIENT_REQUESTCREATESHIP, "FLPACKET_CLIENT_REQUESTCREATESHIP",   // 06d9f3b7
                             &RPCPacketFactory<CClientRequestCreateShipPacket>);
    packetFactory->RegisterType(FLPACKET_CLIENT_INTERFACEITEMUSED, "FLPACKET_CLIENT_INTERFACEITEMUSED",   // 06d9f3cd
                             &RPCPacketFactory<CClientInterfaceItemUsedPacket>);
    packetFactory->RegisterType(FLPACKET_CLIENT_RTCDONE, "FLPACKET_CLIENT_RTCDONE",   // 06d9f3e3
                             &RPCPacketFactory<CClientRTCDonePacket>);
    packetFactory->RegisterType(FLPACKET_CLIENT_ABORT_MISSION, "FLPACKET_CLIENT_ABORT_MISSION",   // 06d9f3f9
                             &RPCPacketFactory<CClientAbortMissionPacket>);
    packetFactory->RegisterType(FLPACKET_CLIENT_LAUNCHCOMPLETE, "FLPACKET_CLIENT_LAUNCHCOMPLETE",   // 06d9f40f
                             &RPCPacketFactory<CClientLaunchCompletePacket>);
    packetFactory->RegisterType(FLPACKET_CLIENT_JUMPINCOMPLETE, "FLPACKET_CLIENT_JUMPINCOMPLETE",   // 06d9f425
                             &RPCPacketFactory<CClientJumpInCompletePacket>);
    packetFactory->RegisterType(FLPACKET_CLIENT_HAIL, "FLPACKET_CLIENT_HAIL",   // 06d9f43b
                             &RPCPacketFactory<CClientHailPacket>);
    packetFactory->RegisterType(FLPACKET_CLIENT_GFGOODBUY, "FLPACKET_CLIENT_GFGOODBUY",   // 06d9f451
                             &RPCPacketFactory<CClientGFGoodBuyPacket>);
    packetFactory->RegisterType(FLPACKET_CLIENT_GFGOODSELL, "FLPACKET_CLIENT_GFGOODSELL",   // 06d9f467
                             &RPCPacketFactory<CClientGFGoodSellPacket>);
    packetFactory->RegisterType(FLPACKET_CLIENT_GFGOODVAPORIZED, "FLPACKET_CLIENT_GFGOODVAPORIZED",   // 06d9f47d
                             &RPCPacketFactory<CClientGFGoodVaporizedPacket>);
    packetFactory->RegisterType(FLPACKET_CLIENT_GFSELECTOBJECT, "FLPACKET_CLIENT_GFSELECTOBJECT",   // 06d9f493
                             &RPCPacketFactory<CClientGFSelectObjectPacket>);
    packetFactory->RegisterType(FLPACKET_CLIENT_SAVEGAME, "FLPACKET_CLIENT_SAVEGAME",   // 06d9f4a9
                             &RPCPacketFactory<CClientSaveGamePacket>);
    packetFactory->RegisterType(FLPACKET_CLIENT_MINEASTEROID, "FLPACKET_CLIENT_MINEASTEROID",   // 06d9f4bf
                             &RPCPacketFactory<CClientMineAsteroidPacket>);
    packetFactory->RegisterType(FLPACKET_CLIENT_MISSIONRESPONSE, "FLPACKET_CLIENT_MISSIONRESPONSE",   // 06d9f4d5
                             &RPCPacketFactory<CClientMissionResponsePacket>);
    packetFactory->RegisterType(FLPACKET_CLIENT_TRADERESPONSE, "FLPACKET_CLIENT_TRADERESPONSE",   // 06d9f4eb
                             &RPCPacketFactory<CClientTradeResponsePacket>);
    packetFactory->RegisterType(FLPACKET_CLIENT_DBGCREATESHIP, "FLPACKET_CLIENT_DBGCREATESHIP",   // 06d9f501
                             &RPCPacketFactory<CClientDebugCreateShipPacket>);
    packetFactory->RegisterType(FLPACKET_CLIENT_DBGLOADSYSTEM, "FLPACKET_CLIENT_DBGLOADSYSTEM",   // 06d9f517
                             &RPCPacketFactory<CClientDebugLoadSystemPacket>);
    packetFactory->RegisterType(FLPACKET_CLIENT_DBGFREESYSTEM, "FLPACKET_CLIENT_DBGFREESYSTEM",   // 06d9f52d
                             &RPCPacketFactory<CClientDebugFreeSystemPacket>);
    packetFactory->RegisterType(FLPACKET_CLIENT_DOCK, "FLPACKET_CLIENT_DOCK",   // 06d9f543
                             &RPCPacketFactory<CClientDockPacket>);
    packetFactory->RegisterType(FLPACKET_CLIENT_DBGCONSOLE, "FLPACKET_CLIENT_DBGCONSOLE",   // 06d9f559
                             &RPCPacketFactory<CClientDebugConsolePacket>);
    packetFactory->RegisterType(FLPACKET_CLIENT_DBGDESTROYOBJECT, "FLPACKET_CLIENT_DBGDESTROYOBJECT",   // 06d9f56f
                             &RPCPacketFactory<CClientDebugDestroyObjectPacket>);
    packetFactory->RegisterType(FLPACKET_CLIENT_DBGRELOCATE_SHIP, "FLPACKET_CLIENT_DBGRELOCATE_SHIP",   // 06d9f585
                             &RPCPacketFactory<CClientDebugRelocateShipPacket>);
    packetFactory->RegisterType(FLPACKET_CLIENT_SETMANEUVER, "FLPACKET_CLIENT_SETMANEUVER",   // 06d9f59b
                             &RPCPacketFactory<CClientSetManeuverPacket>);
    packetFactory->RegisterType(FLPACKET_CLIENT_REQCOLLISIONGROUPS, "FLPACKET_CLIENT_REQCOLLISIONGROUPS",   // 06d9f5b1
                             &RPCPacketFactory<CClientRequestCollisionGroupsPacket>);
    packetFactory->RegisterType(FLPACKET_CLIENT_REQHULLSTATUS, "FLPACKET_CLIENT_REQHULLSTATUS",   // 06d9f5c7
                             &RPCPacketFactory<CClientRequestHullStatusPacket>);
    packetFactory->RegisterType(FLPACKET_CLIENT_REQUEST_USE_ITEM, "FLPACKET_CLIENT_REQUEST_USE_ITEM",   // 06d9f5dd
                             &RPCPacketFactory<CClientRequestUseItemPacket>);
    packetFactory->RegisterType(FLPACKET_CLIENT_REQINVINCIBILITY, "FLPACKET_CLIENT_REQINVINCIBILITY",   // 06d9f5f3
                             &RPCPacketFactory<CClientRequestInvincibilityPacket>);
    packetFactory->RegisterType(FLPACKET_CLIENT_MISSIONSAVEB, "FLPACKET_CLIENT_MISSIONSAVEB",   // 06d9f609
                             &RPCPacketFactory<CClientMissionSaveBPacket>);
    packetFactory->RegisterType(FLPACKET_CLIENT_REQDIFFICULTYSCALE, "FLPACKET_CLIENT_REQDIFFICULTYSCALE",   // 06d9f61f
                             &RPCPacketFactory<CClientRequestDifficultyScalePacket>);
    return 0;
}

// The callers, as in retail: IServerImpl::Startup runs FUN_06d9f100 (06d8f2cf) and
// FUN_06d9ace0 (06d8f2df), IClient slot 10 runs FUN_06d9bc80 (06d8ef4e) and FUN_06d9ace0
// (06d8ef5e), each on the packet factory FUN_06d95e50 (RPCGetPacketFactory) hands back.
// That is a singleton over .data:DAT_06dbbe38, so both halves fill ONE table and the
// second channel-1 registration answers 0x42 per id (06d960e4), which these registrators
// ignore.
