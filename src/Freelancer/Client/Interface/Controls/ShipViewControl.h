// CShipViewControl: the rotating 3D ship preview of the NeuroNet inventory, dealer and
// ship-dealer windows. The ship mesh in its own camera and light rig, with the mounted
// equipment shown on the hardpoints.
//
// Retail: freelancer.exe, Client\Interface\ShipViewControl.cpp, class ShipViewControl.

#pragma once

// Built by the "ShipViewControl" window factory, and directly by
// CWinControl::CreateShipViewControl. SetPosition is CWin3D's, not CWinControl's.
// CUIShipViewControl derives from this class (UIShipViewControl.h).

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

// One row of the hardpoint list BuildHardpointList builds.
struct ShipViewHPEntry
{
    int IDs;          // the hp-type caption IDS
    std::string Name; // the hardpoint name
    int SortKey;      // the caption table row while sorting; 0 in the stored copy
    int Group;        // HasHPTypeGroup's grouping of the hp type (0 / 1 / 2)
    int ClassValue;        // ShipViewHPTypeClass of the hp type (0..9)
};

// The hp class of an equipment archetype for the ship view: 0 when the archetype is unknown,
// 1 for an item without a hp type, 4 (and *outWeapon) for HP_TYPE_GUN, HP_TYPE_TURRET and
// HP_TYPE_TORPEDO, otherwise the hp type itself -- and *outShield when that is one of the
// shield generator hp types on a shield generator archetype.
int ShipViewEquipmentHPClass(unsigned archID, Archetype::CEquipmentArchetype const** outWeapon,
                             Archetype::CEquipmentArchetype const** outShield);
// The same for an EquipDesc's ArchID.
int ShipViewEquipDescHPClass(EquipDesc const* desc, Archetype::CEquipmentArchetype const** outWeapon,
                             Archetype::CEquipmentArchetype const** outShield);
// The hardpoint class shown for an hp type.
int ShipViewHPTypeClass(int hpType);
// The row count of the hp-type caption table (0x3c).
int ShipViewHPTypeTableCount();
// The hp type of caption table row index, 0 outside 0..0x3b.
int ShipViewHPTypeTableType(int index);

// The bits of CShipViewControl::m_ViewFlags.
enum ShipViewFlags
{
    SHIP_VIEW_SHOW_RECT = 0x04,       // ini key show_rect
    SHIP_VIEW_SHOW_WIREFRAME = 0x08,  // ini key show_wireframe; also WIN_PROP_RENDER_FLAGS
    // The flag argument of SelectInstance; nothing in the control reads it.
    SHIP_VIEW_INSTANCE_FLAG = 0x10,
    // The flag argument of SelectHPClass / SelectEquipDesc / SelectGood, which also clear
    // SHIP_VIEW_INSTANCE_FLAG; nothing in the control reads it.
    SHIP_VIEW_HP_CLASS_FLAG = 0x20,
};

class CShipViewControl : public CWinControl  // retail: ShipViewControl
{
public:
    CShipViewControl();
    ~CShipViewControl() override;

    // The argument list of CWinControl::CreateShipViewControl after the name. rectColor /
    // wireColor point at RGBA byte quads.
    void Init(Vector const* newRotSpeed, Vector const* newOffset, Vector const* newYpr,
              Vector const* newViewSize, char const* hardpoint, bool showRect, bool showWire,
              unsigned const* rectColor, unsigned const* wireColor);

    // --- CWin3D / CWinControl overrides ---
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
    // two angles; start records them, otherwise the difference turns m_DragYpr.
    void DragRotate(bool start);
    // m_DragYpr = *ypr.
    void SetDragYpr(Vector const* ypr);
    // Replace the shown equipment (null: none) and the marker meshes.
    void LoadEquipment(EquipDescList const* list);
    // Frame newInstance: bounds, camera distance, camera placement.
    void SetInstance(long newInstance, bool fixedDistance);
    // Place the camera on the framed instance (mode 1 from the side,
    // mode 0 along its own z axis); other modes do nothing.
    void PlaceCamera(int placeMode);
    // Load path into the ship holder, frame it and centre it. materialPath is handed to the
    // holder's LoadFromPath as its material-library path (may be null).
    bool LoadMesh(char const* path, char const* materialPath, bool fixedDistance,
                  bool dpConnect);
    // LoadEquipment(null), then the ship archetype's mesh.
    bool LoadShip(IDString const* shipID, bool fixedDistance, bool dpConnect);
    // Select newSelection (-1: no change); unused is never read.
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
    // The item instance on the hardpoint called name, or -1.
    long GetInstanceOnHardpoint(char const* name) const;
    // FindHardpointForGood(Arch2Good(desc->ArchID)), null for no desc.
    char const* FindHardpointForEquipDesc(EquipDesc const* desc, bool firstMatch) const;
    // A hardpoint of the ship that can take goodID.
    char const* FindHardpointForGood(unsigned goodID, bool firstMatch) const;
    // The screen rect of the view box around position.
    void ComputeScreenRect(float const* position, bool setCamera);
    // Is hpType among m_HPTypes.
    bool HasHPType(int hpType) const;
    // m_HPTypes = the hp types whose legal hardpoints include hpName.
    void CollectHPTypes(char const* hpName);
    // Does any hp type in m_HPTypes fall in group.
    bool HasHPTypeGroup(int group) const;
    // The Init fields one at a time.
    void SetViewSize(float const* newViewSize);
    void SetRotSpeed(Vector const* newRotSpeed);
    void SetObjectYpr(Vector const* newYpr);
    void SetAttachPosition(Vector const* newPosition);
    // SHIP_VIEW_SHOW_RECT / SHIP_VIEW_SHOW_WIREFRAME.
    void SetShowRect(bool show);
    void SetShowWireframe(bool show);
    // RGBA floats 0..1 into the byte colours.
    void SetRectColor(float const* rgba);
    void SetWireColor(float const* rgba);
    // Rebuild m_HPList from the hardpoints of the shown equipment.
    void BuildHardpointList();
    int GetHardpointListCount() const;
    // &m_HPList[index], null out of range.
    ShipViewHPEntry const* GetHardpointListEntry(int index) const;

    long GetInstance() const { return m_Instance; }
    long GetSelInstance() const { return m_SelInstance; }
    // Clears the given m_ViewFlags bits.
    void ClearViewFlags(unsigned char flags) { m_ViewFlags = (unsigned char)(m_ViewFlags & ~flags); }

private:
    IDString m_ShipID;
    CClientMeshHolder m_ShipHolder;
    Matrix m_ObjectOrientation;
    Vector m_ObjectYpr;                        // degrees
    CSpaceCamera m_Camera;
    unsigned char m_Ambient[4];                  // RGBA {0,0,0,0xff}
    CEngineLight* m_Lights[8];                   // three used
    int m_LightCount;
    Vector m_ViewSize;
    Vector m_AttachPos;                        // the hardpoint position
    Vector m_ViewOffset;
    int m_ScreenRect[4];                         // left, top, right, bottom
    float m_Distance;                            // camera distance
    Vector m_Center;                           // bounds centre
    float m_FovY;
    long m_Instance;                             // the framed engine instance (-1)
    unsigned char m_WireColor[4];
    unsigned char m_RectColor[4];
    // The original has four colour bytes here that the constructor sets to
    // {0xc3, 0xb8, 0x20, 0xff}; nothing reads them.
    EquipDescList m_Equipment;
    EquipVisualSet* m_Visuals;
    Vector m_RotAccum;
    Vector m_RotSpeed;
    // The original has an int here that Reset() sets to -1; nothing reads it.
    // The original has an int here that Reset() zeroes; nothing reads it.
    // The original has an int here that Reset() zeroes; nothing reads it.
    int m_SelHPClass;
    Archetype::CEquipmentArchetype const* m_SelWeapon;
    Archetype::CEquipmentArchetype const* m_SelShield;
    long m_SelInstance;
    float m_SelRadius;
    float m_SelExtent;
    // The original has an int here that nothing writes or reads.
    // ShipViewFlags bits.
    unsigned char m_ViewFlags;
    int m_Mode;                                  // SHIP_VIEW_PROP_MODE; ctor 2
    Vector m_DragYpr;
    Vector m_DragLast;                         // the last drag angles
    std::vector<CClientMeshHolder*> m_MountHolders; // a marker per hardpoint
    // The original has an int here that nothing writes or reads.
    std::vector<int> m_HPTypes;                  // the hp types of one hardpoint
    // The original has a byte here that the constructor zeroes; nothing reads it.
    std::vector<ShipViewHPEntry> m_HPList;

private:
    CShipViewControl(CShipViewControl const&) = delete;
    CShipViewControl& operator=(CShipViewControl const&) = delete;
};
