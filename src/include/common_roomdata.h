// RoomData, the scene description of one room of a base, with the records it owns: setpoints,
// cameras, character and ship placements, hotspots, lights, props, nozzles, and FlashLightSetInfo.
//
// Implemented in Bases/common_roominfo.cpp, common_flashlightsetinfo.cpp and common_roomdata.cpp.
// See docs/re/common.md (bases, rooms).
//
// Retail: Common.dll, Common\RoomData.cpp and Common\SetpointProperties.cpp.

#pragma once

#include "common_exports.h"
#include "common_csys.h"
#include "common_text.h"
#include "common_hardpoint.h"
#include "common_thornscript.h"
#include "common_baseproperties.h" // AmbientScriptInfo

#include <list>
#include <vector>

class INI_Reader;
struct CObject;

// SetpointProperties::CharType: the "pc" / "npc" / "none" / "rpc" token of the setpoint name
// (extract_from_name, combine_to_name).
enum ESetpointCharType
{
    kSetpointCharNone = -1,
    kSetpointCharNpc = 0,
    kSetpointCharPc = 1,
    kSetpointCharRpc = 2,
};

// SetpointProperties::Posture: the "stand" / "sitlow" / "sithigh" token of the setpoint name;
// any other token is kSetpointPostureSpecial (a relocation marker). -1 is the unset default.
enum ESetpointPosture
{
    kSetpointPostureUnset = -1,
    kSetpointPostureStand = 0,
    kSetpointPostureSitLow = 1,
    kSetpointPostureSitHigh = 2,
    kSetpointPostureSpecial = 3,
};

// ---------------------------------------------------------------------------
// SetpointProperties — sizeof 0x24. Parsed from setpoint name convention
// "zs/pc/Segment/00/Name/posture" (or "zg/..." for a zone-group setpoint).
// Retail (0x1b190/0x1b1b0 ctor/clear): +0=bValid byte(0), +1=bZoneScript byte(0),
// +4=char_type(-1), +8=segment(str*), +0xC=zone(-1), +0x10=name[16], +0x20=posture(-1).
// Confirmed by combine_to_name (0x1b660), the exact reverse of extract_from_name
// (0x1b2b0): builds "Zs|Zg / pc|npc|rpc / Segment / %02d(Zone) / NameBuffer / posture".
// ---------------------------------------------------------------------------
struct COMMON_API SetpointProperties
{
    SetpointProperties();
    ~SetpointProperties();
    SetpointProperties(SetpointProperties const& Other);
    SetpointProperties& operator=(SetpointProperties const& Other);

    void clear();
    void destroy();
    void set_segment(char const* Segment);
    void extract_from_name(char const* Name);
    char const* combine_to_name() const;

    unsigned char bValid;       // +0x00  0 or 1 -- name matched zs/zg naming convention
    unsigned char bZoneScript;  // +0x01  1="zs/" prefix (zone/solar setpoint), 0="zg/" prefix (zone group)
    unsigned char Pad02;        // +0x02  padding (retail leaves uninitialized; zeroed here)
    unsigned char Pad03;        // +0x03  padding
    int CharType;               // +0x04  -1=none, 0=npc, 1=pc, 2=rpc
    char const* Segment;        // +0x08  malloc'd string
    int Zone;                   // +0x0C  zone number (-1 default)
    char NameBuffer[16];        // +0x10  uppercase segment copy
    int Posture;                // +0x20  0=stand,1=sitlow,2=sithigh,3=special, -1 default/unset
};

static_assert(sizeof(SetpointProperties) == 0x24, "SetpointProperties sizeof 0x24");

// ---------------------------------------------------------------------------
// Room sub-structures
// ---------------------------------------------------------------------------

// RoomCameraInfo — camera snapshot from Thorn or INI [Camera].
// Clear zeros name, sets identity Csys, fov=35, near=0.25, far=1e6.
struct COMMON_API RoomCameraInfo
{
    RoomCameraInfo();
    // Retail exports operator= (0x06273370) but no copy ctor: the copy ctor is the implicit
    // trivial one (a raw member copy, Name shared), which is not exported. RoomData's own
    // copy (0x06261330) uses it for the embedded Camera.
    ~RoomCameraInfo();
    RoomCameraInfo& operator=(RoomCameraInfo const& Other);

    void clear();
    void destroy();

    char const* Name;           // +0x00
    Csys Frame;                 // +0x04  pos+orient = 0x30
    float Fov;                  // +0x34  default 35.0
    float NearPlane;            // +0x38  default 0.25
    float FarPlane;             // +0x3C  default 1000000.0
};

static_assert(sizeof(RoomCameraInfo) == 0x40, "RoomCameraInfo sizeof 0x40");

// SetpointInfo — named position in a room (from Thorn type 7 or INI).
struct COMMON_API SetpointInfo
{
    SetpointInfo();
    // 0x062612d0: Name copied as a pointer, Frame copied, SetpointProperties copy ctor.
    SetpointInfo(SetpointInfo const& Other);
    ~SetpointInfo();
    // Retail exports no operator=; RoomData keeps setpoints as SetpointInfo* (retail +0x164).
    SetpointInfo& operator=(SetpointInfo const& Other) = delete;

    void clear();
    void destroy();

    char const* Name;           // +0x00
    Csys Frame;                 // +0x04
    SetpointProperties Props;   // +0x34
};

// CharPlaceInfo — character placement slot in a room.
struct COMMON_API CharPlaceInfo
{
    CharPlaceInfo();
    // Retail exports neither a copy ctor nor operator=: placements live behind pointers
    // (RoomData::CharacterPlacements) and RoomData's own copy only copies those pointers.
    // (The implicit trivial copy ctor is not exported; operator= is deleted so that no
    // implicit copy assignment is exported either.)
    ~CharPlaceInfo();

    CharPlaceInfo& operator=(CharPlaceInfo const& Other) = delete;

    void clear();
    void destroy();
    bool is_named(char const* Name) const;

    char const* Name;           // +0x00
    // Retail also carries a Csys Frame (+0x04..+0x33, identity by default) and three
    // fields sourced from the matching Setpoint's SetpointProperties (+0x34 CharType,
    // +0x38 Posture, +0x3c bZoneScript) here, ahead of StartScript at +0x40.
    // read_CharacterPlacement_block (INI [CharacterPlacement]) only ever supplies
    // Name/StartScript, leaving these three at their defaults; RoomData::read_set_script's
    // post-loop over Setpoints (0x06278e20, after the main Thorn entity loop) populates them
    // for every Setpoint whose Props.bValid is set (its name matched the zs/zg convention).
    Csys Frame;                 // +0x04, identity by default
    int CharType;                // +0x34, default -1 -- copy of SetpointProperties::CharType
    int Posture;                 // +0x38, default -1 -- copy of SetpointProperties::Posture
    unsigned char bZoneScript;   // +0x3c, default 0 -- copy of SetpointProperties::bZoneScript
    char const* StartScript;    // +0x40
};

// ShipPlaceInfo — ship placement in a room (PlayerShipPlacement / ForSaleShipPlacement).
struct COMMON_API ShipPlaceInfo
{
    ShipPlaceInfo();
    // Retail exports neither a copy ctor nor operator= (see CharPlaceInfo).
    ~ShipPlaceInfo();

    ShipPlaceInfo& operator=(ShipPlaceInfo const& Other) = delete;

    void clear();
    void destroy();

    char const* Nickname;        // +0x00  copied from the matched Setpoint's Name on "name="
    Csys Frame;                  // +0x04  copied from the matched Setpoint's Frame on "name="
    bool bIsPlayerShip;          // +0x34  true for [PlayerShipPlacement], false for [ForSaleShipPlacement]
    bool bIsForSale;             // +0x35  false for [PlayerShipPlacement], true for [ForSaleShipPlacement]
    char const* LandingScript;   // +0x38  [PlayerShipPlacement] "landing_script" only
    char const* LaunchingScript; // +0x3c  [PlayerShipPlacement] "launching_script" only
};

static_assert(sizeof(ShipPlaceInfo) == 0x40, "ShipPlaceInfo sizeof 0x40");

// RoomButtonInfo::Behavior: the "behavior=" option table RoomData::read_Hotspot_block reads
// (.data:063eabc8, names as in the table; no match gives -1). The client's NavBar keeps the
// same value as a service tab's type.
enum EHotspotBehavior : int
{
    kHotspotExitDoor = 1,
    kHotspotNewsVendor = 2,
    kHotspotMissionVendor = 3,
    kHotspotLaunch = 4,
    kHotspotStartDealer = 5,
    kHotspotFrontDesk = 6,
    kHotspotStartShipDealer = 7,
    kHotspotStartEquipDealer = 8,
    kHotspotMoveRight = 9,
    kHotspotMoveLeft = 0xa,
    kHotspotVirtualRoom = 0xb,
    kHotspotRepair = 0xc,
};

// RoomButtonInfo — button/hotspot in a room.
struct COMMON_API RoomButtonInfo
{
    RoomButtonInfo();
    // Retail exports neither a copy ctor nor operator=: RoomData keeps its hotspots as
    // RoomButtonInfo* (vector at retail +0x194, filled by read_Hotspot_block through the
    // allocate-and-append helper FUN_06279400).
    ~RoomButtonInfo();

    RoomButtonInfo& operator=(RoomButtonInfo const& Other) = delete;

    void clear();
    void destroy();

    char const* Name;               // +0x00
    char const* RoomSwitch;         // +0x04  "room_switch="
    char const* VirtualRoom;        // +0x08  "virtual_room="
    char const* SetVirtualRoom;     // +0x0c  "set_virtual_room="
    int Behavior;                   // +0x10  "behavior=", EHotspotBehavior, -1 if unset
    unsigned int StateSend;         // +0x14  "state_send=" bitmask
    unsigned int StateRead;         // +0x18  "state_read=" bitmask
    char const* StateTransition[4]; // +0x1c/0x20/0x24/0x28  "state_transition=", up to 4 entries
};

static_assert(sizeof(RoomButtonInfo) == 0x2c, "RoomButtonInfo sizeof 0x2c");

// RoomLightInfo — light entity from Thorn type 5.
struct COMMON_API RoomLightInfo
{
    RoomLightInfo();
    ~RoomLightInfo();

    RoomLightInfo& operator=(RoomLightInfo const& Other);

    void clear();
    void destroy();

    Csys Frame;         // +0x00, 0x30 bytes
    // +0x30 -- RoomData::add_set_script_light (0x15960) copies this from
    // ThornLightProperties+0xC/+0x10/+0x14. A direction, not a colour: read_set_script's
    // "LtShadowSource"/"LtGlareSource" branch (06274ec9) rotates it by the entity's orientation
    // and normalizes it into RoomData's Shadow/GlareLightDirection; the ctor/clear default is
    // (0, 0, -1.0f).
    Vector Direction;
    // +0x3C -- ThornLightProperties+0x28. Retail's named-light branch compares exactly this
    // dword against 3 (06274eb1 `CMP [ESP+0xd4],EBX` with EBX=3, set at 06274dd3) and takes
    // the rotate-the-direction path when it matches, versus copying the entity's own position
    // for every other value. So 3 selects directional-light semantics; the meaning of the
    // other values is not established by any call site in this module, hence the neutral name.
    int Mode;
    // +0x40 -- ThornLightProperties+0x2C/+0x30/+0x34. The RGB colour: the same
    // named-light branch stores this triple verbatim into RoomData::ShadowLightColor /
    // GlareLightColor (06274f9d / 062750cb) on both the mode==3 and mode!=3 paths, i.e. it is
    // the one field that survives unchanged regardless of the geometry interpretation.
    float Color[3];
    // +0x4C, 0x58 bytes -- the undecoded tail of ThornLightProperties (+0x38..+0x90); nothing
    // in Common.dll reads past +0x34. Left uninitialized by the ctor/clear() (0x13410 /
    // 0x13490 skip from +0x38 to +0xa4). Its layout is not decoded.
    unsigned char Opaque4C[0x58];
    // +0xA4 -- add_set_script_light's 4th parameter; read_set_script passes the Thorn
    // entity's +0x40 byte (0627510a). The ctor/clear() zero it; no reader in common.dll.
    unsigned char Type;
    // +0xA5..+0xA7: trailing compiler alignment padding, not addressed by any retail code path.
};

static_assert(sizeof(RoomLightInfo) == 0xA8, "RoomLightInfo sizeof 0xA8");
static_assert(offsetof(RoomLightInfo, Direction) == 0x30, "RoomLightInfo+0x30 direction");
static_assert(offsetof(RoomLightInfo, Mode) == 0x3C, "RoomLightInfo+0x3C mode");
static_assert(offsetof(RoomLightInfo, Color) == 0x40, "RoomLightInfo+0x40 colour");
static_assert(offsetof(RoomLightInfo, Opaque4C) == 0x4C, "RoomLightInfo+0x4C opaque tail");
static_assert(offsetof(RoomLightInfo, Type) == 0xA4, "RoomLightInfo+0xA4 type byte");

// RoomPropInfo — furniture/prop from Thorn type 1 (COMPOUND).
struct COMMON_API RoomPropInfo
{
    RoomPropInfo();
    // Retail exports operator= (0x062612b0, a 0x15-dword block copy) but no copy ctor (the
    // implicit trivial one is not exported).
    ~RoomPropInfo();

    RoomPropInfo& operator=(RoomPropInfo const& Other);

    void clear();
    void destroy();

    // Field meanings from the one producer, RoomData::read_set_script's COMPOUND branch
    // (FUN_062788b0 then .text:06274d4e..06274dcb), and the one consumer, freelancer.exe
    // FUN_0044a030, which copies each into a Gf::ObjectProp (0x0044a0b7..0x0044a27f).
    char const* Template;       // +0x00 entity +0x3c (the archetype / PetalDB nickname)
    char const* Name;           // +0x04 entity +0x38
    int Category;               // +0x08 PetalInterfaceDatabase::get_category("category")
    Csys Frame;                 // +0x0C entity +0x08 position, +0x14 orientation
    bool bVisible;              // +0x3C entity flags bit 1 -> RoomObject +0x10
    bool bLit;                  // +0x3D entity flags bit 2 -> RoomObject +0x11
    bool bFog;                  // +0x3E no "nofog" user property -> RoomObject +0x12
    bool bRoomMain;             // +0x3F "hardpoint" user property, or category 0 -> prop +0x49
    unsigned char LightGroup;   // +0x40 entity +0x40 byte -> RoomObject +0x15
    unsigned char Layer;        // +0x41 entity +0x41 byte -> RoomObject +0x16
    unsigned RenderType;        // +0x44 ThornGetRenderType(entity, 0) -> RoomObject +0x18
    char const* Loadout;        // +0x48 "loadout" user property, or ""
    unsigned PriorityId;        // +0x4C CreateID("priority"), 0 without one; RtcSlider gate
    bool bRunningLights;        // +0x50 "running_lights" user property -> RoomObject +0x14
};

// operator= (0x062612b0) block-copies 0x15 dwords.
static_assert(sizeof(RoomPropInfo) == 0x54, "RoomPropInfo sizeof 0x54");

// ExhaustNozzleInfo — engine exhaust nozzle offset.
struct COMMON_API ExhaustNozzleInfo
{
    ExhaustNozzleInfo();
    ExhaustNozzleInfo& operator=(ExhaustNozzleInfo const& Other);

    bool GetHardpointOffset_NS(Transform& Out) const;

    // Fields as CEEngine's ctor fills each appended element (.text:06295d73-06295dad).
    unsigned short SubObjId;     // +0x00  SUBOBJ_ID_NONE (0, .rdata:063a4aa4) = no hardpoint bound
    unsigned short Pad02;        // +0x02  never written (retail inserts an uninitialised element)
    int Index;                   // +0x04  N of "HpEngine0<N>" (.text:06295d7a)
    long ParentInstance;         // +0x08  FindHardpoint_OS out handle (.text:06295d81)
    Transform Offset;            // +0x0C  hardpoint Orient then Position
};

static_assert(offsetof(ExhaustNozzleInfo, Offset) == 0x0C, "ExhaustNozzleInfo+0xC transform");
static_assert(sizeof(ExhaustNozzleInfo) == 0x3C, "ExhaustNozzleInfo sizeof 0x3C");

class RoomData;

// FlashLightSetInfo::Mode, stamped by read_FlashLightSet_block / read_FlashLightLine_block and
// tested by FlashLightSetInfo::fixup; 0 is the cleared state.
enum EFlashLightMode
{
    kFlashLightModeSet = 1,     // the LightFrames are used verbatim
    kFlashLightModeLine = 2,    // NumLineLights frames interpolated between LightFrames[0] and [1]
};
// FlashLightSetInfo -- ctor 0x06273bb0 / dtor 0x06273bf0 / clear 0x06273c30 /
// add_light_csys 0x06273d70 / unfixup 0x06274120. Per-object runtime table of resolved
// flashlight-hardpoint frames (unrelated to RoomLightInfo, 0x06273410).
//
// clear()/dtor reset the two 64-slot Csys banks (LightFrames/FinalFrames) with
// Csys::set_identity() (0x06261170) inlined per slot.
struct COMMON_API FlashLightSetInfo
{
public:
    FlashLightSetInfo();
    ~FlashLightSetInfo();

    void clear();
    // .text:06273bf0: the exported ?destroy@FlashLightSetInfo@@QAEXXZ and the destructor are
    // one ICF-folded body (free both string banks, then tail-jump into clear()).
    void destroy();
    void unfixup();

    // 0x06273db0 ?fixup@FlashLightSetInfo@@QAEXJPBVHardpointSummary@@PBVRoomData@@@Z.
    // Resolves HardpointNames[]/SetpointNames[] (hardpoints of the room's compound instance,
    // then room setpoints) into LightFrames[0..NumLights), then appends to FinalFrames:
    // Mode 1 copies LightFrames verbatim (add_light_csys inlined), Mode 2 interpolates
    // NumLineLights steps between LightFrames[0] and LightFrames[1]. Called by
    // RoomData::fixup_FlashLight_list (0x06277000) and RoomData::fixup (0x06277ce5). The
    // Instance argument is not read.
    void fixup(long Instance, HardpointSummary const* HpSum, RoomData const* Room);

private:
    // Private in retail (?add_light_csys@FlashLightSetInfo@@AAEXABVCsys@@@Z). fixup() inlines
    // the same append rather than calling it.
    void add_light_csys(Csys const& LightFrame);

public:

    // clear() (0x06273c30): 7 floats + a mode, defaulting to 1.0f, 1.0f, 1.0f, 2.0f, 0.1f,
    // 0.2f, 1.0f, 0. The floats are the [FlashlightSet] / [FlashlightLine] keys color (or
    // icolor / 255), scale, gap, blink, endpause (read_FlashLightSet_block 0x06276c00); only
    // Mode is read by fixup(), the rest by the client's room flashlights (freelancer 0044a3a0).
    float ColorR;   // +0x00  0x3f800000 = 1.0f
    float ColorG;   // +0x04  0x3f800000 = 1.0f
    float ColorB;   // +0x08  0x3f800000 = 1.0f
    float Scale;    // +0x0C  0x40000000 = 2.0f
    float Gap;      // +0x10  0x3dcccccd = 0.1f
    float Blink;    // +0x14  0x3e4ccccd = 0.2f
    float EndPause; // +0x18  0x3f800000 = 1.0f
    long  Mode;     // +0x1C  0 -- fixup() branches on this: 1 = copy LightFrames verbatim,
                    // 2 = interpolate LightFrames[0]/[1] over NumLineLights steps

    // +0x020/+0x120: 64 parallel malloc'd string slots. HardpointNames[i]/SetpointNames[i]
    // form a pair per light slot (fixup() resolves HardpointNames[i] against a
    // HardpointSummary, then overrides that Csys from a room setpoint lookup when
    // SetpointNames[i] is also set). Freed with malloc_strfree, same as the rest of the
    // port's malloc'd char* fields.
    char const* HardpointNames[64];  // +0x020
    char const* SetpointNames[64];   // +0x120

    // +0x220: bank of 64 Csys, default-identity (see class comment). Populated by
    // fixup() from HardpointNames/SetpointNames; left at identity until that exists.
    Csys LightFrames[64];            // +0x220

    long NumLights;      // +0xE20 -- count of valid HardpointNames/LightFrames slots
    long NumLineLights;  // +0xE24 -- "numlights" ([FlashlightLine] only); fixup() reads it when Mode == 2
    long Cursor;         // +0xE28 -- write index into FinalFrames; reset to 0 by unfixup()

    // +0xE2C: second bank of 64 Csys, also default-identity. add_light_csys() appends to
    // FinalFrames[Cursor++].
    Csys FinalFrames[64];            // +0xE2C
};

static_assert(offsetof(FlashLightSetInfo, Mode) == 0x1C, "FlashLightSetInfo Mode at +0x1C");
static_assert(offsetof(FlashLightSetInfo, HardpointNames) == 0x20, "FlashLightSetInfo HardpointNames at +0x20");
static_assert(offsetof(FlashLightSetInfo, SetpointNames) == 0x120, "FlashLightSetInfo SetpointNames at +0x120");
static_assert(offsetof(FlashLightSetInfo, LightFrames) == 0x220, "FlashLightSetInfo LightFrames at +0x220");
static_assert(offsetof(FlashLightSetInfo, NumLights) == 0xE20, "FlashLightSetInfo NumLights at +0xE20");
static_assert(offsetof(FlashLightSetInfo, Cursor) == 0xE28, "FlashLightSetInfo Cursor at +0xE28");
static_assert(offsetof(FlashLightSetInfo, FinalFrames) == 0xE2C, "FlashLightSetInfo FinalFrames at +0xE2C");
static_assert(sizeof(FlashLightSetInfo) == 0x1A2C, "FlashLightSetInfo sizeof 0x1A2C");

// ---------------------------------------------------------------------------
// RoomData -- one room of a base (E:\FL\Scratch\Source\Common\RoomData.cpp). Retail
// sizeof 0x208; every field below is at its retail offset in retail order (the vectors are
// 0x10 bytes in VC6, the port's std::vector differs in size, so the offsets after +0x134
// are documentation, not layout). Records are owned through pointers in the vectors;
// destroy() deletes them, clear() only drops them.
//   ctor 06274150, dtor 06274300, copy ctor 06261330 and operator= 06261780 (both the
//   compiler-generated memberwise copies: strings and record pointers are SHARED), clear
//   06274540, destroy 062748d0.
// freelancer.exe and Server.dll read the fields directly.
// ---------------------------------------------------------------------------
class COMMON_API RoomData
{
public:
    RoomData();
    // 0x06261330 / 0x06261780: memberwise. Strings and record pointers are copied as
    // pointers (the copy shares them with Other), Animations by a 0x20-dword block copy, the
    // camera by RoomCameraInfo's implicit copy (06261762 REP MOVSD 0x10) in the copy ctor
    // and by RoomCameraInfo::operator= (06261d59) in the assignment.
    RoomData(RoomData const& Other) = default;
    ~RoomData();
    RoomData& operator=(RoomData const& Other) = default;

    // 06277c50: read_from_ini(File) unless bLoaded, then bLoaded = true.
    void load();
    void unload();
    // Retail 0x06277c10 stores param_1 at +0x00 and param_2 at +0x04, and its only caller
    // (BaseData::read_Room_block, .text:0626504f..06265058) passes (BaseData+0 = base id,
    // CreateID("%X_%s") = room id, nickname, file).
    void init(unsigned NewBaseId, unsigned NewRoomId, char const* NewNickname, char const* NewFile);
    void clear();
    void destroy();
    void fixup(long Instance);
    void unfixup();

    RoomCameraInfo const* find_camera(char const* Name, char const* ScriptName) const;
    RoomCameraInfo const* find_camera_generic(char const* Pattern, char const* ScriptName) const;
    SetpointInfo const* find_setpoint(char const* Name, char const* ScriptName) const;
    SetpointInfo const* find_setpoint_generic(char const* Pattern, char const* ScriptName) const;

    void enumerate_CharacterPlacement_ini(void(__cdecl* Callback)(int, INI_Reader*, void*),
                                          void* Context) const;

    RoomCameraInfo const* get_camera_info() const;

private:
    // Everything below is private in retail (`AAE` / `CAX` in the mangled names, e.g.
    // ?read_from_ini@RoomData@@AAEXPBD@Z, ?make_setpoint_name_generic@RoomData@@CAXPBDPAD@Z).
    // FlashLightSetInfo::fixup (0x06273db0) calls apply_setpoint, so it is a friend.
    friend struct FlashLightSetInfo;

    void warn(INI_Reader* Reader, bool bError);

    void read_from_ini(char const* RelPath);
    void read_set_script(char const* RelPath);
    void read_ambient_script(INI_Reader* Reader);
    void read_RoomInfo_block(INI_Reader* Reader);
    void read_Camera_block(INI_Reader* Reader);
    void read_Sound_block(INI_Reader* Reader);
    void read_CharacterPlacement_block(INI_Reader* Reader);
    void read_PlayerShipPlacement_block(INI_Reader* Reader);
    void read_ForSaleShipPlacement_block(INI_Reader* Reader);
    void read_Hotspot_block(INI_Reader* Reader);
    void read_FlashLightSet_block(INI_Reader* Reader);
    void read_FlashLightLine_block(INI_Reader* Reader);

    void add_set_script_light(unsigned long Id, Csys const& Frame,
                              ThornLightProperties const* Props, unsigned char Type);
    // The parameters in RoomPropInfo field order (+0x00 .. +0x50).
    void add_set_script_Prop(char const* Template, char const* Name, int Category,
                             Csys const& Frame, bool bVisible, bool bLit, bool bFog,
                             bool bRoomMain, unsigned char LightGroup, signed char Layer,
                             unsigned long RenderType, char const* Loadout,
                             unsigned long PriorityId, bool bRunningLights);
    void add_set_script_Camera(unsigned long Id, Csys const& Frame, char const* Name,
                               ThornCameraProperties const* Props);
    void add_set_script_Setpoint(unsigned long Id, Csys const& Frame, char const* Name,
                                 ThornEntity const* Entity);

    // 06275bb0, called from fixup() only.
    void setup_Camera();
    void unsetup_Camera();

    CharPlaceInfo* find_CharacterPlacement(char const* Name);
    SetpointInfo const* apply_setpoint(char const* Name, char** OutName, Csys* OutFrame,
                                       char const* ScriptName);
    static void __cdecl make_setpoint_name_generic(char const* Name, char* OutGeneric);

    void fixup_FlashLight_list(long Instance, HardpointSummary const* HpSum);
    void unfixup_FlashLight_list();

public:

    // Retail field map, in retail order. init (06277c10) writes +0x00..+0x10, read_RoomInfo_block
    // (06275490) +0x14..+0xc8, read_Sound_block (06275860) +0xcc..+0xd5, read_set_script
    // (06274b40) +0xd8..+0x130 and the record vectors, read_Camera_block (06275aa0) +0x1c4,
    // setup_Camera (06275bb0) +0x1c8.
    unsigned BaseId;                    // +0x00
    unsigned RoomId;                    // +0x04
    // +0x08: set by init (0) and load (1). Neither the ctor nor clear() writes it (06274150,
    // 06274540): it stays uninitialised until init, its only creator (BaseData::read_Room_block)
    // calling init right after the ctor.
    bool bLoaded;
    char* Nickname;                     // +0x0c  malloc_strcpy (init)
    char* File;                         // +0x10  malloc_strcpy (init)
    // +0x14 "animation" / "animation_oneshot" names, +0x94 their loop flags (1 / 0), +0xb4 the
    // count. read_RoomInfo_block indexes both arrays by the count with no bound check.
    char* Animations[0x20];             // +0x14
    bool AnimationLoop[0x20];           // +0x94
    int AnimationCount;                 // +0xb4
    char* GoodscartScript;              // +0xb8  "goodscart_script" value 0
    unsigned GoodscartPriorityId;       // +0xbc  CreateID(value 1), 0 without one; RtcSlider gate
    bool bCutoffShadowZ;                // +0xc0
    float CutoffShadowZ;                // +0xc4
    float ExtraShadowHeightOffset;      // +0xc8
    ID_String Music;                    // +0xcc  [Sound] music = id [, oneshot]
    ID_String Ambient;                  // +0xd0  [Sound] ambient = id [, oneshot]
    bool bMusicLoop;                    // +0xd4  1 unless "oneshot"
    bool bAmbientLoop;                  // +0xd5  1 unless "oneshot"
    // +0xd8: the set_script's ambient entity (Thorn type 9): three ints / 255.0. clear (1,1,1).
    Vector AmbientColor;
    // +0xe4..+0x108: the set_script light named "LtShadowSource"; +0x10c..+0x130 the one named
    // "LtGlareSource". The flag at +0xe5 / +0x10d is 1 when the light is directional (D3D light
    // type 3 in the light blob): then the direction (+0xf4 / +0x11c) is the blob's direction
    // turned by the entity's orientation (3DMathEngine slot 11) and normalized; for any other
    // light type only the position (+0xe8 / +0x110, the entity's own) is written.
    bool bShadowLight;                  // +0xe4
    bool bShadowLightWorldSpaceDir;     // +0xe5  clear: 1
    Vector ShadowLightPosition;         // +0xe8
    Vector ShadowLightDirection;        // +0xf4  clear: (0, 1, 0)
    Vector ShadowLightColor;            // +0x100 the blob's diffuse colour
    bool bGlareLight;                   // +0x10c
    bool bGlareLightWorldSpaceDir;      // +0x10d clear: 1
    Vector GlareLightPosition;          // +0x110
    Vector GlareLightDirection;         // +0x11c clear: (0, 1, 0)
    Vector GlareLightColor;             // +0x128
    // The owned record vectors. destroy() deletes every element; clear() only empties them.
    std::vector<RoomCameraInfo*> Cameras;           // +0x134 set_script cameras (type 3)
    std::vector<RoomLightInfo*> Lights;             // +0x144 set_script lights (type 5, on)
    std::vector<RoomPropInfo*> Props;               // +0x154 set_script compounds (type 1)
    std::vector<SetpointInfo*> Setpoints;           // +0x164 set_script setpoints (types 3, 7)
    std::vector<CharPlaceInfo*> CharacterPlacements; // +0x174 one per zs/zg setpoint
    // +0x184: [PlayerShipPlacement] and [ForSaleShipPlacement] in file order; the bytes +0x34 /
    // +0x35 of the record tell them apart. freelancer.exe FUN_00448a60 indexes it directly.
    std::vector<ShipPlaceInfo*> ShipPlacements;
    std::vector<RoomButtonInfo*> Hotspots;          // +0x194 [Hotspot]
    std::vector<FlashLightSetInfo*> FlashLightSets; // +0x1a4 [FlashlightSet] / [FlashlightLine]
    std::vector<AmbientScriptInfo*> AmbientScripts; // +0x1b4 [Room] scene =
    char* CameraName;                   // +0x1c4 [Camera] name
    RoomCameraInfo Camera;              // +0x1c8 the camera setup_Camera resolved
};
