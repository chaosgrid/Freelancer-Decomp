// The packet classes of the COMMON channel (channel 1: the packets both sides send), shared by
// RemoteClient.dll and remoteserver.dll and defined in CommonPacketCodecs.cpp.
//
// The packet classes keep each retail sender's ownership contract, with native C++ containers
// instead of VC6 layouts.
//
// Retail: RemoteClient.dll and remoteserver.dll.

#pragma once

#include "RPCWireStream.h"
#include "Common/INIReader.h" // Vector; packet fields use native C++ containers.
#include "Common/PhySys.h" // Quaternion; shared Common math type.
#include "Server/IServerTypes.h" // FireWeaponInfo and the other common call arguments
#include <vector>

// These eight retail classes share the byte-buffer wire body, but their senders
// have different ownership contracts. The pointer remains a pointer, never an STL
// object representation in the packet stream. The destructor is its RAII owner.
class CCommonBufferPacketBase : public CDAPacket {
public:
    CCommonBufferPacketBase(unsigned int id, bool inNullTerminate);
    ~CCommonBufferPacketBase() override;
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;

    // The two copy forms preserve the different native RC/RS ownership order.
    void BorrowData(unsigned char* inData, unsigned int size);
    void AdoptData(unsigned char* inData, unsigned int size);
    void CopyData(const void* inData, unsigned int size);
    void CopyDataIfNull(const void* inData, unsigned int size);

    unsigned char* m_Data;
    unsigned int m_DataSize; // Native constructor deliberately leaves this unset.
    bool m_OwnsData;
private:
    const bool m_NullTerminate;
};

template<unsigned int id, bool terminatePayloadData = false>
class CCommonBufferPacket : public CCommonBufferPacketBase {
public:
    CCommonBufferPacket() : CCommonBufferPacketBase(id, terminatePayloadData) {}
    static int Factory(CDAPacket** outPacket) {
        return RPCPacketFactory<CCommonBufferPacket>(outPacket);
    }
};

using CSetWeaponGroupPacket = CCommonBufferPacket<FLPACKET_COMMON_SET_WEAPON_GROUP, true>;
using CSetVisitedStatePacket = CCommonBufferPacket<FLPACKET_COMMON_SET_VISITED_STATE>;
using CRequestBestPathPacket = CCommonBufferPacket<FLPACKET_COMMON_REQUEST_BEST_PATH>;
using CRequestPlayerStatsPacket = CCommonBufferPacket<FLPACKET_COMMON_REQUEST_PLAYER_STATS>;
using CRequestGroupPositionsPacket = CCommonBufferPacket<FLPACKET_COMMON_REQUEST_GROUP_POSITIONS>;
using CSetMissionLogPacket = CCommonBufferPacket<FLPACKET_COMMON_SET_MISSION_LOG>;
using CSetInterfaceStatePacket = CCommonBufferPacket<FLPACKET_COMMON_SET_INTERFACE_STATE>;
using CRequestRankLevelPacket = CCommonBufferPacket<FLPACKET_COMMON_REQUEST_RANK_LEVEL>;

class CUpdateObjectPacket : public CDAPacket {
public:
    CUpdateObjectPacket();
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    static int Factory(CDAPacket** outPacket) {
        return RPCPacketFactory<CUpdateObjectPacket>(outPacket);
    }
    unsigned char m_State; // TODO: object-update flag semantics.
    unsigned int m_ObjectID;
    Vector m_Position;
    Quaternion m_Orientation;
    float m_UpdateTime;
    float m_Throttle; // TODO: meaning of the fifth quantized float.
};

class CPlayerTradePacket : public CDAPacket {
public:
    CPlayerTradePacket();
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    static int Factory(CDAPacket** outPacket) {
        return RPCPacketFactory<CPlayerTradePacket>(outPacket);
    }
    // Fields coexist as in retail; a variant would discard untouched decode state.
    unsigned int m_Action;
    int m_Reason;
    unsigned int m_TargetPlayer;
    int m_Money;
    unsigned char m_Accepted;
    unsigned int m_EquipArchID;
    int m_EquipCount;
    float m_EquipHealth;
    unsigned short m_EquipID;
};

class CChatMsgPacket : public CDAPacket {
public:
    CChatMsgPacket();
    ~CChatMsgPacket() override;
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    static int Factory(CDAPacket** outPacket) {
        return RPCPacketFactory<CChatMsgPacket>(outPacket);
    }
    unsigned int m_TargetID;
    unsigned int m_SenderID; // TODO: meaning of the second chat DWORD.
    unsigned int m_DataSize;
    unsigned char* m_Data;
};

class CPopUpDialogPacket : public CDAPacket {
public:
    CPopUpDialogPacket();
    ~CPopUpDialogPacket() override;
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    static int Factory(CDAPacket** outPacket) {
        return RPCPacketFactory<CPopUpDialogPacket>(outPacket);
    }
    unsigned int m_TitleSize;
    unsigned char* m_TitleData;
    unsigned int m_TextSize;
    unsigned char* m_TextData;
    unsigned int m_Buttons; // TODO: semantics of the final dialog DWORD.
};

class CFireWeaponPacket : public CDAPacket {
public:
    CFireWeaponPacket();
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    // The sender's fields from the call's argument.
    void SetInfo(const FireWeaponInfo& info) {
        m_ObjectID = info.objectID;
        m_TargetPos = info.targetPos;
        m_Hardpoints = info.hardpoints;
    }
    // The receiver's call argument from the fields.
    void GetInfo(FireWeaponInfo& info) const {
        info.objectID = m_ObjectID;
        info.targetPos = m_TargetPos;
        info.hardpoints = m_Hardpoints;
    }

private:
    unsigned int m_ObjectID;
    Vector m_TargetPos;
    std::vector<unsigned short> m_Hardpoints;
};

class CTractorObjectsPacket : public CDAPacket {
public:
    CTractorObjectsPacket();
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    // The sender's fields from the call's argument.
    void SetInfo(const TractorObjectsInfo& info) {
        m_ObjectID = info.objectID;
        m_TractorEquipID = info.tractorEquipID;
        m_TargetIDs = info.targetIDs;
    }
    // The receiver's call argument from the fields.
    void GetInfo(TractorObjectsInfo& info) const {
        info.objectID = m_ObjectID;
        info.tractorEquipID = m_TractorEquipID;
        info.targetIDs = m_TargetIDs;
    }

private:
    unsigned int m_ObjectID;
    unsigned short m_TractorEquipID;
    std::vector<unsigned int> m_TargetIDs;
};

class CGoTradeLanePacket : public CDAPacket {
public:
    CGoTradeLanePacket();
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    // The sender's fields from the call's argument.
    void SetInfo(const GoTradelaneInfo& info) {
        m_ObjectID = info.objectID;
        m_TradelaneRing1 = info.tradelaneRing1;
        m_TradelaneRing2 = info.tradelaneRing2;
        m_MidLane = info.midLane;
    }
    // The receiver's call argument from the fields.
    void GetInfo(GoTradelaneInfo& info) const {
        info.objectID = m_ObjectID;
        info.tradelaneRing1 = m_TradelaneRing1;
        info.tradelaneRing2 = m_TradelaneRing2;
        info.midLane = (m_MidLane != 0);
    }

private:
    unsigned int m_ObjectID;
    unsigned int m_TradelaneRing1;
    unsigned int m_TradelaneRing2;
    unsigned char m_MidLane; // TODO: semantics of the fourth value, passed as a bool.
};

class CJettisonCargoPacket : public CDAPacket {
public:
    CJettisonCargoPacket();
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    // The sender's fields from the call's argument.
    void SetInfo(const JettisonCargoInfo& info) {
        m_ObjectID = info.objectID;
        m_ItemID = info.itemID;
        m_Count = info.count;
    }
    // The receiver's call argument from the fields.
    void GetInfo(JettisonCargoInfo& info) const {
        info.objectID = m_ObjectID;
        info.itemID = m_ItemID;
        info.count = m_Count;
    }

private:
    unsigned int m_ObjectID;
    unsigned short m_ItemID;
    unsigned int m_Count;
};

class CActivateEquipPacket : public CDAPacket {
public:
    CActivateEquipPacket() : CDAPacket(FLPACKET_COMMON_ACTIVATEEQUIP), m_EquipID(0) {}
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override {
        // RC06b67c60 / RS06bfef50: every failed reservation returns literal 0x16.
        RPCWireStream stream(*this, bufferHolder, capacity);
        stream.PutHeader();
        if (!stream.Put(&m_ObjectID, 4)) return PACKET_ENCODE_OVERFLOW;
        if (!stream.Put(&m_EquipID, 2)) return PACKET_ENCODE_OVERFLOW;
        if (!stream.Put(&m_Active, 1)) return PACKET_ENCODE_OVERFLOW;
        return stream.FinishEncodeSuccess(outLength);
    }
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override {
        RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
        if (!stream.Get(&m_ObjectID, 4)) return m_MarshalError;
        if (!stream.Get(&m_EquipID, 2)) return m_MarshalError;
        if (!stream.Get(&m_Active, 1)) return m_MarshalError;
        return stream.Finish(outLength, false);
    }
    // The sender's fields from the call's argument.
    void SetInfo(const ActivateEquipInfo& info) {
        m_ObjectID = info.objectID;
        m_EquipID = info.equipID;
        m_Active = info.activate;
    }
    // The receiver's call argument from the fields.
    void GetInfo(ActivateEquipInfo& info) const {
        info.objectID = m_ObjectID;
        info.equipID = m_EquipID;
        info.activate = (m_Active != 0);
    }

private:
    unsigned int m_ObjectID;
    unsigned char m_Active;
    unsigned short m_EquipID;
};

class CActivateCruisePacket : public CDAPacket {
public:
    CActivateCruisePacket() : CDAPacket(FLPACKET_COMMON_ACTIVATECRUISE) {}
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override {
        // RC06b67f10 / RS06bff200: every failed reservation returns literal 0x16.
        RPCWireStream stream(*this, bufferHolder, capacity);
        stream.PutHeader();
        if (!stream.Put(&m_ObjectID, 4)) return PACKET_ENCODE_OVERFLOW;
        if (!stream.Put(&m_Active, 1)) return PACKET_ENCODE_OVERFLOW;
        if (!stream.Put(&m_DisruptCruise, 1)) return PACKET_ENCODE_OVERFLOW;
        return stream.FinishEncodeSuccess(outLength);
    }
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override {
        RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
        if (!stream.Get(&m_ObjectID, 4)) return m_MarshalError;
        if (!stream.Get(&m_Active, 1)) return m_MarshalError;
        if (!stream.Get(&m_DisruptCruise, 1)) return m_MarshalError;
        return stream.Finish(outLength, false);
    }
    // The sender's fields from the call's argument.
    void SetInfo(const ActivateCruiseInfo& info) {
        m_ObjectID = info.objectID;
        m_Active = info.activate;
        m_DisruptCruise = info.disruptCruise;
    }
    // The receiver's call argument from the fields.
    void GetInfo(ActivateCruiseInfo& info) const {
        info.objectID = m_ObjectID;
        info.activate = (m_Active != 0);
        info.disruptCruise = (m_DisruptCruise != 0);
    }

private:
    unsigned int m_ObjectID;
    unsigned char m_Active;
    unsigned char m_DisruptCruise; // TODO: second cruise flag semantics beyond bool normalization.
};

class CActivateThrustersPacket : public CDAPacket {
public:
    CActivateThrustersPacket() : CDAPacket(FLPACKET_COMMON_ACTIVATETHRUSTERS) {}
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override {
        // RC06b686f0 / RS06bff9e0: every failed reservation returns literal 0x16.
        RPCWireStream stream(*this, bufferHolder, capacity);
        stream.PutHeader();
        if (!stream.Put(&m_ObjectID, 4)) return PACKET_ENCODE_OVERFLOW;
        if (!stream.Put(&m_Active, 1)) return PACKET_ENCODE_OVERFLOW;
        return stream.FinishEncodeSuccess(outLength);
    }
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override {
        RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
        if (!stream.Get(&m_ObjectID, 4)) return m_MarshalError;
        if (!stream.Get(&m_Active, 1)) return m_MarshalError;
        return stream.Finish(outLength, false);
    }
    // The sender's fields from the call's argument.
    void SetInfo(const ActivateThrustersInfo& info) {
        m_ObjectID = info.objectID;
        m_Active = info.activate;
    }
    // The receiver's call argument from the fields.
    void GetInfo(ActivateThrustersInfo& info) const {
        info.objectID = m_ObjectID;
        info.activate = (m_Active != 0);
    }

private:
    unsigned int m_ObjectID;
    unsigned char m_Active;
};

class CSetTargetPacket : public CDAPacket {
public:
    CSetTargetPacket() : CDAPacket(FLPACKET_COMMON_SETTARGET), m_SubObjID(0), m_TargetSubObjID(0) {}
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override {
        // RC06b68980 / RS06bffc70: every failure returns EBP=0x16 (06b689d7).
        RPCWireStream stream(*this, bufferHolder, capacity);
        stream.PutHeader();
        if (!stream.Put(&m_ObjectID, 4)) return PACKET_ENCODE_OVERFLOW;
        if (!stream.Put(&m_TargetID, 4)) return PACKET_ENCODE_OVERFLOW;
        if (!stream.Put(&m_SubObjID, 2)) return PACKET_ENCODE_OVERFLOW;
        if (!stream.Put(&m_TargetSubObjID, 2)) return PACKET_ENCODE_OVERFLOW;
        return stream.FinishEncodeSuccess(outLength);
    }
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override {
        RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
        if (!stream.Get(&m_ObjectID, 4)) return m_MarshalError;
        if (!stream.Get(&m_TargetID, 4)) return m_MarshalError;
        if (!stream.Get(&m_SubObjID, 2)) return m_MarshalError;
        if (!stream.Get(&m_TargetSubObjID, 2)) return m_MarshalError;
        return stream.Finish(outLength, false);
    }
    // The sender's fields from the call's argument.
    void SetInfo(const SetTargetInfo& info) {
        m_ObjectID = info.objectID;
        m_TargetID = info.targetObjectID;
        m_SubObjID = info.subObjID;
        m_TargetSubObjID = info.targetSubObjID;
    }
    // The receiver's call argument from the fields.
    void GetInfo(SetTargetInfo& info) const {
        info.objectID = m_ObjectID;
        info.subObjID = m_SubObjID;
        info.targetObjectID = m_TargetID;
        info.targetSubObjID = m_TargetSubObjID;
    }

private:
    unsigned int m_ObjectID;
    unsigned int m_TargetID;
    unsigned short m_SubObjID;
    unsigned short m_TargetSubObjID;
};

class CStopTradeLanePacket : public CDAPacket {
public:
    CStopTradeLanePacket() : CDAPacket(FLPACKET_COMMON_STOPTRADELANE), m_ShipID(0), m_TradeLaneRing1(0), m_TradeLaneRing2(0) {}
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override {
        // RC06b68440 / RS06bff730: every failed reservation returns literal 0x16.
        RPCWireStream stream(*this, bufferHolder, capacity);
        stream.PutHeader();
        if (!stream.Put(&m_ShipID, 4)) return PACKET_ENCODE_OVERFLOW;
        if (!stream.Put(&m_TradeLaneRing1, 4)) return PACKET_ENCODE_OVERFLOW;
        if (!stream.Put(&m_TradeLaneRing2, 4)) return PACKET_ENCODE_OVERFLOW;
        return stream.FinishEncodeSuccess(outLength);
    }
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override {
        RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
        if (!stream.Get(&m_ShipID, 4)) return m_MarshalError;
        if (!stream.Get(&m_TradeLaneRing1, 4)) return m_MarshalError;
        if (!stream.Get(&m_TradeLaneRing2, 4)) return m_MarshalError;
        return stream.Finish(outLength, false);
    }
    unsigned int m_ShipID;
    unsigned int m_TradeLaneRing1;
    unsigned int m_TradeLaneRing2;
};
