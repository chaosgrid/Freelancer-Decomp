// CharacterSet: the character-select list that Server.dll builds for every saved character, the
// list that FLPACKET_SERVER_CHARACTERINFO carries, declared once for Server.dll, rpclocal.dll
// and freelancer.exe.
//
// The list is a COwnerList of CharacterInfo records (MetaList.h). The record keeps the original
// member order and values; its strings are std::wstring and its lists std::list, so its layout
// differs from the original one.
//
// Retail: Server.dll, class CCharacterSet (RTTI OwnerList<CCharacterSet::CharacterInfo>).

#pragma once

#include "IServerTypes.h"
#include "Common/Archetype.h"
#include "Common/Costume.h"
#include "Common/EquipDesc.h"
#include "Common/MetaList.h"

#include <list>
#include <string>

class CharacterSet
{
public:
    struct CharacterInfo;

    // m_UseHeap is false in every module.
    COwnerList<CharacterInfo> Characters;

    // Server fills it from PlayerData::SaveFailureCount and then zeroes the
    // counter; rpclocal carries it as the payload's first dword; freelancer.exe
    // copies it to its connect context. When CharacterInfoReq's bool is true the
    // original leaves it unset; here the constructor zeroes it.
    unsigned int SaveFailureCount;

    // Defined below, after OwnerListDeleteData's specialisation for the record:
    // the constructor is what instantiates COwnerList<CharacterInfo>'s virtual
    // functions, and with them Free() and the element delete.
    CharacterSet();
};

// The record. Server.dll builds it from a PlayerData::SavedCharacter (each
// member comes from the SavedCharacter member of the same name unless its
// comment says otherwise); freelancer.exe copies it member by member and reads
// it at character select.
struct CharacterSet::CharacterInfo
{
    // The description string id every autosave record gets in place of its own.
    enum : unsigned int { AUTOSAVE_DESCRIP_STRID = 0x65c };

    CharacterID ID;                // the SavedCharacters key
    // stricmp(FileName, "Restart.fl") == 0 and stricmp(FileName, "AutoSave.fl") == 0.
    // Also the first two keys of the list's sort order.
    unsigned char IsRestart;
    unsigned char IsAutoSave;
    std::wstring Name;
    std::wstring Description;        // L"" for the autosave
    unsigned int DescripStrID;       // AUTOSAVE_DESCRIP_STRID for the autosave
    // A FILETIME, compared with CompareFileTime.
    unsigned int TimestampLow;       // dwLowDateTime
    unsigned int TimestampHigh;      // dwHighDateTime
    unsigned int ShipArchetype;
    int Money;
    int NumKills;
    int NumMissionSuccesses;
    int NumMissionFailures;
    float HullStatus;
    // Common.dll's EquipDescList, built and destroyed through its imported
    // constructor and destructor.
    EquipDescList Equipment;
    std::list<CollisionGroupDesc> CollisionGroups;
    unsigned int SystemID;
    unsigned int BaseID;
    unsigned int LocationID;
    unsigned int VoiceID;            // CreateID of SavedCharacter::Voice's text
    unsigned int Rank;
    Costume ComCostume;
    Costume BaseCostume;

    // The constructor that Server and freelancer.exe inline: the key's first
    // byte, both flags and every dword are zeroed, the two Costumes go through
    // their constructor (the four parts and the count, not the accessory
    // slots). Each costume copy reads accessory ids only up to AccessoryCount;
    // the remaining slots stay unwritten.
    CharacterInfo()
        : IsRestart(0), IsAutoSave(0), DescripStrID(0), TimestampLow(0), TimestampHigh(0),
          ShipArchetype(0), Money(0), NumKills(0), NumMissionSuccesses(0),
          NumMissionFailures(0), HullStatus(0.0f), SystemID(0), BaseID(0), LocationID(0),
          VoiceID(0), Rank(0)
    {
        ID.Buffer[0] = '\0';
        // The Costume constructor: ComCostume, then BaseCostume.
        ComCostume.PartIDs[0] = 0;
        ComCostume.PartIDs[1] = 0;
        ComCostume.PartIDs[2] = 0;
        ComCostume.PartIDs[3] = 0;
        ComCostume.AccessoryCount = 0;
        BaseCostume.PartIDs[0] = 0;
        BaseCostume.PartIDs[1] = 0;
        BaseCostume.PartIDs[2] = 0;
        BaseCostume.PartIDs[3] = 0;
        BaseCostume.AccessoryCount = 0;
    }
};

// COwnerList<T>::Free deletes its elements through OwnerListDeleteData. This
// record has real members, and the original's Free runs its destructor (the
// two lists, the two strings) before it frees the block.
template <>
inline void OwnerListDeleteData<CharacterSet::CharacterInfo>(CharacterSet::CharacterInfo* data)
{
    delete data;
}

inline CharacterSet::CharacterSet()
    : Characters(), SaveFailureCount(0)
{
}
