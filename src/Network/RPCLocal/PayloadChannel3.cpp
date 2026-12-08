// The client-to-server half of rpclocal: the channel-3 packet types and the client-side
// dispatcher that reads a packet's routing header and calls one slot of the real IServer
// Server.dll handed back.
//
// Retail: rpclocal.dll, the channel-3 packet types and Network\FLServerPacketHandler.cpp.

#include "Payloads.h"
#include "PacketClasses.h"
#include "Containers.h"
#include "Server/Pub.h"
#include "Server/IServer.h"
// EquipDesc and its setters (retail imports .rdata:06db3004, 06db3070..06db308c), used by
// the two PLAYER_TRADE equipment sub-types.
// CollisionGroupDesc's complete definition, for ch3 0x36 REQCOLLISIONGROUPS: retail passes
// the payload's own list to IServer+0x6c, the port builds a real
// std::list<CollisionGroupDesc>.
#include "Common/Object.h"
#include "Port/BitCast.h"

#include <cstring>
#include <list>
#include <new>

// FUN_06d86a70 mirrors IServerImpl::HandlePacket: it reads the routing header at
// CDAPacket+0x0c, switches on the channel, and for channels 1 and 3 calls one vtable slot
// of the real IServer Server.dll handed back (.data:DAT_06dbbd24, filled by
// IServerImpl::Startup from DAT_06dbbd5c). Channel 2 never reaches it.
//
// Each layout is read from the sender (the IServerImpl slot body, allocating through
// FUN_06d96300(m_PacketFactory, 3, opcode, &outPacket)), the receiver (the matching case here) and
// the registry size (payload == operator new() size - 0x20). The 27 channel-1 and 53 channel-3
// call sites reach 80 distinct IServerImpl slots whose arity and argument types match
// Pub.h; the 13 untouched slots are lifecycle/connection 9..17, GetServerID (88),
// GetServerSig (89), DumpPacketStats (90) and PushToServer (92, IServerImpl's own virtual).
//
// ch3 0x0a GFREQUESTSHIPINFO is registered (size 0x20, payload 0) but has no sender and no
// case in retail: a dead retail entry (docs/re/rpclocal.md).
//
// The container types 0x16 REQEQUIPMENT, 0x17 REQCARGO and 0x36 REQCOLLISIONGROUPS use the
// retail std::list wire layout from Containers.{h,cpp}; the real EquipDescList /
// std::list<CollisionGroupDesc> are handed to IServer; rpclocal links Common.lib, so these
// are the real Common types (docs/re/rpclocal.md), and the RPC*Mirror structures are
// wire layouts only.

// ---------------------------------------------------------------------------
// The real interfaces Server.dll handed back. Retail keeps them in .data:0x06dbbd24
// (IServer, aliased from 0x06dbbd5c) and .data:0x06dbbd20 (IChatServer, from
// 0x06dbbd60). IServerImpl::Startup publishes both; Shutdown clears them.
// ---------------------------------------------------------------------------
IServer* g_RealServer = nullptr;
IChatServer* g_RealChatServer = nullptr;

// ---------------------------------------------------------------------------
// Shared helpers. The block writers FUN_06d9a160, FUN_06d9a5f0, FUN_06d9aab0 and the blob
// writer FUN_06d97b00 (shared with channel 2) all do RPCCopyBlock (Payloads.h) and store
// block and length in two payload fields. The three block writers add
// `if (size == 0 || src == 0) return` (their callers carry that test here); FUN_06d97b00
// has none.
// ---------------------------------------------------------------------------

// Helpers local to this file.
namespace
{
    // Inline wcslen; retail does not test the pointer. (Inline strlen is RPCStringLength.)
    unsigned int RPCWideLength(const wchar_t* text) {
        unsigned int length = 0;
        while (text[length] != 0) {
            ++length;
        }
        return length;
    }

    // ===========================================================================
    // Generic marshallers. The argument index is the position in the retail IServer
    // signature (src/include/Server/Pub.h), NOT counting `this`. A shape that serves several
    // packet classes is a template on the class.
    // ===========================================================================

    // payload+0x00 = args[index], by value.
    template<unsigned int index, typename PacketType>
    bool MarshalClientDwordAt(PacketType& packet, const unsigned int* args, unsigned int argCount) {
        PayloadClientDword wire;
        wire.Field_0x00 = args[index];
        return RPCPayloadWrite(packet.Wire, wire);
    }

    // payload+0x00 = the bits of args[index], a float argument passed as its bits.
    template<unsigned int index, typename PacketType>
    bool MarshalClientFloatAt(PacketType& packet, const unsigned int* args, unsigned int argCount) {
        PayloadClientFloat wire;
        BitCopy(wire.Field_0x00, args[index]);
        return RPCPayloadWrite(packet.Wire, wire);
    }

    // payload+0x00 = *(dword*)args[index], where the method takes `uint const&` (Dock's first
    // argument).
    template<unsigned int index, typename PacketType>
    bool MarshalClientDwordByRefAt(PacketType& packet, const unsigned int* args, unsigned int argCount) {
        PayloadClientDword wire;
        wire.Field_0x00 = *reinterpret_cast<const unsigned int*>(args[index]);
        return RPCPayloadWrite(packet.Wire, wire);
    }

    // Nothing is serialized at all. ch3 0x05, 0x10, 0x38, 0x42 -- the whole call is the
    // opcode plus the implicit session.
    bool MarshalClientEmpty(CDAPacket*, const unsigned int*, unsigned int) {
        return true;
    }

    // The first three dwords of the struct args[0] points at, copied straight through, each
    // byte for byte.
    template<typename PacketType>
    bool MarshalClientStructHead(PacketType& packet, const unsigned int* args, unsigned int argCount) {
        const unsigned int* src = reinterpret_cast<const unsigned int*>(args[0]);
        PayloadClientDwordTriple& wire = packet.Wire;
        RPCPayloadWrite(wire.Field_0x00, src[0]);
        RPCPayloadWrite(wire.Field_0x04, src[1]);
        RPCPayloadWrite(wire.Field_0x08, src[2]);
        return true;
    }

    // The same for the four dwords of GFGOODBUY's payload.
    bool MarshalGFGoodBuy(CClientGFGoodBuyPacket& packet, const unsigned int* args,
                          unsigned int argCount) {
        const unsigned int* src = reinterpret_cast<const unsigned int*>(args[0]);
        PayloadClientGFGoodBuy& wire = packet.Wire;
        RPCPayloadWrite(wire.BaseID, src[0]);
        RPCPayloadWrite(wire.Null04, src[1]);
        RPCPayloadWrite(wire.GoodID, src[2]);
        RPCPayloadWrite(wire.Count, src[3]);
        return true;
    }

    // ===========================================================================
    // ch3 0x01 FLPACKET_CLIENT_LOGIN -- sender IServerImpl::Login 0x06d8cc70,
    // receiver caseD_1. IServer slot 18 (+0x48) Login(SLoginInfo const&, uint).
    //
    // The receiver fills a file-static SLoginInfo at .data:0x06dbba38 (not re-entrant in retail
    // either) and passes its address. The wcsncpy caps (0x28 and 0x10 wide characters) and the
    // explicit NUL stores at .data:0x06dbba86 / 0x06dbbaf6 pin the second string to +0xa0 and
    // the flag to +0xc0.
    // ===========================================================================

    LoginInfo g_StaticLoginInfo;   // retail .data:0x06dbba38

    bool MarshalLogin(CClientLoginPacket& packet, const unsigned int* args,
                      unsigned int argCount) {
        const LoginInfo* info = reinterpret_cast<const LoginInfo*>(args[0]);
        // IServerImpl::Login 0x06d8cc70: two unbounded wcscpy calls into a 0x404-byte stack
        // window (to +0x000 and +0x200), the flag byte to +0x400, then 0x402 bytes copied into
        // the payload. Window bytes neither wcscpy reaches are uninitialised in retail; zeroed
        // here.
        PayloadClientLogin wire;
        for (unsigned int i = 0; i < (unsigned int)sizeof(wire); ++i) {
            reinterpret_cast<unsigned char*>(&wire)[i] = 0;
        }
        wcscpy(wire.AccountName, info->AccountName);
        wcscpy(wire.Password, info->Password);
        // Retail reads the single byte at +0xc0.
        wire.CreateFlag = *reinterpret_cast<const unsigned char*>(&info->CreateFlag);
        // Exactly 0x402 bytes; +0x402/+0x403 keep what the constructor left.
        memcpy(&packet.Wire, &wire, 0x402);
        return true;
    }

    bool DeliverLogin(const CClientLoginPacket& packet, IServer* server,
                      unsigned int sessionID) {
        const PayloadClientLogin* wire =
            &packet.Wire;
        // wcsncpy pads with NULs up to the count. Retail never clears the static; bytes not
        // overwritten keep their zero .data image.
        wcsncpy(g_StaticLoginInfo.AccountName, wire->AccountName, 0x28);
        wcsncpy(g_StaticLoginInfo.Password, wire->Password, 0x10);
        // A byte store at +0xc0; the flag's upper three bytes stay as they were.
        *reinterpret_cast<unsigned char*>(&g_StaticLoginInfo.CreateFlag) = wire->CreateFlag;
        // Retail's two explicit terminator stores, +0x4e and +0xbe.
        g_StaticLoginInfo.AccountName[0x27] = 0;
        g_StaticLoginInfo.Password[0x0f] = 0;
        server->Login(g_StaticLoginInfo, sessionID);
        return true;
    }

    // ===========================================================================
    // ch3 0x03 FLPACKET_CLIENT_MUNCOLLISION -- sender 0x06d8d6e0, receiver caseD_3.
    // IServer slot 53 (+0xd4) SPMunitionCollision(SSPMunitionCollisionInfo const&, uint).
    // Identity mapping; the only narrow field is the word at +0x0c on both sides.
    // ===========================================================================
    bool MarshalMunCollision(CClientMunitionCollisionPacket& packet,
                             const unsigned int* args, unsigned int argCount) {
        const SPMunitionCollisionInfo* info = reinterpret_cast<const SPMunitionCollisionInfo*>(args[0]);
        PayloadClientMunCollision wire;
        wire.ProjectileArchID = info->ProjectileArchID;
        wire.AttackerID = info->AttackerID;
        wire.ObjectID = info->ObjectID;
        wire.SubObjID = info->SubObjID;
        wire.Pad_0x0e = 0;
        wire.HitPosX = info->HitPosX;
        wire.HitPosY = info->HitPosY;
        wire.HitPosZ = info->HitPosZ;
        return RPCPayloadWrite(packet.Wire, wire);
    }

    bool DeliverMunCollision(const CClientMunitionCollisionPacket& packet, IServer* server,
                             unsigned int sessionID) {
        const PayloadClientMunCollision& wire = packet.Wire;
        SPMunitionCollisionInfo info;
        info.ProjectileArchID = wire.ProjectileArchID;
        info.AttackerID = wire.AttackerID;
        info.ObjectID = wire.ObjectID;
        info.SubObjID = wire.SubObjID;
        info.Pad_0x0e = 0;
        info.HitPosX = wire.HitPosX;
        info.HitPosY = wire.HitPosY;
        info.HitPosZ = wire.HitPosZ;
        server->SPMunitionCollision(info, sessionID);
        return true;
    }

    // ===========================================================================
    // ch3 0x04 REQUESTLAUNCH / 0x07 ENTERBASE / 0x0b SYSTEM_SWITCH_OUT_COMPLETE /
    // 0x0d EXITBASE / 0x0e ENTERLOCATION / 0x0f EXITLOCATION / 0x13 GFSELECTOBJECT /
    // 0x15 REQSHIPARCH -- one dword, the FIRST argument; the session is the second and is
    // dropped. Receivers push (payload+0x00, sessionID) in that order.
    // ===========================================================================
    bool DeliverPlayerLaunch(const CClientRequestLaunchPacket& packet,
                             IServer* server, unsigned int sessionID) {
        server->PlayerLaunch(packet.Wire.Field_0x00, sessionID);
        return true;
    }
    bool DeliverBaseEnter(const CClientEnterBasePacket& packet, IServer* server,
                          unsigned int sessionID) {
        server->BaseEnter(packet.Wire.Field_0x00, sessionID);
        return true;
    }
    bool DeliverBaseExit(const CClientExitBasePacket& packet, IServer* server,
                         unsigned int sessionID) {
        server->BaseExit(packet.Wire.Field_0x00, sessionID);
        return true;
    }
    bool DeliverLocationEnter(const CClientEnterLocationPacket& packet,
                              IServer* server, unsigned int sessionID) {
        server->LocationEnter(packet.Wire.Field_0x00, sessionID);
        return true;
    }
    bool DeliverLocationExit(const CClientExitLocationPacket& packet, IServer* server,
                             unsigned int sessionID) {
        server->LocationExit(packet.Wire.Field_0x00, sessionID);
        return true;
    }
    bool DeliverSystemSwitchOutComplete(const CClientSystemSwitchOutCompletePacket& packet,
                                        IServer* server, unsigned int sessionID) {
        server->SystemSwitchOutComplete(packet.Wire.Field_0x00, sessionID);
        return true;
    }
    bool DeliverGFObjSelect(const CClientGFSelectObjectPacket& packet,
                            IServer* server, unsigned int sessionID) {
        server->GFObjSelect(packet.Wire.Field_0x00, sessionID);
        return true;
    }
    bool DeliverReqShipArch(const CClientRequestShipArchPacket& packet, IServer* server,
                            unsigned int sessionID) {
        server->ReqShipArch(packet.Wire.Field_0x00, sessionID);
        return true;
    }
    bool DeliverReqSetCash(const CClientRequestSetCashPacket& packet, IServer* server,
                           unsigned int sessionID) {
        server->ReqSetCash((int)packet.Wire.Field_0x00, sessionID);
        return true;
    }
    bool DeliverReqChangeCash(const CClientRequestChangeCashPacket& packet,
                              IServer* server, unsigned int sessionID) {
        server->ReqChangeCash((int)packet.Wire.Field_0x00, sessionID);
        return true;
    }
    bool DeliverReqHullStatus(const CClientRequestHullStatusPacket& packet,
                              IServer* server, unsigned int sessionID) {
        server->ReqHullStatus(packet.Wire.Field_0x00, sessionID);
        return true;
    }
    bool DeliverReqDifficultyScale(const CClientRequestDifficultyScalePacket& packet,
                                   IServer* server, unsigned int sessionID) {
        server->ReqDifficultyScale(packet.Wire.Field_0x00, sessionID);
        return true;
    }

    // ch3 0x35 INTERFACEITEMUSED / 0x41 ABORT_MISSION / 0x45 MISSIONSAVEB / 0x47 RTCDONE --
    // these four take the session FIRST, so retail serializes the SECOND argument and the
    // receiver pushes (sessionID, payload+0x00).
    bool DeliverInterfaceItemUsed(const CClientInterfaceItemUsedPacket& packet,
                                  IServer* server, unsigned int sessionID) {
        server->InterfaceItemUsed(sessionID, packet.Wire.Field_0x00);
        return true;
    }
    bool DeliverAbortMission(const CClientAbortMissionPacket& packet,
                             IServer* server, unsigned int sessionID) {
        server->AbortMission(sessionID, packet.Wire.Field_0x00);
        return true;
    }
    bool DeliverMissionSaveB(const CClientMissionSaveBPacket& packet, IServer* server,
                             unsigned int sessionID) {
        server->MissionSaveB(sessionID, packet.Wire.Field_0x00);
        return true;
    }
    bool DeliverRTCDone(const CClientRTCDonePacket& packet, IServer* server,
                        unsigned int sessionID) {
        server->RTCDone(sessionID, packet.Wire.Field_0x00);
        return true;
    }

    // ===========================================================================
    // ch3 0x05 REQUESTCHARINFO -- sender IServerImpl::CharacterInfoReq 0x06d8cd00 writes
    // NOTHING, and the receiver pushes a literal 0 for the bool. So the bool argument is
    // lost in transit on purpose: retail always asks for the short form over the wire.
    // ch3 0x10 REQUESTCREATESHIP / 0x38 REQUESTNEWCHARINFO / 0x42 SKIP_AUTOSAVE take the
    // session only.
    // ===========================================================================
    bool DeliverCharacterInfoReq(const CClientRequestCharInfoPacket&, IServer* server,
                                 unsigned int sessionID) {
        server->CharacterInfoReq(sessionID, false);
        return true;
    }
    bool DeliverRequestCreateShip(const CClientRequestCreateShipPacket&,
                                  IServer* server, unsigned int sessionID) {
        server->RequestCreateShip(sessionID);
        return true;
    }
    bool DeliverNewCharacterInfoReq(const CClientRequestNewCharInfoPacket&,
                                    IServer* server, unsigned int sessionID) {
        server->NewCharacterInfoReq(sessionID);
        return true;
    }
    bool DeliverCharacterSkipAutosave(const CClientSkipAutosavePacket&,
                                      IServer* server, unsigned int sessionID) {
        server->CharacterSkipAutosave(sessionID);
        return true;
    }

    // ===========================================================================
    // ch3 0x06 SELECTCHARACTER / 0x3a DESTROYCHAR -- the payload IS the CHARACTER_ID, and
    // the receiver hands packet+0x20 straight to the slot.
    //
    // Senders 0x06d8cd60 / 0x06d8ce90 (and 0x06d8db10 for SAVEGAME) call the imported
    // COMMON.DLL CHARACTER_ID::operator= into packet+0x20, no size test in front.
    // ===========================================================================
    bool MarshalCharacterID(CRPCCharacterIDPacket& packet, const unsigned int* args,
                            unsigned int argCount) {
        CharacterID* dst = reinterpret_cast<CharacterID*>(packet.CharacterID);
        *dst = *reinterpret_cast<const CharacterID*>(args[0]);
        return true;
    }

    bool DeliverCharacterSelect(const CClientSelectCharacterPacket& packet,
                                IServer* server, unsigned int sessionID) {
        server->CharacterSelect(*reinterpret_cast<const CharacterID*>(packet.CharacterID), sessionID);
        return true;
    }

    bool DeliverDestroyCharacter(const CClientDestroyCharacterPacket& packet,
                                 IServer* server, unsigned int sessionID) {
        server->DestroyCharacter(*reinterpret_cast<const CharacterID*>(packet.CharacterID), sessionID);
        return true;
    }

    // ===========================================================================
    // ch3 0x08 REQUESTBASEINFO / 0x09 REQUESTLOCATIONINFO -- sender 0x06d8d500 / 0x06d8d550.
    // IServer slots 39 (+0x9c) and 40 (+0xa0), both (uint, uint, bool).
    // ===========================================================================
    template<typename PacketType>
    bool MarshalInfoRequest(PacketType& packet, const unsigned int* args, unsigned int argCount) {
        PayloadClientInfoRequest wire;
        wire.ID = args[0];
        wire.Full = (unsigned char)(args[2] & 0xff);
        wire.Pad_0x05[0] = 0;
        wire.Pad_0x05[1] = 0;
        wire.Pad_0x05[2] = 0;
        return RPCPayloadWrite(packet.Wire, wire);
    }

    bool DeliverBaseInfoRequest(const CClientRequestBaseInfoPacket& packet,
                                IServer* server, unsigned int sessionID) {
        const PayloadClientInfoRequest& wire = packet.Wire;
        server->BaseInfoRequest(wire.ID, sessionID, wire.Full != 0);
        return true;
    }

    bool DeliverLocationInfoRequest(const CClientRequestLocationInfoPacket& packet,
                                    IServer* server, unsigned int sessionID) {
        const PayloadClientInfoRequest& wire = packet.Wire;
        server->LocationInfoRequest(wire.ID, sessionID, wire.Full != 0);
        return true;
    }

    // ===========================================================================
    // ch3 0x0c OBJCOLLISION -- sender 0x06d8d7b0, receiver caseD_c. The halves of
    // SSPObjCollisionInfo are swapped on the wire and swapped back on arrival.
    // ===========================================================================
    bool MarshalObjCollision(CClientObjectCollisionPacket& packet,
                             const unsigned int* args, unsigned int argCount) {
        const SPObjCollisionInfo* info = reinterpret_cast<const SPObjCollisionInfo*>(args[0]);
        PayloadClientObjCollision wire;
        wire.ObjectID = info->TargetID;
        wire.SubObjID = info->TargetSubObjID;
        wire.Pad_0x06 = 0;
        wire.TargetObjectID = info->SourceID;
        wire.TargetSubObjID = info->SourceSubObjID;
        wire.Pad_0x0e = 0;
        wire.DamageBits = info->DamageBits;
        return RPCPayloadWrite(packet.Wire, wire);
    }

    bool DeliverObjCollision(const CClientObjectCollisionPacket& packet, IServer* server,
                             unsigned int sessionID) {
        const PayloadClientObjCollision& wire = packet.Wire;
        SPObjCollisionInfo info;
        info.SourceID = wire.TargetObjectID;
        info.SourceSubObjID = wire.TargetSubObjID;
        info.Pad_0x06 = 0;
        info.TargetID = wire.ObjectID;
        info.TargetSubObjID = wire.SubObjID;
        info.Pad_0x0e = 0;
        info.DamageBits = wire.DamageBits;
        server->SPObjCollision(info, sessionID);
        return true;
    }

    // ===========================================================================
    // ch3 0x3d BADLANDSOBJCOLLISION -- sender 0x06d8d760, receiver caseD_3d. Same idea,
    // a three-field rotation.
    // ===========================================================================
    bool MarshalBadLandsObjCollision(CClientBadlandsObjectCollisionPacket& packet,
                                     const unsigned int* args, unsigned int argCount) {
        const SPBadLandsObjCollisionInfo* info =
            reinterpret_cast<const SPBadLandsObjCollisionInfo*>(args[0]);
        PayloadClientBadLandsObjCollision wire;
        wire.ObjectID = info->ObjectID;
        wire.SubObjID = info->SubObjID;
        wire.Pad_0x06 = 0;
        wire.BadLandsObjID = info->BadLandsObjID;
        return RPCPayloadWrite(packet.Wire, wire);
    }

    bool DeliverBadLandsObjCollision(const CClientBadlandsObjectCollisionPacket& packet,
                                     IServer* server, unsigned int sessionID) {
        const PayloadClientBadLandsObjCollision& wire = packet.Wire;
        SPBadLandsObjCollisionInfo info;
        info.BadLandsObjID = wire.BadLandsObjID;
        info.ObjectID = wire.ObjectID;
        info.SubObjID = wire.SubObjID;
        info.Pad_0x0a = 0;
        server->SPBadLandsObjCollision(info, sessionID);
        return true;
    }

    // ===========================================================================
    // ch3 0x11 GFGOODSELL / 0x12 GFGOODBUY / 0x3c GFGOODVAPORIZED -- straight struct-head
    // copies of three, four and three dwords. IServer slots 46 (+0xb8), 45 (+0xb4) and
    // 42 (+0xa8). Retail never shows the total size of SGFGoodSellInfo / SGFGoodVaporizedInfo
    // (hence no static_assert); only these three dwords travel.
    // ===========================================================================
    bool DeliverGFGoodSell(const CClientGFGoodSellPacket& packet, IServer* server,
                           unsigned int sessionID) {
        const PayloadClientDwordTriple& wire = packet.Wire;
        GFGoodSellInfo info;
        info.BaseID = wire.Field_0x00;
        info.GoodID = wire.Field_0x04;
        info.Count = wire.Field_0x08;
        server->GFGoodSell(info, sessionID);
        return true;
    }

    bool DeliverGFGoodVaporized(const CClientGFGoodVaporizedPacket& packet,
                                IServer* server, unsigned int sessionID) {
        const PayloadClientDwordTriple& wire = packet.Wire;
        GFGoodVaporizedInfo info;
        info.Field_0x00 = wire.Field_0x00;
        info.Field_0x04 = wire.Field_0x04;
        info.Field_0x08 = wire.Field_0x08;
        server->GFGoodVaporized(info, sessionID);
        return true;
    }

    bool DeliverGFGoodBuy(const CClientGFGoodBuyPacket& packet, IServer* server,
                          unsigned int sessionID) {
        const PayloadClientGFGoodBuy& wire = packet.Wire;
        GFGoodBuyInfo info;
        info.BaseID = wire.BaseID;
        info.Null04 = wire.Null04;
        info.GoodID = wire.GoodID;
        info.Count = wire.Count;
        server->GFGoodBuy(info, sessionID);
        return true;
    }

    // ===========================================================================
    // ch3 0x14 MISSIONRESPONSE -- sender 0x06d8da80, IServer slot 43 (+0xac).
    // ===========================================================================
    bool MarshalMissionResponse(CClientMissionResponsePacket& packet,
                                const unsigned int* args, unsigned int argCount) {
        PayloadClientMissionResponse wire;
        wire.OfferID = args[0];
        wire.OfferKind = args[1];
        wire.Accepted = (unsigned char)(args[2] & 0xff);
        wire.Pad_0x09[0] = 0;
        wire.Pad_0x09[1] = 0;
        wire.Pad_0x09[2] = 0;
        return RPCPayloadWrite(packet.Wire, wire);
    }

    bool DeliverMissionResponse(const CClientMissionResponsePacket& packet,
                                IServer* server, unsigned int sessionID) {
        const PayloadClientMissionResponse& wire = packet.Wire;
        server->MissionResponse(wire.OfferID, wire.OfferKind, wire.Accepted, sessionID);
        return true;
    }

    // ===========================================================================
    // ch3 0x18 REQADDITEM / 0x1a REQMODIFYITEM -- senders 0x06d8d230 / 0x06d8d300 plus the
    // string writers FUN_06d9a160 / FUN_06d9a5f0. IServer slots 30 (+0x78) and 32 (+0x80).
    // The packet owns the hardpoint copy, so both are self-contained and get a destructor.
    // ===========================================================================
    bool MarshalReqAddItem(CClientRequestAddItemPacket& packet, const unsigned int* args,
                           unsigned int argCount) {
        const char* hardpoint = reinterpret_cast<const char*>(args[1]);
        const unsigned int length = RPCStringLength(hardpoint) + 1;
        PayloadClientReqAddItem wire;
        wire.ArchID = args[0];
        wire.Count = (int)args[2];
        wire.HardpointSize = 0;
        wire.Health = *reinterpret_cast<const float*>(&args[3]);
        wire.Mounted = (unsigned char)(args[4] & 0xff);
        wire.Pad_0x11[0] = 0;
        wire.Pad_0x11[1] = 0;
        wire.Pad_0x11[2] = 0;
        // FUN_06d9a160(hardpoint, strlen + 1), with its own guard.
        wire.Hardpoint = nullptr;
        if (length != 0 && hardpoint != nullptr) {
            wire.Hardpoint = static_cast<char*>(RPCCopyBlock(hardpoint, length));
            wire.HardpointSize = length;
        }
        return RPCPayloadWrite(packet.Wire, wire);
    }

    bool DeliverReqAddItem(const CClientRequestAddItemPacket& packet, IServer* server,
                           unsigned int sessionID) {
        const PayloadClientReqAddItem& wire = packet.Wire;
        server->ReqAddItem(wire.ArchID, wire.Hardpoint, wire.Count, wire.Health,
                           wire.Mounted, sessionID);
        return true;
    }

    bool MarshalReqModifyItem(CClientRequestModifyItemPacket& packet,
                              const unsigned int* args, unsigned int argCount) {
        const char* hardpoint = reinterpret_cast<const char*>(args[1]);
        const unsigned int length = RPCStringLength(hardpoint) + 1;
        PayloadClientReqModifyItem wire;
        wire.Count = (int)args[2];
        wire.HardpointSize = 0;
        wire.EquipID = args[0] & 0xffff;
        wire.Health = *reinterpret_cast<const float*>(&args[3]);
        wire.Mounted = (unsigned char)(args[4] & 0xff);
        wire.Pad_0x11[0] = 0;
        wire.Pad_0x11[1] = 0;
        wire.Pad_0x11[2] = 0;
        // FUN_06d9a5f0(hardpoint, strlen + 1), with its own guard.
        wire.Hardpoint = nullptr;
        if (length != 0 && hardpoint != nullptr) {
            wire.Hardpoint = static_cast<char*>(RPCCopyBlock(hardpoint, length));
            wire.HardpointSize = length;
        }
        return RPCPayloadWrite(packet.Wire, wire);
    }

    bool DeliverReqModifyItem(const CClientRequestModifyItemPacket& packet,
                              IServer* server, unsigned int sessionID) {
        const PayloadClientReqModifyItem& wire = packet.Wire;
        // Retail reads payload+0x08 as a word, not the dword the sender wrote.
        server->ReqModifyItem((unsigned short)(wire.EquipID & 0xffff), wire.Hardpoint, wire.Count,
                              wire.Health, wire.Mounted, sessionID);
        return true;
    }

    // ===========================================================================
    // ch3 0x19 REQREMOVEITEM -- sender 0x06d8d2b0, IServer slot 31 (+0x7c).
    // The sender zero-extends the ushort into a dword; the receiver reads it back as a word.
    // ===========================================================================
    bool MarshalReqRemoveItem(CClientRequestRemoveItemPacket& packet,
                              const unsigned int* args, unsigned int argCount) {
        PayloadClientReqRemoveItem wire;
        wire.EquipID = args[0] & 0xffff;
        wire.Count = args[1];
        return RPCPayloadWrite(packet.Wire, wire);
    }

    bool DeliverReqRemoveItem(const CClientRequestRemoveItemPacket& packet,
                              IServer* server, unsigned int sessionID) {
        const PayloadClientReqRemoveItem& wire = packet.Wire;
        server->ReqRemoveItem((unsigned short)(wire.EquipID & 0xffff), (int)wire.Count, sessionID);
        return true;
    }

    // ===========================================================================
    // ch3 0x1e SAVEGAME -- sender 0x06d8db10 plus the wide-string writer FUN_06d9aab0.
    // IServer slot 58 (+0xe8). The packet owns the description copy.
    // ===========================================================================
    bool MarshalSaveGame(CClientSaveGamePacket& packet, const unsigned int* args,
                         unsigned int argCount) {
        // CHARACTER_ID::operator= into packet+0x20, as MarshalCharacterID does.
        CharacterID* dst = reinterpret_cast<CharacterID*>(packet.Wire.CharID);
        *dst = *reinterpret_cast<const CharacterID*>(args[0]);
        // wcslen with no pointer test, then FUN_06d9aab0(description, wcslen + 1) with its own
        // guard.
        const wchar_t* description = reinterpret_cast<const wchar_t*>(args[1]);
        const unsigned int count = RPCWideLength(description) + 1;
        wchar_t* block = nullptr;
        unsigned int storedCount = 0;
        if (count != 0 && description != nullptr) {
            block = static_cast<wchar_t*>(RPCCopyBlock(description, count * 2));
            storedCount = count;
        }
        packet.Wire.Description = block;
        packet.Wire.DescriptionCount = storedCount;
        return true;
    }

    bool DeliverSaveGame(const CClientSaveGamePacket& packet, IServer* server,
                         unsigned int sessionID) {
        const wchar_t* description = packet.Wire.Description;
        server->SaveGame(*reinterpret_cast<const CharacterID*>(packet.Wire.CharID), description, sessionID);
        return true;
    }

    // ===========================================================================
    // ch3 0x20 MINEASTEROID -- sender 0x06d8dcf0, IServer slot 62 (+0xf8). The receiver
    // rebuilds the Vector on its own stack between the first and the last three dwords.
    // ===========================================================================
    bool MarshalMineAsteroid(CClientMineAsteroidPacket& packet,
                             const unsigned int* args, unsigned int argCount) {
        const Vector* position = reinterpret_cast<const Vector*>(args[1]);
        PayloadClientMineAsteroid wire;
        wire.SystemID = args[0];
        wire.PositionX = position->x;
        wire.PositionY = position->y;
        wire.PositionZ = position->z;
        wire.LootID = args[2];
        wire.SecondaryLoot = args[3];
        wire.Quantity = args[4];
        return RPCPayloadWrite(packet.Wire, wire);
    }

    bool DeliverMineAsteroid(const CClientMineAsteroidPacket& packet, IServer* server,
                             unsigned int sessionID) {
        const PayloadClientMineAsteroid& wire = packet.Wire;
        const Vector position = {wire.PositionX, wire.PositionY, wire.PositionZ};
        server->MineAsteroid(wire.SystemID, position, wire.LootID, wire.SecondaryLoot,
                             wire.Quantity, sessionID);
        return true;
    }

    // ===========================================================================
    // ch3 0x24 DOCK -- sender 0x06d8dbb0 dereferences its FIRST argument (uint const&).
    // IServer slot 91 (+0x16c) Dock(uint const&, uint const&); the receiver passes
    // packet+0x20 for the first and the ADDRESS of its own session local for the second.
    // ===========================================================================
    bool DeliverDock(const CClientDockPacket& packet, IServer* server,
                     unsigned int sessionID) {
        server->Dock(packet.Wire.Field_0x00, sessionID);
        return true;
    }

    // ===========================================================================
    // ch3 0x27 TRADERESPONSE -- sender 0x06d8dad0 via FUN_06d97b00 (length first, block
    // second). IServer slot 44 (+0xb0) TradeResponse(uchar const*, int, uint).
    // ===========================================================================
    bool MarshalTradeResponse(CClientTradeResponsePacket& packet,
                              const unsigned int* args, unsigned int argCount) {
        PayloadClientBlob wire;
        wire.Size = args[1];
        // FUN_06d97b00: bare operator new(len) and the copy, no guard at all.
        wire.Buffer = RPCCopyBlock(reinterpret_cast<const void*>(args[0]), args[1]);
        return RPCPayloadWrite(packet.Wire, wire);
    }

    bool DeliverTradeResponse(const CClientTradeResponsePacket& packet,
                              IServer* server, unsigned int sessionID) {
        const PayloadClientBlob& wire = packet.Wire;
        server->TradeResponse(static_cast<const unsigned char*>(wire.Buffer), (int)wire.Size, sessionID);
        return true;
    }

    // ===========================================================================
    // ch3 0x2b CARGOSCAN -- sender 0x06d8ebd0 dereferences both `uint const&` arguments.
    // IServer slot 65 (+0x104); the receiver passes packet+0x20 and packet+0x24 as the two
    // references, so the packet's own storage backs them.
    // ===========================================================================
    bool MarshalSPScanCargo(CClientCargoScanPacket& packet, const unsigned int* args,
                            unsigned int argCount) {
        PayloadClientScanCargo wire;
        wire.ScannerID = *reinterpret_cast<const unsigned int*>(args[0]);
        wire.TargetID = *reinterpret_cast<const unsigned int*>(args[1]);
        return RPCPayloadWrite(packet.Wire, wire);
    }

    bool DeliverSPScanCargo(const CClientCargoScanPacket& packet, IServer* server,
                            unsigned int sessionID) {
        const PayloadClientScanCargo* wire =
            &packet.Wire;
        server->SPScanCargo(wire->ScannerID, wire->TargetID, sessionID);
        return true;
    }

    // ===========================================================================
    // ch3 0x2f SETMANEUVER -- sender 0x06d8e670, IServer slot 66 (+0x108)
    // SetManeuver(uint Session, XSetManeuver const&): the session comes FIRST.
    // ===========================================================================
    bool MarshalSetManeuver(CClientSetManeuverPacket& packet,
                            const unsigned int* args, unsigned int argCount) {
        const SetManeuverInfo* info = reinterpret_cast<const SetManeuverInfo*>(args[1]);
        PayloadClientDwordTriple wire;
        wire.Field_0x00 = info->ShipFrom;
        wire.Field_0x04 = info->ObjectID;
        wire.Field_0x08 = info->ManeuverID;
        return RPCPayloadWrite(packet.Wire, wire);
    }

    bool DeliverSetManeuver(const CClientSetManeuverPacket& packet, IServer* server,
                            unsigned int sessionID) {
        const PayloadClientDwordTriple& wire = packet.Wire;
        SetManeuverInfo info;
        info.ShipFrom = wire.Field_0x00;
        info.ObjectID = wire.Field_0x04;
        info.ManeuverID = wire.Field_0x08;
        server->SetManeuver(sessionID, info);
        return true;
    }

    // ===========================================================================
    // ch3 0x31 REQUEST_EVENT / 0x32 REQUEST_CANCEL -- senders 0x06d8eaf0 / 0x06d8eb60,
    // IServer slots 60 (+0xf0) and 61 (+0xf4). Retail truncates the int event type and the
    // trailing ulong to one byte each on the way out and extends them back on the way in.
    // ===========================================================================
    bool MarshalRequestEvent(CClientRequestEventPacket& packet,
                             const unsigned int* args, unsigned int argCount) {
        PayloadClientRequestEvent wire;
        wire.EventType = (unsigned char)(args[0] & 0xff);
        wire.Pad_0x01[0] = 0;
        wire.Pad_0x01[1] = 0;
        wire.Pad_0x01[2] = 0;
        wire.ShipID = args[1];
        wire.TargetID = args[2];
        wire.SecondID = args[3];
        wire.Flag = (unsigned char)(args[4] & 0xff);
        wire.Pad_0x11[0] = 0;
        wire.Pad_0x11[1] = 0;
        wire.Pad_0x11[2] = 0;
        return RPCPayloadWrite(packet.Wire, wire);
    }

    bool DeliverRequestEvent(const CClientRequestEventPacket& packet,
                             IServer* server, unsigned int sessionID) {
        const PayloadClientRequestEvent& wire = packet.Wire;
        server->RequestEvent((int)wire.EventType, wire.ShipID, wire.TargetID, wire.SecondID,
                             (unsigned long)wire.Flag, sessionID);
        return true;
    }

    bool MarshalRequestCancel(CClientRequestCancelPacket& packet,
                              const unsigned int* args, unsigned int argCount) {
        PayloadClientRequestCancel wire;
        wire.EventType = (unsigned char)(args[0] & 0xff);
        wire.Pad_0x01[0] = 0;
        wire.Pad_0x01[1] = 0;
        wire.Pad_0x01[2] = 0;
        wire.ShipID = args[1];
        wire.TargetID = args[2];
        wire.Field_0x0c = (unsigned char)(args[3] & 0xff);
        wire.Pad_0x0d[0] = 0;
        wire.Pad_0x0d[1] = 0;
        wire.Pad_0x0d[2] = 0;
        return RPCPayloadWrite(packet.Wire, wire);
    }

    bool DeliverRequestCancel(const CClientRequestCancelPacket& packet,
                              IServer* server, unsigned int sessionID) {
        const PayloadClientRequestCancel& wire = packet.Wire;
        server->RequestCancel((int)wire.EventType, wire.ShipID, wire.TargetID,
                              (unsigned long)wire.Field_0x0c, sessionID);
        return true;
    }

    // ===========================================================================
    // ch3 0x37 COMMCOMPLETE -- sender 0x06d8dd70, IServer slot 63 (+0xfc). The slot takes four
    // payload values and no session id.
    // ===========================================================================
    bool MarshalCommComplete(CClientCommCompletePacket& packet,
                             const unsigned int* args, unsigned int argCount) {
        PayloadClientCommComplete wire;
        wire.SenderID = args[0];
        wire.ReceiverID = args[1];
        wire.MsgID = args[2];
        wire.Result = args[3];
        return RPCPayloadWrite(packet.Wire, wire);
    }

    bool DeliverCommComplete(const CClientCommCompletePacket& packet, IServer* server,
                             unsigned int) {
        const PayloadClientCommComplete& wire = packet.Wire;
        server->CommComplete(wire.SenderID, wire.ReceiverID, wire.MsgID, (CommResult)wire.Result);
        return true;
    }

    // ===========================================================================
    // ch3 0x39 CREATENEWCHAR -- sender 0x06d8cdf0, IServer slot 22 (+0x58). As with LOGIN,
    // retail's receiver fills a file-static SCreateCharacterInfo (.data:0x06dbbb10) and
    // passes its address.
    // ===========================================================================
    CreateCharacterInfo g_StaticCreateCharacterInfo;   // retail .data:0x06dbbb10

    bool MarshalCreateNewCharacter(CClientCreateNewCharacterPacket& packet,
                                   const unsigned int* args, unsigned int argCount) {
        const CreateCharacterInfo* info = reinterpret_cast<const CreateCharacterInfo*>(args[0]);
        // wcsncpy of 0x40 wide characters out of the 0x18-character Name, as retail asks (it
        // stops at the first NUL and pads); all 0x90 payload bytes are written.
        PayloadClientCreateNewChar wire;
        wcsncpy(wire.Name, info->Name, 0x40);
        wire.FactionID = info->FactionID;
        wire.BaseID = info->BaseID;
        wire.PackageID = info->PackageID;
        wire.PilotID = info->PilotID;
        wire.Name[0x3f] = 0;
        return RPCPayloadWrite(packet.Wire, wire);
    }

    bool DeliverCreateNewCharacter(const CClientCreateNewCharacterPacket& packet,
                                   IServer* server, unsigned int sessionID) {
        const PayloadClientCreateNewChar& wire = packet.Wire;
        // Retail quirk: unbounded wcscpy into the static's Name, no clearing; the four dwords
        // stored after it overwrite whatever a long name spilled into them.
        wcscpy(g_StaticCreateCharacterInfo.Name, wire.Name);
        g_StaticCreateCharacterInfo.FactionID = wire.FactionID;
        g_StaticCreateCharacterInfo.BaseID = wire.BaseID;
        g_StaticCreateCharacterInfo.PackageID = wire.PackageID;
        g_StaticCreateCharacterInfo.PilotID = wire.PilotID;
        server->CreateNewCharacter(g_StaticCreateCharacterInfo, sessionID);
        return true;
    }

    // ===========================================================================
    // ch3 0x3e LAUNCHCOMPLETE / 0x43 JUMPINCOMPLETE -- senders 0x06d8d8e0 / 0x06d8d930,
    // IServer slots 49 (+0xc4) and 50 (+0xc8). Both arguments travel; no session is appended.
    // ===========================================================================
    bool MarshalLaunchComplete(CClientLaunchCompletePacket& packet, const unsigned int* args,
                               unsigned int argCount) {
        PayloadClientLaunchComplete wire;
        wire.BaseObjID = args[0];
        wire.ShipID = args[1];
        return RPCPayloadWrite(packet.Wire, wire);
    }

    bool MarshalJumpInComplete(CClientJumpInCompletePacket& packet, const unsigned int* args,
                               unsigned int argCount) {
        PayloadClientJumpInComplete wire;
        wire.SystemID = args[0];
        wire.ShipID = args[1];
        return RPCPayloadWrite(packet.Wire, wire);
    }

    bool DeliverLaunchComplete(const CClientLaunchCompletePacket& packet,
                               IServer* server, unsigned int) {
        const PayloadClientLaunchComplete& wire = packet.Wire;
        server->LaunchComplete(wire.BaseObjID, wire.ShipID);
        return true;
    }

    bool DeliverJumpInComplete(const CClientJumpInCompletePacket& packet,
                               IServer* server, unsigned int) {
        const PayloadClientJumpInComplete& wire = packet.Wire;
        server->JumpInComplete(wire.SystemID, wire.ShipID);
        return true;
    }

    // ===========================================================================
    // ch3 0x3f HAIL -- sender 0x06d8d980, IServer slot 51 (+0xcc). All three arguments
    // travel; no session is appended.
    // ===========================================================================
    bool MarshalHail(CClientHailPacket& packet, const unsigned int* args,
                     unsigned int argCount) {
        PayloadClientHail wire;
        wire.ShipID = args[0];
        wire.TargetID = args[1];
        wire.SystemID = args[2];
        return RPCPayloadWrite(packet.Wire, wire);
    }

    bool DeliverHail(const CClientHailPacket& packet, IServer* server, unsigned int) {
        const PayloadClientHail& wire = packet.Wire;
        server->Hail(wire.ShipID, wire.TargetID, wire.SystemID);
        return true;
    }

    // ===========================================================================
    // ch3 0x40 REQUEST_USE_ITEM -- sender 0x06d8ec20, IServer slot 56 (+0xe0). Identity
    // mapping of SSPUseItem.
    // ===========================================================================
    bool MarshalSPRequestUseItem(CClientRequestUseItemPacket& packet,
                                 const unsigned int* args, unsigned int argCount) {
        const SPUseItem* info = reinterpret_cast<const SPUseItem*>(args[0]);
        PayloadClientUseItem wire;
        wire.ObjectID = info->ObjectID;
        wire.ItemID = info->ItemID;
        wire.Count = info->Count;
        return RPCPayloadWrite(packet.Wire, wire);
    }

    bool DeliverSPRequestUseItem(const CClientRequestUseItemPacket& packet,
                                 IServer* server, unsigned int sessionID) {
        const PayloadClientUseItem& wire = packet.Wire;
        SPUseItem info;
        info.ObjectID = wire.ObjectID;
        info.ItemID = wire.ItemID;
        info.Count = wire.Count;
        server->SPRequestUseItem(info, sessionID);
        return true;
    }

    // ===========================================================================
    // ch3 0x44 REQINVINCIBILITY -- sender 0x06d8ec80, IServer slot 57 (+0xe4). The sender
    // crosses the two byte arguments (reason at +0x04, bool at +0x05) and the receiver
    // crosses them back, which is what tells the two bytes apart.
    // ===========================================================================
    bool MarshalSPRequestInvincibility(CClientRequestInvincibilityPacket& packet,
                                       const unsigned int* args, unsigned int argCount) {
        PayloadClientInvincibility wire;
        wire.ShipID = args[0];
        wire.Reason = (unsigned char)(args[2] & 0xff);
        wire.Invincible = (unsigned char)(args[1] & 0xff);
        wire.Pad_0x06[0] = 0;
        wire.Pad_0x06[1] = 0;
        return RPCPayloadWrite(packet.Wire, wire);
    }

    bool DeliverSPRequestInvincibility(const CClientRequestInvincibilityPacket& packet,
                                       IServer* server, unsigned int sessionID) {
        const PayloadClientInvincibility& wire = packet.Wire;
        server->SPRequestInvincibility(wire.ShipID, wire.Invincible,
                                       (InvincibilityReason)wire.Reason, sessionID);
        return true;
    }

    // ===========================================================================
    // The six debug-only channel-3 types. Retail registers them but release has no sender; the
    // dispatcher answers each with an FDUMP naming retail's source file and line.
    // ===========================================================================
    const char* const g_ServerPacketHandlerFile =
        "E:\\FL\\Scratch\\Source\\Network\\FLServerPacketHandler.cpp";

    // DACOM FDUMP via import .rdata:06db311c, severity 0x100001, format .rdata:06db389c (no
    // trailing newline), file string .rdata:06db38b4.
    bool ReportDebugPacket(int line, const char* message) {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s", g_ServerPacketHandlerFile, line, message);
        return false;
    }

    bool DeliverDbgCreateShip(const CClientDebugCreateShipPacket&, IServer*,
                              unsigned int) {
        return ReportDebugPacket(0x26a, "FLPACKET_CLIENT_DBGCREATESHIP encountered in release mode");
    }
    bool DeliverDbgLoadSystem(const CClientDebugLoadSystemPacket&, IServer*,
                              unsigned int) {
        return ReportDebugPacket(0x217, "FLPACKET_CLIENT_DBGLOADSYSTEM encountered in release mode");
    }
    bool DeliverDbgDestroyObject(const CClientDebugDestroyObjectPacket&, IServer*,
                                 unsigned int) {
        return ReportDebugPacket(0x1e4, "FLPACKET_CLIENT_DBGDESTROYOBJECT encountered in Final Release mode");
    }
    bool DeliverDbgConsole(const CClientDebugConsolePacket&, IServer*, unsigned int) {
        return ReportDebugPacket(0x204, "FLPACKET_CLIENT_DBGCONSOLE encountered in release mode");
    }
    bool DeliverDbgFreeSystem(const CClientDebugFreeSystemPacket&, IServer*,
                              unsigned int) {
        return ReportDebugPacket(0x227, "FLPACKET_CLIENT_DBGFREESYSTEM encountered in release mode");
    }
    bool DeliverDbgRelocateShip(const CClientDebugRelocateShipPacket&, IServer*,
                                unsigned int) {
        return ReportDebugPacket(0x1f5, "FLPACKET_CLIENT_DBGRELOCATE_SHIP encountered in Final Release mode");
    }

    // ===========================================================================
    // The three container types, closed by the serializer in Containers.{h,cpp}.
    //
    // 0x16 REQEQUIPMENT  -- sender IServerImpl::ReqEquipment       (0x06d8cf90)
    //                       receiver FUN_06d87ec0, IServer slot 28 (+0x70)
    // 0x17 REQCARGO      -- sender IServerImpl::ReqCargo           (0x06d8d0e0)
    //                       receiver FUN_06d880a0, IServer slot 29 (+0x74)
    // 0x36 REQCOLLISIONGROUPS
    //                    -- sender IServerImpl::ReqCollisionGroups (0x06d8cf50)
    //                       receiver FUN_06d8f7d0, IServer slot 27 (+0x6c)
    //
    // The two REQ*EQUIPMENT senders differ only in the opcode they allocate, their receivers
    // only in the IServer slot they call (+0x70 vs +0x74). Registry sizes: REQEQUIPMENT and
    // REQCARGO 0x24 (payload = the handle pointer), REQCOLLISIONGROUPS 0x2c (payload 0x0c = the
    // std::list header itself). Each case pushes one container reference plus the session id.
    //
    // Both containers are the real Common types: retail imports the EquipDesc ctor, setters,
    // make_internal and is_internal by name (.rdata:06db3004, 06db3070..06db308c, 06db30d8)
    // and std::list<EquipDesc>::_Buynode (06db30ac). See docs/re/rpclocal.md.
    // ===========================================================================

    // args[0] is the caller's EquipDescList, whose node chain is walked directly.
    bool MarshalReqEquipmentCommon(CRPCEquipListPacket& packet, const unsigned int* args,
                                   unsigned int argCount) {
        const EquipDescList& source = *reinterpret_cast<const EquipDescList*>(args[0]);

        // The local handle is filled, deep-copied into the packet (FUN_06d8fa90) and destroyed
        // (FUN_06d91340), also on a throw.
        RPCEquipWireHandle handle;
        RPCEquipHandleFromList(&handle, source);
        packet.AssignEquipHandle(&handle);
        return true;
    }

    bool DeliverReqEquipmentCommon(const CRPCEquipListPacket& packet, IServer* server,
                                   unsigned int sessionID, bool cargo) {
        // Retail FUN_06d87ec0: an empty EquipDescList, then the handle (FUN_06d95d20 fills
        // it), the list refilled from it, one IServer call, and both destroyed in reverse order
        // (also on a throw).
        EquipDescList list;
        RPCEquipWireHandle handle;
        packet.ExtractEquipHandle(&handle);
        RPCEquipListFromHandle(list, &handle);

        if (cargo) {
            server->ReqCargo(list, sessionID);
        } else {
            server->ReqEquipment(list, sessionID);
        }

        return true;
    }

    bool DeliverReqEquipment(const CClientRequestEquipmentPacket& packet, IServer* server,
                             unsigned int sessionID) {
        return DeliverReqEquipmentCommon(packet, server, sessionID, false);
    }

    bool DeliverReqCargo(const CClientRequestCargoPacket& packet, IServer* server,
                         unsigned int sessionID) {
        return DeliverReqEquipmentCommon(packet, server, sessionID, true);
    }

    // 0x36 REQCOLLISIONGROUPS. Retail's sender splices the caller's list into the payload with
    // FUN_06d8f710; its receiver passes packet+0x20, because the payload is the list object.
    bool MarshalReqCollisionGroups(CClientRequestCollisionGroupsPacket& packet,
                                   const unsigned int* args, unsigned int argCount) {
        const std::list<CollisionGroupDesc>& source =
            *reinterpret_cast<const std::list<CollisionGroupDesc>*>(args[0]);

        // Walks the caller's list directly into the list the packet constructor built; each
        // value travels as 8 raw bytes.
        packet.AssignGroups(source);                                       // FUN_06d8f710
        return true;
    }

    bool DeliverReqCollisionGroups(const CClientRequestCollisionGroupsPacket& packet,
                                   IServer* server, unsigned int sessionID) {
        // Retail passes the payload's address as the list reference. The port's std::list is
        // its own toolchain's container, so the node chain is copied into one first (as the
        // create-object header does, retail's inline copy at 06d8505c).
        std::list<CollisionGroupDesc> groups;
        RPCCollisionGroupListFromWire(groups, &packet.Wire);
        server->ReqCollisionGroups(groups, sessionID);
        return true;
    }
} // namespace

// ===========================================================================
// The channel-3 table. Ordered by opcode, not by the retail registrator's order.
// ===========================================================================
const RPCServerBoundCodec g_ClientPacketCodecs[] = {
    { PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_LOGIN), "FLPACKET_CLIENT_LOGIN",                      0x404,
      RPCMarshalAs<MarshalLogin>,                  RPCDeliverToServerAs<DeliverLogin> },
    { PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_MUNCOLLISION), "FLPACKET_CLIENT_MUNCOLLISION",               0x1c,
      RPCMarshalAs<MarshalMunCollision>,           RPCDeliverToServerAs<DeliverMunCollision> },
    { PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_REQUESTLAUNCH), "FLPACKET_CLIENT_REQUESTLAUNCH",              0x04,
      RPCMarshalAs<MarshalClientDwordAt<0, CClientRequestLaunchPacket>>,
      RPCDeliverToServerAs<DeliverPlayerLaunch> },
    { PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_REQUESTCHARINFO), "FLPACKET_CLIENT_REQUESTCHARINFO",            0x00,
      MarshalClientEmpty,                             RPCDeliverToServerAs<DeliverCharacterInfoReq> },
    { PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_SELECTCHARACTER), "FLPACKET_CLIENT_SELECTCHARACTER",            0x200,
      RPCMarshalAs<MarshalCharacterID>,            RPCDeliverToServerAs<DeliverCharacterSelect> },
    { PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_ENTERBASE), "FLPACKET_CLIENT_ENTERBASE",                  0x04,
      RPCMarshalAs<MarshalClientDwordAt<0, CClientEnterBasePacket>>,
      RPCDeliverToServerAs<DeliverBaseEnter> },
    { PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_REQUESTBASEINFO), "FLPACKET_CLIENT_REQUESTBASEINFO",            0x08,
      RPCMarshalAs<MarshalInfoRequest<CClientRequestBaseInfoPacket>>,
      RPCDeliverToServerAs<DeliverBaseInfoRequest> },
    { PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_REQUESTLOCATIONINFO), "FLPACKET_CLIENT_REQUESTLOCATIONINFO",        0x08,
      RPCMarshalAs<MarshalInfoRequest<CClientRequestLocationInfoPacket>>,
      RPCDeliverToServerAs<DeliverLocationInfoRequest> },
    { PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_SYSTEM_SWITCH_OUT_COMPLETE), "FLPACKET_CLIENT_SYSTEM_SWITCH_OUT_COMPLETE", 0x04,
      RPCMarshalAs<MarshalClientDwordAt<0, CClientSystemSwitchOutCompletePacket>>,
      RPCDeliverToServerAs<DeliverSystemSwitchOutComplete> },
    { PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_OBJCOLLISION), "FLPACKET_CLIENT_OBJCOLLISION",               0x14,
      RPCMarshalAs<MarshalObjCollision>,           RPCDeliverToServerAs<DeliverObjCollision> },
    { PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_EXITBASE), "FLPACKET_CLIENT_EXITBASE",                   0x04,
      RPCMarshalAs<MarshalClientDwordAt<0, CClientExitBasePacket>>,
      RPCDeliverToServerAs<DeliverBaseExit> },
    { PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_ENTERLOCATION), "FLPACKET_CLIENT_ENTERLOCATION",              0x04,
      RPCMarshalAs<MarshalClientDwordAt<0, CClientEnterLocationPacket>>,
      RPCDeliverToServerAs<DeliverLocationEnter> },
    { PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_EXITLOCATION), "FLPACKET_CLIENT_EXITLOCATION",               0x04,
      RPCMarshalAs<MarshalClientDwordAt<0, CClientExitLocationPacket>>,
      RPCDeliverToServerAs<DeliverLocationExit> },
    { PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_REQUESTCREATESHIP), "FLPACKET_CLIENT_REQUESTCREATESHIP",          0x00,
      MarshalClientEmpty,                             RPCDeliverToServerAs<DeliverRequestCreateShip> },
    { PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_GFGOODSELL), "FLPACKET_CLIENT_GFGOODSELL",                 0x0c,
      RPCMarshalAs<MarshalClientStructHead<CClientGFGoodSellPacket>>,
      RPCDeliverToServerAs<DeliverGFGoodSell> },
    { PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_GFGOODBUY), "FLPACKET_CLIENT_GFGOODBUY",                  0x10,
      RPCMarshalAs<MarshalGFGoodBuy>,              RPCDeliverToServerAs<DeliverGFGoodBuy> },
    { PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_GFSELECTOBJECT), "FLPACKET_CLIENT_GFSELECTOBJECT",             0x04,
      RPCMarshalAs<MarshalClientDwordAt<0, CClientGFSelectObjectPacket>>,
      RPCDeliverToServerAs<DeliverGFObjSelect> },
    { PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_MISSIONRESPONSE), "FLPACKET_CLIENT_MISSIONRESPONSE",            0x0c,
      RPCMarshalAs<MarshalMissionResponse>,        RPCDeliverToServerAs<DeliverMissionResponse> },
    { PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_REQSHIPARCH), "FLPACKET_CLIENT_REQSHIPARCH",                0x04,
      RPCMarshalAs<MarshalClientDwordAt<0, CClientRequestShipArchPacket>>,
      RPCDeliverToServerAs<DeliverReqShipArch> },
    { PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_REQEQUIPMENT), "FLPACKET_CLIENT_REQEQUIPMENT",               0x04,
      RPCMarshalAs<MarshalReqEquipmentCommon>,     RPCDeliverToServerAs<DeliverReqEquipment> },
    { PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_REQCARGO), "FLPACKET_CLIENT_REQCARGO",                   0x04,
      RPCMarshalAs<MarshalReqEquipmentCommon>,     RPCDeliverToServerAs<DeliverReqCargo> },
    { PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_REQADDITEM), "FLPACKET_CLIENT_REQADDITEM",                 0x18,
      RPCMarshalAs<MarshalReqAddItem>,             RPCDeliverToServerAs<DeliverReqAddItem> },
    { PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_REQREMOVEITEM), "FLPACKET_CLIENT_REQREMOVEITEM",              0x08,
      RPCMarshalAs<MarshalReqRemoveItem>,          RPCDeliverToServerAs<DeliverReqRemoveItem> },
    { PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_REQMODIFYITEM), "FLPACKET_CLIENT_REQMODIFYITEM",              0x18,
      RPCMarshalAs<MarshalReqModifyItem>,          RPCDeliverToServerAs<DeliverReqModifyItem> },
    { PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_REQSETCASH), "FLPACKET_CLIENT_REQSETCASH",                 0x04,
      RPCMarshalAs<MarshalClientDwordAt<0, CClientRequestSetCashPacket>>,
      RPCDeliverToServerAs<DeliverReqSetCash> },
    { PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_REQCHANGECASH), "FLPACKET_CLIENT_REQCHANGECASH",              0x04,
      RPCMarshalAs<MarshalClientDwordAt<0, CClientRequestChangeCashPacket>>,
      RPCDeliverToServerAs<DeliverReqChangeCash> },
    { PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_SAVEGAME), "FLPACKET_CLIENT_SAVEGAME",                   0x208,
      RPCMarshalAs<MarshalSaveGame>,               RPCDeliverToServerAs<DeliverSaveGame> },
    { PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_MINEASTEROID), "FLPACKET_CLIENT_MINEASTEROID",               0x1c,
      RPCMarshalAs<MarshalMineAsteroid>,           RPCDeliverToServerAs<DeliverMineAsteroid> },
    { PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_DBGCREATESHIP), "FLPACKET_CLIENT_DBGCREATESHIP",              0x70,
      nullptr,                                     RPCDeliverToServerAs<DeliverDbgCreateShip> },
    { PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_DBGLOADSYSTEM), "FLPACKET_CLIENT_DBGLOADSYSTEM",              0x08,
      nullptr,                                     RPCDeliverToServerAs<DeliverDbgLoadSystem> },
    { PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_DOCK), "FLPACKET_CLIENT_DOCK",                       0x04,
      RPCMarshalAs<MarshalClientDwordByRefAt<0, CClientDockPacket>>,
      RPCDeliverToServerAs<DeliverDock> },
    { PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_DBGDESTROYOBJECT), "FLPACKET_CLIENT_DBGDESTROYOBJECT",           0x08,
      nullptr,                                     RPCDeliverToServerAs<DeliverDbgDestroyObject> },
    { PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_TRADERESPONSE), "FLPACKET_CLIENT_TRADERESPONSE",              0x08,
      RPCMarshalAs<MarshalTradeResponse>,          RPCDeliverToServerAs<DeliverTradeResponse> },
    { PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_CARGOSCAN), "FLPACKET_CLIENT_CARGOSCAN",                  0x08,
      RPCMarshalAs<MarshalSPScanCargo>,            RPCDeliverToServerAs<DeliverSPScanCargo> },
    { PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_DBGCONSOLE), "FLPACKET_CLIENT_DBGCONSOLE",                 0x84,
      nullptr,                                     RPCDeliverToServerAs<DeliverDbgConsole> },
    { PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_DBGFREESYSTEM), "FLPACKET_CLIENT_DBGFREESYSTEM",              0x00,
      nullptr,                                     RPCDeliverToServerAs<DeliverDbgFreeSystem> },
    { PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_SETMANEUVER), "FLPACKET_CLIENT_SETMANEUVER",                0x0c,
      RPCMarshalAs<MarshalSetManeuver>,            RPCDeliverToServerAs<DeliverSetManeuver> },
    { PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_DBGRELOCATE_SHIP), "FLPACKET_CLIENT_DBGRELOCATE_SHIP",           0x10,
      nullptr,                                     RPCDeliverToServerAs<DeliverDbgRelocateShip> },
    { PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_REQUEST_EVENT), "FLPACKET_CLIENT_REQUEST_EVENT",              0x14,
      RPCMarshalAs<MarshalRequestEvent>,           RPCDeliverToServerAs<DeliverRequestEvent> },
    { PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_REQUEST_CANCEL), "FLPACKET_CLIENT_REQUEST_CANCEL",             0x10,
      RPCMarshalAs<MarshalRequestCancel>,          RPCDeliverToServerAs<DeliverRequestCancel> },
    { PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_INTERFACEITEMUSED), "FLPACKET_CLIENT_INTERFACEITEMUSED",          0x04,
      RPCMarshalAs<MarshalClientDwordAt<1, CClientInterfaceItemUsedPacket>>,
      RPCDeliverToServerAs<DeliverInterfaceItemUsed> },
    { PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_REQCOLLISIONGROUPS), "FLPACKET_CLIENT_REQCOLLISIONGROUPS",         0x0c,
      RPCMarshalAs<MarshalReqCollisionGroups>,
      RPCDeliverToServerAs<DeliverReqCollisionGroups> },
    { PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_COMMCOMPLETE), "FLPACKET_CLIENT_COMMCOMPLETE",               0x10,
      RPCMarshalAs<MarshalCommComplete>,           RPCDeliverToServerAs<DeliverCommComplete> },
    { PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_REQUESTNEWCHARINFO), "FLPACKET_CLIENT_REQUESTNEWCHARINFO",         0x00,
      MarshalClientEmpty,
      RPCDeliverToServerAs<DeliverNewCharacterInfoReq> },
    { PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_CREATENEWCHAR), "FLPACKET_CLIENT_CREATENEWCHAR",              0x90,
      RPCMarshalAs<MarshalCreateNewCharacter>,
      RPCDeliverToServerAs<DeliverCreateNewCharacter> },
    { PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_DESTROYCHAR), "FLPACKET_CLIENT_DESTROYCHAR",                0x200,
      RPCMarshalAs<MarshalCharacterID>,            RPCDeliverToServerAs<DeliverDestroyCharacter> },
    { PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_REQHULLSTATUS), "FLPACKET_CLIENT_REQHULLSTATUS",              0x04,
      RPCMarshalAs<MarshalClientFloatAt<0, CClientRequestHullStatusPacket>>,
      RPCDeliverToServerAs<DeliverReqHullStatus> },
    { PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_GFGOODVAPORIZED), "FLPACKET_CLIENT_GFGOODVAPORIZED",            0x0c,
      RPCMarshalAs<MarshalClientStructHead<CClientGFGoodVaporizedPacket>>,
      RPCDeliverToServerAs<DeliverGFGoodVaporized> },
    { PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_BADLANDSOBJCOLLISION), "FLPACKET_CLIENT_BADLANDSOBJCOLLISION",       0x0c,
      RPCMarshalAs<MarshalBadLandsObjCollision>,
      RPCDeliverToServerAs<DeliverBadLandsObjCollision> },
    { PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_LAUNCHCOMPLETE), "FLPACKET_CLIENT_LAUNCHCOMPLETE",             0x08,
      RPCMarshalAs<MarshalLaunchComplete>,         RPCDeliverToServerAs<DeliverLaunchComplete> },
    { PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_HAIL), "FLPACKET_CLIENT_HAIL",                       0x0c,
      RPCMarshalAs<MarshalHail>,                   RPCDeliverToServerAs<DeliverHail> },
    { PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_REQUEST_USE_ITEM), "FLPACKET_CLIENT_REQUEST_USE_ITEM",           0x08,
      RPCMarshalAs<MarshalSPRequestUseItem>,       RPCDeliverToServerAs<DeliverSPRequestUseItem> },
    { PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_ABORT_MISSION), "FLPACKET_CLIENT_ABORT_MISSION",              0x04,
      RPCMarshalAs<MarshalClientDwordAt<1, CClientAbortMissionPacket>>,
      RPCDeliverToServerAs<DeliverAbortMission> },
    { PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_SKIP_AUTOSAVE), "FLPACKET_CLIENT_SKIP_AUTOSAVE",              0x00,
      MarshalClientEmpty,
      RPCDeliverToServerAs<DeliverCharacterSkipAutosave> },
    { PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_JUMPINCOMPLETE), "FLPACKET_CLIENT_JUMPINCOMPLETE",             0x08,
      RPCMarshalAs<MarshalJumpInComplete>,         RPCDeliverToServerAs<DeliverJumpInComplete> },
    { PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_REQINVINCIBILITY), "FLPACKET_CLIENT_REQINVINCIBILITY",           0x08,
      RPCMarshalAs<MarshalSPRequestInvincibility>,
      RPCDeliverToServerAs<DeliverSPRequestInvincibility> },
    { PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_MISSIONSAVEB), "FLPACKET_CLIENT_MISSIONSAVEB",               0x04,
      RPCMarshalAs<MarshalClientDwordAt<1, CClientMissionSaveBPacket>>,
      RPCDeliverToServerAs<DeliverMissionSaveB> },
    { PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_REQDIFFICULTYSCALE), "FLPACKET_CLIENT_REQDIFFICULTYSCALE",         0x04,
      RPCMarshalAs<MarshalClientFloatAt<0, CClientRequestDifficultyScalePacket>>,
      RPCDeliverToServerAs<DeliverReqDifficultyScale> },
    { PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_RTCDONE), "FLPACKET_CLIENT_RTCDONE",                    0x04,
      RPCMarshalAs<MarshalClientDwordAt<1, CClientRTCDonePacket>>,
      RPCDeliverToServerAs<DeliverRTCDone> },
};

const unsigned int CLIENT_PACKET_CODEC_COUNT =
    (unsigned int)(sizeof(g_ClientPacketCodecs) / sizeof(g_ClientPacketCodecs[0]));

const RPCServerBoundCodec* RPCFindServerBoundCodec(unsigned int channel, unsigned int opcode) {
    if (channel != PACKET_CHANNEL_CLIENT) {
        return nullptr;
    }
    for (unsigned int i = 0; i < CLIENT_PACKET_CODEC_COUNT; ++i) {
        if (g_ClientPacketCodecs[i].Opcode == (unsigned short)opcode) {
            return &g_ClientPacketCodecs[i];
        }
    }
    return nullptr;
}

// ---------------------------------------------------------------------------
// AddTradeEquip / DelTradeEquip (IServer slots 83 and 84, +0x14c / +0x150) take
// `EquipDesc const&`, built with COMMON.DLL's EquipDesc ctor and setters in retail's order.
// ---------------------------------------------------------------------------

// Helpers local to this file.
namespace
{
    // ===========================================================================
    // The channel-1 half of FUN_06d86a70: the channel-1 packet types delivered into IServer
    // instead of IClient. Wire structs are those of PayloadChannel1.cpp; the 27 call sites (19
    // plain cases plus the eight PLAYER_TRADE sub-types) match Pub.h's arities.
    // IServerImpl serializes all 81 retail senders (IServerImpl.cpp); five channel-1 types need an
    // IServer-direction marshaller of their own (see the block comment above IServerImpl).
    // ===========================================================================
    bool DispatchCommonPacketToServer(const CDAPacket* packet, IServer* server,
                                         IChatServer* chatServer, unsigned int sessionID) {
        switch (packet->GetOpcode()) {
        case FLPacketOpcode(FLPACKET_COMMON_UPDATEOBJECT): { // UPDATEOBJECT -> slot 52 SPObjUpdate
            const PayloadCommonUpdateObject& wire =
                static_cast<const CCommonUpdateObjectPacket*>(packet)->Wire;
            SPObjUpdateInfo info;
            info.ObjectID = wire.ObjectID;
            info.Orientation = wire.Orientation;
            info.Position = wire.Position;
            // Retail widens the wire float into the struct's double with FLD/FSTP.
            info.Timestamp = (double)wire.Timestamp;
            // Retail copies packet+0x48 as a plain dword into the struct's +0x28.
            info.ThrottleBits = *reinterpret_cast<const unsigned int*>(&wire.Throttle);
            info.State = wire.State;
            info.Pad_0x2d[0] = 0;
            info.Pad_0x2d[1] = 0;
            info.Pad_0x2d[2] = 0;
            server->SPObjUpdate(info, sessionID);
            return true;
        }
        case FLPacketOpcode(FLPACKET_COMMON_FIREWEAPON): { // FIREWEAPON -> slot 0
            const PayloadCommonFireWeapon& wire =
                static_cast<const CCommonFireWeaponPacket*>(packet)->Wire;
            // A local XFireWeaponInfo; the hardpoint vector is a copy of the elements (inlined
            // operator=), never the packet's block, freed after the call.
            FireWeaponInfo info;
            info.ObjectID = wire.ObjectID;
            info.TargetPos = wire.TargetPos;
            const unsigned int count = wire.Hardpoints.Count();
            if (count != 0) {
                info.Hardpoints.assign(wire.Hardpoints.Begin, wire.Hardpoints.Begin + count);
            }
            server->FireWeapon(sessionID, info);
            return true;
        }
        case FLPacketOpcode(FLPACKET_COMMON_SETTARGET): { // SETTARGET -> slot 4. The wire packs both ids first, XSetTarget interleaves.
            const PayloadCommonSetTarget& wire =
                static_cast<const CCommonSetTargetPacket*>(packet)->Wire;
            SetTargetInfo info;
            info.ObjectID = wire.ObjectID;
            info.SubObjID = wire.SubObjID;
            info.Pad_0x06 = 0;
            info.TargetObjectID = wire.TargetObjectID;
            info.TargetSubObjID = wire.TargetSubObjID;
            info.Pad_0x0e = 0;
            server->SetTarget(sessionID, info);
            return true;
        }
        case FLPacketOpcode(FLPACKET_COMMON_CHATMSG): { // CHATMSG -> IChatServer slot 0. Retail: SubmitChat(Session & 0xffff,
                       // payload+0x08, payload+0x0c, payload+0x00, -1).
            if (chatServer == nullptr) {
                return false;
            }
            const PayloadCommonChatMsg& wire =
                static_cast<const CCommonChatMsgPacket*>(packet)->Wire;
            const ChatID sender(sessionID & 0xffff);
            const ChatID target(wire.TargetID);
            chatServer->SubmitChat(sender, wire.Size, wire.Buffer, target, -1);
            return true;
        }
        case FLPacketOpcode(FLPACKET_COMMON_ACTIVATEEQUIP): { // ACTIVATEEQUIP -> slot 1
            const PayloadCommonActivateEquip& wire =
                static_cast<const CCommonActivateEquipPacket*>(packet)->Wire;
            ActivateEquipInfo info;
            info.ObjectID = wire.ObjectID;
            info.EquipID = wire.EquipID;
            info.Activate = (wire.Activate != 0);
            info.Pad_0x07 = 0;
            server->ActivateEquip(sessionID, info);
            return true;
        }
        case FLPacketOpcode(FLPACKET_COMMON_ACTIVATECRUISE): { // ACTIVATECRUISE -> slot 2
            const PayloadCommonActivateCruise& wire =
                static_cast<const CCommonActivateCruisePacket*>(packet)->Wire;
            ActivateCruiseInfo info;
            info.ObjectID = wire.ObjectID;
            info.Activate = (wire.Activate != 0);
            info.DisruptCruise = (unsigned char)(wire.DisruptCruise != 0 ? 1 : 0);
            info.Pad_0x06[0] = 0;
            info.Pad_0x06[1] = 0;
            server->ActivateCruise(sessionID, info);
            return true;
        }
        case FLPacketOpcode(FLPACKET_COMMON_GOTRADELANE): { // GOTRADELANE -> slot 6
            const PayloadCommonGoTradelane& wire =
                static_cast<const CCommonGoTradeLanePacket*>(packet)->Wire;
            GoTradelaneInfo info;
            info.ObjectID = wire.ObjectID;
            info.TradelaneRing1 = wire.TradelaneRing1;
            info.TradelaneRing2 = wire.TradelaneRing2;
            info.MidLane = (wire.MidLane != 0);
            info.Pad_0x0d[0] = 0;
            info.Pad_0x0d[1] = 0;
            info.Pad_0x0d[2] = 0;
            server->GoTradelane(sessionID, info);
            return true;
        }
        case FLPacketOpcode(FLPACKET_COMMON_STOPTRADELANE): { // STOPTRADELANE -> slot 7: ship, entrance and exit from the
                       // IServerImpl sender 06d8e770; sessionID comes from this dispatcher.
            const PayloadCommonStopTradelane& wire =
                static_cast<const CCommonStopTradeLanePacket*>(packet)->Wire;
            server->StopTradelane(sessionID, wire.ShipID, wire.TradelaneRing1, wire.TradelaneRing2);
            return true;
        }
        case FLPacketOpcode(FLPACKET_COMMON_SET_WEAPON_GROUP): { // SET_WEAPON_GROUP -> slot 70
            const PayloadCommonBuffer& wire =
                static_cast<const CCommonSetWeaponGroupPacket*>(packet)->Wire;
            server->SetWeaponGroup(sessionID, static_cast<unsigned char*>(wire.Buffer), (int)wire.Size);
            return true;
        }
        case FLPacketOpcode(FLPACKET_COMMON_PLAYER_TRADE): { // PLAYER_TRADE -> the eight trade slots, picked by the bitmask at +0x00
            const PayloadCommonPlayerTrade& wire =
                static_cast<const CCommonPlayerTradePacket*>(packet)->Wire;
            switch (wire.SubType) {
            case PLAYER_TRADE_INITIATE_TRADE:
                server->InitiateTrade(sessionID, wire.ShipID);
                return true;
            case PLAYER_TRADE_TERMINATE_TRADE:
                server->TerminateTrade(sessionID, (int)wire.Reason);
                return true;
            case PLAYER_TRADE_SET_TRADE_MONEY:
                server->SetTradeMoney(sessionID, wire.Money);
                return true;
            case PLAYER_TRADE_ADD_TRADE_EQUIP: {
                EquipDesc desc;
                desc.SetArchID(wire.EquipArchID);
                desc.SetCount((int)wire.EquipCount);
                desc.SetStatus(wire.EquipStatus);
                desc.SetID(wire.EquipID);                       // zero-extended word
                server->AddTradeEquip(sessionID, desc);          // IServer+0x14c
                return true;
            }
            case PLAYER_TRADE_DEL_TRADE_EQUIP: {
                // Retail never calls set_status here; health stays at the constructor default.
                EquipDesc desc;
                desc.SetArchID(wire.EquipArchID);
                desc.SetCount((int)wire.EquipCount);
                desc.SetID(wire.EquipID);
                server->DelTradeEquip(sessionID, desc);          // IServer+0x150
                return true;
            }
            case PLAYER_TRADE_REQUEST_TRADE:
                server->RequestTrade(sessionID, wire.ShipID);
                return true;
            case PLAYER_TRADE_ACCEPT_TRADE:
                server->AcceptTrade(sessionID, wire.Accepted != 0);
                return true;
            case PLAYER_TRADE_STOP_TRADE_REQUEST:
                // Retail quirk: the one sub-type that does not forward the session id;
                // StopTradeRequest gets payload+0x08 instead.
                server->StopTradeRequest(wire.ShipID);
                return true;
            default:
                return false;
            }
        }
        case FLPacketOpcode(FLPACKET_COMMON_SET_VISITED_STATE): { // SET_VISITED_STATE -> slot 71
            const PayloadCommonBuffer& wire =
                static_cast<const CCommonSetVisitedStatePacket*>(packet)->Wire;
            server->SetVisitedState(sessionID, static_cast<unsigned char*>(wire.Buffer), (int)wire.Size);
            return true;
        }
        case FLPacketOpcode(FLPACKET_COMMON_JETTISONCARGO): { // JETTISONCARGO -> slot 8
            const PayloadCommonJettisonCargo& wire =
                static_cast<const CCommonJettisonCargoPacket*>(packet)->Wire;
            JettisonCargoInfo info;
            info.ObjectID = wire.ObjectID;
            info.ItemID = wire.ItemID;
            info.Pad_0x06 = 0;
            info.Count = wire.Count;
            server->JettisonCargo(sessionID, info);
            return true;
        }
        case FLPacketOpcode(FLPACKET_COMMON_ACTIVATETHRUSTERS): { // ACTIVATETHRUSTERS -> slot 3
            const PayloadCommonActivateThrusters& wire =
                static_cast<const CCommonActivateThrustersPacket*>(packet)->Wire;
            ActivateThrustersInfo info;
            info.ObjectID = wire.ObjectID;
            info.Activate = (wire.Activate != 0);
            info.Pad_0x05[0] = 0;
            info.Pad_0x05[1] = 0;
            info.Pad_0x05[2] = 0;
            server->ActivateThrusters(sessionID, info);
            return true;
        }
        case FLPacketOpcode(FLPACKET_COMMON_REQUEST_BEST_PATH): { // REQUEST_BEST_PATH -> slot 72
            const PayloadCommonBuffer& wire =
                static_cast<const CCommonRequestBestPathPacket*>(packet)->Wire;
            server->RequestBestPath(sessionID, static_cast<unsigned char*>(wire.Buffer), (int)wire.Size);
            return true;
        }
        case FLPacketOpcode(FLPACKET_COMMON_REQUEST_GROUP_POSITIONS): { // REQUEST_GROUP_POSITIONS -> slot 75
            const PayloadCommonBuffer& wire =
                static_cast<const CCommonRequestGroupPositionsPacket*>(packet)->Wire;
            server->RequestGroupPositions(sessionID, static_cast<unsigned char*>(wire.Buffer), (int)wire.Size);
            return true;
        }
        case FLPacketOpcode(FLPACKET_COMMON_REQUEST_PLAYER_STATS): { // REQUEST_PLAYER_STATS -> slot 73
            const PayloadCommonBuffer& wire =
                static_cast<const CCommonRequestPlayerStatsPacket*>(packet)->Wire;
            server->RequestPlayerStats(sessionID, static_cast<unsigned char*>(wire.Buffer), (int)wire.Size);
            return true;
        }
        case FLPacketOpcode(FLPACKET_COMMON_SET_MISSION_LOG): { // SET_MISSION_LOG -> slot 76
            const PayloadCommonBuffer& wire =
                static_cast<const CCommonSetMissionLogPacket*>(packet)->Wire;
            server->SetMissionLog(sessionID, static_cast<unsigned char*>(wire.Buffer), (int)wire.Size);
            return true;
        }
        case FLPacketOpcode(FLPACKET_COMMON_REQUEST_RANK_LEVEL): { // REQUEST_RANK_LEVEL -> slot 78
            const PayloadCommonBuffer& wire =
                static_cast<const CCommonRequestRankLevelPacket*>(packet)->Wire;
            server->RequestRankLevel(sessionID, static_cast<unsigned char*>(wire.Buffer), (int)wire.Size);
            return true;
        }
        case FLPacketOpcode(FLPACKET_COMMON_POP_UP_DIALOG): { // POP_UP_DIALOG -> slot 74. Retail forwards ONLY payload+0x10; the two
                       // flattened FmtStr blocks are dropped on this side of the wire.
            const PayloadCommonPopUpDialog& wire =
                static_cast<const CCommonPopUpDialogPacket*>(packet)->Wire;
            server->PopUpDialog(sessionID, wire.Buttons);
            return true;
        }
        case FLPacketOpcode(FLPACKET_COMMON_SET_INTERFACE_STATE): { // SET_INTERFACE_STATE -> slot 77
            const PayloadCommonBuffer& wire =
                static_cast<const CCommonSetInterfaceStatePacket*>(packet)->Wire;
            server->SetInterfaceState(sessionID, static_cast<unsigned char*>(wire.Buffer), (int)wire.Size);
            return true;
        }
        case FLPacketOpcode(FLPACKET_COMMON_TRACTOROBJECTS): { // TRACTOROBJECTS -> slot 5
            const PayloadCommonTractorObjects& wire =
                static_cast<const CCommonTractorObjectsPacket*>(packet)->Wire;
            TractorObjectsInfo info;
            info.ObjectID = wire.ObjectID;
            info.TractorEquipID = wire.TractorEquipID;
            info.Pad_0x06 = 0;
            const unsigned int count = wire.TargetIDs.Count();
            if (count != 0) {
                info.TargetIDs.assign(wire.TargetIDs.Begin, wire.TargetIDs.End);
            }
            server->TractorObjects(sessionID, info);
            return true;
        }
        default:
            // Retail drops the packet silently.
            return false;
        }
    }
} // namespace

// ===========================================================================
// RPCDispatchToServer -- the entry point, retail FUN_06d86a70(param_1, packet).
//
// Retail also releases the packet on every path (FUN_06d8f4a0); here the release stays with
// the caller (the pump in LocalClientProxy.cpp), so this function only routes.
// ===========================================================================
bool RPCDispatchToServer(CDAPacket* packet, unsigned int sessionID) {
    if (packet == nullptr) {
        return false;
    }
    IServer* server = g_RealServer;
    if (server == nullptr) {
        return false;
    }

    const unsigned int channel = packet->GetChannel();
    if (channel == PACKET_CHANNEL_COMMON) {
        return DispatchCommonPacketToServer(packet, server, g_RealChatServer, sessionID);
    }
    if (channel != PACKET_CHANNEL_CLIENT) {
        // Channel 2 never reaches this dispatcher in retail.
        return false;
    }

    const RPCServerBoundCodec* codec = RPCFindServerBoundCodec(PACKET_CHANNEL_CLIENT, packet->GetOpcode());
    if (codec == nullptr || codec->Deliver == nullptr) {
        // ch3 0x0a GFREQUESTSHIPINFO: registered, no case in retail either.
        return false;
    }
    return codec->Deliver(packet, server, sessionID);
}
