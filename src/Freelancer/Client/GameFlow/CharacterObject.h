// CharacterObject: the room object a person in a base is. A deformable body built from a
// Costume's bodyparts (DALib::g_Deform), up to eight accessory meshes on its hardpoints, a
// screen hotspot, an idle script of its own and the behaviour script a click starts.
//
// Retail: freelancer.exe, Client\gf\ObjectDeformable.cpp.

#pragma once

// Built by the room (CreateCharacterObject) for every character record the server sends, and
// by the GameFlow script spawn for a DEFORMABLE entity no room character stands in for.

#include "Common/Csys.h"
#include "Hotspot.h"
#include "RoomControl.h"

class DetailSwitchTable;
struct GFScriptSequence;
struct ICamera;

// The per-part LOD switch table a character body draws with. CCharacterObject keeps one; the
// "pc" characters (CharType SETPOINT_CHAR_PC) all share one instead, which
// ReleaseSharedCharacterLOD releases.
struct CharacterLODSet
{
    void* Instance;                   // the IDeformable instance
    int Counts[4];                    // the LOD count of each bodypart (0 = no part)
    float SwitchObject[4][16];              // each LOD's switch distance
    DetailSwitchTable* Tables[4];     // the bodypart's DetailSwitchTable

    // Build the deformable from the four bodyparts (0 body, 1 head,
    // 2 left hand, 3 right hand) and read back its LOD switch table.
    void BuildDeformable(Bodypart const* const* bodyParts);
};

// BuildDeformable's part table is IDeformable::Create's DeformPartDesc / DeformLODDesc
// (Deformable2/IDeformable.h): sixteen LOD slots per part, whose Fraction comes back filled.

// The description CreateCharacterObject builds and CCharacterObject's ctor reads.
struct CharacterDesc
{
    // Props constructed, Placement null, PlacementIndex -1, ScriptSpatial 0, Pos 0, Orient
    // identity.
    CharacterDesc();
    // Props.Destroy(), then its destructor.
    ~CharacterDesc();

    CharacterProperties Props;
    CharPlaceInfo* Placement;      // the room placement the character stands on, or null
    int PlacementIndex;            // its index in the room's placement vector, -1 = none
    unsigned char ScriptSpatial;  // handed to the own script's sequence (SetApplySpatial)
    Vector Pos;
    Matrix Orient;

private:
    CharacterDesc(CharacterDesc const&) = delete;
    CharacterDesc& operator=(CharacterDesc const&) = delete;
};

struct CCharacterObject;

// The character's hotspot: the screen rectangle of its bounding sphere.
class CCharacterHotspot : public CHotspot
{
public:
    // CHotspot's constructor, then no character and not offscreen.
    CCharacterHotspot();
    // Only the CHotspot destructor.
    ~CCharacterHotspot() override;

    // The rectangle around the owner's engine instance
    // projected with radius 1.0: x - 0.6r, y - r, 1.2r wide, 2r high, each
    // floor(v + 0.5); m_Offscreen = 0. Not projected: m_Offscreen = 1 and the rectangle zero.
    void UpdateScreenRect(ICamera* camera);

    void SetCharacter(CCharacterObject* character) { m_Character = character; }

private:
    CCharacterObject* m_Character;
    unsigned char m_Offscreen;
};

// CCharacterObject::m_ScriptState.
enum CharacterScriptState : int
{
    CHARACTER_SCRIPT_OWN = 0,       // its own idle script may run
    CHARACTER_SCRIPT_TAKEN_OVER = 1, // a sequence took the character (TakeOverForScript)
    CHARACTER_SCRIPT_RELEASED = 2,  // released without release (ResetScriptState)
};

// CCharacterObject::m_Role, from the placement's setpoint segment (Load).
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
    // Members built, the handles -1, then Load(desc).
    CCharacterObject(CRoomRuntime* inOwner, CharacterDesc const& desc);
    ~CCharacterObject() override;

    void SetFloorHeight(float value) override;
    void Update(double deltaSeconds) override;
    InstanceIndex GetEngineInstance() override;
    void DrawOpaque(ICamera* camera) override;
    void OnHotspotEnter(unsigned long cookie, int const* point) override;
    void OnHotspotLeave(unsigned long cookie, int const* point) override;
    void OnHotspotClick(unsigned long cookie, int const* point) override;

    // Restart the own script: a live sequence is restarted (or
    // played when it never was), else the idle script (m_Props.Script) is created and played.
    void RestartOwnScript();
    // A new GameFlow sequence playing scriptName for this character, framed by the placement;
    // null for no name, a warning to the debug log when none can be allocated.
    GFScriptSequence* CreateOwnScript(char const* scriptName, unsigned char spatial);
    // The own script becomes scriptName (unless it already
    // is): the old one destroyed, the new one created and, while not taken over, played.
    void SetOwnScript(char const* scriptName, unsigned char spatial);
    // The hotspot answers the mouse only with a behaviour or a
    // role.
    void UpdateHotspotEnabled();

    // NoUpdate cleared; with release m_OwnScript and m_OwnScriptPlaying are cleared and
    // m_OwnScriptName freed, otherwise m_ScriptState = CHARACTER_SCRIPT_RELEASED. Caller: the
    // Thorn deformable entity, with a flag of its owning script.
    void ResetScriptState(unsigned char release);
    // A GameFlow script takes the character over: NoUpdate set (no more self-update); with
    // keepOwnScript clear the character's own sequence is destroyed through the script manager,
    // m_OwnScript / m_OwnScriptPlaying cleared, m_OwnScriptName freed, and m_ScriptState =
    // CHARACTER_SCRIPT_TAKEN_OVER. Caller: the script spawn, with a flag of the owning script.
    void TakeOverForScript(unsigned char keepOwnScript);
    // The part named partName: a cached hit from m_Parts, else
    // CompoundInstanceFindFirstName on the engine instance, cached in the first unused entry
    // (entry 0 when all five are used). -1 when there is none.
    long FindPart(char const* partName);
    // ++ / -- m_ActiveMotions unless handle is -1.
    void AddMotionHandle(int handle);
    void RemoveMotionHandle(int handle);
    // ++ / -- m_ActiveAims unless handle is -1.
    void AddAimHandle(void* handle);
    void RemoveAimHandle(void* handle);
    // One of the six "$BGCS_*" context tokens rewritten into the voice-message name voices.ini
    // carries, from this character's costume gender, its room's base and its faction. Returns
    // the static buffer g_BgcsContextBuffer on every exit (valid until the next call). Caller:
    // the GameFlow script code with the speaking actor.
    char const* ResolveBgcsContextToken(char const* templateName) const;

    // One cached part lookup (five of them in m_Parts).
    struct PartCacheEntry
    {
        PartCacheEntry();
        ~PartCacheEntry();

        char* Name;          // _strdup'd, freed with free()
        long Part;           // -1 = not resolved
        unsigned char Used;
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
    CharacterLODSet m_LOD;              // m_LOD.Instance is the IDeformable instance
    CharacterProperties m_Props;         // the server's record
    CharPlaceInfo* m_Placement;
    int m_PlacementIndex;                // -1 = not on a room placement
    int m_LODIDs[4];                     // PickLods's pick per part, -1 = none
    long m_AccessoryInstances[MAX_ACCESSORIES];      // -1 = none
    CHardpointSummary m_AccessoryHardpoints[MAX_ACCESSORIES];
    int m_AccessoryCount;
    CCharacterHotspot* m_Hotspot;
    unsigned char m_Hovered;            // the mouse is over the hotspot (name tooltip)
    wchar_t* m_DisplayName;              // m_Props.NameIDs as ids, or m_Props.NameWide
    int m_Role;                          // CharacterRole
    CHardpointSummary m_Hardpoints;       // the body's hardpoints
    PartCacheEntry m_Parts[PART_CACHE_ENTRIES];
    GFScriptSequence* m_OwnScript;      // the idle script (CreateOwnScript)
    char* m_OwnScriptName;               // malloc'd
    unsigned char m_OwnScriptPlaying;   // Play ran on m_OwnScript
    int m_ScriptState;                   // CharacterScriptState
    int m_ActiveMotions;                 // motion handles Thorn_Deformable holds
    int m_ActiveAims;                    // aim handles Thorn_Deformable holds
    unsigned char m_PoseDirty;          // the pose moved: the next Update walks the mixer
    Vector m_LastPos;                  // the engine instance's position last Update
    Matrix m_LastOrient;                 // and its orientation
    unsigned char m_HasLastPose;
    unsigned char m_SharedDeform;       // a "pc" record: the body is the shared one

    // The record, role, body, accessories, hotspot, name and
    // own script.
    void Load(CharacterDesc const& desc);
    // m_LODIDs from the camera distance.
    void PickLods(ICamera* camera);

    CCharacterObject(CCharacterObject const&) = delete;
    CCharacterObject& operator=(CCharacterObject const&) = delete;
};

// The shared "pc" body destroyed and its table cleared. Caller: LeaveGameflowBase.
void ReleaseSharedCharacterLOD();

// A new CCharacterObject for owner from props at placement (index
// placementIndex) and frame.
CCharacterObject* CreateCharacterObject(CharacterProperties const& props, CharPlaceInfo* placement,
                                        int placementIndex, CRoomRuntime* owner,
                                        unsigned char scriptSpatial, Csys const& frame);

// Plays the behaviour behaviorKey of room's script behaviours for character as a letterboxed
// GameFlow sequence (the behaviour's scripts, dialog texts and characters), named after
// placement; callback / callbackA go to the sequence's stop callback.
void StartCharacterBehaviorScript(CCharacterObject* character, CRoomRuntime* room,
                                  CharPlaceInfo const* placement, unsigned behaviorKey,
                                  void(__cdecl* callback)(void*, void*, unsigned char),
                                  void* callbackA);

// Puts the player character of the current room at the current room's setpoint setpointName
// (stricmp over the room's setpoints): pose position and orientation on its instance, then
// SetFloorHeight with the setpoint's height. Callers: the NavBar (six sites).
void PlacePlayerAtSetpoint(char const* setpointName);
