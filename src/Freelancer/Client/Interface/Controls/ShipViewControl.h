// ShipViewControl: the rotating 3D ship preview of the NeuroNet inventory, dealer and
// ship-dealer windows. The ship mesh in its own camera and light rig, with the mounted
// equipment shown on the hardpoints. RTTI .?AUShipViewControl@@ : WinControl.
//
// Retail: freelancer.exe, Client\Interface\ShipViewControl.cpp, class ShipViewControl.

#pragma once

// WINFACTORY<ShipViewControl> "ShipViewControl": ctor FUN_005870f0 (vftable 0x005e4d60), Create
// FUN_00587160 (operator new(0x570)). Also built directly by WinControl::CreateShipViewControl
// (FUN_005a1020).
//
// vftable 0x005e4bcc (45 slots) -- WinControl's with the overrides below; slot 0 is
// FUN_00583b70 (scalar deleting dtor), slot 5 is Win3D's SetPosition (not WinControl's) and
// slot 19 jumps to WinControl's MouseEvent. UIShipViewControl (vftable 0x005e59a4) derives from
// this class and replaces slots 0 / 8 / 9 (UIShipViewControl.h).
//
// Size 0x570. The port's EquipDescList and std::vector members are Common's / the current
// CRT's, so the offsets from +0x4c8 on are retail's for reference only.

#include "Interface/WinControl.h"

#include "Space/Cameras/SpaceCamera.h"

#include "Common/EquipDesc.h"
#include "Common/EquipmentArchetype.h"
#include "Common/FLIDMaker.h"

#include <stddef.h>
#include <stdint.h>

#include <string>
#include <vector>

struct CEngineLight;
struct EquipVisualSet;

namespace Archetype
{
    struct CEquipmentArchetype;
}

// One row of the hardpoint list BuildHardpointList builds (retail element 0x20 bytes).
struct ShipViewHPEntry
{
    int IDs;          // +0x00 DAT_00615244[k] -- the hp-type caption IDS
    std::string Name; // +0x04 the hardpoint name (VC6 std::string, 0x10 bytes)
    int SortKey;      // +0x14 the DAT_00615240 row while sorting; 0 in the stored copy
    int Group;        // +0x18 HasHPTypeGroup's grouping of the hp type (0 / 1 / 2)
    int ClassValue;        // +0x1c ShipViewHPTypeClass of the hp type (0..9)
};

// The hp class of an equipment archetype for the ship view: 0 when the
// archetype is unknown, 1 for an item without a hp type, 4 (and *OutWeapon) for hp types 4, 0xa
// and 0xd, otherwise the hp type itself -- and *OutShield when it is 5..8 on a ShieldGenerator.
int ShipViewEquipmentHPClass(unsigned archID, Archetype::CEquipmentArchetype const** outWeapon,
                             Archetype::CEquipmentArchetype const** outShield);
// The same for an EquipDesc (its ArchId at +4), tail-jumping into the above.
int ShipViewEquipDescHPClass(EquipDesc const* desc, Archetype::CEquipmentArchetype const** outWeapon,
                             Archetype::CEquipmentArchetype const** outShield);
// FUN_00585b10 (cdecl) -- the hardpoint class shown for an hp type (switch table 0x00585b90).
int ShipViewHPTypeClass(int hpType);
// FUN_00584710 -- the row count of the hp-type caption table DAT_00615240 (0x3c).
int ShipViewHPTypeTableCount();
// FUN_00584720 -- DAT_00615240[Index].HpType, 0 outside 0..0x3b.
int ShipViewHPTypeTableType(int index);

// The named bits of ShipViewControl::m_ViewFlags (the unnamed ones, 0x10 and 0x20, are set by the
// Select* methods).
enum ShipViewFlags
{
    SHIP_VIEW_SHOW_RECT = 0x04,       // ini key show_rect
    SHIP_VIEW_SHOW_WIREFRAME = 0x08,  // ini key show_wireframe; also WIN_PROP_RENDER_FLAGS
};

class CShipViewControl : public CWinControl  // retail: ShipViewControl
{
public:
    // FUN_005836a0
    CShipViewControl();
    ~CShipViewControl() override;

    // FUN_005842a0 (RET 0x24) -- the argument list of FUN_005a1020 after the name. RectColor /
    // WireColor point at RGBA byte quads.
    void Init(Vector const* newRotSpeed, Vector const* newOffset, Vector const* newYpr,
              Vector const* newViewSize, char const* hardpoint, bool showRect, bool showWire,
              unsigned const* rectColor, unsigned const* wireColor);

    // --- Win3D / WinControl overrides ---
    bool HitTest(Vector const* ray) override;
    void SetPosition(Vector const* newPosition) override;
    bool IsPositionInViewport(unsigned a) override;
    bool Create(CWin3D* newParent, void* data) override;
    void Update() override;
    void Draw() override;
    intptr_t SetProperty(int msg, uintptr_t a, uintptr_t b) override;

    // Clear the selection and the drag state; frame nothing.
    void Reset();
    // Mouse drag rotation: the mouse ray projected into the rect gives
    // two angles; bStart records them, otherwise the difference turns +0x520.
    void DragRotate(bool start);
    // +0x520 = Ypr.
    void SetDragYpr(Vector const* ypr);
    // Replace the shown equipment (null: none) and the marker meshes.
    void LoadEquipment(EquipDescList const* list);
    // Frame Instance: bounds, camera distance, camera placement.
    void SetInstance(long newInstance, bool fixedDistance);
    // Place the camera on the framed instance (mode 1 from the side,
    // mode 0 along its own z axis); other modes do nothing.
    void PlaceCamera(int placeMode);
    // FUN_00585890 (RET 0x10) -- load Path into the ship holder, frame it and centre it.
    // MaterialPath is handed to FUN_0059ec80 as its material-library path (may be null).
    bool LoadMesh(char const* path, char const* materialPath, bool fixedDistance,
                  bool dpConnect);
    // LoadEquipment(null), then the ship archetype's mesh.
    bool LoadShip(IDString const* shipID, bool fixedDistance, bool dpConnect);
    // Select Instance (-1: no change); Unused is never read.
    void SelectInstance(long newSelection, bool flag, int unused);
    // Select a hp class / weapon / shield directly.
    void SelectHPClass(int hpClass, Archetype::CEquipmentArchetype const* weapon,
                       Archetype::CEquipmentArchetype const* shield, bool flag);
    // Select by an EquipDesc's archetype.
    void SelectEquipDesc(EquipDesc const* desc, bool flag);
    // Select by a good id.
    void SelectGood(unsigned goodID, bool flag);
    // The hardpoint name of the attached item instance, or null.
    char const* GetHardpointOfInstance(long itemInstance) const;
    // The item instance on the hardpoint named Name, or -1.
    long GetInstanceOnHardpoint(char const* name) const;
    // FindHardpointForGood(Arch2Good(Desc->ArchId)), null for no Desc.
    char const* FindHardpointForEquipDesc(EquipDesc const* desc, bool firstMatch) const;
    // A hardpoint of the ship that can take GoodId.
    char const* FindHardpointForGood(unsigned goodID, bool firstMatch) const;
    // The screen rect of the view box around Position.
    void ComputeScreenRect(float const* position, bool setCamera);
    // Is HpType among the +0x54c hp types.
    bool HasHPType(int hpType) const;
    // +0x54c = the hp types whose legal hardpoints include HpName.
    void CollectHPTypes(char const* hpName);
    // Does any +0x54c hp type fall in Group.
    bool HasHPTypeGroup(int group) const;
    // FUN_005868c0 / 005868e0 / 00586900 / 00586a10 (RET 4) -- the Init fields one at a time.
    void SetViewSize(float const* newViewSize);
    void SetRotSpeed(Vector const* newRotSpeed);
    void SetObjectYpr(Vector const* newYpr);
    void SetAttachPosition(Vector const* newPosition);
    // FUN_00586a30 / 00586a50 (RET 4) -- flag bits 2 / 3.
    void SetShowRect(bool show);
    void SetShowWireframe(bool show);
    // FUN_00586a70 / 00586af0 (RET 4) -- RGBA floats 0..1 into the byte colours.
    void SetRectColor(float const* rgba);
    void SetWireColor(float const* rgba);
    // Rebuild +0x560 from the hardpoints of the shown equipment.
    void BuildHardpointList();
    int GetHardpointListCount() const;
    // &+0x560[Index], null out of range.
    ShipViewHPEntry const* GetHardpointListEntry(int index) const;

    long GetInstance() const { return m_Instance; }
    long GetSelInstance() const { return m_SelInstance; }
    // Clears the given m_ViewFlags bits.
    void ClearViewFlags(unsigned char flags) { m_ViewFlags = (unsigned char)(m_ViewFlags & ~flags); }

private:
    // Member offsets in the comments are the original's; the port leaves out the unused members noted below.
    IDString m_ShipID;
    CClientMeshHolder m_ShipHolder;
    Matrix m_ObjectOrientation;
    Vector m_ObjectYpr;                        // +0x37c -- degrees
    CSpaceCamera m_Camera;
    unsigned char m_Ambient[4];                  // +0x448 -- RGBA {0,0,0,0xff}
    CEngineLight* m_Lights[8];                   // +0x44c -- three used
    int m_LightCount;
    Vector m_ViewSize;
    Vector m_AttachPos;                        // +0x47c -- the hardpoint position
    Vector m_ViewOffset;
    int m_ScreenRect[4];                         // +0x494 -- left, top, right, bottom
    float m_Distance;                            // +0x4a4 -- camera distance
    Vector m_Center;                           // +0x4a8 -- bounds centre
    float m_FovY;
    long m_Instance;                             // +0x4b8 -- the framed engine instance (-1)
    unsigned char m_WireColor[4];
    unsigned char m_RectColor[4];
    // The original has four colour bytes here (+0x4c4) that the constructor sets to
    // {0xc3, 0xb8, 0x20, 0xff}; nothing reads them.
    EquipDescList m_Equipment;                   // +0x4c8 (retail VC6 list, 0xc bytes)
    EquipVisualSet* m_Visuals;
    Vector m_RotAccum;
    Vector m_RotSpeed;
    // The original has an int here (+0x4f0) that Reset() sets to -1; nothing reads it.
    // The original has an int here (+0x4f4) that Reset() zeroes; nothing reads it.
    // The original has an int here (+0x4f8) that Reset() zeroes; nothing reads it.
    int m_SelHPClass;
    Archetype::CEquipmentArchetype const* m_SelWeapon;
    Archetype::CEquipmentArchetype const* m_SelShield;
    long m_SelInstance;
    float m_SelRadius;
    float m_SelExtent;
    // The original has an int here (+0x514) that nothing writes or reads.
    // +0x518 -- bit2 show_rect, bit3 show_wireframe (also property 0x19), bit4 (SelectInstance),
    // bit5 (SelectHPClass / SelectEquipDesc / SelectGood). Win3D::Flags is +0x6c.
    unsigned char m_ViewFlags;
    int m_Mode;                                  // +0x51c -- property 0x4c; ctor 2
    Vector m_DragYpr;
    Vector m_DragLast;                         // +0x52c -- the last drag angles
    std::vector<CClientMeshHolder*> m_MountHolders; // +0x538 -- a marker per hardpoint
    // The original has an int here (+0x548) that nothing writes or reads.
    std::vector<int> m_HPTypes;                  // +0x54c -- the hp types of one hardpoint
    // The original has a byte here (+0x55c) that the constructor zeroes; nothing reads it.
    std::vector<ShipViewHPEntry> m_HPList;

private:
    CShipViewControl(CShipViewControl const&) = delete;
    CShipViewControl& operator=(CShipViewControl const&) = delete;
};
