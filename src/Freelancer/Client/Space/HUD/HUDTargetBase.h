// HUD_Target_Base: the common base of the target panel (HUD_Target) and the player-status panel
// (HUD_Status). It owns a private 3D view of one object (a GameCamera at +0x3b8 looking at a
// wireframe part cache of the object at +0x3a0), a slide-out animation (ButtonMover) and the
// sub-target pick / tool tip under the mouse.
//
// Retail: freelancer.exe, Client\Space\HUD_Target_Base.cpp.

#pragma once

// RTTI .?AUHUD_Target_Base@@ : HUDItem @0, WinControl @0x38 (Win3D @0x38, IDataViewOwner @0xb4),
// ButtonMover @0x364, Event::Handler @0x384. Size 0x4e0.
//   ctor FUN_004e6020 (thiscall, no arguments), dtor FUN_004da630 (scalar deleting FUN_004e6140)
//   vftables: HUDItem face 0x005d8e3c (17 slots), WinControl face 0x005d8d84 (45 slots),
//             IDataViewOwner face 0x005d8d74, ButtonMover face 0x005d8d68, Handler 0x005d8d60
//             (_purecall 0x005b8064 -- the class is abstract; HUD_Target / HUD_Status fill it).
//
// HUDItem-face overrides / additions:
//   0 FUN_004e6140 dtor, 11 LAB_004e6270 SetViewObject, 12 FUN_00401e90, 13 FUN_0053e4a0,
//   14 / 15 / 16 FUN_00401e90.
// WinControl-face overrides:
//   0 LAB_004e7fc0 (thunk to the dtor), 4 LAB_004e7d20 HitTest, 9 FUN_004b5060 (Win3D::Create,
//   inherited), 11 FUN_004e7980 Update, 13 FUN_004e7890 Draw, 42 FUN_004e7950 SetProperty.
// ButtonMover-face override: 0 FUN_004e79b0.

#include "EngBase/IEngineInstance.h" // InstanceIndex / ArchetypeIndex
#include "Interface/Controls/ButtonMover.h"
#include "Interface/EventHandler.h"
#include "Common/Fonts/FontString.h"   // HUDWideText
#include "HUD.h"
#include "Common/Graphics/PartCache.h"
#include "Space/Cameras/GameCam.h"
#include "Interface/WinControl.h"

#include "X86Math/X86Math.h"

#include <map>
#include <string>
#include <vector>

class INIReader;
class IFont;
struct CSpaceCamera;
struct IObjRW;
class CEquip;
class CNNTextControl;
struct CObject;
struct CShip;
struct CSimple;

// -------------------------------------------------------------------------------------------
// HUDInstanceBounds -- the object-space AABB of an engine instance hierarchy, each part taken
// as the sphere IEngine::GetInstanceExtent reports, moved into the frame of Xform.
// Retail: a 0x18-byte stack object. FUN_004e6880 and FUN_004e69c0 are also called from
// ShipViewControl::SetInstance (FUN_00585380).
// -------------------------------------------------------------------------------------------
struct HUDInstanceBounds
{
    Vector Max; // +0x00
    Vector Min; // +0x0c

    // FUN_004e65d0 -- root sphere (extent flag 0, centre through the instance transform, then
    // InverseTransform by Xform) gives Min = c - r, Max = c + r; every GetRelatedInstance(,1,)
    // child is folded in by ExpandChildren (the loop body is the same code as FUN_004e69c0).
    HUDInstanceBounds(InstanceIndex instance, Transform const* xform, bool includeShieldParts);

    // No retail ctor: ShipViewControl::SetInstance fills Max / Min on its own stack and then
    // calls ExpandChildren on it.
    HUDInstanceBounds() = default;

    // FUN_004e6580 -- *Out = (Max + Min) * 0.5; returns Out.
    Vector* GetCenter(Vector* out) const;

    // FUN_004e69c0 -- for each child of Instance: unless bIncludeShieldParts,
    // skip a shield part (CObject::is_shield_part of the instance's user-data object); otherwise
    // grow Min / Max by the child's sphere and recurse into it.
    void ExpandChildren(InstanceIndex instance, Transform const* xform, bool includeShieldParts);

    // FUN_004e68d0 -- the part's extent radius; OutCenter = its extent centre moved to world
    // space through the instance transform.
    float GetPartSphere(InstanceIndex instance, Vector* outCenter) const;

    // FUN_004e6960 -- UserData(Instance)->is_shield_part(inst_to_part(Instance)) with both
    // CObject lookups inlined.
    bool IsShieldPart(InstanceIndex instance) const;
};

// FUN_004e6880 (thiscall on the transform) -- *Out = InverseTransform(Xform, In); returns Out.
Vector* HUDInverseTransformPoint(Transform const* xform, Vector* out, Vector const* in);

// -------------------------------------------------------------------------------------------
// HUDSpherePick -- a ray against the part spheres of an instance hierarchy, keeping the nearest
// part (the largest cosine to the ray) whose closest point lies within a slack distance of its
// sphere. Retail stack object of at least 0x74 bytes, with a block at +0x1c..+0x4b that nothing
// reads or writes; the port leaves it out. Used by HUD_Target_Base::PickSubTarget.
// -------------------------------------------------------------------------------------------
struct HUDSpherePick
{
    // Member offsets in the comments are the original's; the port leaves out the unused members noted below.
    Vector Origin;             // +0x00
    Vector Dir;                // +0x0c  unit
    // The original has a float here (+0x18) that Setup() sets to -1.0f; nothing reads it.
    // The original has a byte here (+0x4c) that the constructor sets to its argument; nothing
    // reads it.
    // The original has an int here (+0x50) that the constructor and Setup() set to -1; nothing
    // reads it.
    int HitCount;               // +0x54
    float BestKey;              // +0x58  -cosine of the best hit
    Vector HitPoint;           // +0x5c  ray point of the best hit
    Vector HitSurface;         // +0x68  sphere point of the best hit

    // FUN_00422ba0
    explicit HUDSpherePick(unsigned char flag);

    // FUN_00422bc0 -- Origin = From, Dir = normalize(To - From), the rest reset.
    void Setup(Vector const* from, Vector const* to);

    // FUN_00422e30 (recursive) -- children first (any hit makes the result
    // true), then this instance: extent flag 1 sphere, FUN_00422c70; accepted when the cosine
    // is above 0.5, the ray-to-sphere gap is <= Slack and (no hit yet or -cosine < bestKey).
    bool Test(InstanceIndex instance, float slack);
};

// FUN_00422c70 (cdecl) -- W = TransformXform(Xform, Center). t = (W - Origin) . Dir. t < 0:
// OutRay = Origin, cosine 1; else OutRay = Origin + t * Dir, cosine = t / |W - Origin|. Q =
// OutRay - W; OutSurface = W + Q * (Radius / |Q|); when |Q| < Radius, OutRay = OutSurface.
// Returns the cosine.
float HUDRaySphereClosest(Vector const* origin, Vector const* dir, Vector const* center,
                          float radius, Vector* outRay, Vector* outSurface,
                          Transform const* xform);

// FUN_0045a740 -- true while the HUD must not pick under the mouse: a NeuroNet screen is up
// (DAT_0067dcc8), the software cursor is hidden (FUN_0041dd90), the server tick is held
// (FUN_0042d730) or DAT_00668761 (LocationController +0x59) is set. Past those, false while the player is docked
// (FUN_004c4810); in space, true only when there is no player object (FUN_0054baf0).
bool HUDIsMousePickBlocked();

// FUN_0045a7c0 (cdecl) -- the collision-group type -> ids_name table DAT_00611400 (0x15 pairs:
// 0 and 1 -> 0x708, then bit n (n = 1..19) -> 0x708 + n); 0 for any other value.
unsigned HUDCollisionGroupTypeIDs(unsigned collisionGroupType);

// FUN_0045a1a0 (cdecl, returns Out) -- the damage colour of a part, Damage = 1 - relative
// health: < 0.25 the HUD chrome (DAT_00679bb4); < 0.5 bytes {ff, 80, 40, ff}; <= 0.75 bytes
// {ff, 40, 40, ff}; above that a red that follows the UI pulse: t = FUN_0059d570, flipped to
// 1 - t while FUN_0059d560 is set, bytes {R, G, G, ff} with R = ftol(255 * t) and
// G = ftol(R * t). Callers: ColourGroupParts, ColourEquipParts.
unsigned long* HUDDamageColorARGB(unsigned long* outARGB, float damage);

// FUN_004c71b0 (cdecl, returns Out4) -- the screen rectangle of two points through the Win3D
// camera (DAT_0067dbf8) slot 0x34 Project: A gives left / top, B right / bottom, each
// truncated with ftol. A failed projection writes nothing, so that pair keeps whatever the
// four scratch dwords held (see .cpp). Callers: CHUDTargetBase::SetupViewCamera and 0x004cc1c9.
int* HUDProjectScreenRect(int* outRect4, Vector const* a, Vector const* b);

// FUN_004e7090 (thiscall on Xform, returns Out) -- Out = TransformXform(Xform, In) through the
// HUD_Target_Base math engine DAT_00674b1c. 29 retail call sites, among them SetupViewCamera
// and the beam effect (BeamEffect.cpp).
Vector* HUDTransformPoint(Transform const* xform, Vector* out, Vector const* in);

// FUN_00543320 (thiscall on the IObjRW, no arguments) -- the CShip behind an IObjRW: null ObjRw,
// a null IObjInspectImpl CBase (ObjRw + 0xc), a null CBase::Object or a class that is not a ship
// (& 0x503 != 0x503) gives null. Callers: HUD_Target.
CShip* HUDShipOfObjRw(IObjRW* objRw);

// FUN_0045a4e0 (cdecl) -- the reputation colour of Other as the player sees it, into *OutArgb:
// white (DAT_00679b84) without both objects; purple (DAT_00679b9c) when Other's client gameobj
// has byte +0x18c bit 2; pink (DAT_00679b88) for a player ship in the player's group (CShip
// +0x1b4); else by Other's attitude towards Player: <= -0.6 red (DAT_00679ba8), >= 0.6 green
// (DAT_00679bac), otherwise -- or when the query fails -- white. Callers: HUD_Target,
// HUD_ContactList, 0x004ec0fd, 0x004eef2d.
void HUDReputationColor(unsigned long* outARGB, IObjRW* player, IObjRW* other);

// FUN_0045a6e0 (cdecl) -- the band of a reputation Attitude: 0 at or below -0.6, 1 at or below
// -0.2, 4 at or above 0.6, 3 above 0.2, otherwise 2. Sole retail caller NnPlayerInfo::Draw
// (NNPlayerInfo.cpp).
int HUDReputationBand(float attitude);

// FUN_004d4c70 (cdecl) -- true for a solar the player has not visited. False when the object's
// client gameobj (FUN_005416c0 on +0xb0) is watch-listed (+0xa8) with get_type & 0x107ffdff,
// or when the object is not a solar ((class & 0x303) != 0x303); otherwise true unless bit 0 is
// set in CSolar::GetVisitValue | the visit-map flags (FUN_004c4da0). Callers: HUD_ContactList,
// HUD_Target, 0x004ecb73, 0x004ece71, 0x004efe0e.
bool HUDIsUnvisitedSolar(CSimple const* object);

// FUN_004d4d00 (cdecl) -- the visit byte of an object: 1 for null or a non-solar; for a solar,
// CSolar::GetVisitValue | the visit-map flags of its +0xb0 id (0 without an entry). Caller:
// 0x004755b8.
unsigned char HUDObjectVisitFlags(CObject const* object);

// FUN_004d4d50 (cdecl) -- the type caption ids of a CSimple from TypeBits (+0xe0), first match:
// bit 0 -> 0x4a0, bit 1 -> 0x4a1, bit 2 -> 0x4a2, 0x8010 -> 0x4a3, 0x40 -> 0x4a4, 0x80 -> 0x4a5,
// 0x100 -> 0x4a6, none -> 0x4a7. Callers: HUD_Target and five other retail sites.
unsigned HUDObjectTypeIDs(CSimple const* object);

// HUDWideText (the two-word heap wide string, FUN_004142a0 / FUN_00414280 / FUN_00444e20) is
// declared in FontString.h.

// DAT_00674b6c -- the 3DMathEngine HUD_Target_Base.cpp / HUD_Targetable_Objects.cpp share,
// fetched with FUN_005b73e0 on first use at every site.
extern CI3DMathEngine* g_HUDObjectsMath;

// FUN_005472a0 (cdecl; retail Client\space\ship.cpp) -- the ids_name of an object: 0 for null;
// a ship ((class & 0x503) == 0x503) reads Archetype (+0x88) -> ids_name (+0x14) with no null
// test; anything else tail-calls CSimple::get_name (vt+0x88). Callers include HUD_Target and
// HUDBuildObjectCaption.
unsigned GetObjectIDsName(CObject const* object);

// FUN_005472d0 (cdecl; retail Client\space\ship.cpp) -- Out = "" (DAT_005c8ce0), then for a
// ship ((class & 0x503) == 0x503) the pilot name (CShip::get_pilot_name) when there is one, or
// Out cleared when there is none. Returns wcslen(Out->Text), 0 without a buffer. Callers
// include HUD_Target.
unsigned GetShipPilotName(CObject const* object, HUDWideText* out);

// FUN_0048dc10 (cdecl; retail NavMap) -- the nav-map sector of Pos into Out: the system's
// navMapScale (ISystem slot 20, 1.0 without a system) scales Pos; row = bands of 33333 from
// -99999 over z * scale + 2700, column = the same over x * scale (0..8 each); ids 0x515 + row
// and 0x506 + column (0x10 chars) formatted into ids 0x54d (0x40 chars). Out has no bound.
void NavMapSectorName(Vector const* pos, wchar_t* out);

// FUN_004e8060 (cdecl) -- the object-kind ids of TypeBits, first match: 1 -> 0x563, 2 -> 0x44b,
// 4 -> 0x564, 8 -> 0x565, 0x8010 -> 0x566, 0x20 -> 0x567, 0x40 -> 0x568, 0x80 -> 0x4fa,
// 0x100 -> 0x44c, 0x200 -> 0x442, 0x400 -> 0x56a, 0x800 -> 0x56b, 0x1000 -> 0x56c,
// 0x2000 -> 0x56d, none -> 0. Caller: HUDBuildObjectCaption.
unsigned HUDObjectKindIDs(unsigned typeBits);

// FUN_004e8d30 (cdecl) -- "A->B" for a trade-lane ring: walk PrevRing (+0x1d8) and NextRing
// (+0x1dc) through ClientObjDB_FindObject to the two ends of the lane and take their
// CSolar::get_tradelane_space_name; the order follows the player's side of the ring's plane
// (its -z axis through TransformMatrix, normalised: player . n - ring . n > 0 swaps them).
// False (Out untouched or half written, as in retail) for a non-solar, no player, a broken
// chain, a missing name or text that would not fit in Capacity. Caller: HUDBuildObjectCaption.
bool HUDTradelaneCaption(CSimple const* object, wchar_t* out, int capacity);

// HUDBuildObjectCaption's Mode.
enum HUDCaptionMode : int
{
    CAPTION_NAME = 0,
    CAPTION_LOCATION = 1,
    CAPTION_NAME_AND_LOCATION = 2,  // the two lines, separated by a newline
};

// FUN_004e8100 (cdecl) -- the caption of an object into Out. Mode 0: the name line; 1: the
// location line; 2: both, separated by "\n". The name comes from the faction (Reputation::Vibe
// GetAffiliation / GetName: the two FmtStr names, a player's display name, the faction short
// name + " - " when bFactionShortName), a docking ring's base owner (cached in DAT_00674b80 /
// DAT_00674b84), the object-kind ids or the ids_name, plus " (%d)" for a loot stack; the
// location is the trade-lane "A->B", the ids_name for TypeBits & 0x8c0, or the system name,
// ids 0x561 and the nav-map sector. Built in g_NNTextScratchB (DAT_0066fc60) with
// g_NNTextScratchA (DAT_0066dc60) as scratch. Callers include HUD_ContactList, HUD_Status and
// HUD_Target.
bool HUDBuildObjectCaption(CSimple const* object, HUDWideText* out, int mode,
                           bool factionShortName);

// -------------------------------------------------------------------------------------------
// CHUDTargetBase
// -------------------------------------------------------------------------------------------
class CHUDTargetBase : public CHUDItem, public CWinControl, public CButtonMover, public CEventHandler
{
public:
    // FUN_004e6020. m_ViewRadius / m_ViewCenter, m_HitCenter..m_ToggleButton and m_HomePosition
    // on (retail +0x388..+0x397, +0x4b4..+0x4cb and +0x4d4..) are left to the derived
    // constructors.
    CHUDTargetBase();
    // FUN_004da630
    ~CHUDTargetBase() override;

    // --- HUDItem face, new slots 11..16 ---
    // slot 11 (+0x2c) LAB_004e6270 -- point the 3D view at Target's client object and
    // rebuild the wireframe part cache (see .cpp).
    virtual void SetViewObject(IObjRW* target);
    // slot 12 (+0x30) FUN_00401e90 (empty) -- SetProperty(0x26, m_ToggleButton) calls it;
    // HUD_Target starts the slide-out there.
    virtual void ToggleExpanded();
    // slot 13 (+0x34) FUN_0053e4a0 (empty) -- OnMoveFinished passes 0; HUD_Target hands the
    // byte to SetProperty(1, bHide, 0) of its panel controls -- WinControl property 1 hides on
    // A == 1 (WinControl.cpp), so the byte is "hide".
    virtual void HideExpandedControls(bool hide);
    // slot 14 (+0x38) FUN_00401e90 -- Draw calls it right after drawing m_ViewPanel.
    virtual void DrawViewObject();
    // slot 15 (+0x3c) FUN_00401e90
    virtual void UpdateLabels();
    // slot 16 (+0x40) FUN_00401e90 -- SetViewObject calls it after re-pointing the view.
    virtual void OnViewObjectChanged();

    // --- WinControl face ---
    // LAB_004e7d20
    bool HitTest(Vector const* ray) override;
    // FUN_004e7980
    void Update() override;
    // FUN_004e7890
    void Draw() override;
    // FUN_004e7950
    intptr_t SetProperty(int msg, uintptr_t a, uintptr_t b) override;

    // --- ButtonMover face ---
    // FUN_004e79b0
    void OnMoveFinished() override;

    // FUN_004e7e20 -- the equipment SubId of the HUDItem target (+0x28) when SubId is not
    // SUBOBJ_ID_NONE and the target's CObject is a ship (class & 0x503 == 0x503), via
    // CEquipManager::FindByID. Otherwise null. Caller: HUD_Status.
    CEquip* FindTargetEquip(unsigned short subID);

protected:
    // FUN_004e6160 -- hide every collision group root in the part cache (MarkHidden, no
    // recursion), then every attached equipment root (mask 0x1fe0, with recursion).
    void HideGroupAndEquipParts();

    // FUN_004e70e0 -- point m_ViewCamera (+0x3b8) at the viewed object for the
    // target view: the viewport is the hit box (m_HitCenter +- the half extents) projected through
    // the Win3D camera, shifted ScreenShift screen widths and inset by an eighth; half fov x 35;
    // the camera stands m_ViewRadius * 1.1 / tan(35) from the object's centre, either along the
    // player-ship -> object direction (GetDirectionMatrix; four times as far for loot) or, with
    // bFixedOrbit, along the object's own z axis turned -90 degrees about x. Then
    // Win3DSetViewport, the perspective, and m_SubTargetPickEnabled = 1. Caller: HUD_Target
    // DrawViewObject (GetGameOption(0xc) != 0, -0.0125f).
    void SetupViewCamera(bool fixedOrbit, float screenShift);

    // FUN_004e7070 -- recolour the part cache for the damage view: clear the active flag of the
    // hidden non-root parts (FUN_004059d0), then the collision groups and the equipment.
    // Caller: HUD_Target DrawViewObject.
    void ColourViewParts();

    // FUN_004e6cb0 -- for a CEqObj view: every collision group root re-activated (no recursion)
    // in the chrome colour, or the damage colour (FUN_0045a1a0) while damaged, dimmed to 70 %
    // per byte, pulsed (FUN_00561f20) when it is the sub-target and the mouse may pick.
    void ColourGroupParts();

    // FUN_004e6ec0 -- for a CEqObj view: every attached equipment (mask 0x1fe0) with a root,
    // re-activated with recursion, in DAT_00679b98 or the damage colour; a manual gun
    // (Gun +0xba == 0) instead amber (DAT_00679ba4) while active, else the chrome colour; pulsed
    // when it is the sub-target and the mouse may pick. Not dimmed.
    void ColourEquipParts();

    // FUN_004e75b0 -- mouse-over sub-target of the viewed object -> m_SubTargetID and the ToolTip.
    void UpdateSubTargetToolTip();

    // FUN_004e79f0 -- ids_name of the part under screen point (X, Y); *OutSubId / *OutCount
    // describe it (see .cpp).
    unsigned PickSubTarget(int x, int y, unsigned short* outSubID, int* outCount);

    // The CObject the +0x398 watcher views: retail inlines the `watched - 8, IObjInspectImpl::CBase
    // +4` chain at each use (null anywhere along it -> null).
    CObject* GetViewCObject() const;

public:
    unsigned char GetExpanded() const { return m_Expanded; }

protected:
    float m_ViewRadius;                  // +0x388
    Vector m_ViewCenter;                // +0x38c
    BaseWatcher m_ViewObject;            // +0x398
    PartCache m_PartCache;              // +0x3a0
    unsigned short m_SubTargetID;        // +0x3b4
    // CGameCamera is 4 bytes smaller than retail's, so the members after it sit 4 lower than in
    // retail (retail offsets in brackets).
    CGameCamera m_ViewCamera;            // +0x3b8 .. +0x4ac (retail .. +0x4b0)
    unsigned char m_SubTargetPickEnabled; // +0x4ac (retail +0x4b0)
    Vector m_HitCenter;                 // +0x4b0 (retail +0x4b4)  derived ctors (HUD_Target {-0.387, -0.29, -1})
    float m_HitHalfWidth;                // +0x4bc (retail +0x4c0)  HUD_Target 0.11
    float m_HitHalfHeight;               // +0x4c0 (retail +0x4c4)  HUD_Target 0.11
    CWinControl* m_ToggleButton;          // +0x4c4 (retail +0x4c8)  SetProperty(0x26, this) -> ToggleExpanded
    CWinControl* m_ViewPanel;             // +0x4c8 (retail +0x4cc)  Draw -> DrawViewObject after drawing it
    unsigned char m_Expanded;           // +0x4cc (retail +0x4d0)  toggled by OnMoveFinished
    Vector m_HomePosition;              // +0x4d0 (retail +0x4d4)  derived ctors

private:
    CHUDTargetBase(CHUDTargetBase const&) = delete;
    CHUDTargetBase& operator=(CHUDTargetBase const&) = delete;
};
