// The HUD element registry, the HUDItem base class every HUD panel derives from, the
// HUDFACTORY<T> self-registering factories, and HUD_Steer (the mouse-flight steering arrow).
//
// Retail: freelancer.exe, Client\space\HUD.cpp (FDUMP path at .rdata 0x005d6dcc).

#pragma once

// Globals (.data):
//   DAT_00673510 / DAT_00673514 -- factory chain head / tail   (LAB_004c72a0 zeroes them)
//   DAT_00673518 / DAT_0067351c -- active HUDItem list head / tail (LAB_004c7260)
//   DAT_00673408 / DAT_0067340c -- the stored hud.ini path, length + char[0x104] (LAB_004c7360)
//   DAT_00673520 -- the HUD ShapeDB (g_HUDShapeDB, ShapeDB.h)
//   DAT_00673570 -- the [HUD] static_txm texture reference (static ctor LAB_004cc950)
//   DAT_00612374 -- the [HUD] static_blend int (initial value 2)
//   DAT_00673548 -- HUD_Steer::Render's lazily acquired 3DMathEngine (FUN_005b73e0)

#include "Common/Graphics/MeshHolder.h"
#include "Common/Watchable.h"  // BaseWatcher
#include "Common/FixedString.h"
#include "Interface/EventHandler.h" // EUserCmd

class INIReader;
struct IObjRW;
struct CSpaceCamera;
struct SpaceCommand;
struct TextureRef;

// -------------------------------------------------------------------------------------------
// HUDItem (RTTI .?AVHUDItem@@, vftable 0x005d6eac, 11 slots, 0x38 bytes).
//
// No out-of-line constructor exists: every derived constructor inlines it (e.g. 0x004c84d8 in
// HUD_Steer's factory, 0x004c8de3 in HUD_Button's), including a redundant inlined SetTarget(0).
// Destructor FUN_004c8630 (vptr back, watcher cleared); scalar deleting FUN_004c8650.
//
// Slots (retail byte offset; implementation in the HUDItem vftable):
//   0 +0x00 FUN_004c8650  scalar deleting dtor
//   1 +0x04 FUN_0044fd00  false -- HUD_Steer answers its +0x38 byte (LAB_004c8670)
//   2 +0x08 FUN_0053e4a0  no-op -- broadcast by FUN_004c78a0 from the HUD camera's slot 0x5c,
//                          whose argument is the ViewRect it just applied
//   3 +0x0c FUN_004b6c50  true -- FUN_004c73d0 keeps the element only when true
//   4 +0x10 FUN_00401e90  no-op -- FUN_004c77a0's first pass
//   5 +0x14 FUN_004c81a0  watch an IObjRW (broadcast by FUN_004c7330)
//   6 +0x18 FUN_0053aaa0  no-op -- FUN_004c8090 (camera, frame time)
//   7 +0x1c FUN_0053f330  false -- polled by FUN_004c7820 (camera slot 0x70)
//   8 +0x20 FUN_0053f330  -- polled by FUN_004c7860 (camera slot 0x74)
//   9 +0x24 FUN_0053f330
//  10 +0x28 FUN_00401e90  no-op
// Slots 7 and 8 receive the command record FUN_0054bcb0 hands the active camera (SpaceCommand,
// 0x1c bytes, retail 0x28, whose first dword is the command id -- HUD_Button::MouseEvent
// 0x004c9430 builds one).
// None of the twelve HUDItem-derived vftables overrides slots 7..10, and only HUD_Steer's
// overrides slot 1, so their names stay open.
// -------------------------------------------------------------------------------------------

class CHUDItem  // retail: HUDItem
{
public:
    CHUDItem();
    // FUN_004c8630
    virtual ~CHUDItem();

    // slot 1 (+0x04) FUN_0044fd00
    virtual bool Slot1();
    // slot 2 (+0x08) FUN_0053e4a0
    virtual void SetViewport(int const* viewRect4);
    // slot 3 (+0x0c) FUN_004b6c50
    virtual bool Init();
    // slot 4 (+0x10) FUN_00401e90
    virtual void Shutdown();
    // slot 5 (+0x14) FUN_004c81a0 -- watch Target's Watchable (IObjRW + 8), or nothing
    virtual void SetTarget(IObjRW* target);
    // slot 6 (+0x18) FUN_0053aaa0
    virtual void Render(CSpaceCamera* camera, float deltaSeconds);
    // slots 7 / 8 / 9 (+0x1c / +0x20 / +0x24) FUN_0053f330
    virtual bool Slot7(SpaceCommand* command);
    virtual bool Slot8(SpaceCommand* command);
    virtual bool Slot9(SpaceCommand* command);
    // slot 10 (+0x28) FUN_00401e90
    virtual void Slot10();

    // FUN_004c81d0 -- with a tool-tip id at +0x30, feed the ToolTip window (FUN_004be370) with
    // a rich-text copy of that string. HUD_Button::Update calls it while the button is hovered.
    void ShowToolTip();


protected:
    FixedString<32> m_Name;          // +0x04
    BaseWatcher m_Target;        // +0x28
    int m_ToolTipIDs;            // +0x30 ("tool_tip_id" in the HUD_Button ini)

public:
    CHUDItem* Next;             // +0x34 active-list link

private:
    CHUDItem(CHUDItem const&) = delete;
    CHUDItem& operator=(CHUDItem const&) = delete;
};

// -------------------------------------------------------------------------------------------
// HUDItem_Factory (RTTI .?AVHUDItem_Factory@@, vftable 0x005d6e30: two slots, both
// FUN_0053e180 returning null) and HUDFACTORY<T>.
//
// Layout: +0x00 vptr, +0x04 next in the factory chain, +0x08 TString<32> section name. The
// constructor is inlined into every HUDFACTORY<T> constructor (0x004cd270, 0x004d9990, ...)
// and appends to the chain (FUN_004c72b0). The destructor is not virtual: the atexit thunks
// call LAB_004c8350 directly, which unlinks the factory (FUN_004c72e0's body, inlined).
// -------------------------------------------------------------------------------------------

class CHUDItemFactory  // retail: HUDItem_Factory
{
public:
    explicit CHUDItemFactory(char const* sectionName);
    // LAB_004c8350
    ~CHUDItemFactory();

    // slot 0 (+0x00) -- build the element for the [SectionName] section the reader sits on.
    // FUN_004c73d0 passes its INI_Reader by address.
    virtual CHUDItem* Create(INIReader& reader);
    // slot 1 (+0x04) FUN_0053e180 -- never overridden, never called through a traced site
    virtual CHUDItem* Slot1(void* arg);

    CHUDItemFactory* GetNext() const { return m_Next; }
    FixedString<32> const& GetSectionName() const { return m_SectionName; }

private:
    // FUN_004c72b0 -- append to the factory chain's tail.
    void AddToFactoryList();
    // FUN_004c72e0 -- unlink from the factory chain (no-op if not present).
    void RemoveFromFactoryList();

    CHUDItemFactory* m_Next;     // +0x04
    FixedString<32> m_SectionName;   // +0x08

private:
    CHUDItemFactory(CHUDItemFactory const&) = delete;
    CHUDItemFactory& operator=(CHUDItemFactory const&) = delete;
};

// Retail HUDFACTORY<T>::Create (e.g. FUN_004d9a00 for HUD_Maneuvers, FUN_004cd2e0 for
// HUD_Receiver): operator new(sizeof(T)), T(Reader), and the HUDItem face of the result -- which
// is not the object's address when HUDItem is not T's first base (HUD_Receiver: +0x7c).
template <class T>
class CHudfactory : public CHUDItemFactory
{
public:
    explicit CHudfactory(char const* sectionName) : CHUDItemFactory(sectionName) {}

    CHUDItem* Create(INIReader& reader) override
    {
        T* const element = new T(reader);
        return element;
    }
};

// -------------------------------------------------------------------------------------------
// HUD_Steer (RTTI .?AUHUD_Steer@@ : HUDItem, vftable 0x005d6e7c, 0x74 bytes).
// Built by UHUD_Steer::HUDFACTORY::Create FUN_004c84a0 (the constructor is inlined there),
// destroyed by FUN_004c8c20 (scalar deleting FUN_004c8c00). Its factory is the static object
// DAT_006733dc (ctor FUN_004c8400 from the XC entry LAB_004c82f0, "Steer").
// Overrides: 0 FUN_004c8c00, 1 LAB_004c8670 (the +0x38 byte), 6 LAB_004c8680 Render.
// -------------------------------------------------------------------------------------------

struct CHUD_Steer : public CHUDItem  // retail: HUD_Steer
{
    // FUN_004c84a0's inlined constructor
    explicit CHUD_Steer(INIReader& reader);
    // FUN_004c8c20
    ~CHUD_Steer() override;

    // LAB_004c8670 -- returns m_Byte38
    bool Slot1() override;
    // LAB_004c8680
    void Render(CSpaceCamera* camera, float deltaSeconds) override;

private:
    // Member offsets in the comments are the original's; the port leaves out the unused members noted below.
    unsigned char m_Byte38;          // +0x38 -- ctor 0, never set; Slot1 (LAB_004c8670) returns it
    float m_Radius;                  // +0x3c "radius", 40.0f
    float m_Range;                   // +0x40 "range", 200.0f
    // The original has a float here (+0x44) that the constructor sets to 0.2f; nothing reads it.
    // The original has a byte here (+0x48) that the constructor zeroes; nothing reads it.
    CClientMeshHolder m_MeshHolder;  // +0x4c interface\hud\HUD_steeringarrow.3db
};

// FUN_004c8400 -- UHUD_Steer::HUDFACTORY: the factory whose Create builds HUD_Steer. Retail
// keeps a separate out-of-line copy of the base constructor for it (with the chain append
// inlined) instead of the shared inlined form; the effect is the same.
class CHUD_SteerFactory : public CHUDItemFactory
{
public:
    explicit CHUD_SteerFactory(char const* sectionName) : CHUDItemFactory(sectionName) {}
    // FUN_004c84a0
    CHUDItem* Create(INIReader& reader) override;
};

// -------------------------------------------------------------------------------------------
// Registry functions.
// -------------------------------------------------------------------------------------------

// LAB_004c72a0 -- zero the factory-chain head/tail.
void HUDElementFactoryListInit();

// LAB_004c7260 -- zero the active-element list head/tail.
void HUDElementListInit();
// FUN_004c7330 (cdecl) -- HUDItem::SetTarget(Target) on every active element.
void HUDElementListSetTarget(IObjRW* target);
// FUN_004c78a0 (cdecl) -- HUDItem::SetViewport(ViewRect4) on every active element.
void HUDElementListSetViewport(int const* viewRect4);
// FUN_004c8090 (cdecl) -- HUDItem::Render on every active element, bracketed by the material
// batcher's bin order (1, -1) / (1, 1). Its one caller is the HUD camera's draw FUN_0051daa0.
void HUDElementListRender(CSpaceCamera* camera, float deltaSeconds);
// FUN_004c7820 (cdecl) -- true at the first active element whose Slot7(Command) is true.
bool HUDElementListAnySlot7(SpaceCommand* command);
// FUN_004c7860 (cdecl) -- the same over Slot8.
bool HUDElementListAnySlot8(SpaceCommand* command);
// FUN_004c77a0 -- release the static_txm texture, Shutdown() on every element, delete every
// element, empty the list, then clear the HUD ShapeDB (FUN_00425a20). Called by the space
// teardown.
void HUDElementListShutdown();

// FUN_004c7370 -- ProgressCB's `HUD = ...` key stores the resolved path (cap 0x103,
// DAT_0067340c).
void SetHUDINIPath(char const* path);

// FUN_004c73d0 -- open the stored hud.ini; [HUD] loads shapes / static_txm / static_blend,
// every other section is offered to each factory in chain order until one builds an element;
// an element whose Init() is false is deleted, a section nobody builds is FDUMPed. Then the
// mouse-flight state is reset. Called by the space init.
void LoadHUDElementsFromINI();

// [HUD] static_blend: how the comm window's static noise is blended, named by the source and
// destination factors the draw selects. Other values draw no static.
enum HUDStaticBlend : int
{
    HUD_STATIC_BLEND_SRCALPHA_INVSRCALPHA = 1,
    HUD_STATIC_BLEND_SRCALPHA_ONE = 2,
    HUD_STATIC_BLEND_SRCCOLOR_INVSRCALPHA = 3,
    HUD_STATIC_BLEND_SRCCOLOR_ONE = 4,
    HUD_STATIC_BLEND_ONE_INVSRCALPHA = 5,
    HUD_STATIC_BLEND_ONE_ONE = 6,       // at half brightness
    HUD_STATIC_BLEND_OPAQUE = 7,        // blending off
};

// DAT_00673570 / DAT_00612374 -- read by the comm window's static-noise draw (FUN_004cc9a0).
TextureRef* GetHUDStaticTexture();
HUDStaticBlend GetHUDStaticBlend();

// FUN_004c8b10 (cdecl Out, In, Length) -- Out = In * (1 / Length).
void HUDVec3ScaleByInverse(Vector* out, Vector const* in, float length);

// The three rotation helpers on a row-major 3x3 matrix (retail thiscall on the matrix).
// FUN_004c8b40 -- rotation about Y: [ cos 0 sin ; 0 1 0 ; -sin 0 cos ].
void HUDMatrixRotationY(Matrix* m, float angle);
// FUN_004c8b80 -- rows 1 and 2 turned column by column:
//   row1 = row1 * cos - sin * row2;  row2 = row1 * sin + cos * row2.
void HUDMatrixRotateRows12(Matrix* m, float angle);
// FUN_004c8bc0 -- rows 0 and 1 turned the same way.
void HUDMatrixRotateRows01(Matrix* m, float angle);

// FUN_0053eb10 (cdecl X, Y) -- the angle of (X, Y) measured from the +Y axis: 0 for (0, 0);
// with |X| > |Y| it is atan(Y / |X|) -/+ pi/2, otherwise atan(-X / |Y|), shifted by +/- pi
// when Y < 0 (sign chosen by the sign of that arctangent).
float HUDVectorAngle(float x, float y);
