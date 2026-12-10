// The 162 packet classes of rpclocal (constructor, destructor, factory and virtual methods of each
// packet type) and the three registrators that add them to the packet factory's registry.
//
// Retail: rpclocal.dll, the CDAPacket classes.

#include "Transport.h"
#include "Containers.h"
#include "Payloads.h"
#include "Common/CmnMisc.h"        // SUBOBJ_ID_NONE, the default of three word fields

#include <cstdlib>
#include <new>
#include <ostream>

#include "PacketClasses.h"

// THE HIERARCHY:
//   * CRPCRefObject, the refcounted root;
//   * CDAPacket, with its encode, decode and a no-op dump;
//   * CRPCCreateObjectPacket, an abstract create-object class whose destructor part is
//     inlined into CREATESHIP's and CREATESOLAR's;
//   * CRPCEquipListPacket, the equipment-list class under five classes whose own
//     destructor only resets the vtable pointer and goes on to it;
//   * the 162 concrete classes, C<Channel><Name>Packet.
//
// FACTORIES. All 162 have the same body: clear *outPacket, operator new, return 5 on
// failure, construct, store, return 0, with no null test of the argument.
// RPCPacketFactory<T> (RPC/Packet.h) is that body.
//
// CONSTRUCTORS store exactly what the original constructor stores and nothing else: the
// original operator new does not zero, so neither does the port. The base stores (a 1,
// the packet id and three zeroes) are CRPCRefObject's and CDAPacket's; the rest is listed
// per class. A byte the original copies out of uninitialised stack memory (the empty
// allocator object of an MSVCP60 container, for one) is stored as 0; nothing ever reads it.
//
// DESTRUCTORS are the original bodies; the implicit call to ~CDAPacket at the end is the
// original's closing call to it. A class without one shares the common scalar destructor.
//
// ENCODE / DECODE are CDAPacket's own in every class. DUMP is the class's own, with its
// body in PacketDump.cpp; 150 classes keep the no-op dump.

// Helpers local to this file.
namespace
{
    // What the three registrators return.
    constexpr int REGISTER_OK = 0;
    constexpr int REGISTER_NULL_FACTORY = 4;
} // namespace

// One argument. A null packet factory returns REGISTER_NULL_FACTORY; otherwise every
// RegisterType result is ignored and the function returns REGISTER_OK.
// Retail: 0x06d9ace0
int RPCRegisterCommonPackets(CPacketFactory* packetFactory) {
    if (packetFactory == nullptr) {
        return REGISTER_NULL_FACTORY;
    }
    packetFactory->RegisterType(FLPACKET_COMMON_FIREWEAPON, "FLPACKET_COMMON_FIREWEAPON",
                             &RPCPacketFactory<CCommonFireWeaponPacket>);
    packetFactory->RegisterType(FLPACKET_COMMON_UPDATEOBJECT, "FLPACKET_COMMON_UPDATEOBJECT",
                             &RPCPacketFactory<CCommonUpdateObjectPacket>);
    packetFactory->RegisterType(FLPACKET_COMMON_CHATMSG, "FLPACKET_COMMON_CHATMSG",
                             &RPCPacketFactory<CCommonChatMsgPacket>);
    packetFactory->RegisterType(FLPACKET_COMMON_ACTIVATEEQUIP, "FLPACKET_COMMON_ACTIVATEEQUIP",
                             &RPCPacketFactory<CCommonActivateEquipPacket>);
    packetFactory->RegisterType(FLPACKET_COMMON_SETTARGET, "FLPACKET_COMMON_SETTARGET",
                             &RPCPacketFactory<CCommonSetTargetPacket>);
    packetFactory->RegisterType(FLPACKET_COMMON_ACTIVATECRUISE, "FLPACKET_COMMON_ACTIVATECRUISE",
                             &RPCPacketFactory<CCommonActivateCruisePacket>);
    packetFactory->RegisterType(FLPACKET_COMMON_ACTIVATETHRUSTERS, "FLPACKET_COMMON_ACTIVATETHRUSTERS",
                             &RPCPacketFactory<CCommonActivateThrustersPacket>);
    packetFactory->RegisterType(FLPACKET_COMMON_GOTRADELANE, "FLPACKET_COMMON_GOTRADELANE",
                             &RPCPacketFactory<CCommonGoTradeLanePacket>);
    packetFactory->RegisterType(FLPACKET_COMMON_STOPTRADELANE, "FLPACKET_COMMON_STOPTRADELANE",
                             &RPCPacketFactory<CCommonStopTradeLanePacket>);
    packetFactory->RegisterType(FLPACKET_COMMON_SET_WEAPON_GROUP, "FLPACKET_COMMON_SET_WEAPON_GROUP",
                             &RPCPacketFactory<CCommonSetWeaponGroupPacket>);
    packetFactory->RegisterType(FLPACKET_COMMON_PLAYER_TRADE, "FLPACKET_COMMON_PLAYER_TRADE",
                             &RPCPacketFactory<CCommonPlayerTradePacket>);
    packetFactory->RegisterType(FLPACKET_COMMON_SET_VISITED_STATE, "FLPACKET_COMMON_SET_VISITED_STATE",
                             &RPCPacketFactory<CCommonSetVisitedStatePacket>);
    packetFactory->RegisterType(FLPACKET_COMMON_JETTISONCARGO, "FLPACKET_COMMON_JETTISONCARGO",
                             &RPCPacketFactory<CCommonJettisonCargoPacket>);
    packetFactory->RegisterType(FLPACKET_COMMON_REQUEST_BEST_PATH, "FLPACKET_COMMON_REQUEST_BEST_PATH",
                             &RPCPacketFactory<CCommonRequestBestPathPacket>);
    packetFactory->RegisterType(FLPACKET_COMMON_REQUEST_PLAYER_STATS, "FLPACKET_COMMON_REQUEST_PLAYER_STATS",
                             &RPCPacketFactory<CCommonRequestPlayerStatsPacket>);
    packetFactory->RegisterType(FLPACKET_COMMON_POP_UP_DIALOG, "FLPACKET_COMMON_POP_UP_DIALOG",
                             &RPCPacketFactory<CCommonPopUpDialogPacket>);
    packetFactory->RegisterType(FLPACKET_COMMON_REQUEST_GROUP_POSITIONS, "FLPACKET_COMMON_REQUEST_GROUP_POSITIONS",
                             &RPCPacketFactory<CCommonRequestGroupPositionsPacket>);
    packetFactory->RegisterType(FLPACKET_COMMON_SET_MISSION_LOG, "FLPACKET_COMMON_SET_MISSION_LOG",
                             &RPCPacketFactory<CCommonSetMissionLogPacket>);
    packetFactory->RegisterType(FLPACKET_COMMON_REQUEST_RANK_LEVEL, "FLPACKET_COMMON_REQUEST_RANK_LEVEL",
                             &RPCPacketFactory<CCommonRequestRankLevelPacket>);
    packetFactory->RegisterType(FLPACKET_COMMON_SET_INTERFACE_STATE, "FLPACKET_COMMON_SET_INTERFACE_STATE",
                             &RPCPacketFactory<CCommonSetInterfaceStatePacket>);
    packetFactory->RegisterType(FLPACKET_COMMON_TRACTOROBJECTS, "FLPACKET_COMMON_TRACTOROBJECTS",
                             &RPCPacketFactory<CCommonTractorObjectsPacket>);
    return REGISTER_OK;
}

// One argument. A null packet factory returns REGISTER_NULL_FACTORY; otherwise every
// RegisterType result is ignored and the function returns REGISTER_OK.
// Retail: 0x06d9bc80
int RPCRegisterServerPackets(CPacketFactory* packetFactory) {
    if (packetFactory == nullptr) {
        return REGISTER_NULL_FACTORY;
    }
    packetFactory->RegisterType(FLPACKET_SERVER_CONNECTRESPONSE, "FLPACKET_SERVER_CONNECTRESPONSE",
                             &RPCPacketFactory<CServerConnectResponsePacket>);
    packetFactory->RegisterType(FLPACKET_SERVER_LOGINRESPONSE, "FLPACKET_SERVER_LOGINRESPONSE",
                             &RPCPacketFactory<CServerLoginResponsePacket>);
    packetFactory->RegisterType(FLPACKET_SERVER_DAMAGEOBJECT, "FLPACKET_SERVER_DAMAGEOBJECT",
                             &RPCPacketFactory<CDAPDamageSpaceObj>);
    packetFactory->RegisterType(FLPACKET_SERVER_DESTROYOBJECT, "FLPACKET_SERVER_DESTROYOBJECT",
                             &RPCPacketFactory<CServerDestroyObjectPacket>);
    packetFactory->RegisterType(FLPACKET_SERVER_CREATESHIP, "FLPACKET_SERVER_CREATESHIP",
                             &RPCPacketFactory<CServerCreateShipPacket>);
    packetFactory->RegisterType(FLPACKET_SERVER_REQUEST_RETURNED, "FLPACKET_SERVER_REQUEST_RETURNED",
                             &RPCPacketFactory<CServerRequestReturnedPacket>);
    packetFactory->RegisterType(FLPACKET_SERVER_CHARACTERINFO, "FLPACKET_SERVER_CHARACTERINFO",
                             &RPCPacketFactory<CDAPCharacterInfo>);
    packetFactory->RegisterType(FLPACKET_SERVER_LAUNCH, "FLPACKET_SERVER_LAUNCH",
                             &RPCPacketFactory<CServerLaunchPacket>);
    packetFactory->RegisterType(FLPACKET_SERVER_CHARSELECTVERIFIED, "FLPACKET_SERVER_CHARSELECTVERIFIED",
                             &RPCPacketFactory<CServerCharSelectVerifiedPacket>);
    packetFactory->RegisterType(FLPACKET_SERVER_ACTIVATEOBJECT, "FLPACKET_SERVER_ACTIVATEOBJECT",
                             &RPCPacketFactory<CServerActivateObjectPacket>);
    packetFactory->RegisterType(FLPACKET_SERVER_LAND, "FLPACKET_SERVER_LAND",
                             &RPCPacketFactory<CServerLandPacket>);
    packetFactory->RegisterType(FLPACKET_SERVER_GFCOMPLETENEWSBROADCASTLIST, "FLPACKET_SERVER_GFCOMPLETENEWSBROADCASTLIST",
                             &RPCPacketFactory<CServerGFCompleteNewsBroadcastListPacket>);
    packetFactory->RegisterType(FLPACKET_SERVER_GFCOMPLETEMISSIONCOMPUTERLIST, "FLPACKET_SERVER_GFCOMPLETEMISSIONCOMPUTERLIST",
                             &RPCPacketFactory<CServerGFCompleteMissionComputerListPacket>);
    packetFactory->RegisterType(FLPACKET_SERVER_GFCOMPLETECHARLIST, "FLPACKET_SERVER_GFCOMPLETECHARLIST",
                             &RPCPacketFactory<CServerGFCompleteCharListPacket>);
    packetFactory->RegisterType(FLPACKET_SERVER_GFCOMPLETESCRIPTBEHAVIORLIST, "FLPACKET_SERVER_GFCOMPLETESCRIPTBEHAVIORLIST",
                             &RPCPacketFactory<CServerGFCompleteScriptBehaviorListPacket>);
    packetFactory->RegisterType(FLPACKET_SERVER_GFCOMPLETEAMBIENTSCRIPTLIST, "FLPACKET_SERVER_GFCOMPLETEAMBIENTSCRIPTLIST",
                             &RPCPacketFactory<CServerGFCompleteAmbientScriptListPacket>);
    packetFactory->RegisterType(FLPACKET_SERVER_SYSTEM_SWITCH_OUT, "FLPACKET_SERVER_SYSTEM_SWITCH_OUT",
                             &RPCPacketFactory<CServerSystemSwitchOutPacket>);
    packetFactory->RegisterType(FLPACKET_SERVER_SYSTEM_SWITCH_IN, "FLPACKET_SERVER_SYSTEM_SWITCH_IN",
                             &RPCPacketFactory<CServerSystemSwitchInPacket>);
    packetFactory->RegisterType(FLPACKET_SERVER_SETSHIPARCH, "FLPACKET_SERVER_SETSHIPARCH",
                             &RPCPacketFactory<CServerSetShipArchPacket>);
    packetFactory->RegisterType(FLPACKET_SERVER_SETEQUIPMENT, "FLPACKET_SERVER_SETEQUIPMENT",
                             &RPCPacketFactory<CServerSetEquipmentPacket>);
    packetFactory->RegisterType(FLPACKET_SERVER_SETCARGO, "FLPACKET_SERVER_SETCARGO",
                             &RPCPacketFactory<CServerSetCargoPacket>);
    packetFactory->RegisterType(FLPACKET_SERVER_REQUESTCREATESHIPRESP, "FLPACKET_SERVER_REQUESTCREATESHIPRESP",
                             &RPCPacketFactory<CServerRequestCreateShipRespPacket>);
    packetFactory->RegisterType(FLPACKET_SERVER_SETSTARTROOM, "FLPACKET_SERVER_SETSTARTROOM",
                             &RPCPacketFactory<CServerSetStartRoomPacket>);
    packetFactory->RegisterType(FLPACKET_SERVER_GFDESTROYCHARACTER, "FLPACKET_SERVER_GFDESTROYCHARACTER",
                             &RPCPacketFactory<CServerGFDestroyCharacterPacket>);
    packetFactory->RegisterType(FLPACKET_SERVER_GFDESTROYNEWSBROADCAST, "FLPACKET_SERVER_GFDESTROYNEWSBROADCAST",
                             &RPCPacketFactory<CServerGFDestroyNewsBroadcastPacket>);
    packetFactory->RegisterType(FLPACKET_SERVER_GFDESTROYMISSIONCOMPUTER, "FLPACKET_SERVER_GFDESTROYMISSIONCOMPUTER",
                             &RPCPacketFactory<CServerGFDestroyMissionComputerPacket>);
    packetFactory->RegisterType(FLPACKET_SERVER_GFDESTROYSCRIPTBEHAVIOR, "FLPACKET_SERVER_GFDESTROYSCRIPTBEHAVIOR",
                             &RPCPacketFactory<CServerGFDestroyScriptBehaviorPacket>);
    packetFactory->RegisterType(FLPACKET_SERVER_GFDESTROYAMBIENTSCRIPT, "FLPACKET_SERVER_GFDESTROYAMBIENTSCRIPT",
                             &RPCPacketFactory<CServerGFDestroyAmbientScriptPacket>);
    packetFactory->RegisterType(FLPACKET_SERVER_GFSCRIPTBEHAVIOR, "FLPACKET_SERVER_GFSCRIPTBEHAVIOR",
                             &RPCPacketFactory<CServerGFScriptBehaviorPacket>);
    packetFactory->RegisterType(FLPACKET_SERVER_GFUPDATEAMBIENTSCRIPT, "FLPACKET_SERVER_GFUPDATEAMBIENTSCRIPT",
                             &RPCPacketFactory<CServerGFUpdateAmbientScriptPacket>);
    packetFactory->RegisterType(FLPACKET_SERVER_MISSIONSAVEA, "FLPACKET_SERVER_MISSIONSAVEA",
                             &RPCPacketFactory<CServerMissionSaveAPacket>);
    packetFactory->RegisterType(FLPACKET_SERVER_GFUPDATEMISSIONCOMPUTER, "FLPACKET_SERVER_GFUPDATEMISSIONCOMPUTER",
                             &RPCPacketFactory<CServerGFUpdateMissionComputerPacket>);
    packetFactory->RegisterType(FLPACKET_SERVER_GFUPDATENEWSBROADCAST, "FLPACKET_SERVER_GFUPDATENEWSBROADCAST",
                             &RPCPacketFactory<CServerGFUpdateNewsBroadcastPacket>);
    packetFactory->RegisterType(FLPACKET_SERVER_GFMISSIONVENDORACCEPTANCE, "FLPACKET_SERVER_GFMISSIONVENDORACCEPTANCE",
                             &RPCPacketFactory<CServerGFMissionVendorAcceptancePacket>);
    packetFactory->RegisterType(FLPACKET_SERVER_GFMISSIONVENDORWHYEMPTY, "FLPACKET_SERVER_GFMISSIONVENDORWHYEMPTY",
                             &RPCPacketFactory<CServerGFMissionVendorWhyEmptyPacket>);
    packetFactory->RegisterType(FLPACKET_SERVER_GFUPDATECHAR, "FLPACKET_SERVER_GFUPDATECHAR",
                             &RPCPacketFactory<CServerGFUpdateCharPacket>);
    packetFactory->RegisterType(FLPACKET_SERVER_CREATELOOT, "FLPACKET_SERVER_CREATELOOT",
                             &RPCPacketFactory<CServerCreateLootPacket>);
    packetFactory->RegisterType(FLPACKET_SERVER_SETREPUTATION, "FLPACKET_SERVER_SETREPUTATION",
                             &RPCPacketFactory<CServerSetReputationPacket>);
    packetFactory->RegisterType(FLPACKET_SERVER_ADJUSTATTITUDE, "FLPACKET_SERVER_ADJUSTATTITUDE",
                             &RPCPacketFactory<CServerAdjustAttitudePacket>);
    packetFactory->RegisterType(FLPACKET_SERVER_SETGROUPFEELINGS, "FLPACKET_SERVER_SETGROUPFEELINGS",
                             &RPCPacketFactory<CServerSetGroupFeelingsPacket>);
    packetFactory->RegisterType(FLPACKET_SERVER_CREATEMINE, "FLPACKET_SERVER_CREATEMINE",
                             &RPCPacketFactory<CServerCreateMinePacket>);
    packetFactory->RegisterType(FLPACKET_SERVER_CREATECOUNTER, "FLPACKET_SERVER_CREATECOUNTER",
                             &RPCPacketFactory<CServerCreateCounterPacket>);
    packetFactory->RegisterType(FLPACKET_SERVER_EXPLODEASTEROIDMINE, "FLPACKET_SERVER_EXPLODEASTEROIDMINE",
                             &RPCPacketFactory<CServerExplodeAsteroidMinePacket>);
    packetFactory->RegisterType(FLPACKET_SERVER_LOADHINT, "FLPACKET_SERVER_LOADHINT",
                             &RPCPacketFactory<CServerLoadHintPacket>);
    packetFactory->RegisterType(FLPACKET_SERVER_SETDIRECTIVE, "FLPACKET_SERVER_SETDIRECTIVE",
                             &RPCPacketFactory<CServerSetDirectivePacket>);
    packetFactory->RegisterType(FLPACKET_SERVER_CREATEGUIDED, "FLPACKET_SERVER_CREATEGUIDED",
                             &RPCPacketFactory<CServerCreateGuidedPacket>);
    packetFactory->RegisterType(FLPACKET_SERVER_ITEMTRACTORED, "FLPACKET_SERVER_ITEMTRACTORED",
                             &RPCPacketFactory<CServerItemTractoredPacket>);
    packetFactory->RegisterType(FLPACKET_SERVER_SETREMOVEITEM, "FLPACKET_SERVER_SETREMOVEITEM",
                             &RPCPacketFactory<CServerSetRemoveItemPacket>);
    packetFactory->RegisterType(FLPACKET_SERVER_SETADDITEM, "FLPACKET_SERVER_SETADDITEM",
                             &RPCPacketFactory<CServerSetAddItemPacket>);
    packetFactory->RegisterType(FLPACKET_SERVER_SETCASH, "FLPACKET_SERVER_SETCASH",
                             &RPCPacketFactory<CServerSetCashPacket>);
    packetFactory->RegisterType(FLPACKET_SERVER_REQUESTSPACESCRIPT, "FLPACKET_SERVER_REQUESTSPACESCRIPT",
                             &RPCPacketFactory<CServerRequestSpaceScriptPacket>);
    packetFactory->RegisterType(FLPACKET_SERVER_SETMISSIONOBJECTIVESTATE, "FLPACKET_SERVER_SETMISSIONOBJECTIVESTATE",
                             &RPCPacketFactory<CServerSetMissionObjectiveStatePacket>);
    packetFactory->RegisterType(FLPACKET_SERVER_CFGINTERFACENOTIFICATION, "FLPACKET_SERVER_CFGINTERFACENOTIFICATION",
                             &RPCPacketFactory<CServerCfgInterfaceNotificationPacket>);
    packetFactory->RegisterType(FLPACKET_SERVER_MARKOBJ, "FLPACKET_SERVER_MARKOBJ",
                             &RPCPacketFactory<CServerMarkObjPacket>);
    packetFactory->RegisterType(FLPACKET_SERVER_SETMISSIONOBJECTIVES, "FLPACKET_SERVER_SETMISSIONOBJECTIVES",
                             &RPCPacketFactory<CServerSetMissionObjectivesPacket>);
    packetFactory->RegisterType(FLPACKET_SERVER_REPLACEMISSIONOBJECTIVE, "FLPACKET_SERVER_REPLACEMISSIONOBJECTIVE",
                             &RPCPacketFactory<CServerReplaceMissionObjectivePacket>);
    packetFactory->RegisterType(FLPACKET_SERVER_SET_STORY_CUE, "FLPACKET_SERVER_SET_STORY_CUE",
                             &RPCPacketFactory<CServerSetStoryCuePacket>);
    packetFactory->RegisterType(FLPACKET_SERVER_SET_CAMERA, "FLPACKET_SERVER_SET_CAMERA",
                             &RPCPacketFactory<CServerSetCameraPacket>);
    packetFactory->RegisterType(FLPACKET_SERVER_REVERT_CAMERA, "FLPACKET_SERVER_REVERT_CAMERA",
                             &RPCPacketFactory<CServerRevertCameraPacket>);
    packetFactory->RegisterType(FLPACKET_SERVER_SET_MISSION_MESSAGE, "FLPACKET_SERVER_SET_MISSION_MESSAGE",
                             &RPCPacketFactory<CServerSetMissionMessagePacket>);
    packetFactory->RegisterType(FLPACKET_SERVER_REPAIROBJECT, "FLPACKET_SERVER_REPAIROBJECT",
                             &RPCPacketFactory<CServerRepairObjectPacket>);
    packetFactory->RegisterType(FLPACKET_SERVER_SETNUMKILLS, "FLPACKET_SERVER_SETNUMKILLS",
                             &RPCPacketFactory<CServerSetNumKillsPacket>);
    packetFactory->RegisterType(FLPACKET_SERVER_SETMISSIONSUCCESSES, "FLPACKET_SERVER_SETMISSIONSUCCESSES",
                             &RPCPacketFactory<CServerSetMissionSuccessesPacket>);
    packetFactory->RegisterType(FLPACKET_SERVER_SETMISSIONFAILURES, "FLPACKET_SERVER_SETMISSIONFAILURES",
                             &RPCPacketFactory<CServerSetMissionFailuresPacket>);
    packetFactory->RegisterType(FLPACKET_SERVER_BURNFUSE, "FLPACKET_SERVER_BURNFUSE",
                             &RPCPacketFactory<CServerBurnFusePacket>);
    packetFactory->RegisterType(FLPACKET_SERVER_CREATESOLAR, "FLPACKET_SERVER_CREATESOLAR",
                             &RPCPacketFactory<CServerCreateSolarPacket>);
    packetFactory->RegisterType(FLPACKET_SERVER_SETCOLLISIONGROUPS, "FLPACKET_SERVER_SETCOLLISIONGROUPS",
                             &RPCPacketFactory<CServerSetCollisionGroupsPacket>);
    packetFactory->RegisterType(FLPACKET_SERVER_SETHULLSTATUS, "FLPACKET_SERVER_SETHULLSTATUS",
                             &RPCPacketFactory<CServerSetHullStatusPacket>);
    packetFactory->RegisterType(FLPACKET_SERVER_SETGUIDEDTARGET, "FLPACKET_SERVER_SETGUIDEDTARGET",
                             &RPCPacketFactory<CServerSetGuidedTargetPacket>);
    packetFactory->RegisterType(FLPACKET_SERVER_SENDCOMM, "FLPACKET_SERVER_SENDCOMM",
                             &RPCPacketFactory<CServerSendCommPacket>);
    packetFactory->RegisterType(FLPACKET_SERVER_USE_ITEM, "FLPACKET_SERVER_USE_ITEM",
                             &RPCPacketFactory<CServerUseItemPacket>);
    packetFactory->RegisterType(FLPACKET_SERVER_SCANNOTIFY, "FLPACKET_SERVER_SCANNOTIFY",
                             &RPCPacketFactory<CServerScanNotifyPacket>);
    packetFactory->RegisterType(FLPACKET_SERVER_PLAYERLIST, "FLPACKET_SERVER_PLAYERLIST",
                             &RPCPacketFactory<CServerPlayerListPacket>);
    packetFactory->RegisterType(FLPACKET_SERVER_REMOTEOBJECTCARGOUPDATE, "FLPACKET_SERVER_REMOTEOBJECTCARGOUPDATE",
                             &RPCPacketFactory<CServerRemoteObjectCargoUpdatePacket>);
    packetFactory->RegisterType(FLPACKET_SERVER_MISCOBJUPDATE, "FLPACKET_SERVER_MISCOBJUPDATE",
                             &RPCPacketFactory<CServerMiscObjUpdatePacket>);
    packetFactory->RegisterType(FLPACKET_SERVER_FORMATION_UPDATE, "FLPACKET_SERVER_FORMATION_UPDATE",
                             &RPCPacketFactory<CServerFormationUpdatePacket>);
    packetFactory->RegisterType(FLPACKET_SERVER_OBJECTCARGOUPDATE, "FLPACKET_SERVER_OBJECTCARGOUPDATE",
                             &RPCPacketFactory<CServerObjectCargoUpdatePacket>);
    packetFactory->RegisterType(FLPACKET_SERVER_SENDNNMESSAGE, "FLPACKET_SERVER_SENDNNMESSAGE",
                             &RPCPacketFactory<CServerSendNNMessagePacket>);
    packetFactory->RegisterType(FLPACKET_SERVER_SET_MUSIC, "FLPACKET_SERVER_SET_MUSIC",
                             &RPCPacketFactory<CServerSetMusicPacket>);
    packetFactory->RegisterType(FLPACKET_SERVER_CANCEL_MUSIC, "FLPACKET_SERVER_CANCEL_MUSIC",
                             &RPCPacketFactory<CServerCancelMusicPacket>);
    packetFactory->RegisterType(FLPACKET_SERVER_PLAY_SOUND_EFFECT, "FLPACKET_SERVER_PLAY_SOUND_EFFECT",
                             &RPCPacketFactory<CServerPlaySoundEffectPacket>);
    return REGISTER_OK;
}

// One argument. A null packet factory returns REGISTER_NULL_FACTORY; otherwise every
// RegisterType result is ignored and the function returns REGISTER_OK.
// Retail: 0x06d9f100
int RPCRegisterClientPackets(CPacketFactory* packetFactory) {
    if (packetFactory == nullptr) {
        return REGISTER_NULL_FACTORY;
    }
    packetFactory->RegisterType(FLPACKET_CLIENT_REQCHANGECASH, "FLPACKET_CLIENT_REQCHANGECASH",
                             &RPCPacketFactory<CClientRequestChangeCashPacket>);
    packetFactory->RegisterType(FLPACKET_CLIENT_REQSETCASH, "FLPACKET_CLIENT_REQSETCASH",
                             &RPCPacketFactory<CClientRequestSetCashPacket>);
    packetFactory->RegisterType(FLPACKET_CLIENT_REQREMOVEITEM, "FLPACKET_CLIENT_REQREMOVEITEM",
                             &RPCPacketFactory<CClientRequestRemoveItemPacket>);
    packetFactory->RegisterType(FLPACKET_CLIENT_REQMODIFYITEM, "FLPACKET_CLIENT_REQMODIFYITEM",
                             &RPCPacketFactory<CClientRequestModifyItemPacket>);
    packetFactory->RegisterType(FLPACKET_CLIENT_REQCARGO, "FLPACKET_CLIENT_REQCARGO",
                             &RPCPacketFactory<CClientRequestCargoPacket>);
    packetFactory->RegisterType(FLPACKET_CLIENT_REQADDITEM, "FLPACKET_CLIENT_REQADDITEM",
                             &RPCPacketFactory<CClientRequestAddItemPacket>);
    packetFactory->RegisterType(FLPACKET_CLIENT_REQSHIPARCH, "FLPACKET_CLIENT_REQSHIPARCH",
                             &RPCPacketFactory<CClientRequestShipArchPacket>);
    packetFactory->RegisterType(FLPACKET_CLIENT_REQEQUIPMENT, "FLPACKET_CLIENT_REQEQUIPMENT",
                             &RPCPacketFactory<CClientRequestEquipmentPacket>);
    packetFactory->RegisterType(FLPACKET_CLIENT_MUNCOLLISION, "FLPACKET_CLIENT_MUNCOLLISION",
                             &RPCPacketFactory<CClientMunitionCollisionPacket>);
    packetFactory->RegisterType(FLPACKET_CLIENT_BADLANDSOBJCOLLISION, "FLPACKET_CLIENT_BADLANDSOBJCOLLISION",
                             &RPCPacketFactory<CClientBadlandsObjectCollisionPacket>);
    packetFactory->RegisterType(FLPACKET_CLIENT_OBJCOLLISION, "FLPACKET_CLIENT_OBJCOLLISION",
                             &RPCPacketFactory<CClientObjectCollisionPacket>);
    packetFactory->RegisterType(FLPACKET_CLIENT_REQUEST_EVENT, "FLPACKET_CLIENT_REQUEST_EVENT",
                             &RPCPacketFactory<CClientRequestEventPacket>);
    packetFactory->RegisterType(FLPACKET_CLIENT_REQUEST_CANCEL, "FLPACKET_CLIENT_REQUEST_CANCEL",
                             &RPCPacketFactory<CClientRequestCancelPacket>);
    packetFactory->RegisterType(FLPACKET_CLIENT_CARGOSCAN, "FLPACKET_CLIENT_CARGOSCAN",
                             &RPCPacketFactory<CClientCargoScanPacket>);
    packetFactory->RegisterType(FLPACKET_CLIENT_REQUESTLAUNCH, "FLPACKET_CLIENT_REQUESTLAUNCH",
                             &RPCPacketFactory<CClientRequestLaunchPacket>);
    packetFactory->RegisterType(FLPACKET_CLIENT_REQUESTCHARINFO, "FLPACKET_CLIENT_REQUESTCHARINFO",
                             &RPCPacketFactory<CClientRequestCharInfoPacket>);
    packetFactory->RegisterType(FLPACKET_CLIENT_SKIP_AUTOSAVE, "FLPACKET_CLIENT_SKIP_AUTOSAVE",
                             &RPCPacketFactory<CClientSkipAutosavePacket>);
    packetFactory->RegisterType(FLPACKET_CLIENT_SELECTCHARACTER, "FLPACKET_CLIENT_SELECTCHARACTER",
                             &RPCPacketFactory<CClientSelectCharacterPacket>);
    packetFactory->RegisterType(FLPACKET_CLIENT_COMMCOMPLETE, "FLPACKET_CLIENT_COMMCOMPLETE",
                             &RPCPacketFactory<CClientCommCompletePacket>);
    packetFactory->RegisterType(FLPACKET_CLIENT_REQUESTNEWCHARINFO, "FLPACKET_CLIENT_REQUESTNEWCHARINFO",
                             &RPCPacketFactory<CClientRequestNewCharInfoPacket>);
    packetFactory->RegisterType(FLPACKET_CLIENT_CREATENEWCHAR, "FLPACKET_CLIENT_CREATENEWCHAR",
                             &RPCPacketFactory<CClientCreateNewCharacterPacket>);
    packetFactory->RegisterType(FLPACKET_CLIENT_DESTROYCHAR, "FLPACKET_CLIENT_DESTROYCHAR",
                             &RPCPacketFactory<CClientDestroyCharacterPacket>);
    packetFactory->RegisterType(FLPACKET_CLIENT_LOGIN, "FLPACKET_CLIENT_LOGIN",
                             &RPCPacketFactory<CClientLoginPacket>);
    packetFactory->RegisterType(FLPACKET_CLIENT_ENTERBASE, "FLPACKET_CLIENT_ENTERBASE",
                             &RPCPacketFactory<CClientEnterBasePacket>);
    packetFactory->RegisterType(FLPACKET_CLIENT_REQUESTBASEINFO, "FLPACKET_CLIENT_REQUESTBASEINFO",
                             &RPCPacketFactory<CClientRequestBaseInfoPacket>);
    packetFactory->RegisterType(FLPACKET_CLIENT_REQUESTLOCATIONINFO, "FLPACKET_CLIENT_REQUESTLOCATIONINFO",
                             &RPCPacketFactory<CClientRequestLocationInfoPacket>);
    packetFactory->RegisterType(FLPACKET_CLIENT_GFREQUESTSHIPINFO, "FLPACKET_CLIENT_GFREQUESTSHIPINFO",
                             &RPCPacketFactory<CClientGFRequestShipInfoPacket>);
    packetFactory->RegisterType(FLPACKET_CLIENT_SYSTEM_SWITCH_OUT_COMPLETE, "FLPACKET_CLIENT_SYSTEM_SWITCH_OUT_COMPLETE",
                             &RPCPacketFactory<CClientSystemSwitchOutCompletePacket>);
    packetFactory->RegisterType(FLPACKET_CLIENT_EXITBASE, "FLPACKET_CLIENT_EXITBASE",
                             &RPCPacketFactory<CClientExitBasePacket>);
    packetFactory->RegisterType(FLPACKET_CLIENT_ENTERLOCATION, "FLPACKET_CLIENT_ENTERLOCATION",
                             &RPCPacketFactory<CClientEnterLocationPacket>);
    packetFactory->RegisterType(FLPACKET_CLIENT_EXITLOCATION, "FLPACKET_CLIENT_EXITLOCATION",
                             &RPCPacketFactory<CClientExitLocationPacket>);
    packetFactory->RegisterType(FLPACKET_CLIENT_REQUESTCREATESHIP, "FLPACKET_CLIENT_REQUESTCREATESHIP",
                             &RPCPacketFactory<CClientRequestCreateShipPacket>);
    packetFactory->RegisterType(FLPACKET_CLIENT_INTERFACEITEMUSED, "FLPACKET_CLIENT_INTERFACEITEMUSED",
                             &RPCPacketFactory<CClientInterfaceItemUsedPacket>);
    packetFactory->RegisterType(FLPACKET_CLIENT_RTCDONE, "FLPACKET_CLIENT_RTCDONE",
                             &RPCPacketFactory<CClientRTCDonePacket>);
    packetFactory->RegisterType(FLPACKET_CLIENT_ABORT_MISSION, "FLPACKET_CLIENT_ABORT_MISSION",
                             &RPCPacketFactory<CClientAbortMissionPacket>);
    packetFactory->RegisterType(FLPACKET_CLIENT_LAUNCHCOMPLETE, "FLPACKET_CLIENT_LAUNCHCOMPLETE",
                             &RPCPacketFactory<CClientLaunchCompletePacket>);
    packetFactory->RegisterType(FLPACKET_CLIENT_JUMPINCOMPLETE, "FLPACKET_CLIENT_JUMPINCOMPLETE",
                             &RPCPacketFactory<CClientJumpInCompletePacket>);
    packetFactory->RegisterType(FLPACKET_CLIENT_HAIL, "FLPACKET_CLIENT_HAIL",
                             &RPCPacketFactory<CClientHailPacket>);
    packetFactory->RegisterType(FLPACKET_CLIENT_GFGOODBUY, "FLPACKET_CLIENT_GFGOODBUY",
                             &RPCPacketFactory<CClientGFGoodBuyPacket>);
    packetFactory->RegisterType(FLPACKET_CLIENT_GFGOODSELL, "FLPACKET_CLIENT_GFGOODSELL",
                             &RPCPacketFactory<CClientGFGoodSellPacket>);
    packetFactory->RegisterType(FLPACKET_CLIENT_GFGOODVAPORIZED, "FLPACKET_CLIENT_GFGOODVAPORIZED",
                             &RPCPacketFactory<CClientGFGoodVaporizedPacket>);
    packetFactory->RegisterType(FLPACKET_CLIENT_GFSELECTOBJECT, "FLPACKET_CLIENT_GFSELECTOBJECT",
                             &RPCPacketFactory<CClientGFSelectObjectPacket>);
    packetFactory->RegisterType(FLPACKET_CLIENT_SAVEGAME, "FLPACKET_CLIENT_SAVEGAME",
                             &RPCPacketFactory<CClientSaveGamePacket>);
    packetFactory->RegisterType(FLPACKET_CLIENT_MINEASTEROID, "FLPACKET_CLIENT_MINEASTEROID",
                             &RPCPacketFactory<CClientMineAsteroidPacket>);
    packetFactory->RegisterType(FLPACKET_CLIENT_MISSIONRESPONSE, "FLPACKET_CLIENT_MISSIONRESPONSE",
                             &RPCPacketFactory<CClientMissionResponsePacket>);
    packetFactory->RegisterType(FLPACKET_CLIENT_TRADERESPONSE, "FLPACKET_CLIENT_TRADERESPONSE",
                             &RPCPacketFactory<CClientTradeResponsePacket>);
    packetFactory->RegisterType(FLPACKET_CLIENT_DBGCREATESHIP, "FLPACKET_CLIENT_DBGCREATESHIP",
                             &RPCPacketFactory<CClientDebugCreateShipPacket>);
    packetFactory->RegisterType(FLPACKET_CLIENT_DBGLOADSYSTEM, "FLPACKET_CLIENT_DBGLOADSYSTEM",
                             &RPCPacketFactory<CClientDebugLoadSystemPacket>);
    packetFactory->RegisterType(FLPACKET_CLIENT_DBGFREESYSTEM, "FLPACKET_CLIENT_DBGFREESYSTEM",
                             &RPCPacketFactory<CClientDebugFreeSystemPacket>);
    packetFactory->RegisterType(FLPACKET_CLIENT_DOCK, "FLPACKET_CLIENT_DOCK",
                             &RPCPacketFactory<CClientDockPacket>);
    packetFactory->RegisterType(FLPACKET_CLIENT_DBGCONSOLE, "FLPACKET_CLIENT_DBGCONSOLE",
                             &RPCPacketFactory<CClientDebugConsolePacket>);
    packetFactory->RegisterType(FLPACKET_CLIENT_DBGDESTROYOBJECT, "FLPACKET_CLIENT_DBGDESTROYOBJECT",
                             &RPCPacketFactory<CClientDebugDestroyObjectPacket>);
    packetFactory->RegisterType(FLPACKET_CLIENT_DBGRELOCATE_SHIP, "FLPACKET_CLIENT_DBGRELOCATE_SHIP",
                             &RPCPacketFactory<CClientDebugRelocateShipPacket>);
    packetFactory->RegisterType(FLPACKET_CLIENT_SETMANEUVER, "FLPACKET_CLIENT_SETMANEUVER",
                             &RPCPacketFactory<CClientSetManeuverPacket>);
    packetFactory->RegisterType(FLPACKET_CLIENT_REQCOLLISIONGROUPS, "FLPACKET_CLIENT_REQCOLLISIONGROUPS",
                             &RPCPacketFactory<CClientRequestCollisionGroupsPacket>);
    packetFactory->RegisterType(FLPACKET_CLIENT_REQHULLSTATUS, "FLPACKET_CLIENT_REQHULLSTATUS",
                             &RPCPacketFactory<CClientRequestHullStatusPacket>);
    packetFactory->RegisterType(FLPACKET_CLIENT_REQUEST_USE_ITEM, "FLPACKET_CLIENT_REQUEST_USE_ITEM",
                             &RPCPacketFactory<CClientRequestUseItemPacket>);
    packetFactory->RegisterType(FLPACKET_CLIENT_REQINVINCIBILITY, "FLPACKET_CLIENT_REQINVINCIBILITY",
                             &RPCPacketFactory<CClientRequestInvincibilityPacket>);
    packetFactory->RegisterType(FLPACKET_CLIENT_MISSIONSAVEB, "FLPACKET_CLIENT_MISSIONSAVEB",
                             &RPCPacketFactory<CClientMissionSaveBPacket>);
    packetFactory->RegisterType(FLPACKET_CLIENT_REQDIFFICULTYSCALE, "FLPACKET_CLIENT_REQDIFFICULTYSCALE",
                             &RPCPacketFactory<CClientRequestDifficultyScalePacket>);
    return REGISTER_OK;
}

// The callers, as in the original: IServerImpl::Startup runs RPCRegisterClientPackets and
// RPCRegisterCommonPackets, one IClient method runs RPCRegisterServerPackets and
// RPCRegisterCommonPackets, each on the packet factory RPCGetPacketFactory hands back.
// That factory is a singleton, so both halves fill ONE table and the second channel-1
// registration answers PACKET_REGISTER_DUPLICATE per id, which these registrators ignore.
