// CharacterSet: the character-select list that Server.dll builds for every saved character, the
// list that IClient slot 13 (CHARACTERINFO) carries, declared once for Server.dll, rpclocal.dll
// and freelancer.exe.
//
// The names are retail's, from RTTI; the derivation is below.
//
// Retail: Server.dll, class CharacterSet.

#pragma once

// ===========================================================================
// server_characterset.h -- the character-select list: the record Server.dll
// builds for every saved character, the list IClient slot 13 (ch2 0x03
// FLPACKET_SERVER_CHARACTERINFO) carries, and the ONE declaration Server.dll,
// rpclocal.dll and freelancer.exe all read it through.
//
// NAMES. Retail's own, from RTTI. Server.dll's IServerImpl::CharacterInfoReq
// stamps .rdata:06d6ada8 on its 0x18-byte local (.text:06d45288) and, in the
// teardown, .rdata:06d6ada0 (.text:06d4531d). The locators behind them:
//   .rdata:06d6ada4 -> 06d70910, type .rdata:06d7091c
//       -> .data:06d8d0ec ".?AV?$OwnerList@UCharacterInfo@CCharacterSet@@@@"
//   .rdata:06d6ad9c -> 06d70954, type .rdata:06d70960
//       -> .data:06d8d128 ".?AV?$MetaList@UCharacterInfo@CCharacterSet@@@@"
// and 06d70910's base list names MetaList<> as OwnerList<>'s base
// (.rdata:06d70924). freelancer.exe carries the same two descriptors
// (.data:00615b24 / 00615b5c). So the record is `struct
// CharacterSet::CharacterInfo` and the list is OwnerList<> of it -- the
// template in common_metalist.h, whose MetaList<GoodDesc> bodies are
// instruction-for-instruction what this instantiation compiled to:
//   * CharacterInfoReq's teardown (.text:06d452c0 .. .text:06d45341) is
//     OwnerList::free (record destructor FUN_06d45e50 + free, Data = 0, then
//     the nodes through FUN_06d0f970 = FreeNode) followed by MetaList's
//     destructor (the MetaList vptr, then the pool drain);
//   * the builder's FUN_06d5b0b0 / FUN_06d5a930 / FUN_06d11850 are prepend /
//     append / AllocNode, and its inline link at .text:06d49eda .. 06d49ef1
//     is InsertAfter;
//   * rpclocal's FUN_06d852e0 / FUN_06d85340 (vtables .rdata:06db3758 /
//     06db3754) are ~MetaList / ~OwnerList of the same instantiation;
//   * freelancer.exe's FUN_005ae700 is append.
//
// WHAT THE 0x18 OBJECT IS. The OwnerList sits at +0x00 with ITS OWN vptr as
// the complete-object vptr (the locator at 06d70910 has offset 0), so whatever
// encloses it adds no virtual function; the only other field is the dword at
// +0x14. That the enclosing type is CharacterSet itself is the natural reading
// of the RTTI (CharacterInfo is nested in it) but is NOT proven by a descriptor
// of its own -- CharacterSet has none, because it is not polymorphic.
//
// MODERN TYPES. Retail's two strings are MSVCP60 basic_string<unsigned short>
// (VC6 spelled wchar_t that way) and its two lists are VC6 std::list; the port
// uses std::wstring and std::list, so the record is not 0x2dc bytes here and no
// offset below is a byte offset of the port's struct. They are retail's record
// offsets, kept because every reader in every module is written against them.
// Only the ORDER and the VALUES are retail's.
// ===========================================================================

#include "server_types.h"   // CHARACTER_ID
#include "common_goods.h"          // EquipDesc, CollisionGroupDesc, Costume, OwnerList<T>

#include <list>
#include <string>

class CharacterSet
{
public:
    struct CharacterInfo;

    // +0x00 .. +0x13. m_UseHeap is false on every constructor in all three
    // modules (CharacterInfoReq's inline stores .text:06d45278 .. 06d45284;
    // rpclocal FUN_06d852c0 with `PUSH EBP` = 0 at .text:06d844ad).
    COwnerList<CharacterInfo> characters;

    // +0x14. Server fills it from PlayerData::m_SaveFailureCount (+0x344) and
    // then zeroes the counter (.text:06d49f21 .. .text:06d49f39); rpclocal
    // carries it as the payload's first dword (06d89e9d / 06d84a93);
    // freelancer.exe copies it to its connect context +0x1cc (.text:005aac82).
    // CharacterInfoReq never writes it when its bool is true (the local is
    // uninitialised there); the port's constructor zeroes it.
    unsigned int saveFailureCount;

    // Defined below, after OwnerListDeleteData's specialisation for the record:
    // the constructor is what instantiates OwnerList<CharacterInfo>'s vtable,
    // and with it free() and the element delete.
    CharacterSet();
};

// The record. Server.dll FUN_06d499c0 builds it from a PlayerData::SavedCharacter
// (the per-field source is named on each member); freelancer.exe FUN_005aa9c0
// copies it member by member (.text:005aab18 .. .text:005aac5b) and FUN_005ab250
// reads it at character select.
struct CharacterSet::CharacterInfo
{
    CharacterID id;                 // +0x000 the m_SavedCharacters key (.text:06d49bdc)
    // +0x200 / +0x201: stricmp(FileName, "Restart.fl") == 0 and
    // stricmp(FileName, "AutoSave.fl") == 0 (.text:06d49bee / .text:06d49c05,
    // `NEG / SBB / INC`). Also the first two keys of the list's sort order.
    unsigned char isRestart;        // +0x200
    unsigned char isAutoSave;       // +0x201
    std::wstring name;               // +0x204 <- SavedCharacter::Name
    std::wstring description;        // +0x214 <- ::Description; L"" for the autosave
    unsigned int descripStrID;       // +0x224 <- ::descripStrID; 0x65c for the autosave
    // +0x228 / +0x22c: a FILETIME -- CompareFileTime reads it at .text:06d4999d.
    unsigned int timestampLow;       // +0x228 <- ::timestampLow  (dwLowDateTime)
    unsigned int timestampHigh;      // +0x22c <- ::timestampHigh (dwHighDateTime)
    unsigned int shipArchetype;      // +0x230 <- ::ShipArchetype
    int money;                       // +0x234 <- ::Money
    int numKills;                    // +0x238 <- ::numKills
    int numMissionSuccesses;         // +0x23c <- ::numMissionSuccesses
    int numMissionFailures;          // +0x240 <- ::numMissionFailures
    float hullStatus;                // +0x244 <- ::hullStatus
    // +0x248 is a COMMON.DLL EquipDescList: the inlined constructor calls
    // ??0EquipDescList@@QAE@XZ on it (Server .text:06d49b56 via .rdata:06d648f0,
    // rpclocal .text:06d845b0 via .rdata:06db30b8), and rpclocal's EH map destroys it
    // with the imported ~EquipDescList (Unwind@06db2349, ECX = record+0x248). In
    // freelancer.exe the same member's ctor/operator= are expanded to the underlying
    // std::list<EquipDesc> imports (.text:005aaa9a, .text:005aabe7).
    EquipDescList equipment;                     // +0x248 <- ::Equipment
    std::list<CollisionGroupDesc> collisionGroups; // +0x254 <- ::CollisionGroups
    unsigned int systemID;           // +0x260 <- ::SystemId   (.text:06d49dab)
    unsigned int baseID;             // +0x264 <- ::BaseId     (.text:06d49db7)
    unsigned int locationID;         // +0x268 <- ::LocationId (.text:06d49dc3)
    unsigned int voiceID;            // +0x26c <- CreateID(::Voice's text) (.text:06d49dd6)
    unsigned int rank;               // +0x270 <- ::Rank       (.text:06d49de2)
    Costume comCostume;              // +0x274 <- ::comCostume  (.text:06d49e3a)
    Costume baseCostume;             // +0x2a8 <- ::BaseCostume (.text:06d49dee)

    // The constructor both Server (.text:06d49ae1 .. .text:06d49bb7) and
    // freelancer.exe (.text:005aaa27 .. .text:005aab00) inline: the key's first
    // byte, both flags and every dword are zeroed, the two Costumes go through
    // their constructor (FUN_06d0a060 / FUN_004cdc10: the four parts and the
    // count, not the accessory slots). Each costume copy reads accessory ids
    // only up to AccessoryCount; the remaining slots stay unwritten.
    CharacterInfo()
        : isRestart(0), isAutoSave(0), descripStrID(0), timestampLow(0), timestampHigh(0),
          shipArchetype(0), money(0), numKills(0), numMissionSuccesses(0),
          numMissionFailures(0), hullStatus(0.0f), systemID(0), baseID(0), locationID(0),
          voiceID(0), rank(0)
    {
        id.m_Buffer[0] = '\0';
        // RS 06bd4eb0 / Server 06d0a060 / game 004cdc10: comCostume, then BaseCostume.
        comCostume.m_PartIDs[0] = 0;
        comCostume.m_PartIDs[1] = 0;
        comCostume.m_PartIDs[2] = 0;
        comCostume.m_PartIDs[3] = 0;
        comCostume.m_AccessoryCount = 0;
        baseCostume.m_PartIDs[0] = 0;
        baseCostume.m_PartIDs[1] = 0;
        baseCostume.m_PartIDs[2] = 0;
        baseCostume.m_PartIDs[3] = 0;
        baseCostume.m_AccessoryCount = 0;
    }
};

// OwnerList<T>::free deletes its elements through OwnerListDeleteData. This
// record has real members, and retail's free runs its destructor before the
// free: Server FUN_06d45e50 + FUN_06d5ffb0 (.text:06d452eb / .text:06d452f1),
// rpclocal FUN_06d85340's record pass (the two lists, the two strings, then the
// block, .text:06d85396 .. .text:06d853d3).
template <>
inline void OwnerListDeleteData<CharacterSet::CharacterInfo>(CharacterSet::CharacterInfo* data)
{
    delete data;
}

// The retail Costume assignment every CharacterInfo copy uses (Server inline at
// .text:06d49df4 .. .text:06d49e7f, freelancer.exe FUN_0053c250): the four
// parts, the count, then only `count` accessory ids, with a SIGNED count test
// (`JLE` / `JL`).
inline void CharacterInfoCopyCostume(Costume& dest, Costume const& source)
{
    dest.m_PartIDs[0] = source.m_PartIDs[0];
    dest.m_PartIDs[1] = source.m_PartIDs[1];
    dest.m_PartIDs[2] = source.m_PartIDs[2];
    dest.m_PartIDs[3] = source.m_PartIDs[3];
    dest.m_AccessoryCount = source.m_AccessoryCount;
    for (int index = 0; index < (int)dest.m_AccessoryCount; ++index)
        dest.m_AccessoryIDs[index] = source.m_AccessoryIDs[index];
}

inline CharacterSet::CharacterSet()
    : characters(), saveFailureCount(0)
{
}
