// The wire codecs of the COMMON channel's packet types (channel 1). Compiled into both
// RemoteClient.dll and RemoteServer.dll.
//
// Retail: RemoteClient.dll and RemoteServer.dll.

#include "CommonPacketCodecs.h"
#include "Common/CmnMisc.h" // SinglePlayer selects retail's two FIREWEAPON formats.
#include "Port/BitCast.h"

#include <cfloat>
#include <cmath>

CUpdateObjectPacket::CUpdateObjectPacket() : CDAPacket(FLPACKET_COMMON_UPDATEOBJECT) {
    m_Position = {0.0f, 0.0f, 0.0f};
    m_Orientation.w = 1.0f;
    m_Orientation.x = 0.0f;
    m_Orientation.y = 0.0f;
    m_Orientation.z = 0.0f;
}

CPlayerTradePacket::CPlayerTradePacket()
    : CDAPacket(FLPACKET_COMMON_PLAYER_TRADE), m_Action(0), m_Reason(0), m_TargetPlayer(0), m_Money(0),
      m_Accepted(0), m_EquipArchID(0xffffffff), m_EquipCount(0), m_EquipHealth(0.0f) {}

unsigned int CPlayerTradePacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength) {
    // RC06b68c90 / RS06bfff80.
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    const unsigned char actionByte = (unsigned char)m_Action;
    if (!stream.Put(&actionByte, 1)) return PACKET_ENCODE_OVERFLOW;
    const bool isMPServer = IsMPServer();
    bool countTarget = isMPServer;
    bool needTarget = true;
    // The selector is the full DWORD, even though only its low byte was emitted.
    switch (m_Action) {
    case PLAYER_TRADE_INITIATE_TRADE:
    case PLAYER_TRADE_REQUEST_TRADE:
    case PLAYER_TRADE_STOP_TRADE_REQUEST:
        countTarget = true;
        break;
    case PLAYER_TRADE_TERMINATE_TRADE: {
        const unsigned char reasonByte = (unsigned char)m_Reason;
        if (!stream.Put(&reasonByte, 1)) return PACKET_ENCODE_OVERFLOW;
        needTarget = false;
        break;
    }
    case PLAYER_TRADE_SET_TRADE_MONEY:
        if (!stream.Put(&m_Money, 4)) return PACKET_ENCODE_OVERFLOW;
        break;
    case PLAYER_TRADE_ADD_TRADE_EQUIP:
        if (!stream.Put(&m_EquipArchID, 4)) return PACKET_ENCODE_OVERFLOW;
        if (!stream.Put(&m_EquipCount, 4)) return PACKET_ENCODE_OVERFLOW;
        if (!stream.PutFloat(m_EquipHealth)) return PACKET_ENCODE_OVERFLOW;
        if (!stream.Put(&m_EquipID, 2)) return PACKET_ENCODE_OVERFLOW;
        break;
    case PLAYER_TRADE_DEL_TRADE_EQUIP:
        if (!stream.Put(&m_EquipArchID, 4)) return PACKET_ENCODE_OVERFLOW;
        if (!stream.Put(&m_EquipCount, 4)) return PACKET_ENCODE_OVERFLOW;
        if (!stream.Put(&m_EquipID, 2)) return PACKET_ENCODE_OVERFLOW;
        break;
    case PLAYER_TRADE_ACCEPT_TRADE:
        if (!stream.Put(&m_Accepted, 1)) return PACKET_ENCODE_OVERFLOW;
        break;
    default:
        needTarget = false;
        break;
    }
    if (needTarget) {
        // The target DWORD is counted only in this direction, but the sticky m_MarshalError is
        // tested on every path before it is written.
        if (countTarget) stream.Reserve(4, PACKET_ENCODE_OVERFLOW);
        if (m_MarshalError != 0) return PACKET_ENCODE_OVERFLOW;
        stream.PutReserved(&m_TargetPlayer, 4);
    }
    return stream.FinishEncodeSuccess(outLength);
}

unsigned int CPlayerTradePacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    unsigned char actionByte;
    if (!stream.Get(&actionByte, 1)) return m_MarshalError;
    m_Action = actionByte;
    const bool countDirectedTarget = !IsMPServer();
    bool countTarget = countDirectedTarget;
    bool needTarget = true;
    switch (m_Action) {
    case PLAYER_TRADE_INITIATE_TRADE:
    case PLAYER_TRADE_REQUEST_TRADE:
    case PLAYER_TRADE_STOP_TRADE_REQUEST:
        countTarget = true;
        break;
    case PLAYER_TRADE_TERMINATE_TRADE: {
        signed char reasonByte;
        if (!stream.Get(&reasonByte, 1)) return m_MarshalError;
        m_Reason = reasonByte;
        needTarget = false;
        break;
    }
    case PLAYER_TRADE_SET_TRADE_MONEY:
        if (!stream.Get(&m_Money, 4)) return m_MarshalError;
        break;
    case PLAYER_TRADE_ADD_TRADE_EQUIP:
        if (!stream.Get(&m_EquipArchID, 4)) return m_MarshalError;
        if (!stream.Get(&m_EquipCount, 4)) return m_MarshalError;
        if (!stream.Get(&m_EquipHealth, 4)) return m_MarshalError; // Native integer bit-copy.
        if (!stream.Get(&m_EquipID, 2)) return m_MarshalError;
        break;
    case PLAYER_TRADE_DEL_TRADE_EQUIP:
        if (!stream.Get(&m_EquipArchID, 4)) return m_MarshalError;
        if (!stream.Get(&m_EquipCount, 4)) return m_MarshalError;
        if (!stream.Get(&m_EquipID, 2)) return m_MarshalError;
        break;
    case PLAYER_TRADE_ACCEPT_TRADE: {
        unsigned char accepted;
        if (!stream.Get(&accepted, 1)) return m_MarshalError;
        m_Accepted = (unsigned char)(accepted != 0);
        if (countDirectedTarget && !stream.Reserve(4, PACKET_ENCODE_OVERFLOW)) return m_MarshalError;
        // Native decoder bug kept: writes the packet's m_TargetPlayer INTO the input instead of
        // reading it (RS06c004ab / RC06b691bb). The target stays unchanged; the input advances.
        // On the server (IsMPServer) nothing reserves the dword and retail writes it past the
        // counted end of the message; the port only advances there.
        if (countDirectedTarget)
            stream.PutUncounted(&m_TargetPlayer, 4);
        else
            stream.CommitReadPointer(4);
        needTarget = false;
        break;
    }
    default:
        needTarget = false;
        break;
    }
    if (needTarget) {
        if (countTarget && !stream.Reserve(4, PACKET_DECODE_OVERRUN)) return m_MarshalError;
        // Uncounted (sub-types 0x04, 0x08, 0x10 on the server) retail reads the dword after the
        // counted end whether or not the message holds it (RC06b6921b); the port reads it only
        // when it lies inside the received bytes, else the target keeps its value.
        if (countTarget || m_MarshalCursor + 4 <= m_MarshalLimit)
            stream.GetUncounted(&m_TargetPlayer, 4);
        else
            stream.CommitReadPointer(4);
    }
    return stream.Finish(outLength, false);
}

CChatMsgPacket::CChatMsgPacket()
    : CDAPacket(FLPACKET_COMMON_CHATMSG), m_TargetID(0), m_SenderID(0), m_DataSize(0), m_Data(nullptr) {}

CChatMsgPacket::~CChatMsgPacket() {
    if (m_Data != nullptr) ::operator delete(m_Data);
}

unsigned int CChatMsgPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength) {
    // RC06b678c0 / RS06bfebd0.
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&m_DataSize, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.PutBlock(m_Data, m_DataSize)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_TargetID, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_SenderID, 4)) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

unsigned int CChatMsgPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!stream.Get(&m_DataSize, 4)) return m_MarshalError;
    // RC preflights without committing the cursor; RS allocates first in retail. The port tests
    // the room before allocating in both builds.
    if (!RPCWireFits(*this, m_DataSize)) {
        m_MarshalError = PACKET_DECODE_OVERRUN;
        return m_MarshalError;
    }
    // Both native decoders replace the pointer unconditionally (leaking any previous one).
    m_Data = static_cast<unsigned char*>(::operator new(m_DataSize, std::nothrow));
    // RC's null test (the RS copy has none); m_MarshalError and the decoded size remain intact.
    if (m_Data == nullptr) return PACKET_NO_MEMORY;
    if (!stream.Get(m_Data, m_DataSize)) return m_MarshalError;
    if (!stream.Get(&m_TargetID, 4)) return m_MarshalError;
    if (!stream.Get(&m_SenderID, 4)) return m_MarshalError;
    return stream.Finish(outLength, false);
}

CPopUpDialogPacket::CPopUpDialogPacket()
    : CDAPacket(FLPACKET_COMMON_POP_UP_DIALOG), m_TitleSize(0), m_TitleData(nullptr), m_TextSize(0), m_TextData(nullptr), m_Buttons(0) {}

CPopUpDialogPacket::~CPopUpDialogPacket() {
    if (m_TextData != nullptr) ::operator delete(m_TextData);
    if (m_TitleData != nullptr) ::operator delete(m_TitleData);
}

unsigned int CPopUpDialogPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength) {
    // RC06b66a10 / RS06bfdde0.
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&m_TitleSize, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.PutBlock(m_TitleData, m_TitleSize)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_TextSize, 4)) return PACKET_ENCODE_OVERFLOW;
    // Native announces m_TextSize but reserves and copies m_TitleSize from the second block.
    if (!stream.PutBlock(m_TextData, m_TitleSize)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_Buttons, 4)) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

CCommonBufferPacketBase::CCommonBufferPacketBase(unsigned int id,
    bool inNullTerminate)
    : CDAPacket(id), m_Data(nullptr), m_OwnsData(false), m_NullTerminate(inNullTerminate) {}

CCommonBufferPacketBase::~CCommonBufferPacketBase() {
    if (m_OwnsData && m_Data != nullptr) {
        ::operator delete(m_Data);
        m_Data = nullptr;
    }
}

void CCommonBufferPacketBase::BorrowData(unsigned char* inData, unsigned int size) {
    m_Data = inData;
    m_DataSize = size;
}

void CCommonBufferPacketBase::AdoptData(unsigned char* inData, unsigned int size) {
    m_Data = inData;
    m_DataSize = size;
    m_OwnsData = true;
}

void CCommonBufferPacketBase::CopyData(const void* inData, unsigned int size) {
    m_Data = static_cast<unsigned char*>(::operator new(size, std::nothrow));
    std::memcpy(m_Data, inData, size);
    m_DataSize = size;
    m_OwnsData = true;
}

void CCommonBufferPacketBase::CopyDataIfNull(const void* inData, unsigned int size) {
    if (m_Data == nullptr) {
        m_Data = static_cast<unsigned char*>(::operator new(size, std::nothrow));
        m_OwnsData = true;
    }
    std::memcpy(m_Data, inData, size);
    m_DataSize = size;
}

unsigned int CCommonBufferPacketBase::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength) {
    // Eight COMMON bodies, e.g. COMMON 0x11 RC06b65e50 / RS06bfd2d0: the size is reread after
    // the prefix store and reserved unconditionally; failure returns 0x16 without rewriting the
    // sticky m_MarshalError.
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&m_DataSize, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.PutBlock(m_Data, m_DataSize)) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

unsigned int CCommonBufferPacketBase::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!stream.Get(&m_DataSize, 4)) return m_MarshalError;
    // RC (06b66006) preflights without committing the cursor, as cursor + size in 32 bits, so a
    // size near 2^32 wraps and passes; RS (06bfd480) allocates before its only body check. The
    // port tests the room before allocating in both builds.
    if (!RPCWireFits(*this, m_DataSize)) {
        m_MarshalError = PACKET_DECODE_OVERRUN;
        return m_MarshalError;
    }
    if (m_Data == nullptr) {
        // Only SET_WEAPON_GROUP reserves a terminator. The allocation follows the
        // payload bounds check above; an existing pointer is never resized.
        const unsigned int allocationSize = m_DataSize + (m_NullTerminate ? 1u : 0u);
        m_Data = static_cast<unsigned char*>(::operator new(allocationSize, std::nothrow));
        // RC returns allocation error 5 with m_MarshalError still zero and without
        // changing ownership; RS has no allocation-failure branch here.
        if (m_Data == nullptr) return PACKET_NO_MEMORY;
        m_OwnsData = true;
    }
    if (!stream.Get(m_Data, m_DataSize)) return m_MarshalError;
    if (m_NullTerminate) m_Data[m_DataSize] = 0;
    return stream.Finish(outLength, false);
}

// Helpers local to this file.
namespace {
const double FIRE_SMALL_LIMIT = 64.0;             // PE 06c0e338
const double FIRE_MEDIUM_LIMIT = 8192.0;          // PE 06c0e330
const float FIRE_SMALL_PRE_SCALE = 0.015625f;       // PE 06c0e32c: 0000803c
const float FIRE_MEDIUM_PRE_SCALE = 0.0001220703125f; // PE 06c0e328: 00000039
const double FIRE_SMALL_SCALE = 127.0;            // PE 06c0df40
const double FIRE_MEDIUM_SCALE = 32767.0;          // PE 06c0e320
const double FIRE_SMALL_INVERSE = 64.0 / 127.0;    // PE 06c0e348: 080402814020e03f
const double FIRE_MEDIUM_INVERSE = 8192.0 / 32767.0; // PE 06c0e340: 800040002000d03f
const double UPDATE_INVERSE_SCALE = 1.0 / 127.0;   // PE 06c0df48: 080402814020803f

// UPDATEOBJECT multiplies before it commits the position or W pointer, and only then truncates
// (_ftol). The commit stores the destination cached before the preceding payload write plus its
// width; it never rereads m_MarshalPtr. The product is a double local: float * 127.0 has at most
// 31 significant bits, so the double holds the x87 value exactly.
unsigned char RPCUpdateQuantize(const float& value, unsigned int* pointerToCommit,
    unsigned int committedPointer) {
    const double scaled = value * FIRE_SMALL_SCALE;
    if (pointerToCommit != nullptr) *pointerToCommit = committedPointer;
    return (unsigned char)(__int64)scaled;
}

void RPCUpdateExpand(signed char encoded, float& value) {
    const int quantized = encoded;
    value = (float)(quantized * UPDATE_INVERSE_SCALE);
}

// Retail's x87 test sends equal, greater and unordered (NaN) on to the next tier; only
// strictly-less selects a tier. Z has only the small comparison in retail.
unsigned char RPCFirePickTier(const float& value, bool hasMediumTier) {
    const float magnitude = std::fabs(value);
    if (magnitude < FIRE_SMALL_LIMIT) return 1;
    if (hasMediumTier && magnitude < FIRE_MEDIUM_LIMIT) return 2;
    return 0;
}

// FMUL float followed by FMUL double, then _ftol's truncating signed integer conversion. Tier
// selection bounds the finite result to +/-32767.
unsigned int RPCFireQuantize(const float& value, bool medium) {
    const float preScale = medium ? FIRE_MEDIUM_PRE_SCALE : FIRE_SMALL_PRE_SCALE;
    const double scale = medium ? FIRE_MEDIUM_SCALE : FIRE_SMALL_SCALE;
    return (unsigned int)(__int64)((double)value * preScale * scale);
}

bool RPCFirePutComponent(RPCWireStream& stream, const float& value,
    unsigned char flags, unsigned char smallBit, unsigned char mediumBit) {
    if ((flags & smallBit) != 0) {
        const unsigned char quantized = (unsigned char)RPCFireQuantize(value, false);
        return stream.Put(&quantized, 1);
    }
    if ((flags & mediumBit) != 0) {
        const unsigned short quantized = (unsigned short)RPCFireQuantize(value, true);
        return stream.Put(&quantized, 2);
    }
    return stream.PutFloat(value);
}

bool RPCFireGetComponent(RPCWireStream& stream, float& value,
    unsigned char flags, unsigned char smallBit, unsigned char mediumBit,
    bool smallCommitBefore, bool mediumCommitBefore) {
    int quantized;
    unsigned int width;
    bool commitBefore;
    const double* scale;
    if ((flags & smallBit) != 0) {
        signed char encoded;
        if (!stream.GetBeforePointerCommit(&encoded, 1)) return false;
        quantized = encoded;
        width = 1;
        commitBefore = smallCommitBefore;
        scale = &FIRE_SMALL_INVERSE;
    } else if ((flags & mediumBit) != 0) {
        short encoded;
        if (!stream.GetBeforePointerCommit(&encoded, 2)) return false;
        quantized = encoded;
        width = 2;
        commitBefore = mediumCommitBefore;
        scale = &FIRE_MEDIUM_INVERSE;
    } else {
        // Uncompressed decoding copies integer bits, unlike float encoding.
        return stream.Get(&value, 4);
    }
    if (commitBefore) stream.CommitReadPointer(width);
    value = static_cast<float>(quantized * *scale);
    if (!commitBefore) stream.CommitReadPointer(width);
    return true;
}
} // namespace

unsigned int CUpdateObjectPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength) {
    // RC06b64c70 / RS06bfc0f0.
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&m_State, 1)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_ObjectID, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Reserve(12, PACKET_ENCODE_OVERFLOW)) return PACKET_ENCODE_OVERFLOW;
    // Integer copy of the position; the pointer commit is delayed past the next FMUL.
    unsigned int positionBits[3];
    positionBits[0] = BitCast<unsigned int>(m_Position.x);
    positionBits[1] = BitCast<unsigned int>(m_Position.y);
    positionBits[2] = BitCast<unsigned int>(m_Position.z);
    const unsigned int positionDestination = m_MarshalPtr;
    std::memcpy(reinterpret_cast<void*>(positionDestination), positionBits, sizeof(positionBits));
    // All four conversions precede the first quaternion-byte capacity check.
    const unsigned char x = RPCUpdateQuantize(m_Orientation.x, &m_MarshalPtr,
        positionDestination + 12);
    const unsigned char y = RPCUpdateQuantize(m_Orientation.y, nullptr, 0);
    const unsigned char z = RPCUpdateQuantize(m_Orientation.z, nullptr, 0);
    const unsigned char w = RPCUpdateQuantize(m_Orientation.w, nullptr, 0);
    if (!stream.Put(&x, 1)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&y, 1)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&z, 1)) return PACKET_ENCODE_OVERFLOW;
    // w is stored at the cached destination, the extra value's FLD/FMUL follows, then the
    // pointer commit, then _ftol.
    if (!stream.Reserve(1, PACKET_ENCODE_OVERFLOW)) return PACKET_ENCODE_OVERFLOW;
    const unsigned int wDestination = m_MarshalPtr;
    std::memcpy(reinterpret_cast<void*>(wDestination), &w, sizeof(w));
    const unsigned char throttleByte = RPCUpdateQuantize(m_Throttle, &m_MarshalPtr, wDestination + 1);
    if (!stream.Put(&throttleByte, 1)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.PutFloat(m_UpdateTime)) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

unsigned int CUpdateObjectPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!stream.Get(&m_State, 1)) return m_MarshalError;
    if (!stream.Get(&m_ObjectID, 4)) return m_MarshalError;
    if (!stream.Get(&m_Position, 12)) return m_MarshalError;
    signed char x;
    signed char y;
    signed char z;
    signed char w;
    // Native reads and commits all four bytes before modifying the quaternion.
    if (!stream.Get(&x, 1)) return m_MarshalError;
    if (!stream.Get(&y, 1)) return m_MarshalError;
    if (!stream.Get(&z, 1)) return m_MarshalError;
    if (!stream.Get(&w, 1)) return m_MarshalError;
    RPCUpdateExpand(x, m_Orientation.x);
    RPCUpdateExpand(y, m_Orientation.y);
    RPCUpdateExpand(z, m_Orientation.z);
    RPCUpdateExpand(w, m_Orientation.w);
    signed char throttleByte;
    if (!stream.Get(&throttleByte, 1)) return m_MarshalError;
    RPCUpdateExpand(throttleByte, m_Throttle);
    if (!stream.Get(&m_UpdateTime, 4)) return m_MarshalError; // Integer bit-copy, no x87.
    return stream.Finish(outLength, false);
}

unsigned int CPopUpDialogPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    // Retail ignores both helper results, including RC's allocation error 5.
    // A sticky marshal error still advances each later checked field's cursor.
    RPCWireDecodeOwnedBlock(*this, stream, m_TitleSize, m_TitleData);
    RPCWireDecodeOwnedBlock(*this, stream, m_TextSize, m_TextData);
    if (!stream.Get(&m_Buttons, 4)) return m_MarshalError;
    return stream.Finish(outLength, false);
}

CFireWeaponPacket::CFireWeaponPacket() : CDAPacket(FLPACKET_COMMON_FIREWEAPON), m_ObjectID(0) {
    m_TargetPos = {FLT_MAX, FLT_MAX, FLT_MAX};
}

unsigned int CFireWeaponPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength) {
    // RC06b651f0 / RS06bfc670.
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&m_ObjectID, 4)) return PACKET_ENCODE_OVERFLOW;
    if (SinglePlayer()) {
        if (!RPCWirePutVector(stream, m_TargetPos)) return PACKET_ENCODE_OVERFLOW;
        const unsigned char count = (unsigned char)m_Hardpoints.size();
        if (!stream.Put(&count, 1)) return PACKET_ENCODE_OVERFLOW;
    } else {
        unsigned char flags = RPCFirePickTier(m_TargetPos.x, true);
        flags |= (unsigned char)(RPCFirePickTier(m_TargetPos.y, true) << 2);
        flags |= (unsigned char)(RPCFirePickTier(m_TargetPos.z, false) << 4);
        if (m_Hardpoints.size() == 1) flags |= FIRE_WEAPON_ONE_HARDPOINT;
        if (!stream.Put(&flags, 1)) return PACKET_ENCODE_OVERFLOW;
        if (!RPCFirePutComponent(stream, m_TargetPos.x, flags, FIRE_WEAPON_X_SMALL, FIRE_WEAPON_X_MEDIUM)) return PACKET_ENCODE_OVERFLOW;
        if (!RPCFirePutComponent(stream, m_TargetPos.y, flags, FIRE_WEAPON_Y_SMALL, FIRE_WEAPON_Y_MEDIUM)) return PACKET_ENCODE_OVERFLOW;
        if (!RPCFirePutComponent(stream, m_TargetPos.z, flags, FIRE_WEAPON_Z_SMALL, FIRE_WEAPON_Z_MEDIUM)) return PACKET_ENCODE_OVERFLOW;
        const unsigned char count = (unsigned char)m_Hardpoints.size();
        // The full-size one-element flag and this low-byte test differ at 257.
        if (count != 1 && !stream.Put(&count, 1)) return PACKET_ENCODE_OVERFLOW;
    }
    for (std::vector<unsigned short>::const_iterator it = m_Hardpoints.begin(); it != m_Hardpoints.end(); ++it) {
        if (!stream.Put(&*it, 2)) return PACKET_ENCODE_OVERFLOW;
    }
    return stream.FinishEncodeSuccess(outLength);
}

unsigned int CFireWeaponPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!stream.Get(&m_ObjectID, 4)) return m_MarshalError;
    unsigned char count;
    if (SinglePlayer()) {
        if (!stream.Get(&m_TargetPos, 12)) return m_MarshalError;
        if (!stream.Get(&count, 1)) return m_MarshalError;
    } else {
        unsigned char flags;
        if (!stream.Get(&flags, 1)) return m_MarshalError;
        // Native commits its stream pointer on different sides of FSTP for
        // these branches; preserve that ordering even for an FP exception.
        if (!RPCFireGetComponent(stream, m_TargetPos.x, flags, FIRE_WEAPON_X_SMALL, FIRE_WEAPON_X_MEDIUM, false, true)) return m_MarshalError;
        if (!RPCFireGetComponent(stream, m_TargetPos.y, flags, FIRE_WEAPON_Y_SMALL, FIRE_WEAPON_Y_MEDIUM, true, false)) return m_MarshalError;
        if (!RPCFireGetComponent(stream, m_TargetPos.z, flags, FIRE_WEAPON_Z_SMALL, FIRE_WEAPON_Z_MEDIUM, true, false)) return m_MarshalError;
        if ((flags & FIRE_WEAPON_ONE_HARDPOINT) != 0) count = 1;
        else if (!stream.Get(&count, 1)) return m_MarshalError;
    }
    for (unsigned int index = 0; index < count; ++index) {
        unsigned short hardpoint;
        if (!stream.Get(&hardpoint, 2)) return m_MarshalError;
        m_Hardpoints.push_back(hardpoint);
    }
    return stream.Finish(outLength, false);
}

CTractorObjectsPacket::CTractorObjectsPacket()
    : CDAPacket(FLPACKET_COMMON_TRACTOROBJECTS), m_ObjectID(0), m_TractorEquipID(0) {}

unsigned int CTractorObjectsPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength) {
    // RC06b697b0 / RS06c00aa0.
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&m_ObjectID, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_TractorEquipID, 2)) return PACKET_ENCODE_OVERFLOW;
    const unsigned short count = (unsigned short)m_TargetIDs.size();
    if (!stream.Put(&count, 2)) return PACKET_ENCODE_OVERFLOW;
    // Retail truncates the count to a WORD but emits every element, independently.
    for (std::vector<unsigned int>::const_iterator it = m_TargetIDs.begin(); it != m_TargetIDs.end(); ++it) {
        if (!stream.Put(&*it, 4)) return PACKET_ENCODE_OVERFLOW;
    }
    return stream.FinishEncodeSuccess(outLength);
}

unsigned int CTractorObjectsPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!stream.Get(&m_ObjectID, 4)) return m_MarshalError;
    if (!stream.Get(&m_TractorEquipID, 2)) return m_MarshalError;
    unsigned short count;
    if (!stream.Get(&count, 2)) return m_MarshalError;
    for (unsigned int index = 0; index < count; ++index) {
        unsigned int targetID;
        if (!stream.Get(&targetID, 4)) return m_MarshalError;
        m_TargetIDs.push_back(targetID); // Decode appends to existing contents.
    }
    return stream.Finish(outLength, false);
}

CGoTradeLanePacket::CGoTradeLanePacket() : CDAPacket(FLPACKET_COMMON_GOTRADELANE) {}

unsigned int CGoTradeLanePacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength) {
    // RC06b68180 / RS06bff470.
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&m_ObjectID, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_TradelaneRing1, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_TradelaneRing2, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_MidLane, 1)) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

unsigned int CGoTradeLanePacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!stream.Get(&m_ObjectID, 4)) return m_MarshalError;
    if (!stream.Get(&m_TradelaneRing1, 4)) return m_MarshalError;
    if (!stream.Get(&m_TradelaneRing2, 4)) return m_MarshalError;
    if (!stream.Get(&m_MidLane, 1)) return m_MarshalError;
    return stream.Finish(outLength, false);
}

CJettisonCargoPacket::CJettisonCargoPacket()
    : CDAPacket(FLPACKET_COMMON_JETTISONCARGO), m_ObjectID(0), m_ItemID(0), m_Count(0) {}

unsigned int CJettisonCargoPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength) {
    // RC06b69530 / RS06c00820.
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&m_ObjectID, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_ItemID, 2)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_Count, 4)) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

unsigned int CJettisonCargoPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!stream.Get(&m_ObjectID, 4)) return m_MarshalError;
    if (!stream.Get(&m_ItemID, 2)) return m_MarshalError;
    if (!stream.Get(&m_Count, 4)) return m_MarshalError;
    return stream.Finish(outLength, false);
}
