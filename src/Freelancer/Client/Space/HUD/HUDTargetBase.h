// CHUDTargetBase: the common base of the target panel (CHUDTarget) and the player-status panel
// (CHUD_Status). It owns a private 3D view of one object (a CGameCamera looking at a
// wireframe part cache of the object), a slide-out animation (CButtonMover) and the
// sub-target pick / tool tip under the mouse. The class is abstract; CHUDTarget and
// CHUD_Status complete it.
//
// Retail: freelancer.exe, Client\Space\HUD_Target_Base.cpp.

#pragma once

#include "EngBase/IEngineInstance.h"
#include "Interface/Controls/ButtonMover.h"
#include "Interface/EventHandler.h"
#include "Common/Fonts/FontString.h"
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
// as the sphere IEngine::GetInstanceExtent reports, moved into the frame of xform.
// CShipViewControl::SetInstance uses it too.
// -------------------------------------------------------------------------------------------
struct HUDInstanceBounds
{
    Vector Max;
    Vector Min;

    // The root sphere (extent flag 0, centre through the instance transform, then
    // InverseTransform by xform) gives Min = c - r, Max = c + r; every GetRelatedInstance(,1,)
    // child is folded in by ExpandChildren.
    HUDInstanceBounds(InstanceIndex instance, Transform const* xform, bool includeShieldParts);

    // The original has no such constructor: CShipViewControl::SetInstance fills Max / Min
    // itself and then calls ExpandChildren on it.
    HUDInstanceBounds() = default;

    // *out = (Max + Min) * 0.5; returns out.
    Vector* GetCenter(Vector* out) const;

    // For each child of instance: unless includeShieldParts,
    // skip a shield part (CObject::IsShieldPart of the instance's user-data object); otherwise
    // grow Min / Max by the child's sphere and recurse into it.
    void ExpandChildren(InstanceIndex instance, Transform const* xform, bool includeShieldParts);

    // The part's extent radius; outCenter = its extent centre moved to world
    // space through the instance transform.
    float GetPartSphere(InstanceIndex instance, Vector* outCenter) const;

    // Whether the part is a shield part of the CObject in the instance's user data
    // (CObject::IsShieldPart of CObject::InstToPart).
    bool IsShieldPart(InstanceIndex instance) const;
};

// *out = InverseTransform(xform, in); returns out.
Vector* HUDInverseTransformPoint(Transform const* xform, Vector* out, Vector const* in);

// -------------------------------------------------------------------------------------------
// HUDSpherePick -- a ray against the part spheres of an instance hierarchy, keeping the nearest
// part (the largest cosine to the ray) whose closest point lies within a slack distance of its
// sphere. The original also has a block of members that nothing reads or writes; it is left
// out. Used by CHUDTargetBase::PickSubTarget.
// -------------------------------------------------------------------------------------------
struct HUDSpherePick
{
    Vector Origin;
    Vector Dir;                // unit length
    // The original has a float here that Setup() sets to -1.0f; nothing reads it.
    // The original has a byte here that the constructor sets to its argument; nothing
    // reads it.
    // The original has an int here that the constructor and Setup() set to -1; nothing
    // reads it.
    int HitCount;
    float BestKey;              // -cosine of the best hit
    Vector HitPoint;           // ray point of the best hit
    Vector HitSurface;         // sphere point of the best hit

    explicit HUDSpherePick(unsigned char flag);

    // Origin = from, Dir = normalize(to - from), the rest reset.
    void Setup(Vector const* from, Vector const* to);

    // Recursive: children first (any hit makes the result true), then this instance: its
    // extent flag 1 sphere through HUDRaySphereClosest; accepted when the cosine is above 0.5,
    // the ray-to-sphere gap is <= slack and (no hit yet or -cosine < BestKey).
    bool Test(InstanceIndex instance, float slack);
};

// W = TransformXform(xform, center). t = (W - origin) . dir. t < 0:
// outRay = origin, cosine 1; else outRay = origin + t * dir, cosine = t / |W - origin|. Q =
// outRay - W; outSurface = W + Q * (radius / |Q|); when |Q| < radius, outRay = outSurface.
// Returns the cosine.
float HUDRaySphereClosest(Vector const* origin, Vector const* dir, Vector const* center,
                          float radius, Vector* outRay, Vector* outSurface,
                          Transform const* xform);

// True while the HUD must not pick under the mouse: a NeuroNet screen is up, the software
// cursor is hidden, the server tick is held or the location controller is in a transition.
// Past those, false while the player is docked; in space, true only when there is no player
// object.
bool HUDIsMousePickBlocked();

// The ids_name of a collision-group type from a table of 0x15 pairs (0 and 1 -> 0x708, then
// GROUP_TYPE_ bit n (n = 1..19) -> 0x708 + n); 0 for any other value.
unsigned HUDCollisionGroupTypeIDs(unsigned collisionGroupType);

// The damage colour of a part into *outARGB, damage = 1 - relative health: < 0.25 the HUD
// chrome (g_HUDChromeColorRGBA); < 0.5 bytes {ff, 80, 40, ff}; <= 0.75 bytes {ff, 40, 40, ff};
// above that a red that follows the UI pulse: t = NNUIPulsePhaseNorm(), flipped to 1 - t while
// NNUIPulseDirection() is set, bytes {R, G, G, ff} with R = ftol(255 * t) and
// G = ftol(R * t). Returns outARGB. Callers: ColourGroupParts, ColourEquipParts.
unsigned long* HUDDamageColorARGB(unsigned long* outARGB, float damage);

// The screen rectangle of two points through the Win3D camera's Project: a gives left / top,
// b right / bottom, each truncated with ftol. A failed projection gives its corner 0, 0 (see
// .cpp). Returns outRect4. Callers include CHUDTargetBase::SetupViewCamera.
int* HUDProjectScreenRect(int* outRect4, Vector const* a, Vector const* b);

// *out = TransformXform(xform, in) through this file's math engine; returns out. Used by
// SetupViewCamera and the beam effect (BeamEffect.cpp), among many others.
Vector* HUDTransformPoint(Transform const* xform, Vector* out, Vector const* in);

// The CShip behind an IObjRW: a null objRw, a null CBase, a null CObject or an object that is
// not a ship gives null. Callers: CHUDTarget.
CShip* HUDShipOfObjRw(IObjRW* objRw);

// The reputation colour of other as the player sees it, into *outARGB: white
// (g_NNPaletteWhite) without both objects; purple (g_NNPalettePurple) while other's ship has a
// pending trade request (SHIP_FLAG_TRADE_REQUEST); pink (g_NNPalettePink) for a player ship in
// the player's group (CShip::GroupID); else by other's attitude towards player: <= -0.6 red,
// >= 0.6 green, otherwise -- or when the query fails -- white. Callers: CHUDTarget,
// CHUD_ContactList and others.
void HUDReputationColor(unsigned long* outARGB, IObjRW* player, IObjRW* other);

// The band of a reputation attitude: 0 at or below -0.6, 1 at or below -0.2, 4 at or above
// 0.6, 3 above 0.2, otherwise 2. Caller: CNNPlayerInfo::Draw (NNPlayerInfo.cpp).
int HUDReputationBand(float attitude);

// True for a solar the player has not visited. False when the object's client gameobj is
// watch-listed with a solar, ship or loot type, or when the object is not a solar; otherwise
// true unless bit 0 is set in CSolar::GetVisitValue | the visit-map flags
// (GetPlayerVisitFlags). Callers: CHUD_ContactList, CHUDTarget and others.
bool HUDIsUnvisitedSolar(CSimple const* object);

// The visit byte of an object: 1 for null or a non-solar; for a solar,
// CSolar::GetVisitValue | the visit-map flags of its id (0 without an entry).
unsigned char HUDObjectVisitFlags(CObject const* object);

// The type caption ids of a CSimple for the first matching OBJ_ bit of its GetType(), 0x4a7
// for none. Callers: CHUDTarget and five other sites.
unsigned HUDObjectTypeIDs(CSimple const* object);

// HUDWideText (the two-word heap wide string) is declared in FontString.h.

// The 3DMathEngine HUDTargetBase.cpp and HUDTargetableObjects.cpp share, acquired on first
// use at every site.
extern CI3DMathEngine* g_HUDObjectsMath;

// (In the original, part of Client\space\ship.cpp.) The ids_name of an object: 0 for null;
// a ship reads its archetype's IDsName with no null test; anything else returns
// CSimple::GetName. Callers include CHUDTarget and HUDBuildObjectCaption.
unsigned GetObjectIDsName(CObject const* object);

// (In the original, part of Client\space\ship.cpp.) out = "", then for a ship the pilot name
// (CShip::GetPilotName) when there is one, or out cleared when there is none. Returns
// wcslen(out->Text), 0 without a buffer. Callers include CHUDTarget.
unsigned GetShipPilotName(CObject const* object, HUDWideText* out);

// (In the original, part of the nav map.) The nav-map sector of pos into out: the system's
// nav-map scale (1.0 without a system) scales pos; row = bands of 33333 from -99999 over
// z * scale + 2700, column = the same over x * scale (0..8 each); IDS_SECTOR_ROW_1 + row and
// IDS_SECTOR_COLUMN_A + column (0x10 chars) formatted into IDS_SECTOR_FORMAT (0x40 chars). out has no bound.
void NavMapSectorName(Vector const* pos, wchar_t* out);

// The object-kind caption ids for the first matching OBJ_ bit of typeBits, 0 for none.
// Caller: HUDBuildObjectCaption.
unsigned HUDObjectKindIDs(unsigned typeBits);

// "A->B" for a trade-lane ring: walk the previous and next rings (GetPrevTradeRing /
// GetNextTradeRing) through ClientObjDB_FindObject to the two ends of the lane and take their
// CSolar::GetTradelaneSpaceName; the order follows the player's side of the ring's plane
// (its -z axis through TransformMatrix, normalised: player . n - ring . n > 0 swaps them).
// False (out untouched or half written, as in the original) for a non-solar, no player, a
// broken chain, a missing name or text that would not fit in capacity. Caller:
// HUDBuildObjectCaption.
bool HUDTradelaneCaption(CSimple const* object, wchar_t* out, int capacity);

// HUDBuildObjectCaption's mode.
enum HUDCaptionMode : int
{
    CAPTION_NAME = 0,
    CAPTION_LOCATION = 1,
    CAPTION_NAME_AND_LOCATION = 2,  // the two lines, separated by a newline
};

// The caption of an object into out. CAPTION_NAME: the name line; CAPTION_LOCATION: the
// location line; CAPTION_NAME_AND_LOCATION: both, separated by "\n". The name comes from the
// faction (Reputation::Vibe::GetAffiliation / GetName: the two FmtStr names, a player's display
// name, the faction short name + " - " when factionShortName), a docking ring's base owner
// (cached), the object-kind ids or the ids_name, plus " (%d)" for a loot stack; the location is
// the trade-lane "A->B", the ids_name for a jump gate, trade-lane ring or jump hole, or the
// system name, IDS_SYSTEM_COMMA and the nav-map sector. Built in g_NNTextScratchB with
// g_NNTextScratchA as scratch. Callers include CHUD_ContactList, CHUD_Status and CHUDTarget.
bool HUDBuildObjectCaption(CSimple const* object, HUDWideText* out, int mode,
                           bool factionShortName);

// -------------------------------------------------------------------------------------------
// CHUDTargetBase
// -------------------------------------------------------------------------------------------
class CHUDTargetBase : public CHUDItem, public CWinControl, public CButtonMover, public CEventHandler
{
public:
    // m_ViewRadius / m_ViewCenter, m_HitCenter .. m_ToggleButton and m_HomePosition are left
    // to the derived constructors.
    CHUDTargetBase();
    ~CHUDTargetBase() override;

    // --- CHUDItem face, new virtuals ---
    // Point the 3D view at target's client object and rebuild the wireframe part cache (see
    // .cpp).
    virtual void SetViewObject(IObjRW* target);
    // Empty here. SetProperty(WIN_NOTIFY_CLICK, m_ToggleButton) calls it; CHUDTarget starts
    // the slide-out there.
    virtual void ToggleExpanded();
    // Empty here. OnMoveFinished passes false; CHUDTarget hands the value to SetProperty(1,
    // hide, 0) of its panel controls -- CWinControl property 1 hides on a == 1 (WinControl.cpp),
    // so the value is "hide".
    virtual void HideExpandedControls(bool hide);
    // Empty here. Draw calls it right after drawing m_ViewPanel.
    virtual void DrawViewObject();
    virtual void UpdateLabels();
    // Empty here. SetViewObject calls it after re-pointing the view.
    virtual void OnViewObjectChanged();

    // --- CWinControl face ---
    bool HitTest(Vector const* ray) override;
    void Update() override;
    void Draw() override;
    intptr_t SetProperty(int msg, uintptr_t a, uintptr_t b) override;

    // --- CButtonMover face ---
    void OnMoveFinished() override;

    // The equipment subID of the CHUDItem target when subID is not SUBOBJ_ID_NONE and the
    // target's CObject is a ship, via EquipManager::FindByID. Otherwise null. Caller:
    // CHUD_Status.
    CEquip* FindTargetEquip(unsigned short subID);

protected:
    // Hide every collision group root in the part cache (MarkHidden, no
    // recursion), then every attached equipment root (with recursion).
    void HideGroupAndEquipParts();

    // Point m_ViewCamera at the viewed object for the
    // target view: the viewport is the hit box (m_HitCenter +- the half extents) projected through
    // the Win3D camera, shifted screenShift screen widths and inset by an eighth; half fov x 35;
    // the camera stands m_ViewRadius * 1.1 / tan(35) from the object's centre, either along the
    // player-ship -> object direction (GetDirectionMatrix; four times as far for loot) or, with
    // fixedOrbit, along the object's own z axis turned -90 degrees about x. Then
    // Win3DSetViewport, the perspective, and m_SubTargetPickEnabled = 1. Caller:
    // CHUDTarget::DrawViewObject (GetGameOption(0xc) != 0, -0.0125f).
    void SetupViewCamera(bool fixedOrbit, float screenShift);

    // Recolour the part cache for the damage view: clear the active flag of the hidden
    // non-root parts, then the collision groups and the equipment. Caller:
    // CHUDTarget::DrawViewObject.
    void ColourViewParts();

    // For a CEqObj view: every collision group root re-activated (no recursion)
    // in the chrome colour, or the damage colour (HUDDamageColorARGB) while damaged, dimmed to
    // 70 % per byte, pulsed when it is the sub-target and the mouse may pick.
    void ColourGroupParts();

    // For a CEqObj view: every attached equipment with a root, re-activated with recursion, in
    // g_NNPaletteBlue or the damage colour; a gun without auto_turret instead amber
    // (g_NNPaletteAmber) while active, else the chrome colour; pulsed when it is the sub-target
    // and the mouse may pick. Not dimmed.
    void ColourEquipParts();

    // Mouse-over sub-target of the viewed object -> m_SubTargetID and the ToolTip.
    void UpdateSubTargetToolTip();

    // ids_name of the part under screen point (x, y); *outSubID / *outCount
    // describe it (see .cpp).
    unsigned PickSubTarget(int x, int y, unsigned short* outSubID, int* outCount);

    // The CObject m_ViewObject watches (null anywhere along the chain -> null).
    CObject* GetViewCObject() const;

public:
    unsigned char GetExpanded() const { return m_Expanded; }

protected:
    float m_ViewRadius;
    Vector m_ViewCenter;
    BaseWatcher m_ViewObject;
    PartCache m_PartCache;
    unsigned short m_SubTargetID;
    CGameCamera m_ViewCamera;
    unsigned char m_SubTargetPickEnabled;
    Vector m_HitCenter;                 // derived ctors (CHUDTarget {-0.387, -0.29, -1})
    float m_HitHalfWidth;                // CHUDTarget 0.11
    float m_HitHalfHeight;               // CHUDTarget 0.11
    CWinControl* m_ToggleButton;          // SetProperty(WIN_NOTIFY_CLICK, this) -> ToggleExpanded
    CWinControl* m_ViewPanel;             // Draw -> DrawViewObject after drawing it
    unsigned char m_Expanded;           // toggled by OnMoveFinished
    Vector m_HomePosition;              // derived ctors

private:
    CHUDTargetBase(CHUDTargetBase const&) = delete;
    CHUDTargetBase& operator=(CHUDTargetBase const&) = delete;
};
