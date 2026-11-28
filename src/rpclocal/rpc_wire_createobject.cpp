// The hardpoint-name dictionary and the shared create-object codec: the 0x7c-byte header and
// the Encode and Decode slots of the channel-2 CREATESHIP and CREATESOLAR packets.
//
// Retail: rpclocal.dll, the codec slots of the packet classes.

#include "rpc_containers.h"
#include "rpc_payloads.h"

// Retail imports COMMON.DLL EquipDesc::is_internal (.rdata:06db30d8) and ::make_internal
// (.rdata:06db3070) and uses them as the hardpoint gate on both sides of the wire.
#include "common_goods.h"
// The CREATESHIP / CREATESOLAR codec's other COMMON imports (IAT slots from the call bytes):
// [06db3108] Archetype::LargeIDToSmallID, [06db3000] SmallIDToLargeID, [06db3110]
// GetArchMaxHitPts, [06db305c] SinglePlayer, and the data import [06db3100] SUBOBJ_ID_NONE
// (the slot holds the ADDRESS of the ushort).
#include "common_misc.h"
#include "rpc_packet_classes.h"

#include <cstddef>
#include <cstring>
#include <map>
#include <new>
#include <string>
#include "rpc_containers_internal.h"

// ===========================================================================
// The hardpoint-name dictionary -- FUN_06da2820 (build), FUN_06da2980 (name -> code),
// FUN_06da2a80 (code -> name).
//
// Only the CREATESHIP/CREATESOLAR equipment codec uses it, as a name compressor: a known
// hardpoint ships as one byte instead of a length byte plus the string.
//
// The dictionary is a fixed, null-terminated array of char* in rpclocal's .data
// (06dbb770..06dbb814, terminator 06dbb818); it is not read from a file and cannot grow.
// FUN_06da2820 runs once from the serializer's construction (06d95f07), filling the
// std::map at .data:06dbbf64 and the count at .data:06dbbf78. Codes start at 1:
// FUN_06da2a80 indexes DAT_06dbb76c[code], so code 0 means "not in the dictionary".
//
// The gap is retail's, not a transcription slip: there is no HpRunningLight08 or 09.
// ===========================================================================
static const char* const GRpcHardpointNames[] = {
    nullptr,               // code 0 -- DAT_06dbb76c itself, never a valid hardpoint
    "HpCM01",              // 06dbb770
    "HpCargo01",
    "HpCargo02",
    "HpContrail01",
    "HpContrail02",
    "HpDockLight01",
    "HpDockLight02",
    "HpDockLight03",
    "HpHeadlight",
    "HpMine01",
    "HpRunningLight01",
    "HpRunningLight02",
    "HpRunningLight03",
    "HpRunningLight04",
    "HpRunningLight05",
    "HpRunningLight06",
    "HpRunningLight07",
    "HpRunningLight10",    // no 08 / 09 in retail
    "HpRunningLight11",
    "HpRunningLight12",
    "HpRunningLight13",
    "HpShield01",
    "HpThruster01",
    "HpTurret01",
    "HpTurret02",
    "HpTurret03",
    "HpTurret04",
    "HpTurret05",
    "HpTurret06",
    "HpTurret07",
    "HpTurret08",
    "HpTurret09",
    "HpTurret_U1_01",
    "HpTurret_U1_02",
    "HpTurret_U1_03",
    "HpTurret_U1_04",
    "HpTurret_U1_05",
    "HpTurret_U3_01",
    "HpWeapon01",
    "HpWeapon02",
    "HpWeapon03",
    "HpWeapon04",          // 06dbb814
    nullptr                // 06dbb818, the terminator
};

// .data:06dbbf64, a CRT-initialised global as in retail. Its builder runs from the
// serializer's constructor (FUN_06d95e50 / RpcGetPacketSerializer, reached only from
// IServerImpl::Startup, IClient slot 10 or DumpPacketStats), long after static initialisation.
static std::map<std::string, int> GRpcHardpointMap;

// .data:06dbbf78, the count FUN_06da2820 leaves: 42.
static unsigned int GRpcHardpointCount = 0;

// FUN_06da2820. Codes start at 1.
void RpcBuildHardpointDictionary() {
    GRpcHardpointCount = 0;
    int Code = 1;
    for (const char* const* Entry = &GRpcHardpointNames[1]; *Entry != nullptr; ++Entry) {
        GRpcHardpointMap[std::string(*Entry)] = Code;
        ++Code;
        ++GRpcHardpointCount;
    }
}

unsigned int RpcHardpointDictionaryCount() {
    return GRpcHardpointCount;
}

// FUN_06da2980: the map's find on a std::string of the argument; 0 on a miss.
unsigned int RpcHardpointNameToCode(const char* Name) {
    std::map<std::string, int>::const_iterator It = GRpcHardpointMap.find(std::string(Name));
    if (It == GRpcHardpointMap.end()) {
        return 0;
    }
    return static_cast<unsigned int>(It->second);
}

// FUN_06da2a80. The upper bound is an UNSIGNED compare against the BUILT count, so the valid
// range is [1, count].
const char* RpcHardpointCodeToName(unsigned int Code) {
    if (Code == 0) {
        return nullptr;
    }
    if (Code > GRpcHardpointCount) {
        return nullptr;
    }
    return GRpcHardpointNames[Code];
}

// ===========================================================================
// ch2 0x04 CREATESHIP / 0x42 CREATESOLAR -- the shared 0x7c-byte header codec
//
// Encoder FUN_06da3720, decoder FUN_06da4020. Neither is a whole packet codec: both are
// called from the concrete type's Encode/Decode slot (06d97d20 / 06d98250 for CREATESHIP,
// 06dac7c0 / 06daca80 for CREATESOLAR) after the routing header, and each type's own tail
// follows on return. Every byte below belongs to FRpcCreateObjectWire (Wire+0xNN ==
// packet+0x20+0xNN) and stops at Wire+0x6c: the DamageList's four tail members
// (packet+0x8c..0x98) are NOT touched; only the node chain and the Size at packet+0x88 travel.
//
// Both take three stack arguments that they never read; they run entirely off the packet's
// four marshalling dwords, so the port passes only the FRpcMarshalStream view.
//
// RETURN: 0, or the direction's sticky error (0x16 encode, 0x17 decode).
// ===========================================================================

// 06da3ba0 -- one equipment record.
static void RpcEncodeCreateObjectEquip(FRpcMarshalStream& Stream,
                                       const FRpcEquipWireRecord* Record) {
    unsigned char Flags = 0;
    if (Record->bEquipped != 0) {
        Flags |= kEquipRecordEquipped;
    }
    if (Record->bMission != 0) {
        Flags |= kEquipRecordMission;
    }
    // A SIGNED compare on the int Count.
    if (Record->Count > 255) {
        Flags |= kEquipRecordWideCount;
    }
    // UNSIGNED, on the ushort Id.
    if (Record->Id > 255) {
        Flags |= kEquipRecordWideId;
    }
    // No hardpoint at all, a dictionary hit, or a literal string.
    unsigned char HardpointCode = 0;
    if (Record->Hardpoint == nullptr) {
        Flags |= kEquipRecordNoHardpoint;
    } else {
        HardpointCode =
            static_cast<unsigned char>(RpcHardpointNameToCode(Record->Hardpoint) & 0xffu);
        if (HardpointCode == 0) {
            Flags |= kEquipRecordHardpointText;
        }
    }
    if (Record->Count == 1) {
        Flags |= kEquipRecordUnitCount;
    }
    // float vs double 1.0 (.rdata:06db3c58): the bit is set only on equality, so an
    // undamaged item ships no status byte.
    if (static_cast<double>(Record->Status) == 1.0) {
        Flags |= kEquipRecordFullHealth;
    }

    Stream.PutByte(Flags);
    if ((Flags & kEquipRecordUnitCount) == 0) {
        if ((Flags & kEquipRecordWideCount) != 0) {
            Stream.PutDword(static_cast<unsigned int>(Record->Count));
        } else {
            Stream.PutByte(static_cast<unsigned char>(
                static_cast<unsigned int>(Record->Count) & 0xffu));
        }
    }
    if ((Flags & kEquipRecordFullHealth) == 0) {
        // Status * 255.0 (DAT_06db60f0), ftol, one byte.
        Stream.PutQuantized(Record->Status, FRpcMarshalStream::kPercentScale);
    }
    Stream.PutWord(Archetype::LargeIDToSmallID(Record->ArchId));
    if ((Flags & kEquipRecordWideId) != 0) {
        Stream.PutWord(Record->Id);
    } else {
        Stream.PutByte(static_cast<unsigned char>(Record->Id & 0xffu));
    }
    if ((Flags & kEquipRecordNoHardpoint) != 0) {
        return;
    }
    if ((Flags & kEquipRecordHardpointText) != 0) {
        // Retail sends the LOW BYTE of HardpointSize as the length but the whole WORD's worth
        // of bytes, so a name of 256 bytes or more would ship a truncated length with a
        // full-length body. Retail's own names top out at fifteen characters; reproduced.
        Stream.PutByte(static_cast<unsigned char>(Record->HardpointSize & 0xffu));
        Stream.PutBytes(Record->Hardpoint, Record->HardpointSize);
    } else {
        Stream.PutByte(HardpointCode);
    }
}

// 06da4421 -- the same record, read back.
static bool RpcDecodeCreateObjectEquip(FRpcMarshalStream& Stream,
                                       FRpcEquipWireRecord* Record) {
    unsigned char Flags = 0;
    if (!Stream.GetByte(Flags)) {
        return false;
    }
    // Both bits land as a plain 0/1, not as the mask.
    Record->bMission = static_cast<unsigned char>((Flags >> 1) & 0x01u);
    Record->bEquipped = static_cast<unsigned char>(Flags & 0x01u);

    unsigned int Scratch = 0;
    if ((Flags & kEquipRecordUnitCount) != 0) {
        Record->Count = 1;
    } else if ((Flags & kEquipRecordWideCount) != 0) {
        if (!Stream.GetDword(Scratch)) {
            return false;
        }
        Record->Count = static_cast<int>(Scratch);
    } else {
        unsigned char Narrow = 0;
        if (!Stream.GetByte(Narrow)) {
            return false;
        }
        Record->Count = static_cast<int>(Narrow);                        // zero-extended
    }

    if ((Flags & kEquipRecordFullHealth) != 0) {
        // Exactly 1.0f, the constant the encoder compared against.
        Record->Status = 1.0f;
    } else if (!Stream.GetQuantizedUnsigned(Record->Status,
                                            FRpcMarshalStream::kPercentInvScale)) {
        return false;
    }

    unsigned short Small = 0;
    if (!Stream.GetWord(Small)) {
        return false;
    }
    Record->ArchId = Archetype::SmallIDToLargeID(Small);

    if ((Flags & kEquipRecordWideId) != 0) {
        if (!Stream.GetWord(Record->Id)) {
            return false;
        }
    } else {
        unsigned char Narrow = 0;
        if (!Stream.GetByte(Narrow)) {
            return false;
        }
        Record->Id = static_cast<unsigned short>(Narrow);                // zero-extended
    }

    if ((Flags & kEquipRecordNoHardpoint) != 0) {
        // Both fields cleared again, though the record had already been zeroed.
        Record->HardpointSize = 0;
        Record->Hardpoint = nullptr;
        return true;
    }
    unsigned char Raw = 0;
    if ((Flags & kEquipRecordHardpointText) != 0) {
        if (!Stream.GetByte(Raw)) {
            return false;
        }
        Record->HardpointSize = static_cast<unsigned short>(Raw);
        if (Record->HardpointSize == 0) {
            return true;
        }
        // Untested allocation, stored at once, bound checked after.
        Record->Hardpoint = static_cast<char*>(
            ::operator new(Record->HardpointSize, std::nothrow));
        return Stream.GetBytes(Record->Hardpoint, Record->HardpointSize);
    }
    if (!Stream.GetByte(Raw)) {
        return false;
    }
    // An out-of-range code simply leaves the record hardpointless, which is how retail
    // survives a dictionary mismatch between the two ends of the wire.
    const char* Name = RpcHardpointCodeToName(static_cast<unsigned int>(Raw));
    if (Name == nullptr) {
        return true;
    }
    // strlen+1, stored WITH the terminator; the copy includes the terminator too.
    unsigned int Length = 0;
    while (Name[Length] != '\0') {
        ++Length;
    }
    ++Length;
    Record->HardpointSize = static_cast<unsigned short>(Length & 0xffffu);
    // Untested allocation of the stored WORD.
    Record->Hardpoint = static_cast<char*>(
        ::operator new(static_cast<unsigned int>(Record->HardpointSize), std::nothrow));
    unsigned int Index = 0;
    do {
        Record->Hardpoint[Index] = Name[Index];
    } while (Name[Index++] != '\0');
    return true;
}

// The decoder's collision-group node splice (06da4764) is RpcCollisionGroupListPushBack above.

unsigned int RpcEncodeCreateObjectCommon(FRpcMarshalStream& Stream,
                                         const FRpcCreateObjectWire* Wire) {
    Stream.PutDword(Wire->ObjId);
    // The archetype id goes out narrowed to 16 bits and comes back through SmallIDToLargeID.
    Stream.PutWord(Archetype::LargeIDToSmallID(Wire->ArchetypeNickname));
    Stream.PutDword(Wire->DockingBaseId);
    Stream.PutDword(static_cast<unsigned int>(Wire->VibeGroupId));
    // The swap is retail's: packet+0x34 (Wire+0x14) goes out BEFORE packet+0x30.
    Stream.PutDword(Wire->CostumeBody);
    Stream.PutDword(Wire->CostumeHead);
    // The count goes as a BYTE off the int field.
    Stream.PutByte(static_cast<unsigned char>(
        static_cast<unsigned int>(Wire->IdCount) & 0xffu));
    // IdCount DWORDS, checked and copied as IdCount*4 bytes.
    Stream.PutBytes(Wire->Ids, static_cast<unsigned int>(Wire->IdCount) * 4u);
    Stream.PutDword(Wire->VoiceId);
    // One 12-byte check, then a plain three-dword copy (FUN_06d8f510), not a quantizer.
    Stream.PutBytes(&Wire->PosX, 12u);
    // Four ftol(f * 127.0) bytes. Memory order is w,x,y,z but the wire order is x,y,z,w --
    // OrientW goes LAST.
    Stream.PutQuantized(Wire->OrientX, FRpcMarshalStream::kOrientationScale);
    Stream.PutQuantized(Wire->OrientY, FRpcMarshalStream::kOrientationScale);
    Stream.PutQuantized(Wire->OrientZ, FRpcMarshalStream::kOrientationScale);
    Stream.PutQuantized(Wire->OrientW, FRpcMarshalStream::kOrientationScale);
    {
        // 06da3a9c, the hull fraction: HitPts read as a SIGNED int and rounded to float
        // before the divide by GetArchMaxHitPts(ArchetypeNickname), then * 255.0, ftol, one
        // byte.
        const float HullPoints = static_cast<float>(static_cast<int>(Wire->HitPts));
        const int MaxHitPts = Archetype::GetArchMaxHitPts(Wire->ArchetypeNickname);
        unsigned char Percent = 0;
        if (MaxHitPts != 0) {
            const double Scaled = (static_cast<double>(HullPoints) /
                                   static_cast<double>(MaxHitPts)) *
                                  FRpcMarshalStream::kPercentScale;
            Percent = static_cast<unsigned char>(
                static_cast<unsigned long>(static_cast<long>(Scaled)) & 0xffu);
        }
        // MaxHitPts == 0 cannot be reached through Common.dll (GetArchMaxHitPts defaults
        // to 1 on a miss). If it ever were, retail's FDIVR would produce an infinity and
        // its ftol would return 0x80000000, whose low byte is 0 -- which is the byte the
        // branch above emits. So this is retail's result without retail's undefined cast.
        Stream.PutByte(Percent);
    }
    if (SinglePlayer()) {
        Stream.PutDword(Wire->LoadoutId);
    }
    // The handle's list pointer is null until the first push_back. A null list ships a zero
    // COUNT and no records, which is not the same code path as a present-but-empty list.
    const FRpcEquipWireListHeader* Equip = Wire->Equipment.GetList();
    if (Equip == nullptr) {
        Stream.PutWord(static_cast<unsigned short>(0));
    } else {
        // The LOW WORD of the list's Size.
        Stream.PutWord(static_cast<unsigned short>(Equip->Size & 0xffffu));
        // The dummy is used untested, and so is each node's record (unlike CHARACTERINFO's
        // encoder, which tests it). RpcCreateObjectHeaderWrite builds every list, so every
        // dummy exists here.
        for (const FRpcEquipWireNode* Node = Equip->Head->Next;
             Node != Equip->Head && !Stream.Failed(); Node = Node->Next) {
            RpcEncodeCreateObjectEquip(Stream, Node->Value);
        }
    }
    // The LOW BYTE of the list's size (packet+0x7c): the collision-group count is ONE BYTE
    // here, unlike CHARACTERINFO's dword.
    Stream.PutByte(static_cast<unsigned char>(Wire->CollisionGroups.size() & 0xffu));
    for (std::list<CollisionGroupDesc>::const_iterator Group = Wire->CollisionGroups.begin();
         Group != Wire->CollisionGroups.end() && !Stream.Failed(); ++Group) {
        // One byte of the Id, where CHARACTERINFO sends a word.
        Stream.PutByte(static_cast<unsigned char>(Group->Id & 0xffu));
        // Health, a FLOAT in [0,1], quantized * 255 (CHARACTERINFO sends it raw).
        Stream.PutQuantized(Group->Health, FRpcMarshalStream::kPercentScale);
    }
    if (!SinglePlayer()) {
        return Stream.GetError();
    }
    // The DamageList's size (packet+0x88) as a whole dword.
    Stream.PutDword(static_cast<unsigned int>(Wire->Damage.Entries.size()));
    for (std::list<DamageEntry>::const_iterator Entry = Wire->Damage.Entries.begin();
         Entry != Wire->Damage.Entries.end() && !Stream.Failed(); ++Entry) {
        // SubObjId (value+0x00), Fate (value+0x08), HitPts (value+0x04) -- the middle field
        // goes out LAST.
        Stream.PutWord(Entry->SubObjId);
        Stream.PutDword(static_cast<unsigned int>(Entry->Fate));
        Stream.PutFloat(Entry->HitPts);
    }
    return Stream.GetError();
}

unsigned int RpcDecodeCreateObjectCommon(FRpcMarshalStream& Stream,
                                         FRpcCreateObjectWire* Wire) {
    if (!Stream.GetDword(Wire->ObjId)) {
        return Stream.GetError();
    }
    unsigned short Small = 0;
    if (!Stream.GetWord(Small)) {
        return Stream.GetError();
    }
    Wire->ArchetypeNickname = Archetype::SmallIDToLargeID(Small);
    if (!Stream.GetDword(Wire->DockingBaseId)) {
        return Stream.GetError();
    }
    unsigned int Scratch = 0;
    if (!Stream.GetDword(Scratch)) {
        return Stream.GetError();
    }
    Wire->VibeGroupId = static_cast<int>(Scratch);
    if (!Stream.GetDword(Wire->CostumeBody)) {
        return Stream.GetError();
    }
    if (!Stream.GetDword(Wire->CostumeHead)) {
        return Stream.GetError();
    }
    // The two fields the encoder never sends are cleared here, the only thing in either
    // direction that touches packet+0x38 / +0x3c.
    Wire->CostumeLeftHand = 0;
    Wire->CostumeRightHand = 0;

    unsigned char Narrow = 0;
    if (!Stream.GetByte(Narrow)) {
        return Stream.GetError();
    }
    Wire->IdCount = static_cast<int>(Narrow);                            // zero-extended
    if (Wire->IdCount != 0) {
        // Untested allocation, stored at once.
        Wire->Ids = static_cast<unsigned int*>(
            ::operator new(static_cast<unsigned int>(Wire->IdCount) * 4u, std::nothrow));
        if (!Stream.GetBytes(Wire->Ids, static_cast<unsigned int>(Wire->IdCount) * 4u)) {
            return Stream.GetError();
        }
    }
    if (!Stream.GetDword(Wire->VoiceId)) {
        return Stream.GetError();
    }
    // One 12-byte check, then the plain three-dword copy (FUN_06d8f510), mirrored.
    if (!Stream.GetBytes(&Wire->PosX, 12u)) {
        return Stream.GetError();
    }
    {
        // Retail reads all FOUR bytes first and only then converts, so a short stream leaves
        // none of the four fields written.
        unsigned char Raw[4] = { 0, 0, 0, 0 };
        for (unsigned int Index = 0; Index < 4u; ++Index) {
            if (!Stream.GetByte(Raw[Index])) {
                return Stream.GetError();
            }
        }
        // Sign-extended, then * (1/127).
        Wire->OrientX = static_cast<float>(
            static_cast<double>(static_cast<signed char>(Raw[0])) *
            FRpcMarshalStream::kOrientationInvScale);
        Wire->OrientY = static_cast<float>(
            static_cast<double>(static_cast<signed char>(Raw[1])) *
            FRpcMarshalStream::kOrientationInvScale);
        Wire->OrientZ = static_cast<float>(
            static_cast<double>(static_cast<signed char>(Raw[2])) *
            FRpcMarshalStream::kOrientationInvScale);
        Wire->OrientW = static_cast<float>(
            static_cast<double>(static_cast<signed char>(Raw[3])) *
            FRpcMarshalStream::kOrientationInvScale);
    }
    {
        // 06da435d, the hull fraction back to absolute hit points: GetArchMaxHitPts *
        // (ZERO-extended byte * 1/255), ftol. The decoder multiplies by the reciprocal where
        // the encoder divided, and widens WITHOUT sign where the orientation bytes widened
        // WITH it.
        unsigned char Percent = 0;
        if (!Stream.GetByte(Percent)) {
            return Stream.GetError();
        }
        const double MaxHitPts =
            static_cast<double>(Archetype::GetArchMaxHitPts(Wire->ArchetypeNickname));
        const double Fraction = static_cast<double>(static_cast<unsigned int>(Percent)) *
                                FRpcMarshalStream::kPercentInvScale;
        Wire->HitPts = static_cast<unsigned int>(
            static_cast<long>(MaxHitPts * Fraction));
    }
    if (SinglePlayer()) {
        if (!Stream.GetDword(Wire->LoadoutId)) {
            return Stream.GetError();
        }
    }

    unsigned short Count = 0;
    if (!Stream.GetWord(Count)) {
        return Stream.GetError();
    }
    for (unsigned int Index = 0; Index < static_cast<unsigned int>(Count); ++Index) {
        FRpcEquipWireRecord* Record = static_cast<FRpcEquipWireRecord*>(
            ::operator new(sizeof(FRpcEquipWireRecord), std::nothrow));
        if (Record == nullptr) {
            // Retail SKIPS the record and keeps looping, leaving the stream pointing at a
            // record body it never reads.
            continue;
        }
        RpcContainerInitRecord(Record);
        if (!RpcDecodeCreateObjectEquip(Stream, Record)) {
            // A stream error: retail returns with the record not yet in the list -- leaked,
            // and so it is here.
            return Stream.GetError();
        }
        Wire->Equipment.PushBack(Record);
    }

    unsigned char GroupCount = 0;
    if (!Stream.GetByte(GroupCount)) {
        return Stream.GetError();
    }
    for (unsigned int Index = 0; Index < static_cast<unsigned int>(GroupCount); ++Index) {
        // The node is spliced in FIRST, its value copied from an unwritten stack pair
        // (residue in retail, 0 here); the reads then fill it in place.
        CollisionGroupDesc Blank = {};
        Wire->CollisionGroups.push_back(Blank);
        CollisionGroupDesc& Group = Wire->CollisionGroups.back();
        unsigned char GroupId = 0;
        if (!Stream.GetByte(GroupId)) {
            return Stream.GetError();
        }
        // Only the Id WORD is written (a zero-extended byte).
        Group.Id = static_cast<unsigned short>(GroupId);
        float Health = 0.0f;
        if (!Stream.GetQuantizedUnsigned(Health,
                                         FRpcMarshalStream::kPercentInvScale)) {
            return Stream.GetError();
        }
        Group.Health = Health;
    }

    if (!SinglePlayer()) {
        return Stream.GetError();
    }
    unsigned int DamageCount = 0;
    if (!Stream.GetDword(DamageCount)) {
        return Stream.GetError();
    }
    // A zero count is simply the end of the packet.
    if (DamageCount == 0) {
        return Stream.GetError();
    }
    for (unsigned int Index = 0; Index < DamageCount; ++Index) {
        // Retail appends a default DamageEntry { SUBOBJ_ID_NONE, -1.0f, 0 } (untested 0x14
        // node) and bumps the list's size (packet+0x88, the port's Count) first; the reads
        // then fill the node in place, so a short stream leaves the defaults in it.
        Wire->Damage.Entries.push_back(DamageEntry());
        ++Wire->Damage.Count;
        DamageEntry& Entry = Wire->Damage.Entries.back();
        if (!Stream.GetWord(Entry.SubObjId)) {
            return Stream.GetError();
        }
        unsigned int Fate = 0;
        if (!Stream.GetDword(Fate)) {
            return Stream.GetError();
        }
        Entry.Fate = static_cast<DamageEntry::SubObjFate>(Fate);
        // Four raw bytes into value+0x04, the float HitPts.
        if (!Stream.GetFloat(Entry.HitPts)) {
            return Stream.GetError();
        }
    }
    return Stream.GetError();
}

// ===========================================================================
// The four OUTER wire slots -- ch2 0x04 CREATESHIP and ch2 0x42 CREATESOLAR
//
//   0x06d97d20 CREATESHIP  encode   0x06d98250 CREATESHIP  decode
//   0x06dac7c0 CREATESOLAR encode   0x06daca80 CREATESOLAR decode
//
// Each is the packet vtable's own +0x04 / +0x08 entry. Shape, identical in all four:
//   1. fill packet+0x10..0x1c -- Cursor = 0, Limit = arg2, Ptr = the buffer, Error = 0;
//   2. the routing-header hook -- FUN_06da1380 out (two bytes, cursor := 2),
//      FUN_06da13c0 back (a no-op, the dispatcher already ate them);
//   3. the shared 0x7c header, FUN_06da3720 / FUN_06da4020;
//   4. this type's own tail, below;
//   5. FUN_06da13c0 again as the trailer hook, in BOTH directions;
//   6. *arg3 = the cursor, then the per-type statistics record.
//
// The DamageList's four tail members (packet+0x8c..0x98: bDestroyed, cause, inflictor id and
// inflictor owner) do NOT travel: no slot touches payload below +0x7c, and the shared codec
// stops at packet+0x88. They exist only on the in-process FUN_06d8c830 / FUN_06d84ed0 path.
//
// Argument asymmetry: encode's arg1 is a pointer TO the buffer pointer (06d97d37 / 06dac7d4
// dereference it); decode's arg1 IS the buffer (06d9826b / 06daca9a).
//
// The epilogue's statistics record (FUN_06da16b0 -> FUN_06da1730 on .data:DAT_06dbbf4c) is
// RpcRecordEncodedPacket / RpcRecordDecodedPacket (rpc_transport.cpp). The decode side's
// maximum really is `if (Cursor > Max + 2) Max = Cursor + 2` (06d985ea), NOT
// `if (Cursor + 2 > Max)`; both decoders emit it identically, so it is retail's.
// ===========================================================================

// Both create-object slots move packet+0xa0..0xa8 as ONE twelve-byte run, so the three
// members must be adjacent with no padding.
//
// The port's shared header is not retail's 0x7c bytes (its two containers are this
// toolchain's std::list and DamageList), so each tail is pinned RELATIVE to its first field:
// retail offset minus 0x7c on the right-hand side.
static_assert(offsetof(FPayloadServerCreateShip, bUsingTradelane) == sizeof(FRpcCreateObjectWire),
              "CREATESHIP's tail follows the shared header directly");
static_assert(offsetof(FPayloadServerCreateSolar, bDestructible) == sizeof(FRpcCreateObjectWire),
              "CREATESOLAR's tail follows the shared header directly");
static_assert(offsetof(FPayloadServerCreateShip, VelXBits) -
                  offsetof(FPayloadServerCreateShip, bUsingTradelane) == 0x80 - 0x7c,
              "the twelve-byte run starts at CREATESHIP payload+0x80");
static_assert(offsetof(FPayloadServerCreateShip, VelY) -
                  offsetof(FPayloadServerCreateShip, bUsingTradelane) == 0x84 - 0x7c,
              "FUN_06d8f510 moves packet+0xa0, +0xa4 and +0xa8 back to back");
static_assert(offsetof(FPayloadServerCreateShip, VelZ) -
                  offsetof(FPayloadServerCreateShip, bUsingTradelane) == 0x88 - 0x7c,
              "FUN_06d8f510 moves packet+0xa0, +0xa4 and +0xa8 back to back");
static_assert(offsetof(FPayloadServerCreateShip, Throttle) -
                  offsetof(FPayloadServerCreateShip, bUsingTradelane) == 0x98 - 0x7c,
              "the 127.0-quantized float is CREATESHIP payload+0x98");
static_assert(offsetof(FPayloadServerCreateShip, DisplayNameLength) -
                  offsetof(FPayloadServerCreateShip, bUsingTradelane) == 0xb8 - 0x7c,
              "the wide display name is length at payload+0xb8, buffer at +0xbc");
static_assert(sizeof(FPayloadServerCreateShip) -
                  offsetof(FPayloadServerCreateShip, bUsingTradelane) == 0xcc - 0x7c,
              "CREATESHIP's tail is 0x50 bytes (retail payload 0xcc)");
static_assert(offsetof(FPayloadServerCreateSolar, NameASize) -
                  offsetof(FPayloadServerCreateSolar, bDestructible) == 0x80 - 0x7c,
              "FUN_06da1620 is handed &payload+0x80 for CREATESOLAR's first name block");
static_assert(offsetof(FPayloadServerCreateSolar, NameBSize) -
                  offsetof(FPayloadServerCreateSolar, bDestructible) == 0x88 - 0x7c,
              "FUN_06da1620 is handed &payload+0x88 for CREATESOLAR's second name block");
static_assert(sizeof(FPayloadServerCreateSolar) -
                  offsetof(FPayloadServerCreateSolar, bDestructible) == 0x98 - 0x7c,
              "CREATESOLAR's tail is 0x1c bytes (retail payload 0x98)");

// The create-object encoders inline this pair twice each (CREATESHIP 06d9803b / 06d980d8,
// CREATESOLAR 06dac923 / 06dac9aa).
bool RpcPutSizedBlock(FRpcMarshalStream& Stream, unsigned int Size,
                      const void* Buffer) {
    if (!Stream.PutDword(Size)) {
        return false;
    }
    return Stream.PutBytes(Buffer, Size);
}

// FUN_06da1620, the decode-side counterpart, called with a pointer to the CONTIGUOUS
// {Size, Buffer} pair. Retail allocates BEFORE the second bounds check, so the pointer is
// stored even when the read then fails -- the packet's destructor frees it either way.
bool RpcGetSizedBlock(FRpcMarshalStream& Stream, unsigned int& OutSize,
                      void*& OutBuffer) {
    if (!Stream.GetDword(OutSize)) {
        return false;
    }
    OutBuffer = ::operator new(OutSize, std::nothrow);                   // untested
    return Stream.GetBytes(OutBuffer, OutSize);
}

// ===========================================================================
// The four OUTER wire slots of the create-object pair
//
//   ch2 0x04 CREATESHIP   encode 0x06d97d20 (vtable .rdata:06db3fc8)
//                         decode 0x06d98250 (vtable .rdata:06db3fcc)
//   ch2 0x42 CREATESOLAR  encode 0x06dac7c0
//                         decode 0x06daca80 (vtable .rdata:06db52a4)
//
// These are the packet vtable's +0x04 / +0x08 entries themselves. Each one sets the
// four marshalling dwords up, runs the two-byte routing header hook, calls the shared
// 0x7c header codec above, ships its own tail and reports the byte count. They pass their
// three stack arguments straight through to FUN_06da3720 / FUN_06da4020, which read none.
//
// Same per-direction asymmetry as CHARACTERINFO: encode's first argument is a pointer TO
// the buffer pointer (never written back), decode's IS the buffer; encode's count
// includes the two routing bytes FUN_06da1380 writes, decode's (no-op hook FUN_06da13c0)
// excludes them.
// ===========================================================================
// 0x06d97d20 -- CREATESHIP, packet vtable +0x04.
unsigned int FPacket_FLPACKET_SERVER_CREATESHIP::Encode(unsigned char** BufferHolder,
                                                        unsigned int Capacity,
                                                        unsigned int* OutLength) {
    FRpcMarshalStream Stream(*this, *BufferHolder, Capacity);
    // The two routing bytes; the cursor starts at 2.
    Stream.PutHeaderUnchecked(RpcPacketHeaderWord(PacketId));
    // Retail DISCARDS the shared header's return value and lets the sticky error stop the
    // first field below.
    RpcEncodeCreateObjectCommon(Stream, &Wire.Common);

    unsigned char Flags = 0;
    if (Wire.bUsingTradelane != 0) {                                          // byte test
        Flags |= kCreateShipFlagUsingTradelane;
    }
    if (Wire.OwnerPlayer != 0) {                                          // DWORD test
        Flags |= kCreateShipFlagOwnerPlayer;
    }
    if (Wire.bMarkedBy != 0) {                                          // byte test
        Flags |= kCreateShipFlagMarkedBy;
    }
    if (!Stream.PutByte(Flags)) {
        return Stream.GetError();
    }

    // One 12-byte check, then a plain three-dword move (FUN_06d8f510) of a stack copy of
    // packet+0xa0..0xa8, in memory order.
    unsigned char VectorBytes[12];
    memcpy(VectorBytes, &Wire.VelXBits, sizeof(VectorBytes));
    if (!Stream.PutBytes(VectorBytes, sizeof(VectorBytes))) {
        return Stream.GetError();
    }
    // Throttle * 127.0 (DAT_06db3fd8), ftol, one byte.
    if (!Stream.PutQuantized(Wire.Throttle, FRpcMarshalStream::kOrientationScale)) {
        return Stream.GetError();
    }
    if (!Stream.PutWord(Wire.GroupNameId)) {
        return Stream.GetError();
    }
    if (!Stream.PutByte(Wire.ReputationRank)) {
        return Stream.GetError();
    }

    if ((Flags & kCreateShipFlagOwnerPlayer) != 0) {
        // Only the LOW BYTE of the dword travels; the decoder zero-extends it back.
        if (!Stream.PutByte((unsigned char)(Wire.OwnerPlayer & 0xffu))) {
            return Stream.GetError();
        }
        // GroupId rides on this branch ONLY; the decoder leaves the packet's zero in place
        // when the bit is clear.
        if (!Stream.PutWord(Wire.GroupId)) {
            return Stream.GetError();
        }
        if (!SinglePlayer()) {
            // Retail writes the LOW BYTE of the dword length but copies `length * 2` bytes off
            // the full dword: its own desynchronisation for a name of 128 characters or more;
            // reproduced.
            if (!Stream.PutByte((unsigned char)(Wire.DisplayNameLength & 0xffu))) {
                return Stream.GetError();
            }
            if (!Stream.PutBytes(Wire.DisplayName, Wire.DisplayNameLength * 2u)) {
                return Stream.GetError();
            }
        }
    } else if (!SinglePlayer()) {
        if (!RpcPutSizedBlock(Stream, Wire.NameASize, Wire.NameABuffer)) {
            return Stream.GetError();
        }
        if (!RpcPutSizedBlock(Stream, Wire.NameBSize, Wire.NameBBuffer)) {
            return Stream.GetError();
        }
    }

    // Retail asks SinglePlayer() a second time here (a pure read, so the same answer).
    if (!SinglePlayer()) {
        if (!Stream.PutDword(Wire.Affiliation)) {
            return Stream.GetError();
        }
        // The attitude, [-1,+1], * 127.0.
        if (!Stream.PutQuantized(Wire.Attitude, FRpcMarshalStream::kOrientationScale)) {
            return Stream.GetError();
        }
    }
    *OutLength = Stream.Length();
    // Retail runs the byte-statistics tail on the SUCCESS PATH ONLY. See FPacketWireStats.
    RpcRecordEncodedPacket(PacketId, Stream.Length());
    return 0;
}

// 0x06d98250 -- CREATESHIP, packet vtable +0x08.
unsigned int FPacket_FLPACKET_SERVER_CREATESHIP::Decode(const unsigned char* Buffer,
                                                        unsigned int Size, unsigned int* OutLength) {
    // The buffer pointer is taken with no dereference; the header hook reads nothing.
    FRpcMarshalStream Stream(*this, const_cast<unsigned char*>(Buffer), Size);
    // The shared header's return value is discarded, as on the encode side.
    RpcDecodeCreateObjectCommon(Stream, &Wire.Common);

    unsigned char Flags = 0;
    if (!Stream.GetByte(Flags)) {
        return Stream.GetError();
    }
    // Both bits store the literal 1, and a clear bit leaves the field alone rather than
    // zeroing it (the packet arrives zeroed).
    if ((Flags & kCreateShipFlagUsingTradelane) != 0) {
        Wire.bUsingTradelane = 1;
    }
    if ((Flags & kCreateShipFlagMarkedBy) != 0) {
        Wire.bMarkedBy = 1;
    }

    // The same three dwords, read back in place.
    if (!Stream.GetBytes(&Wire.VelXBits, 12u)) {
        return Stream.GetError();
    }
    // SIGNED * 1/127 (DAT_06db3fe0), which is what makes the byte cover [-1,+1].
    if (!Stream.GetQuantizedSigned(Wire.Throttle,
                                   FRpcMarshalStream::kOrientationInvScale)) {
        return Stream.GetError();
    }
    if (!Stream.GetWord(Wire.GroupNameId)) {
        return Stream.GetError();
    }
    if (!Stream.GetByte(Wire.ReputationRank)) {
        return Stream.GetError();
    }

    if ((Flags & kCreateShipFlagOwnerPlayer) != 0) {
        unsigned char Narrow = 0;
        if (!Stream.GetByte(Narrow)) {
            return Stream.GetError();
        }
        // ZERO-extended into the whole dword.
        Wire.OwnerPlayer = (unsigned int)Narrow;
        if (!Stream.GetWord(Wire.GroupId)) {
            return Stream.GetError();
        }
        if (!SinglePlayer()) {
            unsigned char LengthByte = 0;
            if (!Stream.GetByte(LengthByte)) {
                return Stream.GetError();
            }
            // 06d98461: retail SIGN-extends this count and uses the signed value for the
            // stored length, the untested new(2*n + 2) and the byte run. A byte of 0x80..0xff
            // therefore wraps the cursor backwards past the bound check and copies a wrapped
            // count -- reproduced as it is.
            const unsigned int Length = (unsigned int)(int)(signed char)LengthByte;
            Wire.DisplayNameLength = Length;
            Wire.DisplayName = static_cast<wchar_t*>(
                ::operator new((Length * 2u) + 2u, std::nothrow));
            if (!Stream.GetBytes(Wire.DisplayName, Length * 2u)) {
                return Stream.GetError();
            }
            Wire.DisplayName[Length] = L'\0';
        }
    } else if (!SinglePlayer()) {
        if (!RpcGetSizedBlock(Stream, Wire.NameASize, Wire.NameABuffer)) {
            return Stream.GetError();
        }
        if (!RpcGetSizedBlock(Stream, Wire.NameBSize, Wire.NameBBuffer)) {
            return Stream.GetError();
        }
    }

    if (!SinglePlayer()) {
        if (!Stream.GetDword(Wire.Affiliation)) {
            return Stream.GetError();
        }
        // Signed * 1/127, same as Throttle.
        if (!Stream.GetQuantizedSigned(Wire.Attitude,
                                       FRpcMarshalStream::kOrientationInvScale)) {
            return Stream.GetError();
        }
    }
    *OutLength = Stream.Length();
    // Retail runs the byte-statistics tail on the SUCCESS PATH ONLY. See FPacketWireStats.
    RpcRecordDecodedPacket(PacketId, Stream.Length());
    return 0;
}

// 0x06dac7c0 -- CREATESOLAR, packet vtable +0x04. Shorter than CREATESHIP and with NO flag
// byte: its two leading bytes go out unconditionally, and the reputation pair comes BEFORE
// the two name blocks rather than after them.
unsigned int FPacket_FLPACKET_SERVER_CREATESOLAR::Encode(unsigned char** BufferHolder,
                                                         unsigned int Capacity,
                                                         unsigned int* OutLength) {
    FRpcMarshalStream Stream(*this, *BufferHolder, Capacity);
    Stream.PutHeaderUnchecked(RpcPacketHeaderWord(PacketId));
    RpcEncodeCreateObjectCommon(Stream, &Wire.Common);
    if (!Stream.PutByte(Wire.bDestructible)) {
        return Stream.GetError();
    }
    if (!Stream.PutByte(Wire.bMarkedBy)) {
        return Stream.GetError();
    }
    if (!SinglePlayer()) {
        if (!Stream.PutDword(Wire.Affiliation)) {
            return Stream.GetError();
        }
        // Attitude * 127.0.
        if (!Stream.PutQuantized(Wire.Attitude, FRpcMarshalStream::kOrientationScale)) {
            return Stream.GetError();
        }
        if (!RpcPutSizedBlock(Stream, Wire.NameASize, Wire.NameABuffer)) {
            return Stream.GetError();
        }
        if (!RpcPutSizedBlock(Stream, Wire.NameBSize, Wire.NameBBuffer)) {
            return Stream.GetError();
        }
    }
    *OutLength = Stream.Length();
    // Retail runs the byte-statistics tail on the SUCCESS PATH ONLY. See FPacketWireStats.
    RpcRecordEncodedPacket(PacketId, Stream.Length());
    return 0;
}

// 0x06daca80 -- CREATESOLAR, packet vtable +0x08.
unsigned int FPacket_FLPACKET_SERVER_CREATESOLAR::Decode(const unsigned char* Buffer,
                                                         unsigned int Size, unsigned int* OutLength) {
    FRpcMarshalStream Stream(*this, const_cast<unsigned char*>(Buffer), Size);
    // The shared header's result is discarded.
    RpcDecodeCreateObjectCommon(Stream, &Wire.Common);
    if (!Stream.GetByte(Wire.bDestructible)) {
        return Stream.GetError();
    }
    if (!Stream.GetByte(Wire.bMarkedBy)) {
        return Stream.GetError();
    }
    if (!SinglePlayer()) {
        if (!Stream.GetDword(Wire.Affiliation)) {
            return Stream.GetError();
        }
        // Signed * 1/127, like every quantized field in these tails (the 255.0 pair belongs
        // to the shared header codec).
        if (!Stream.GetQuantizedSigned(Wire.Attitude,
                                       FRpcMarshalStream::kOrientationInvScale)) {
            return Stream.GetError();
        }
        if (!RpcGetSizedBlock(Stream, Wire.NameASize, Wire.NameABuffer)) {
            return Stream.GetError();
        }
        if (!RpcGetSizedBlock(Stream, Wire.NameBSize, Wire.NameBBuffer)) {
            return Stream.GetError();
        }
    }
    *OutLength = Stream.Length();
    // Retail runs the byte-statistics tail on the SUCCESS PATH ONLY. See FPacketWireStats.
    RpcRecordDecodedPacket(PacketId, Stream.Length());
    return 0;
}
