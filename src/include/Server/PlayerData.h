// PlayerData: the per-player record of Server.dll (equipment, ship, mission log, trade offer,
// group, account, selected character, collision groups, ...).
//
// PlayerDB, the account classes and the save-game entry points are in PlayerDB.h; the
// character-file loader is src/Game/Server/CharacterFile.cpp.
//
// Retail: Server.dll, class PlayerData.

#pragma once

#include "IServerTypes.h"
#include "Common/Costume.h"
#include "Common/EquipDesc.h"
#include "Common/Reputation.h"
#include "Common/Archetype.h"

#include <cstddef>
#include <list>
#include <map>
#include <string>
#include <vector>

class CPlayerTradeOffer;   // PlayerTradeOffer.h (PlayerData::TradeOffer)
class Vector;              // INIReader.h (PlayerData::CheckPositionBound)
class CharacterSet;       // CharacterSet.h (PlayerData::BuildCharacterSet)
class CPlayerGroup;        // Pub.h (PlayerData::Group)
class CAccount;            // PlayerDB.h (PlayerData::Account)

// Why PlayerData::CheckForCheats reports a player. The values index the reason texts of
// PlayerData::ReportCheat.
enum CheatReason {
    CHEAT_REASON_NONE = 0,
    CHEAT_REASON_SHIP_RELATED = 1,              // the equipment is worth more than TotalEarned
    CHEAT_REASON_NOT_SOLD_ON_BASE = 2,          // ship or equipment the base does not sell
    CHEAT_REASON_EXCEEDS_SHIP_SPECS = 3,        // equipment the ship cannot mount
    CHEAT_REASON_SHIP_CAPACITY_EXCEEDED = 4,    // cargo over the hold size
};

// ---------------------------------------------------------------------------
// PlayerData -- one player slot of Server.dll: account, selected character, ship,
// equipment, cash, base and location, trade and group state. This header is the only
// definition; do not re-declare it in a .cpp.
//
// The one player table is the slot array of PlayerDB (src/Game/Server/PlayerDB.cpp);
// `PlayerSlot` below is a compatibility alias.
// ---------------------------------------------------------------------------
struct PlayerData {
    // Visit tracking: an entry of the pending queue VisitedStates (see VisitMap).
    struct VisitedState {
        unsigned int SystemID;
        unsigned char VisitFlags;
    };

    // ------------------------------------------------------------------
    // The saved characters found in this player's account directory, keyed by CharacterID
    // (the `.fl` file name). LoadSavedCharacter inserts the key, hands the record to the
    // save-file parser LoadSaveRecord and erases it again when the parse fails. Login does
    // not apply any of this to the live state: LoginAccount runs the whole scan and then
    // zeroes the system, ship, base and location ids.
    //
    // The value is the whole save record, filled by LoadSaveRecord and copied onto the live
    // slot by SelectCharacter. "(ctor: untouched)" fields are left to the per-[Player] reset.
    // ------------------------------------------------------------------
    struct SavedCharacter {
        char FileName[0x200];                        // ctor ""; LoadSavedCharacter copies the file name here
        std::wstring Name;                           // `name`, HexToWide'd
        std::wstring Description;                    // `description`, HexToWide'd
        unsigned int DescripStrID;                   // `descrip_strid`
        unsigned int TimestampLow;                   // `tstamp` value 1
        unsigned int TimestampHigh;                  // `tstamp` value 0
        unsigned int ShipArchetype;                  // `ShipArchetype`
        int Money;                                   // `money` (ftol of a float)
        int NumKills;
        int NumMissionSuccesses;
        int NumMissionFailures;
        float HullStatus;                            // ctor 1.0f
        // Equipment and BaseEquipment are Common.dll EquipDescLists.
        EquipDescList Equipment;                     // `equip` + `cargo`
        std::list<CollisionGroupDesc> CollisionGroups;
        float BaseHullStatus;                        // ctor 1.0f
        EquipDescList BaseEquipment;                 // `base_equip` + `base_cargo`
        std::list<CollisionGroupDesc> BaseCollisionGroups;
        unsigned int BaseID;
        unsigned int LastBaseID;
        unsigned int LocationID;
        unsigned int SystemID;
        Vector Position;                             // (ctor: untouched)
        Matrix Orientation;                          // (ctor: untouched)
        unsigned int StartingRing;                   // an IDString; the ctor clears it
        unsigned int Rank;
        std::vector< ::Reputation::Relation> Relations; // `house` / `group` / `initial_rep`
        unsigned int RepGroup;                       // ctor 0xffffffff
        Costume ComCostume;                          // the `com_*` keys
        FixedString<32> Voice;
        Costume BaseCostume;                         // the bare costume keys
        SubObjectID::EquipIDMaker EquipIDGenerator;      // ctor 0x21
        std::string WeaponGroups;                    // `wg` lines, verbatim
        std::list<FmtStr> MissionLog;                // `log`
        unsigned int InterfaceValue;                      // (ctor: untouched)
        std::map<unsigned int, unsigned char> Visits; // `visit`

        // What the original leaves uninitialised (Position, Orientation, InterfaceValue,
        // accessory slots past the count) is zeroed here.
        SavedCharacter()
            : Name(), Description(), DescripStrID(0), TimestampLow(0), TimestampHigh(0),
              ShipArchetype(0), Money(0), NumKills(0), NumMissionSuccesses(0),
              NumMissionFailures(0), HullStatus(1.0f), Equipment(), CollisionGroups(),
              BaseHullStatus(1.0f), BaseEquipment(), BaseCollisionGroups(), BaseID(0),
              LastBaseID(0), LocationID(0), SystemID(0), StartingRing(0), Rank(0),
              Relations(), RepGroup(0xffffffff), EquipIDGenerator(), WeaponGroups(),
              MissionLog(), InterfaceValue(0), Visits() {
            FileName[0] = '\0';
            Position = {0.0f, 0.0f, 0.0f};
            for (int row = 0; row < 3; ++row)
                for (int col = 0; col < 3; ++col)
                    Orientation.e[row][col] = 0.0f;
            ComCostume = Costume();
            BaseCostume = Costume();
            Voice.Length = 0;
            Voice.Data[0] = '\0';
        }
    };

    // The element constructor PlayerDB::Init runs over every slot.
    // Defined in src/Game/Server/PlayerData.cpp.
    PlayerData();
    // The element destructor PlayerDB::Free runs. Its first act is the slot teardown
    // (Teardown); the member destructors follow.
    ~PlayerData();

    // ---------------------------------------------------------------------------
    // Member functions. The original exports none of them, so the names are this code's
    // own, in the style of Server.dll's exported ones.
    // ---------------------------------------------------------------------------

    // Appends one EquipDesc to the slot's list and returns the sub-object id it
    // was given (SUBOBJ_ID_NONE when the MP gate refuses).
    //   mission -- stored in EquipDesc::Mission. When clear and
    //     ArchIsCombinable(archID), reuses the ID of an existing stack found with
    //     FindMatchingCargo(archID, 0, 1.0f); otherwise mints a fresh id from
    //     EquipIDGenerator. The combinable flag passed to AddEquipmentItem is set on
    //     the combining path, clear otherwise.
    //   notify -- sends FLPACKET_SERVER_SETADDITEM with (ClientID, AddEquipmentItem's
    //     return, the EquipDesc).
    unsigned short AddEquipment(unsigned int archID, CacheString const& hardpoint, int count,
                                 float health, unsigned char equipped, bool mission,
                                 bool notify);

    // RemoveEquipmentItem(id, count); FLPACKET_SERVER_SETREMOVEITEM with
    // (ClientID, result, id, count) when notify.
    void RemoveEquipment(unsigned short id, int count, bool notify);

    // FindMatchingCargo(archID, count, health), FDUMP on a miss, else
    // PlayerData::RemoveEquipment(hit->ID, count, notify).
    void RemoveCargo(unsigned int archID, int count, float health, bool notify);

    // FindEquipmentItem(id) then SetHardpoint/SetCount/SetStatus/
    // SetEquipped; FDUMPs when the id is absent.
    void ModifyEquipment(unsigned short id, CacheString const& hardpoint, int count, float health,
                          unsigned char equipped);

    // No MP gate.
    void SnapshotEquipment();

    // TotalEarned = total equipment value; cash read with the [0, 999999999] clamp; cash
    // set / adjusted with the MP gate, the clamp, FLPACKET_SERVER_SETCASH and
    // PLAYER_WORTH_CHANGED.
    void ResetTotalEarned();
    int GetCash() const;
    void SetCash(int cash);
    void AdjustCash(int amount, bool countEarned);

    // The MP position bound SPObjUpdate applies. The original takes three arguments but
    // reads only the position. Returns false after destroying the ship when the position is
    // out of bounds.
    bool CheckPositionBound(Vector const* position);

    // Named after its FDUMP text. Puts the ship back to the selected character's last-base
    // loadout; the save serializer calls it for a dead MP ship.
    void ReloadShipData();

    // Sets Health on the collision group groupID in CollisionGroups; silently does
    // nothing when the id is absent. Only caller: StarSystem::DamageObject.
    void SetCollisionGroupHealth(unsigned short groupID, float health);

    // Stores the relative hull health in RelativeHealth and, when notify, sends
    // FLPACKET_SERVER_SETHULLSTATUS with (ClientID, the same value). No MP gate.
    void SetRelativeHealth(float relativeHealth, bool notify);

    // With a live TradeOffer, calls IServerImpl::TerminateTrade(ClientID, 0) on g_Server.
    void TerminateTrade();

    // Cancels this session's outbound trade request: notifies the partner, optionally
    // removes this session from the partner's inbound list, and clears
    // TradeRequestPartner.
    void CancelTradeRequest(bool dropPartnerEntry);

    // Cancels any outbound request (CancelTradeRequest(true)), then -- only when the
    // target's client id is non-zero -- adds this session to the target's inbound list,
    // sets TradeRequestPartner = targetID and notifies the target.
    void SetTradeRequest(unsigned int targetID);

    // Replaces CollisionGroups wholesale and reports it with
    // FLPACKET_SERVER_SETCOLLISIONGROUPS. No gate of its own.
    void SetCollisionGroups(std::list<CollisionGroupDesc> const& groups);

    // Validates the archetype and, when it differs from the current one, refills
    // CollisionGroups with the hull's undamaged collision groups.
    void SetShipArch(unsigned int shipArch);

    // Replaces the slot's whole equipment list with newList, minting a fresh
    // EquipIDMaker id for every element that carries SUBOBJ_ID_NONE.
    void LoadEquipment(EquipDescList const& newList);

    // The gate at the start of the save (SerializeToFile). True when a cheat was detected,
    // in which case the save refuses to run.
    bool CheckForCheats();

    // The four detectors CheckForCheats runs, in its order (PlayerData.cpp).
    // An equipped shield or gun outranks the hull's best special hardpoint.
    bool EquipmentExceedsShipSpecs() const;
    // Ship or equipment the current base does not sell.
    bool EquipmentNotSoldOnBase() const;
    // Cash plus the equipment and 0.8 of the hull priced at the current base, saturating
    // at 999999999; 0 when not on a base.
    int TotalEquipmentValue() const;
    // Cargo over the hull's hold size.
    bool HoldOverCapacity() const;

    // Drains the pending-visit queue (VisitedStates) into the committed map (VisitMap),
    // ORing 8 into every entry's flags. SerializeToFile inlines the same drain before
    // serializing the map.
    void FlushPendingVisits();

    // Folds the committed byte for key into flags and answers false only when
    // both 0x10 and 0x08 are then set.
    bool ShouldQueueVisit(unsigned int key, unsigned char flags) const;

    // Appends {key, flags} to the pending-visit vector.
    void QueueVisit(unsigned int key, unsigned char flags);

    // Defined in CharacterFile.cpp. fileName is a base file name, not a path: the
    // function builds the destination from GetUserDataPath, "Accts" / "Accts\MultiPlayer" and
    // the account directory, and appends ".fl" in single player. False when the cheat gate
    // fires or the file cannot be opened.
    bool SerializeToFile(char const* fileName, wchar_t const* description,
                           unsigned int descripStrID);

    // Parses the character file at path into record. Returns true when a [Player] section
    // was seen.
    bool LoadSaveRecord(char const* path, SavedCharacter& record);

    // Parse <dir>\<fileName> into
    // SavedCharacters[fileName]; on failure warn and erase the entry.
    bool LoadSavedCharacter(char const* dir, char const* fileName);

    // Re-read a file the slot has just
    // written into its own record container.
    void ReloadSavedCharacter(char const* fileName);

    // Name "" picks a free "Save%04x".
    bool SaveGame(char const* name, wchar_t const* description, unsigned int descripStrID);

    // Returns CopyFileA's result, or false
    // when the save itself failed.
    bool MissionSave(unsigned int descripStrID);

    bool AutoSave();

    void SkipNextAutosave();

    // The record -> live slot copy of the character select, including the rep-vibe
    // rebuild. sessionID is the select's own argument.
    void ApplySavedCharacter(SavedCharacter const& record, unsigned int sessionID);

    // The visit map packed as {count, {u32 id, u8 flags}...} into an operator-new block
    // and sent to the client.
    void SendVisitedState(unsigned int sessionID);

    // The mission log flattened by AppendMissionLogData into an operator-new block and
    // sent to the client.
    void SendMissionLog(unsigned int sessionID);

    // The tail of the character select, which the SP and MP paths share: re-open the
    // record's file, the SP [Time] / feelings load (Server_LoadSinglePlayerState), the
    // record copy, the visited / weapon-group / mission-log / interface packets and
    // PLAYER_LOAD. Returns true.
    bool LoadSelectedCharacter(SavedCharacter const& record, unsigned int sessionID);

    // Called only by PlayerDB::CreateNewCharacter: expands the exe-side
    // NewCharacter.fl / MPNewCharacter.fl template into
    // <account dir>\<Server_AccountDirName(info.Name)>.fl, FLS1-encodes it, and on success
    // reloads it into SavedCharacters through ReloadSavedCharacter.
    bool CreateNewCharacter(CreateCharacterInfo const& info);

    // MP only: leave the world
    // (system, base, trade, SYSTEM_EXIT / PLAYER_LOGOUT / PLAYER_LOGIN, group logout,
    // player-list removal) and clear SelectedCharacter. Defined in PlayerData.cpp.
    void DeselectCharacter(unsigned int sessionID);

    // IServerImpl::CharacterSelect's worker:
    // find the record (miss -> false); in MP leave the world if a character is
    // selected, drop from the player lists when the id changes, assign
    // SelectedCharacter, clear the session's player list and run the reputation /
    // player-list exchange with every session; then the shared tail
    // PlayerData::LoadSelectedCharacter. Defined in PlayerData.cpp, next to
    // PlayerData::DeselectCharacter.
    bool SelectCharacter(CharacterID const& id, unsigned int sessionID);

    // IServerImpl::CharacterInfoReq's worker: in MP with a selected character, autosave
    // and leave the world; then one CharacterSet::CharacterInfo per saved character,
    // sorted Restart.fl first, AutoSave.fl next, then newest first; the failed-save
    // counter moves into out.SaveFailureCount. Defined in PlayerData.cpp.
    void BuildCharacterSet(CharacterSet& out);

    // IServerImpl::DestroyCharacter's
    // worker: deselect if selected, find the record, refuse Restart.fl, drop the
    // character from g_Players' id map and its account, unlink the file, erase the
    // record, FDUMP in MP. Defined in PlayerData.cpp.
    bool DestroyCharacter(CharacterID const& id, unsigned int sessionID);

    // Outside single player, IClient::PushToClient(ClientID, a null packet), which the
    // MP transport takes as the order to disconnect the client. Defined in PlayerData.cpp.
    void SendClientNullPacket();

    // The character's name from its reputation vibe, or the ">>>BAD   NAME<<<"
    // fallback. Defined in PlayerData.cpp.
    const wchar_t* GetCharacterName() const;

    // True in single player, otherwise whether a character is selected. Defined
    // in PlayerData.cpp.
    bool HasSelectedCharacter() const;

    // The gate four of the equipment functions open with: single player, or a selected
    // character. Inlined in retail.
    bool EquipGateOpen() const;

    // Only caller PlayerDB::LoadUserData. Defined in PlayerData.cpp.
    unsigned char LoginAccount(const char* accountDir, const LoginInfo& info,
                                unsigned int sessionID);

    // EquipIDGenerator.CreateEquipID(); inlined in retail.
    unsigned short NextEquipID();

    // Its only caller is the cheat gate of the save. Defined in PlayerDB.cpp.
    void ReportCheat(CheatReason reason);

    // The slot teardown the destructor runs first. Defined in PlayerData.cpp.
    void Teardown();

    // ORs visitFlags into the committed byte for systemID
    // (VisitMap), inserting the key when absent. Defined in PlayerData.cpp.
    void MergeVisitFlags(unsigned int systemID, unsigned char visitFlags);

    // IServerImpl::SetMissionLog's worker: op 0 clears the
    // log, op 1 pushes a signed count of entries to its front. Defined in
    // CharacterFile.cpp.
    void ApplyMissionLogUpdate(unsigned char* data, int dataLen);

    // ---------------------------------------------------------------------------
    // Accessors.
    // ---------------------------------------------------------------------------

    // Location and ship.
    Vector const& GetInitialPos() const { return InitialPos; }
    Matrix const& GetInitialOrnt() const { return InitialOrnt; }

    // Ship, equipment and appearance.
    unsigned int GetShipArchetype() const { return ShipArchetype; }
    float GetRelativeHealth() const { return RelativeHealth; }
    EquipDescList const& GetEquipment() const { return Equipment; }
    std::list<CollisionGroupDesc> const& GetCollisionGroups() const { return CollisionGroups; }

    // Rank, statistics, reputation.
    unsigned int GetRankLevel() const { return RankLevel; }

    // Group.
    // The group mission pair (GroupMissionID, GroupMissionSetBy), mission first. Retail has
    // no such function.
    // Defined in PlayerData.cpp.
    void SetGroupMission(unsigned int missionID, unsigned int setBy);

    // Session, account and character.
    // A plain std::string assign.
    void SetWeaponGroupName(char const* text) { WeaponGroupName = text; }
    // The original takes the packet block and its length and stores its first dword.
    void SetInterfaceState(unsigned int value) { InterfaceState = value; }

private:
    struct LayoutCheck;

    // The original inlines these. Defined in CharacterFile.cpp.
    void BuildAccountDirName(char* out) const;
    void BuildAccountDir(char* out) const;

public:
    // There is no "active" flag and no in-room / in-base flag: occupancy is ClientID != 0
    // (PlayerDB::IsValid) and the room / base tests are the masked ids themselves
    // (FLIDMaker::ID_VALUE_MASK).
    unsigned int CurrentLocation;     // location ID
    unsigned int CurrentBase;         // base ID

    // Ship/character state.
    // Cash is an int: PlayerData::AdjustCash adds plain ints and clamps against
    // 999999999.
    int Cash;                          // cash, clamped [0, 999999999]
    unsigned int SystemID;            // current system
    unsigned int ShipArchetype;       // ship archetype ID

    // The base the session entered through IServerImpl::BaseEnter.
    //   Written: BaseEnter (= base id), BaseExit, the internal-login clear (LoginAccount),
    //     the slot teardown and the slot ctor (= 0). CharacterSelect and PlayerDB::Cleanup's
    //     undock (PlayerDB_LeaveBase) leave it alone.
    //   Read: BaseEnter (no value bit may be set), BaseExit (!= 0, then == base), and the
    //     MP gate of ReqShipArch, ReqHullStatus, ReqCollisionGroups, ReqEquipment,
    //     ReqAddItem, ReqRemoveItem, ReqModifyItem, ReqSetCash and ReqChangeCash:
    //     `SinglePlayer() || dword != 0` (unmasked test).
    unsigned int EnteredBaseID;      // base entered via BaseEnter, 0 = none

    // The ship FLID is ShipObjectID.

    // Initial spawn position/orientation (SetInitialPos/SetInitialOrnt). The ctor and the
    // teardown store a zero Vector and a 3x3 identity.
    Vector InitialPos;                // initial position vector
    Matrix InitialOrnt;               // initial orientation matrix (3x3)

    // ------------------------------------------------------------------
    // The session's EquipDescList -- mounted equipment and cargo alike. Server.dll calls
    // Common's EquipDescList members on it (GetCargoSpaceOccupied, FindMatchingCargo,
    // AddEquipmentItem / RemoveEquipmentItem / FindEquipmentItem) and the slot reset runs
    // its ctor.
    // ------------------------------------------------------------------
    EquipDescList Equipment;

    // ------------------------------------------------------------------
    // The hull's undamaged collision groups. PlayerData::SetShipArch clears it and refills
    // it through GetUndamagedCollisionGroupList; SetCollisionGroups and ReloadShipData
    // replace it.
    // ------------------------------------------------------------------
    std::list<CollisionGroupDesc> CollisionGroups;

    // The "what the player had when they last landed" snapshot, written by
    // PlayerData::SnapshotEquipment: ShipArchetype, then a copy of Equipment.
    unsigned int EquipSnapshotArch;  // ShipArchetype at snapshot time
    EquipDescList EquipSnapshot;      // equipment at snapshot time

    // The session Costume. pub::Player::SetMonkey / SetRobot write single
    // PartIDs; SetTrent passes the same address to
    // CostumeDescriptions::GetCostume.
    Costume BaseCostume;

    // The second Costume, saved under the "com_" key prefix (com_body, com_head, ...); the
    // save serializer calls the costume writer for ComCostume with "com_" and for
    // BaseCostume with "".
    Costume ComCostume;

    // The `voice` nickname the save file records, an inline char buffer (its address goes
    // to the "%s = %s\n" fprintf).
    char Voice[0x20];

    // The Length half of the FixedString<32> whose Data is `voice`; CharacterSelect's
    // record copy stores it.
    unsigned int VoiceLength;

    // Rank & difficulty
    unsigned int RankLevel;           // player rank level
    int MoneyNeededToNextRank;     // cash needed for next rank
    float DifficultyScale;            // clamped [0.0, 2.0]

    // Stats
    int NumKills;                     // kill count
    int NumMissionSuccesses;         // mission success count
    int NumMissionFailures;          // mission failure count

    // Reputation
    int RepVibe;                      // reputation vibe handle

    // Health. The ctor and the teardown store 0 here, not 1.0f.
    float RelativeHealth;             // normalized hull health (0..1)

    // The player's group, nullptr when none.
    CPlayerGroup* Group;

    // Group mission state, kept per player rather than on CPlayerGroup:
    // CPlayerGroup::GetMissionID walks its member set and returns the first non-zero
    // GroupMissionID; GetMissionSetBy does the same with GroupMissionSetBy; SetMissionID
    // writes both on every member and then notifies the clients.
    unsigned int GroupMissionID;     // mission id shared by the group
    unsigned int GroupMissionSetBy; // who set it

    // Running total of cash awarded. PlayerData::AdjustCash adds the delta here first when
    // its bool argument is true, then clamps cash to [0, 999999999].
    int TotalEarned;

    // The slot-occupied gate: a client id (not an IClient*; the IClient is
    // g_ClientInterface), passed by address to IClient methods and tested for zero by
    // PlayerDB::IsValid.
    unsigned int ClientID;            // client id, 0 = slot free

    // "A cheat has already been reported for this session" latch; the cheat report path
    // bails out when set and sets it after PlayerData::ReportCheat.
    unsigned char CheatReported;

    // One-shot "skip the next autosave" byte. Set by SkipNextAutosave and by
    // pub::Player::DisplayMissionMessage for a type-0 message; AutoSave clears it instead
    // of saving when set (or when the base forbids autosaving); CharacterSelect clears it.
    unsigned char AutosaveSkipPending;

    // Failed-save counter, incremented by SaveGame when SerializeToFile fails;
    // CharacterSelect zeroes it.
    unsigned int SaveFailureCount;

    // The save record's StartingRing, copied by CharacterSelect: the ring solar's nickname
    // id. It is an IDString (Server_GetLaunchPosition calls IDString::IsEmpty on it; the
    // slot reset stores CreateID("NO WHERE")).
    IDString StartingRing;

    // The CharacterID this session has selected (SelectCharacter assigns it; slot
    // init/reset and deselect store ""). The gates
    // `!IsMPServer() || SelectedCharacter[0] != 0` read it as "single player, or a
    // character has been picked" (e.g. PlayerDB::GetActiveCharacterName).
    CharacterID SelectedCharacter;   // "" = none selected

    // Weapon group
    std::string WeaponGroupName;     // weapon group assignment string

    // Interface state
    unsigned int InterfaceState;      // UI/interface state flag

    // -----------------------------------------------------------------------
    // Mission log, a list of FmtStr. The save writer emits each entry as
    //   MadLibId, ValCount, { Data, TypeTag, Flags } x ValCount
    // recursing into a nested record for TypeTag 0x21; the loader rebuilds it with
    // FmtStr::BeginMadLib / Append / EndMadLib.
    // -----------------------------------------------------------------------
    std::list<FmtStr> MissionLog;

    // Visit tracking, two containers:
    //   VisitMap       -- the persistent table
    //   VisitedStates  -- the pending queue
    // The flush PlayerData::FlushPendingVisits ORs `entry.Flags | 8` into the map's byte
    // for each pending key (inserting when absent) and empties the vector; bit 3 marks
    // "committed". SendVisitedState packs the map (dword key + byte flags per entry, after
    // a dword count) and sends it to the client.
    std::map<unsigned int, unsigned char> VisitMap;  // committed visit flags
    std::vector<VisitedState> VisitedStates;        // pending, flushed by FlushPendingVisits

    // The per-player counter that hands out sub-object ids for the equipment on this
    // player's ship; the slot teardown calls EquipIDMaker::Reset on logout.
    SubObjectID::EquipIDMaker EquipIDGenerator;

    // Trade state
    // The live trade offer (PlayerTradeOffer.h). IServerImpl::InitiateTrade allocates one
    // per side; TerminateTrade deletes them.
    CPlayerTradeOffer* TradeOffer;
    unsigned int TradeRequestPartner; // pending OUTBOUND trade request, partner session id
    // Session ids with an outstanding trade request pointed at this player. The slot
    // teardown clears each requester's TradeRequestPartner, notifies it and erases the
    // list.
    std::vector<unsigned int> InboundTradeRequests;
    unsigned int ShipObjectID;       // current ship FLID, 0 when docked

    // The base the save file records as `last_base`, distinct from CurrentBase.
    // BaseEnter stores the entered base here. The save serializer refills CurrentBase
    // from it when the ship id is 0 and CurrentBase has no object bits, and resolves
    // `last_base` from it.
    unsigned int LastBaseID;         // the base `last_base` names

    // The account of this player.
    CAccount* Account;

    // The login account name; the internal-login helper LoginAccount copies it here with
    // wcscpy. The slot teardown fills it with 0xcd bytes.
    wchar_t AccountName[40];           // login account name

    // The saved characters of the account directory (SavedCharacter above), keyed by
    // CharacterID, i.e. ordered by Common.dll's case-insensitive operator< (stricmp),
    // which is why the key is never lowercased.
    std::map<CharacterID, SavedCharacter> SavedCharacters;

    // The ship id IServerImpl::RequestCreateShip reserved for the session (the masked
    // CFLIDMaker id; RequestCreateShip answers with it when already set); PlayerLaunch
    // requires it non-zero and equal to its argument. Zeroed by the login clear, the slot
    // teardown, the initializer and CharacterSelect.
    unsigned int CreatedShipID;      // ship id reserved by RequestCreateShip
    // What pub::Player::GetCharacter reads; every Server.dll write stores zero, so its
    // meaning is not known.
    unsigned int CharID;         // returned by pub::Player::GetCharacter (FLSDK: characterId)

    // The base the session last left. BaseExit copies CurrentBase here before clearing
    // it; BaseEnter treats a non-zero value that differs from the entered base as a system
    // change (SYSTEM_EXIT / SYSTEM_ENTER); PlayerLaunch puts it in the PLAYER_LAUNCH
    // payload. Reset by the internal-login clear, the slot teardown and CharacterSelect.
    unsigned int ExitedBaseID;       // base left by the last BaseExit
};

// Compatibility alias used by many call sites. The real type name is PlayerData, which the
// original's decorated names carry, so the alias must never become the real type name.
typedef PlayerData PlayerSlot;

// The layout is not the original's, so only the cash width is pinned.
struct PlayerData::LayoutCheck {
    static_assert(sizeof(static_cast<PlayerData*>(nullptr)->Cash) == 4, "PlayerData::cash must stay a 4-byte int");
};

// Common.dll exports for Server.dll (C++ linkage to match COMMON_API)
#ifdef COMMON_EXPORTS
#define PLAYERDB_API __declspec(dllexport)
#else
#define PLAYERDB_API __declspec(dllimport)
#endif

// Server.dll-internal forwarder onto g_Players. Defined in src/Game/Server/PlayerDB.cpp.
PlayerSlot* __cdecl PlayerDB_GetPlayer(unsigned int sessionID);

unsigned int __cdecl PlayerDB_GetMaxPlayers();
