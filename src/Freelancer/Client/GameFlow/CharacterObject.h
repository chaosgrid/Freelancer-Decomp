// CharacterObject: the room object a person in a base is. A deformable body built from a
// Costume's bodyparts (DALib::g_Deform), up to eight accessory meshes on its hardpoints, a
// screen hotspot, an idle script of its own and the behaviour script a click starts.
// RTTI .?AVCharacterObject@@.
//
// Retail: freelancer.exe, Client\gf\ObjectDeformable.cpp.

#pragma once

// vtable 0x005cb930, operator new(0x3b0) in FUN_00435b80; the FDUMP file name
// (ObjectDeformable.cpp) is at .rdata 0x005cb964.
//
// Retail slots over RoomObject (0x005e14a4): 0 FUN_004440a0 (deleting dtor), 3 LAB_004449a0
// (SetFloorHeight), 5 LAB_004449d0 (Update), 6 LAB_00444970 (GetEngineInstance), 7 LAB_00445150
// (DrawOpaque), 10..12 FUN_00445a90 / FUN_00445be0 / FUN_00445c10 (hotspot events).
//
// Built by the room (RoomControl FUN_00449e60 -> FUN_00435960 -> FUN_00435b80) for every
// character record the server sends, and by the Gf script spawn (FUN_0044e870) for
// a DEFORMABLE entity no room character stands in for.
//
// The fields keep their retail offsets in comments; the port's RoomObject base is retail's size
// only in iterator-debug builds, and nothing reads a character by raw offset.

#include "Common/Csys.h"
#include "Hotspot.h"
#include "RoomControl.h"

class DetailSwitchTable;
struct GFScriptSequence;
struct ICamera;

// The per-part LOD switch table a character body draws with (0x124 bytes). CharacterObject
// keeps one at +0x30; the "pc" characters (CharacterProperties +0x1c == 1) all share the one at
// DAT_00668948 instead (static init LAB_00443e40 zero-fills it; FUN_00443e90 releases it).
struct CharacterLODSet
{
    void* m_Instance;                   // +0x000 the IDeformable instance
    int m_Counts[4];                    // +0x004 the LOD count of each bodypart (0 = no part)
    float m_SwitchObject[4][16];              // +0x014 each LOD's switch distance
    DetailSwitchTable* m_Tables[4];     // +0x114 the bodypart's DetailSwitchTable

    // FUN_00443b60 (thiscall) -- build the deformable from the four bodyparts (0 body, 1 head,
    // 2 left hand, 3 right hand) and read back its LOD switch table.
    void BuildDeformable(Bodypart const* const* bodyParts);
};

// FUN_00443b60's part table is IDeformable::Create's DeformPartDesc / DeformLODDesc
// (Deformable2/IDeformable.h): sixteen LOD slots per part, whose Fraction comes back filled.

// The description FUN_00435b80 builds on the stack and CharacterObject's ctor reads (0xa0 bytes;
// ctor FUN_00443a90, dtor FUN_00443b10).
struct CharacterDesc
{
    // FUN_00443a90 -- CharacterProperties constructed, Placement 0, PlacementIndex -1,
    // bScriptSpatial 0, Pos 0, Orient identity.
    CharacterDesc();
    // FUN_00443b10 -- CharacterProperties::destroy, then its destructor.
    ~CharacterDesc();

    CharacterProperties props;     // +0x00
    CharPlaceInfo* placement;      // +0x64 the room placement the character stands on, or null
    int placementIndex;            // +0x68 its index in the room's +0x504 vector, -1 = none
    unsigned char scriptSpatial;  // +0x6c handed to the own script's sequence +0x08
    Vector pos;                    // +0x70
    Matrix orient;                 // +0x7c

private:
    CharacterDesc(CharacterDesc const&) = delete;
    CharacterDesc& operator=(CharacterDesc const&) = delete;
};

struct CCharacterObject;

// The Character's hotspot (vftable 0x005cb9ec, operator new(0x28) in FUN_00444290): the screen
// rectangle of its bounding sphere.
class CCharacterHotspot : public CHotspot
{
public:
    // Inlined in FUN_00444290: FUN_00555db0, then +0x20 = 0 and +0x24 = 0.
    CCharacterHotspot();
    // FUN_00444960 (FUN_00444940 the deleting form): the Hotspot destructor.
    ~CCharacterHotspot() override;

    // FUN_00555f60 (thiscall, RET 4) -- the rectangle around the owner's engine instance
    // (Engine slot 36) projected with radius 1.0: x - 0.6r, y - r, 1.2r wide, 2r high, each
    // floor(v + 0.5); +0x24 = 0. Not projected: +0x24 = 1 and the rectangle zero.
    void UpdateScreenRect(ICamera* camera);

    void SetCharacter(CCharacterObject* character) { m_Character = character; }

private:
    CCharacterObject* m_Character;  // +0x20
    unsigned char m_Offscreen;     // +0x24
};

// CCharacterObject::m_ScriptState.
enum CharacterScriptState : int
{
    CHARACTER_SCRIPT_OWN = 0,       // its own idle script may run
    CHARACTER_SCRIPT_TAKEN_OVER = 1, // a sequence took the character (FUN_004454e0)
    CHARACTER_SCRIPT_RELEASED = 2,  // released without bRelease (FUN_00445540)
};

// CCharacterObject::Role, from the placement's setpoint segment (FUN_00444290).
enum CharacterRole : int
{
    CHARACTER_ROLE_NONE = 0,
    CHARACTER_ROLE_BARTENDER = 1,       // "bartender"
    CHARACTER_ROLE_TRADER = 2,          // "trader"
    CHARACTER_ROLE_SHIP_DEALER = 3,      // "shipdealer"
    CHARACTER_ROLE_EQUIPMENT_DEALER = 4, // "equipment"
};

struct CCharacterObject : CRoomObject
{
    // FUN_00443ed0 (thiscall, RET 8) -- members built, the handles -1, then Load(Desc).
    CCharacterObject(CRoomRuntime* inOwner, CharacterDesc const& desc);
    // FUN_004440c0 (FUN_004440a0 is the scalar deleting destructor).
    ~CCharacterObject() override;

    void SetFloorHeight(float value) override;      // 3  LAB_004449a0
    void Update(double deltaSeconds) override;      // 5  LAB_004449d0
    InstanceIndex GetEngineInstance() override;             // 6  LAB_00444970
    void DrawOpaque(ICamera* camera) override;      // 7  LAB_00445150
    void OnHotspotEnter(unsigned long cookie, int const* point) override; // 10 FUN_00445a90 (enter)
    void OnHotspotLeave(unsigned long cookie, int const* point) override; // 11 FUN_00445be0 (leave)
    void OnHotspotClick(unsigned long cookie, int const* point) override; // 12 FUN_00445c10 (click)

    // FUN_00445280 (thiscall) -- restart the own script: a live sequence is restarted (or
    // played when it never was), else the idle script (+0x1ac) is created and played.
    void RestartOwnScript();
    // FUN_00445340 (thiscall, RET 8) -- a new Gf sequence playing ScriptName for this
    // character, framed by the placement; null for no name, FDUMP when none can be allocated.
    GFScriptSequence* CreateOwnScript(char const* scriptName, unsigned char spatial);
    // FUN_00445580 (thiscall, RET 8) -- the own script becomes ScriptName (unless it already
    // is): the old one destroyed, the new one created and, while not taken over, played.
    void SetOwnScript(char const* scriptName, unsigned char spatial);
    // FUN_00445a60 (thiscall) -- the hotspot answers the mouse only with a behaviour or a
    // role.
    void UpdateHotspotEnabled();

    // FUN_00445540 (thiscall, RET 4) -- RoomObject +0x04 cleared; with bRelease the +0x360 /
    // +0x368 pair is cleared and the +0x364 name freed, otherwise +0x36c = 2. Caller:
    // Thorn_Deformable's slot 14 with the owning script's +0x55.
    void ResetScriptState(unsigned char release);
    // FUN_004454e0 (thiscall, RET 4) -- a Gf script takes the character over: RoomObject +0x04
    // set (no more self-update); with bKeepOwnScript clear the character's own sequence (+0x360)
    // is destroyed through the Gf script manager (FUN_004568d0), +0x360 / +0x368 cleared, the
    // +0x364 name freed, and +0x36c = 1. Caller: the spawn's FUN_0044e870 with the owning
    // script's +0x55.
    void TakeOverForScript(unsigned char keepOwnScript);
    // FUN_00445620 (thiscall, RET 4) -- the part named Name: a cached hit from Parts, else
    // CompoundInstanceFindFirstName on the engine instance, cached in the first unused entry
    // (entry 0 when all five are used). -1 when there is none.
    long FindPart(char const* partName);
    // FUN_004456e0 / FUN_004456f0 (thiscall, RET 4) -- ++ / -- m_ActiveMotions unless Handle is -1.
    void AddMotionHandle(int handle);
    void RemoveMotionHandle(int handle);
    // FUN_00445700 / FUN_00445710 (thiscall, RET 4) -- ++ / -- m_ActiveAims unless Handle is -1.
    void AddAimHandle(void* handle);
    void RemoveAimHandle(void* handle);
    // FUN_00445720 (thiscall, RET 4) -- one of the six "$BGCS_*" context tokens rewritten into
    // the voice-message name voices.ini carries, from this character's costume gender (+0x178),
    // its room's base ([+0x08]+0x34) and its faction (+0x164). Returns the static buffer
    // DAT_00668848 on every exit (valid until the next call). Caller: FUN_004570a0 with the
    // speaking actor.
    char const* ResolveBgcsContextToken(char const* templateName) const;

    // One cached part lookup (retail +0x324, five of 0xc bytes). LAB_00444060 builds one,
    // FUN_00444080 tears it down.
    struct PartCacheEntry
    {
        PartCacheEntry();
        ~PartCacheEntry();

        char* name;          // +0x00 _strdup'd, freed with free()
        long part;           // +0x04 -1 = not resolved
        unsigned char used; // +0x08
    };

    static const int PART_CACHE_ENTRIES = 5;
    static const int MAX_ACCESSORIES = 8;

    CharacterLODSet const& GetLOD() const { return m_LOD; }
    CharacterProperties const& GetProps() const { return m_Props; }
    CharacterProperties& GetProps() { return m_Props; }
    // The record destroyed, then the new one copied in.
    void ReplaceProps(CharacterProperties const& props);
    CharPlaceInfo* GetPlacement() const { return m_Placement; }
    int GetPlacementIndex() const { return m_PlacementIndex; }
    int GetRole() const { return m_Role; }
    CHardpointSummary const& GetHardpoints() const { return m_Hardpoints; }
    CHardpointSummary& GetHardpoints() { return m_Hardpoints; }

private:
    CharacterLODSet m_LOD;              // +0x030 (Lod.Instance: the IDeformable instance)
    CharacterProperties m_Props;         // +0x154 the server's record (Props.VoiceId is +0x1b4)
    CharPlaceInfo* m_Placement;          // +0x1b8
    int m_PlacementIndex;                // +0x1bc -1 = not on a room placement
    int m_LODIDs[4];                     // +0x1c0 FUN_00444f90's pick per part, -1 = none
    long m_AccessoryInstances[MAX_ACCESSORIES];      // +0x1d0 -1 = none
    CHardpointSummary m_AccessoryHardpoints[MAX_ACCESSORIES]; // +0x1f0
    int m_AccessoryCount;                // +0x2f0
    CCharacterHotspot* m_Hotspot;        // +0x2f4
    unsigned char m_Hovered;            // +0x2f8 the mouse is over the hotspot (name tooltip)
    wchar_t* m_DisplayName;              // +0x2fc Props.NameIds as ids, or Props.m_NameWide
    int m_Role;                          // +0x300 CharacterRole
    CHardpointSummary m_Hardpoints;       // +0x304 the body's hardpoints
    PartCacheEntry m_Parts[PART_CACHE_ENTRIES]; // +0x324
    GFScriptSequence* m_OwnScript;      // +0x360 the idle script (FUN_00445340)
    char* m_OwnScriptName;               // +0x364 malloc'd
    unsigned char m_OwnScriptPlaying;   // +0x368 FUN_00454f80 ran on +0x360
    int m_ScriptState;                   // +0x36c CharacterScriptState
    int m_ActiveMotions;                 // +0x370 motion handles Thorn_Deformable holds
    int m_ActiveAims;                    // +0x374 aim handles Thorn_Deformable holds
    unsigned char m_PoseDirty;          // +0x378 the pose moved: the next Update walks the mixer
    Vector m_LastPos;                  // +0x37c the engine instance's position last Update
    Matrix m_LastOrient;                 // +0x388 and its orientation
    unsigned char m_HasLastPose;        // +0x3ac
    unsigned char m_SharedDeform;       // +0x3ad Props +0x1c == 1: the body is DAT_00668948's

    // FUN_00444290 (thiscall, RET 4) -- the record, role, body, accessories, hotspot, name and
    // own script.
    void Load(CharacterDesc const& desc);
    // FUN_00444f90 (thiscall, RET 4) -- m_LODIDs from the camera distance.
    void PickLods(ICamera* camera);

    CCharacterObject(CCharacterObject const&) = delete;
    CCharacterObject& operator=(CCharacterObject const&) = delete;
};

// FUN_00443e90 (cdecl) -- the shared "pc" body (DAT_00668948) destroyed (IDeformable slot 6)
// and its table cleared. Caller: the Gameflow base leave FUN_00558a50.
void ReleaseSharedCharacterLOD();

// FUN_00435b80 (cdecl) -- a new CharacterObject for Owner from Props at Placement (index
// PlacementIndex) and Frame.
CCharacterObject* CreateCharacterObject(CharacterProperties const& props, CharPlaceInfo* placement,
                                        int placementIndex, CRoomRuntime* owner,
                                        unsigned char scriptSpatial, Csys const& frame);

// FUN_00435dd0 (cdecl) -- play the behaviour BehaviorKey of Room's script behaviours for
// Character as a letterboxed Gf sequence (the behaviour's scripts, dialog texts and characters),
// named after Placement; Callback / CallbackA go to the sequence's stop callback.
void StartCharacterBehaviorScript(CCharacterObject* character, CRoomRuntime* room,
                                  CharPlaceInfo const* placement, unsigned behaviorKey,
                                  void(__cdecl* callback)(void*, void*, unsigned char),
                                  void* callbackA);

// FUN_00435cf0 (cdecl) -- the player character of the current room (FUN_00449cd0) put at the
// current room's setpoint SetpointName (stricmp over RoomData +0x164): IDeformable slots 19 / 20
// on its instance, then its slot 3 with the setpoint's height. Callers: the NavBar (six sites).
void PlacePlayerAtSetpoint(char const* setpointName);
