// ShipViewControl: the ship mesh, camera and light rig, mounted equipment and hardpoint
// markers of the rotating ship preview. Declared in ShipViewControl.h.
//
// Retail: freelancer.exe, Client\Interface\ShipViewControl.cpp, class ShipViewControl.

#include "ShipViewControl.h"

#include "Common/Graphics/EngineLight.h"      // CEngineLight, EngineLight*
#include "GameFlow/ObjectShip.h"    // GFShipApplyCollisionDamage
#include "Space/Effects/EquipVisualSet.h"  // EquipVisualSet
#include "Core/FrameTimer.h"        // GetClientFrameTimeCapped
#include "Space/HUD/HUD.h"  // HUDMatrixRotationY / RotateRows12 / RotateRows01
#include "Space/HUD/HUDTarget.h"        // HUDInstanceBounds, HUDInverseTransformPoint
#include "UIPulse.h"       // g_HUDChromeColorRGBA
#include "Common/Graphics/OpenGL.h"
#include "Interface/WinFactory.h"

#include "Common/CliArch.h"
#include "Common/Archetype.h"
#include "Common/Csys.h"       // Acquire3DMathEngine
#include "Common/GoodList.h"
#include "Common/INIReader.h"
#include "DACOM/DACOM.h"
#include "DALib/DALib.h"
#include "EngBase/EngBase.h"
#include "Render/IRenderPipeline.h"
#include "RendComp/RendComp.h"
#include "X86Math/X86Math.h"
#include "Common/EqObjArchetype.h"

#include <math.h>
#include <string.h>

CWinfactory<CShipViewControl> g_ShipViewControlFactory("ShipViewControl");

// Types and helpers local to this file.
namespace
{
    // .rdata 0x005e4cd8.
    char const* const g_ShipViewControlCpp =
        "E:\\FL\\Scratch\\Source\\Client\\Interface\\ShipViewControl.cpp";

    // DAT_005c77f4 -- degrees to radians as a float.
    float const DEG_TO_RAD = 0.01745329238474369f;

    // DAT_0067c500 -- this file's lazily acquired 3DMathEngine.
    CI3DMathEngine* g_ShipViewMath = nullptr;

    CI3DMathEngine* GetShipViewMath()
    {
        if (g_ShipViewMath == nullptr)
            g_ShipViewMath = Acquire3DMathEngine();
        return g_ShipViewMath;
    }

    // DAT_00615240 -- 0x3c rows {HpAttachmentType, caption IDS}; no writer in the exe.
    struct HPTypeCaption
    {
        int HPType;
        int IDs;
    };

    HPTypeCaption const g_ShipViewHPTypeCaptions[0x3c] = {
        {HP_TYPE_GUN_SPECIAL1, 1525}, {HP_TYPE_GUN_SPECIAL2, 1526}, {HP_TYPE_GUN_SPECIAL3, 1527},
        {HP_TYPE_GUN_SPECIAL4, 1528}, {HP_TYPE_GUN_SPECIAL5, 1529}, {HP_TYPE_GUN_SPECIAL6, 1530},
        {HP_TYPE_GUN_SPECIAL7, 1531}, {HP_TYPE_GUN_SPECIAL8, 1532}, {HP_TYPE_GUN_SPECIAL9, 1533},
        {HP_TYPE_GUN_SPECIAL10, 1534}, {HP_TYPE_TURRET, 1524}, {HP_TYPE_TURRET_SPECIAL1, 1731},
        {HP_TYPE_TURRET_SPECIAL2, 1732}, {HP_TYPE_TURRET_SPECIAL3, 1733}, {HP_TYPE_TURRET_SPECIAL4, 1734},
        {HP_TYPE_TURRET_SPECIAL5, 1735}, {HP_TYPE_TURRET_SPECIAL6, 1736}, {HP_TYPE_TURRET_SPECIAL7, 1737},
        {HP_TYPE_TURRET_SPECIAL8, 1738}, {HP_TYPE_TURRET_SPECIAL9, 1739}, {HP_TYPE_TURRET_SPECIAL10, 1740},
        {HP_TYPE_TORPEDO, 1521}, {HP_TYPE_TORPEDO_SPECIAL1, 1741}, {HP_TYPE_TORPEDO_SPECIAL2, 1742},
        {HP_TYPE_MINE_DROPPER, 1522}, {HP_TYPE_COUNTERMEASURE_DROPPER, 1523}, {HP_TYPE_FIGHTER_SHIELD_SPECIAL1, 1700},
        {HP_TYPE_FIGHTER_SHIELD_SPECIAL2, 1701}, {HP_TYPE_FIGHTER_SHIELD_SPECIAL3, 1702}, {HP_TYPE_FIGHTER_SHIELD_SPECIAL4, 1704},
        {HP_TYPE_FIGHTER_SHIELD_SPECIAL5, 1705}, {HP_TYPE_FIGHTER_SHIELD_SPECIAL6, 1706}, {HP_TYPE_FIGHTER_SHIELD_SPECIAL7, 1707},
        {HP_TYPE_FIGHTER_SHIELD_SPECIAL8, 1708}, {HP_TYPE_FIGHTER_SHIELD_SPECIAL9, 1709}, {HP_TYPE_FIGHTER_SHIELD_SPECIAL10, 1710},
        {HP_TYPE_FIGHTER_SHIELD_GENERATOR, 1517}, {HP_TYPE_ELITE_SHIELD_SPECIAL1, 1711}, {HP_TYPE_ELITE_SHIELD_SPECIAL2, 1712},
        {HP_TYPE_ELITE_SHIELD_SPECIAL3, 1713}, {HP_TYPE_ELITE_SHIELD_SPECIAL4, 1714}, {HP_TYPE_ELITE_SHIELD_SPECIAL5, 1715},
        {HP_TYPE_ELITE_SHIELD_SPECIAL6, 1716}, {HP_TYPE_ELITE_SHIELD_SPECIAL7, 1717}, {HP_TYPE_ELITE_SHIELD_SPECIAL8, 1718},
        {HP_TYPE_ELITE_SHIELD_SPECIAL9, 1719}, {HP_TYPE_ELITE_SHIELD_SPECIAL10, 1720}, {HP_TYPE_ELITE_SHIELD_GENERATOR, 1518},
        {HP_TYPE_FREIGHTER_SHIELD_SPECIAL1, 1721}, {HP_TYPE_FREIGHTER_SHIELD_SPECIAL2, 1722}, {HP_TYPE_FREIGHTER_SHIELD_SPECIAL3, 1723},
        {HP_TYPE_FREIGHTER_SHIELD_SPECIAL4, 1724}, {HP_TYPE_FREIGHTER_SHIELD_SPECIAL5, 1725}, {HP_TYPE_FREIGHTER_SHIELD_SPECIAL6, 1726},
        {HP_TYPE_FREIGHTER_SHIELD_SPECIAL7, 1727}, {HP_TYPE_FREIGHTER_SHIELD_SPECIAL8, 1728}, {HP_TYPE_FREIGHTER_SHIELD_SPECIAL9, 1729},
        {HP_TYPE_FREIGHTER_SHIELD_SPECIAL10, 1730}, {HP_TYPE_FREIGHTER_SHIELD_GENERATOR, 1519}, {HP_TYPE_THRUSTER, 1520}};

    // The grouping switch HasHPTypeGroup and BuildHardpointList each inline: 0 for 4, 0xa..0xd
    // and 0xf..0x24; 1 for 5..9 and 0x25..0x42; 2 for 0xe and for anything outside 4..0x42 (the
    // switch default is the 0xe case).
    int HPTypeGroup(int hpType)
    {
        if (hpType < HP_TYPE_GUN || hpType > HP_TYPE_FREIGHTER_SHIELD_SPECIAL10)
            return 2;
        if (hpType == HP_TYPE_CARGO_POD)
            return 2;
        if ((hpType >= HP_TYPE_SHIELD_GENERATOR && hpType <= HP_TYPE_THRUSTER) ||
            hpType >= HP_TYPE_FIGHTER_SHIELD_SPECIAL1)
            return 1;
        return 0;
    }

    IRenderPipeline* ShipViewPipeline()
    {
        return DALib::g_Pipeline;
    }

    void SetIdentity9(Matrix* m)
    {
        MatrixSetIdentity(*m);
    }

    // The orientation every ypr writer builds (Create, and inlined in Init, DragRotate and
    // SetObjectYpr).
    void BuildYprOrientation(Matrix* m, Vector const* ypr)
    {
        HUDMatrixRotationY(m, ypr->x * DEG_TO_RAD);
        HUDMatrixRotateRows12(m, ypr->y * DEG_TO_RAD);
        HUDMatrixRotateRows01(m, ypr->z * DEG_TO_RAD);
    }

    // 255.0 is DAT_005c89c0; truncated.
    unsigned char ColorByte(double value)
    {
        return (unsigned char)(int)(value * 255.0);
    }

    // The mountpoint marker holders are released twice in retail: explicitly when an instance
    // is bound, then by ~CClientMeshHolder, which finds nothing.
    void DeleteMountHolder(CClientMeshHolder* holder)
    {
        if (holder->GetEngineInstance() != -1)
            holder->ReleaseWithAnim();
        delete holder;
    }
} // namespace

int ShipViewEquipmentHPClass(unsigned archID, Archetype::CEquipmentArchetype const** outWeapon,
                             Archetype::CEquipmentArchetype const** outShield)
{
    // FUN_005835f0 (cdecl).
    *outWeapon = nullptr;
    *outShield = nullptr;
    Archetype::CEquipmentArchetype* const equip = Archetype::GetEquipment(archID);
    if (equip == nullptr)
        return 0;
    int const hpType = (int)equip->GetHPType();
    if (hpType == HP_TYPE_NONE)
        return 1;
    if (hpType == HP_TYPE_GUN || hpType == HP_TYPE_TURRET || hpType == HP_TYPE_TORPEDO)
    {
        *outWeapon = equip;
        return 4;
    }
    if (hpType == HP_TYPE_SHIELD_GENERATOR || hpType == HP_TYPE_FIGHTER_SHIELD_GENERATOR ||
        hpType == HP_TYPE_ELITE_SHIELD_GENERATOR || hpType == HP_TYPE_FREIGHTER_SHIELD_GENERATOR)
    {
        if (equip->GetClassType() == Archetype::A_CLASS_SHIELD_GENERATOR)
            *outShield = equip;
    }
    return hpType;
}

int ShipViewEquipDescHPClass(EquipDesc const* desc, Archetype::CEquipmentArchetype const** outWeapon,
                             Archetype::CEquipmentArchetype const** outShield)
{
    // FUN_00583690.
    return ShipViewEquipmentHPClass(desc->ArchID, outWeapon, outShield);
}

int ShipViewHPTypeClass(int hpType)
{
    // FUN_00585b10.
    switch (hpType)
    {
    case HP_TYPE_TORPEDO:
    case HP_TYPE_TORPEDO_SPECIAL1:
        return 1;
    case HP_TYPE_TORPEDO_SPECIAL2:
        return 2;
    case HP_TYPE_MINE_DROPPER:
        return 3;
    case HP_TYPE_TURRET:
    case HP_TYPE_TURRET_SPECIAL1:
    case HP_TYPE_TURRET_SPECIAL2:
    case HP_TYPE_TURRET_SPECIAL3:
    case HP_TYPE_TURRET_SPECIAL4:
    case HP_TYPE_TURRET_SPECIAL5:
    case HP_TYPE_TURRET_SPECIAL6:
    case HP_TYPE_TURRET_SPECIAL7:
    case HP_TYPE_TURRET_SPECIAL8:
    case HP_TYPE_TURRET_SPECIAL9:
    case HP_TYPE_TURRET_SPECIAL10:
        return 4;
    case HP_TYPE_COUNTERMEASURE_DROPPER:
        return 5;
    case HP_TYPE_SHIELD_GENERATOR:
    case HP_TYPE_FIGHTER_SHIELD_GENERATOR:
    case HP_TYPE_FIGHTER_SHIELD_SPECIAL1:
    case HP_TYPE_FIGHTER_SHIELD_SPECIAL2:
    case HP_TYPE_FIGHTER_SHIELD_SPECIAL3:
    case HP_TYPE_FIGHTER_SHIELD_SPECIAL4:
    case HP_TYPE_FIGHTER_SHIELD_SPECIAL5:
    case HP_TYPE_FIGHTER_SHIELD_SPECIAL6:
    case HP_TYPE_FIGHTER_SHIELD_SPECIAL7:
    case HP_TYPE_FIGHTER_SHIELD_SPECIAL8:
    case HP_TYPE_FIGHTER_SHIELD_SPECIAL9:
    case HP_TYPE_FIGHTER_SHIELD_SPECIAL10:
        return 6;
    case HP_TYPE_ELITE_SHIELD_GENERATOR:
    case HP_TYPE_ELITE_SHIELD_SPECIAL1:
    case HP_TYPE_ELITE_SHIELD_SPECIAL2:
    case HP_TYPE_ELITE_SHIELD_SPECIAL3:
    case HP_TYPE_ELITE_SHIELD_SPECIAL4:
    case HP_TYPE_ELITE_SHIELD_SPECIAL5:
    case HP_TYPE_ELITE_SHIELD_SPECIAL6:
    case HP_TYPE_ELITE_SHIELD_SPECIAL7:
    case HP_TYPE_ELITE_SHIELD_SPECIAL8:
    case HP_TYPE_ELITE_SHIELD_SPECIAL9:
    case HP_TYPE_ELITE_SHIELD_SPECIAL10:
        return 7;
    case HP_TYPE_FREIGHTER_SHIELD_GENERATOR:
    case HP_TYPE_FREIGHTER_SHIELD_SPECIAL1:
    case HP_TYPE_FREIGHTER_SHIELD_SPECIAL2:
    case HP_TYPE_FREIGHTER_SHIELD_SPECIAL3:
    case HP_TYPE_FREIGHTER_SHIELD_SPECIAL4:
    case HP_TYPE_FREIGHTER_SHIELD_SPECIAL5:
    case HP_TYPE_FREIGHTER_SHIELD_SPECIAL6:
    case HP_TYPE_FREIGHTER_SHIELD_SPECIAL7:
    case HP_TYPE_FREIGHTER_SHIELD_SPECIAL8:
    case HP_TYPE_FREIGHTER_SHIELD_SPECIAL9:
    case HP_TYPE_FREIGHTER_SHIELD_SPECIAL10:
        return 8;
    case HP_TYPE_THRUSTER:
        return 9;
    default:
        return 0;
    }
}

int ShipViewHPTypeTableCount()
{
    // FUN_00584710.
    return 0x3c;
}

int ShipViewHPTypeTableType(int index)
{
    // FUN_00584720.
    if (index < 0 || index >= 0x3c)
        return 0;
    return g_ShipViewHPTypeCaptions[index].HPType;
}

CShipViewControl::CShipViewControl()
{
    // FUN_005836a0, in store order. m_ObjectYpr (+0x37c), m_ScreenRect (+0x494), m_SelRadius /
    // m_SelExtent (+0x50c / +0x510), Lights[3..7], m_Field514 and m_Field548 are not written, as in
    // retail.
    m_ShipID.Clear();
    m_ShipHolder.Construct();
    m_Camera.Construct();
    m_Ambient[3] = 0;
    m_Ambient[2] = 0;
    m_Ambient[1] = 0;
    m_Ambient[0] = 0;
    m_WireColor[3] = 0;
    m_WireColor[2] = 0;
    m_WireColor[1] = 0;
    m_WireColor[0] = 0;
    m_RectColor[3] = 0;
    m_RectColor[2] = 0;
    m_RectColor[1] = 0;
    m_RectColor[0] = 0;
    m_Color4c4[3] = 0;
    m_Color4c4[2] = 0;
    m_Color4c4[1] = 0;
    m_Color4c4[0] = 0;
    m_Visuals = nullptr;
    m_Distance = 0.0f;
    m_Mode = 2;
    Reset();

    m_ViewOffset = {0.0f, 0.0f, 0.0f};
    m_ViewSize = {0.0f, 0.0f, 0.0f};
    m_AttachPos = {0.0f, 0.0f, 0.0f};
    SetIdentity9(&m_ObjectOrientation);

    memcpy(m_WireColor, g_HUDChromeColorRGBA, sizeof(m_WireColor));
    memcpy(m_RectColor, g_HUDChromeColorRGBA, sizeof(m_RectColor));
    m_Color4c4[0] = 0xc3;
    m_Color4c4[1] = 0xb8;
    m_Color4c4[2] = 0x20;
    m_Color4c4[3] = 0xff;
    m_RotSpeed = {0.0f, 0.0f, 0.0f};
    m_RotAccum.x = 0.0f;
    m_RotAccum.y = 0.0f;
    m_Ambient[0] = 0;
    m_Ambient[1] = 0;
    m_Ambient[2] = 0;
    m_Ambient[3] = 0xff;
    m_FovY = 25.0f;
    m_RotAccum.z = 0.0f;

    // Three directional lights.
    float const directions[3][3] = {
        {1.0f, 1.0f, -1.0f}, {-0.965f, 0.259f, 0.965f}, {-1.0f, -1.0f, 1.0f}};
    unsigned char const colors[3][4] = {
        {0xff, 0xff, 0xff, 0xff}, {0x32, 0x46, 0x64, 0xff}, {0x32, 0x46, 0x64, 0xff}};
    m_LightCount = 3;
    for (int index = 0; index < m_LightCount; ++index)
    {
        // operator new(0xc8).
        CEngineLight* const light = static_cast<CEngineLight*>(operator new(sizeof(CEngineLight)));
        EngineLightInit(light, LIGHT_NONE);
        m_Lights[index] = light;
        light->SetType(LIGHT_DIRECTIONAL, false);

        // The direction negated and normalised; the squares sum y, z, x, as retail.
        float const x = directions[index][0];
        float const y = directions[index][1];
        float const z = directions[index][2];
        float const inverse = 1.0f / sqrtf(y * y + z * z + x * x);
        Vector direction;
        direction.x = -(x * inverse);
        direction.y = -(y * inverse);
        direction.z = -(z * inverse);
        light->SetDirection(&direction);
        light->SetColorBytes(colors[index]);
        light->Enable();
    }
    m_Byte55c = 0;
}

CShipViewControl::~CShipViewControl()
{
    // FUN_00583c30.
    for (size_t index = 0; index < m_MountHolders.size(); ++index)
        DeleteMountHolder(m_MountHolders[index]);
    m_MountHolders.clear();

    for (int index = 0; index < m_LightCount; ++index)
    {
        if (m_Lights[index] != nullptr)
            EngineLightDelete(m_Lights[index]);
    }

    if (m_Visuals != nullptr)
    {
        delete m_Visuals;
        m_Visuals = nullptr;
    }
    m_ShipHolder.ReleaseWithAnim();
}

void CShipViewControl::Reset()
{
    // FUN_00583b90.
    m_SelHPClass = 0;
    m_SelWeapon = nullptr;
    m_SelShield = nullptr;
    m_Field4f4 = 0;
    m_Field4f8 = 0;
    m_ViewFlags = 0;
    m_Instance = -1;
    m_SelInstance = -1;
    m_Field4f0 = -1;
    m_DragLast = {0.0f, 0.0f, 0.0f};
    m_DragYpr = {0.0f, 0.0f, 0.0f};
}

bool CShipViewControl::Create(CWin3D* newParent, void* data)
{
    // FUN_00583e30 (RET 8): Win3D's Create inlined (reparent, register, flags), then the INI
    // keys. Always returns 1.
    CWin3D::Create(newParent, nullptr);
    INIReader* const ini = static_cast<INIReader*>(data);
    if (ini == nullptr || !ini->ReadValue())
        return true;

    do
    {
        // Every key is tested in turn; only "viewSize" skips the "hardpoint" test.
        if (ini->IsValue("rot_speed"))
        {
            float const y = ini->GetValueFloat(1);
            float const x = ini->GetValueFloat(0);
            float const z = ini->GetValueFloat(2);
            m_RotSpeed = {x, y, z};
        }
        if (ini->IsValue("offset"))
        {
            float const y = ini->GetValueFloat(1);
            float const x = ini->GetValueFloat(0);
            float const z = ini->GetValueFloat(2);
            m_ViewOffset = {x, y, z};
        }
        if (ini->IsValue("object_ypr"))
        {
            float const y = ini->GetValueFloat(1);
            float const x = ini->GetValueFloat(0);
            float const z = ini->GetValueFloat(2);
            m_ObjectYpr = {x, y, z};
            BuildYprOrientation(&m_ObjectOrientation, &m_ObjectYpr);
        }
        if (ini->IsValue("viewSize"))
        {
            float const y = ini->GetValueFloat(1);
            float const x = ini->GetValueFloat(0);
            float const z = ini->GetValueFloat(2);
            m_ViewSize = {x, y, z};
        }
        else if (ini->IsValue("hardpoint"))
        {
            // The NEW parent's hardpoint, then copied into m_AttachPos.
            SetIdentity9(&m_AttachXform.rotation);
            m_AttachXform.translation.z = 0.0f;
            m_AttachXform.translation.y = 0.0f;
            m_AttachXform.translation.x = 0.0f;
            if (newParent != nullptr)
            {
                CWinControl* const parentControl = newParent->AsWinControl();
                if (parentControl != nullptr)
                {
                    parentControl->GetHardpointTransform(ini->GetValueString(),
                                                         &m_AttachXform);
                    m_AttachPos = m_AttachXform.translation;
                }
            }
        }
        if (ini->IsValue("show_rect"))
        {
            unsigned char const bit = (ini->GetValueFloat(0) != 0.0f) ? SHIP_VIEW_SHOW_RECT : 0;
            m_ViewFlags = (unsigned char)((m_ViewFlags & ~SHIP_VIEW_SHOW_RECT) | bit);
        }
        if (ini->IsValue("show_wireframe"))
        {
            unsigned char const bit = (ini->GetValueFloat(0) != 0.0f) ? SHIP_VIEW_SHOW_WIREFRAME : 0;
            m_ViewFlags = (unsigned char)((m_ViewFlags & ~SHIP_VIEW_SHOW_WIREFRAME) | bit);
        }
        if (ini->IsValue("rect_color"))
        {
            // Components 2, 1, 0, 3 read in that order.
            double const v2 = ini->GetValueFloat(2);
            double const v1 = ini->GetValueFloat(1);
            double const v0 = ini->GetValueFloat(0);
            unsigned char const b3 = ColorByte(ini->GetValueFloat(3));
            m_RectColor[0] = ColorByte(v0);
            m_RectColor[1] = ColorByte(v1);
            m_RectColor[2] = ColorByte(v2);
            m_RectColor[3] = b3;
        }
        if (!ini->IsValue("wire_color"))
            continue;

        double const v2 = ini->GetValueFloat(2);
        double const v1 = ini->GetValueFloat(1);
        double const v0 = ini->GetValueFloat(0);
        unsigned char const b3 = ColorByte(ini->GetValueFloat(3));
        m_WireColor[0] = ColorByte(v0);
        m_WireColor[1] = ColorByte(v1);
        m_WireColor[2] = ColorByte(v2);
        m_WireColor[3] = b3;
    } while (ini->ReadValue());
    return true;
}

void CShipViewControl::Init(Vector const* newRotSpeed, Vector const* newOffset, Vector const* newYpr,
                           Vector const* newViewSize, char const* hardpoint, bool showRect,
                           bool showWire, unsigned const* newRectColor,
                           unsigned const* newWireColor)
{
    // FUN_005842a0 (RET 0x24).
    m_RotSpeed = *newRotSpeed;
    m_ViewOffset = *newOffset;
    m_ObjectYpr = *newYpr;
    BuildYprOrientation(&m_ObjectOrientation, &m_ObjectYpr);
    m_ViewSize = *newViewSize;
    if (hardpoint != nullptr)
    {
        SetIdentity9(&m_AttachXform.rotation);
        m_AttachXform.translation.z = 0.0f;
        m_AttachXform.translation.y = 0.0f;
        m_AttachXform.translation.x = 0.0f;
        if (m_Parent != nullptr)
        {
            CWinControl* const parentControl = m_Parent->AsWinControl();
            if (parentControl != nullptr)
            {
                parentControl->GetHardpointTransform(hardpoint, &m_AttachXform);
                m_AttachPos = m_AttachXform.translation;
            }
        }
    }
    unsigned char bits = (unsigned char)((m_ViewFlags & ~SHIP_VIEW_SHOW_RECT) | (showRect ? SHIP_VIEW_SHOW_RECT : 0));
    bits = (unsigned char)((bits & ~SHIP_VIEW_SHOW_WIREFRAME) | (showWire ? SHIP_VIEW_SHOW_WIREFRAME : 0));
    m_ViewFlags = bits;
    memcpy(m_RectColor, newRectColor, sizeof(m_RectColor));
    memcpy(m_WireColor, newWireColor, sizeof(m_WireColor));
}

void CShipViewControl::Draw()
{
    // LAB_00584470.
    CWin3D::Draw(); // the children; no WinControl mesh
    if (m_Instance == -1)
        return;
    if ((m_ScreenRect[3] | m_ScreenRect[2] | m_ScreenRect[1] | m_ScreenRect[0]) == 0)
        return;

    // This control's light rig and ambient.
    CEngineLight::ClearRegisteredList();
    unsigned char ambientRGB[3];
    ambientRGB[0] = m_Ambient[0];
    ambientRGB[1] = m_Ambient[1];
    ambientRGB[2] = m_Ambient[2];
    EngineLightSetAmbientRGBBytes(ambientRGB);
    EngineLightApplyList(m_Lights, (unsigned)m_LightCount, AsCamera(&m_Camera), nullptr);

    // The camera into the screen rect, the old viewport kept.
    m_Camera.SetFovY(m_FovY);
    m_Camera.SetViewportEx(m_ScreenRect, 1);
    int savedViewport[4];
    Win3DGetViewport(0xba2, savedViewport);
    ICamera* const viewCamera = AsCamera(&m_Camera);
    Win3DSetViewport(viewCamera, g_ShipViewControlCpp, 0x1d8);

    // Clear the depth buffer over the camera's viewport.
    IRenderPipeline* const pipe = ShipViewPipeline();
    int const* const view = viewCamera->GetViewport();
    int clearRect[4];
    clearRect[0] = 0;
    clearRect[1] = 0;
    clearRect[2] = view[2] - view[0] - 1;
    clearRect[3] = view[3] - view[1] - 1;
    pipe->ClearBuffers(2, clearRect);
    Win3DApplyCameraPerspective(viewCamera);

    // z on, draw the framed instance, then back.
    pipe->SetRenderState(D3DRS_ZENABLE, 1);
    pipe->SetRenderState(D3DRS_ZFUNC, D3DCMP_LESSEQUAL);
    pipe->SetRenderState(D3DRS_ZWRITEENABLE, 1);
    // 0x300 is the flag word (rendcomp LAB_06c32a80).
    DALib::g_Renderer->RenderInstance(viewCamera, m_Instance, 1.0f, 0x300, nullptr, nullptr);
    Win3DDisable(0xb71);
    pipe->SetRenderState(D3DRS_ZENABLE, 0);
    pipe->SetRenderState(D3DRS_ZFUNC, D3DCMP_ALWAYS);
    pipe->SetRenderState(D3DRS_ZWRITEENABLE, 0);
    Win3DDisable(0xb71);

    // The Win3D camera and the saved viewport back, white ambient.
    Win3DApplyCamera(AsCamera(Win3DGetCamera()));
    Win3DSetViewportRect(savedViewport[0], savedViewport[1], savedViewport[2],
                         savedViewport[3], g_ShipViewControlCpp, 0x1fc);
    unsigned char const white[3] = {0xff, 0xff, 0xff};
    CEngineLight::ClearRegisteredList();
    EngineLightSetAmbientRGBBytes(white);
}

void CShipViewControl::SetPosition(Vector const* newPosition)
{
    // LAB_004b5020: Win3D's, not WinControl's.
    CWin3D::SetPosition(newPosition);
}

bool CShipViewControl::IsPositionInViewport(unsigned a)
{
    // LAB_005846b0 (RET 4): A is a position; true when its view box lies strictly inside the
    // Win3D camera's viewport (DAT_0067dca4..DAT_0067dcb0).
    ComputeScreenRect(reinterpret_cast<float const*>((uintptr_t)a), false);
    CSpaceCamera const* const winCamera = Win3DGetCamera();
    int const width = winCamera->GetStoredViewport()[2] - winCamera->GetStoredViewport()[0] + 1;
    int const height = winCamera->GetStoredViewport()[3] - winCamera->GetStoredViewport()[1] + 1;
    return m_ScreenRect[0] > 0 && m_ScreenRect[2] < width && m_ScreenRect[1] > 0 &&
           m_ScreenRect[3] < height;
}

void CShipViewControl::Update()
{
    // LAB_00584740 -- no base Update call.
    if (m_ShipHolder.HasInstance())
    {
        // Rotate while any rot_speed component squared is non-zero; NaN rotates.
        double const square0 = (double)m_RotSpeed.x * m_RotSpeed.x;
        double const square1 = (double)m_RotSpeed.y * m_RotSpeed.y;
        double const square2 = (double)m_RotSpeed.z * m_RotSpeed.z;
        if (square0 != 0.0 || square1 != 0.0 || square2 != 0.0)
        {
            double const dt = GetClientFrameTimeCapped();
            float const step0 = (float)(dt * m_RotSpeed.x);
            float const step1 = (float)(dt * m_RotSpeed.y);
            float const step2 = (float)(dt * m_RotSpeed.z);
            m_RotAccum.x = step0 + m_RotAccum.x;
            m_RotAccum.y = step1 + m_RotAccum.y;
            m_RotAccum.z = step2 + m_RotAccum.z;

            Transform turned;
            Matrix* const m = &turned.rotation;
            HUDMatrixRotationY(m, (m_ObjectYpr.x + m_RotAccum.x) * DEG_TO_RAD);
            HUDMatrixRotateRows12(m, (m_RotAccum.y + m_ObjectYpr.y) * DEG_TO_RAD);
            HUDMatrixRotateRows01(m, (m_RotAccum.z + m_ObjectYpr.z) * DEG_TO_RAD);
            DALib::g_Engine->SetInstanceOrientation(m_ShipHolder.GetEngineInstance(), m);
            m_ShipHolder.Update();

            // With no equipment shown, re-centre the hull on its longest axis.
            Vector axis;
            axis = {0.0f, 0.0f, 0.0f};
            if (m_ShipHolder.GetEngineInstance() == -1 || m_Visuals != nullptr)
            {
                ComputeScreenRect(&m_Placement.translation.x, true);
                return;
            }
            const ArchetypeIndex arch = DALib::g_Engine->GetInstanceArchetype(m_ShipHolder.GetEngineInstance());
            if (arch == -1)
            {
                ComputeScreenRect(&m_Placement.translation.x, true);
                return;
            }
            float box[6];
            box[0] = 0.0f;
            box[1] = 0.0f;
            box[2] = 0.0f;
            box[3] = 0.0f;
            box[4] = 0.0f;
            box[5] = 0.0f;
            DALib::g_Renderer->GetBounds(arch, 1.0f, box);
            DALib::g_Engine->ReleaseHandle(arch);

            // The axis whose extent dominates, when the other two together are less than half
            // of the total. The sums are grouped as retail's.
            float const dx = box[0] - box[1];
            float const dy = box[2] - box[3];
            float const dz = box[4] - box[5];
            if (dx > dy && dx > dz && (dz + dy) / (dx + (dz + dy)) < 0.5f)
            {
                axis.x = 1.0f;
            }
            else if (dy > dx && dy > dz && (dz + dx) / ((dz + dy) + dx) < 0.5f)
            {
                axis.y = 1.0f;
            }
            else if (dz > dx && dz > dy && (dy + dx) / ((dz + dy) + dx) < 0.5f)
            {
                axis.z = 1.0f;
            }
            else
            {
                ComputeScreenRect(&m_Placement.translation.x, true);
                return;
            }

            // The framed instance's sphere; the point Radius along the axis through
            // {turned, centre}; the ship moved by half its offset from the centre.
            float radius;
            Vector centre;
            DALib::g_Engine->GetInstanceExtent(m_Instance, 0, &radius, &centre);
            turned.translation = centre;
            Vector along;
            along.x = radius * axis.x;
            along.y = axis.y * radius;
            along.z = axis.z * radius;
            Vector tip;
            GetShipViewMath()->TransformXform(tip, turned, along);
            Transform moved;
            moved.rotation = turned.rotation;
            moved.translation.x = (tip.x - centre.x) * 0.5f;
            moved.translation.y = (tip.y - centre.y) * 0.5f;
            moved.translation.z = (tip.z - centre.z) * 0.5f;
            DALib::g_Engine->SetInstanceMatrix(m_ShipHolder.GetEngineInstance(), &moved);
            DALib::g_Engine->UpdateInstance(m_ShipHolder.GetEngineInstance(), 0, nullptr);
        }
        else
        {
            DALib::g_Engine->SetInstanceOrientation(m_ShipHolder.GetEngineInstance(), &m_ObjectOrientation);
            m_ShipHolder.Update();
        }
    }
    ComputeScreenRect(&m_Placement.translation.x, true);
}

bool CShipViewControl::HitTest(Vector const* ray)
{
    // LAB_00584bd0 (RET 4): the ray's point at 1000 projected by the Win3D camera, strictly
    // inside the screen rect.
    Vector world;
    world.x = ray->x * 1000.0f; // DAT_005e4d14
    world.y = ray->y * 1000.0f;
    world.z = ray->z * 1000.0f;
    float x;
    float y;
    float z;
    AsCamera(Win3DGetCamera())->Project(&x, &y, &z, &world);
    return (double)m_ScreenRect[0] < x && (double)m_ScreenRect[2] > x &&
           (double)m_ScreenRect[1] < y && (double)m_ScreenRect[3] > y;
}

void CShipViewControl::DragRotate(bool start)
{
    // FUN_00584c80 (RET 4).
    Vector ray;
    Win3DGetMouseRay(&ray);
    Vector world;
    world.x = ray.x * 1000.0f;
    world.y = ray.y * 1000.0f;
    world.z = ray.z * 1000.0f;
    float x;
    float y;
    float z;
    AsCamera(Win3DGetCamera())->Project(&x, &y, &z, &world);

    // Strictly inside the rect; left / top are rounded to float first.
    float const left = (float)m_ScreenRect[0];
    if (!(x > left))
        return;
    if (!((double)m_ScreenRect[2] > x))
        return;
    float const top = (float)m_ScreenRect[1];
    if (!(y > top))
        return;
    if (!((double)m_ScreenRect[3] > y))
        return;

    float const halfWidth = (float)(m_ScreenRect[2] - m_ScreenRect[0]) * 0.5f;
    float const halfHeight = (float)(m_ScreenRect[3] - m_ScreenRect[1]) * 0.5f;
    Vector angles;
    angles.x = 180.0f - (left + halfWidth - x) / fabsf(halfWidth) * 90.0f;
    angles.y = -90.0f - (top + halfHeight - y) / fabsf(halfHeight) * 90.0f;
    angles.z = 0.0f;
    if (start)
    {
        m_DragLast = angles;
        return;
    }

    // Yaw is mirrored while the pitch is past +-180.
    float delta0 = angles.x - m_DragLast.x;
    float const delta1 = angles.y - m_DragLast.y;
    float const delta2 = -m_DragLast.z;
    if (m_DragYpr.y > 180.0f || m_DragYpr.y < -180.0f)
        delta0 = -delta0;
    m_DragYpr.x = delta0 + m_DragYpr.x;
    m_DragYpr.y = delta1 + m_DragYpr.y;
    m_DragYpr.z = delta2 + m_DragYpr.z;
    m_DragLast = angles;

    // Yaw and pitch wrapped into [-360, 360] (DAT_005e4d20 / DAT_005e4d18 doubles, DAT_005ca23c
    // step).
    if (m_DragYpr.x < -360.0)
    {
        float value = m_DragYpr.x;
        do
            value += 360.0f;
        while (value < -360.0);
        m_DragYpr.x = value;
    }
    if (m_DragYpr.y < -360.0)
    {
        float value = m_DragYpr.y;
        do
            value += 360.0f;
        while (value < -360.0);
        m_DragYpr.y = value;
    }
    if (m_DragYpr.x > 360.0)
    {
        float value = m_DragYpr.x;
        do
            value -= 360.0f;
        while (value > 360.0);
        m_DragYpr.x = value;
    }
    if (m_DragYpr.y > 360.0)
    {
        float value = m_DragYpr.y;
        do
            value -= 360.0f;
        while (value > 360.0);
        m_DragYpr.y = value;
    }

    m_ObjectYpr = m_DragYpr;
    BuildYprOrientation(&m_ObjectOrientation, &m_ObjectYpr);
}

void CShipViewControl::SetDragYpr(Vector const* ypr)
{
    // FUN_00585070 (RET 4).
    m_DragYpr = *ypr;
}

void CShipViewControl::LoadEquipment(EquipDescList const* list)
{
    // FUN_005850f0 (RET 4).
    if (m_Visuals != nullptr)
    {
        m_Visuals->Clear();
        delete m_Visuals;
        m_Visuals = nullptr;
    }
    if (list == nullptr)
        return;

    m_Equipment.Clear();
    m_Equipment = *list;

    // operator new(0x2c).
    m_Visuals = new EquipVisualSet();
    m_Visuals->Populate(m_Instance);

    // Drop internal items and items on a hardpoint the summary lacks.
    CHardpointSummary* const summary = m_Visuals->GetSummary();
    std::list<EquipDesc>::iterator it = m_Equipment.begin();
    while (it != m_Equipment.end())
    {
        EquipDesc const& desc = *it;
        if (desc.IsInternal() || summary->FindName(desc.Hardpoint) == -1)
        {
            it = m_Equipment.Erase(it);
            continue;
        }
        ++it;
    }
    m_Visuals->AttachAll(&m_Equipment);

    // One mountpoint marker per hardpoint.
    for (size_t holderIndex = 0; holderIndex < m_MountHolders.size(); ++holderIndex)
        DeleteMountHolder(m_MountHolders[holderIndex]);
    m_MountHolders.clear();
    int const count = m_Visuals->GetCount();
    if (m_MountHolders.capacity() < (size_t)(count < 0 ? 0 : count))
        m_MountHolders.reserve((size_t)(count < 0 ? 0 : count));
    for (int remaining = count; remaining > 0; --remaining)
    {
        // operator new(0x28).
        CClientMeshHolder* const holder = new CClientMeshHolder();
        holder->Construct();
        holder->LoadFromPath("Interface\\NeuroNet\\Inventory\\mountpoint.3db", 0,
                             true);
        m_MountHolders.push_back(holder);
    }
}

void CShipViewControl::SetInstance(long newInstance, bool fixedDistance)
{
    // FUN_00585380 (RET 8).
    if (newInstance == -1)
    {
        m_Instance = -1;
        if (m_ShipHolder.HasInstance())
            m_ShipHolder.ReleaseWithAnim();
        return;
    }
    m_Instance = newInstance;
    const InstanceIndex handle = newInstance;

    // The instance's sphere centre into world space and back into its own transform's frame.
    Transform xform;
    xform = *DALib::g_Engine->GetInstanceTransform(handle);
    float radius = 0.0f;
    Vector centre;
    DALib::g_Engine->GetInstanceExtent(handle, 0, &radius, &centre);
    // The transform is fetched again, and the point goes through HUD_Target_Base's math engine
    // (DAT_00674b1c), not this file's.
    Vector world;
    HUDTransformPoint(
        DALib::g_Engine->GetInstanceTransform(handle), &world,
        &centre);
    Vector local;
    HUDInverseTransformPoint(&xform, &local, &world);

    // The root sphere as a box (retail recomputes Local between the two halves), then every
    // child folded in.
    HUDInstanceBounds bounds;
    bounds.Min.x = local.x - radius;
    bounds.Min.y = local.y - radius;
    bounds.Min.z = local.z - radius;
    HUDInverseTransformPoint(&xform, &local, &world);
    bounds.Max.x = local.x + radius;
    bounds.Max.y = local.y + radius;
    bounds.Max.z = local.z + radius;
    bounds.ExpandChildren(handle, &xform, true);

    // The centre, then half the wider of x and z (the half-diagonal is computed and discarded,
    // as retail).
    m_Center.x = (bounds.Max.x + bounds.Min.x) * 0.5f;
    m_Center.y = (bounds.Max.y + bounds.Min.y) * 0.5f;
    m_Center.z = (bounds.Max.z + bounds.Min.z) * 0.5f;
    float const halfX = bounds.Max.x - m_Center.x;
    float const halfY = bounds.Max.y - m_Center.y;
    float const halfZ = bounds.Max.z - m_Center.z;
    m_Distance = sqrtf(halfX * halfX + halfY * halfY + halfZ * halfZ);
    float const spanX = bounds.Max.x - bounds.Min.x;
    float const spanZ = bounds.Max.z - bounds.Min.z;
    m_Distance = (float)((double)(spanX > spanZ ? spanX : spanZ) * 0.5);

    // Plus the length of the extent centre; 14 when fixed.
    float extentRadius = m_Distance;
    Vector extentCentre;
    DALib::g_Engine->GetInstanceExtent(m_Instance, 0, &extentRadius, &extentCentre);
    m_Distance = sqrtf(extentCentre.y * extentCentre.y + extentCentre.z * extentCentre.z +
                     extentCentre.x * extentCentre.x) +
               m_Distance;
    if (fixedDistance)
        m_Distance = 14.0f;

    PlaceCamera(1);
    m_ScreenRect[3] = 0;
    m_ScreenRect[2] = 0;
    m_ScreenRect[1] = 0;
    m_ScreenRect[0] = 0;
}

void CShipViewControl::PlaceCamera(int placeMode)
{
    // FUN_00585630 (RET 4).
    if (m_Instance == -1)
        return;

    // The distance that fits the framed radius into the FOV: cot(fov * pi / 180) * radius, at
    // least 2; twice the radius below 1.
    double const cot = 1.0 / tan((double)m_FovY * (double)3.14159265f *
                                 (1.0 / 180.0));
    float reach;
    if (m_Distance < 1.0f)
    {
        reach = m_Distance + m_Distance;
    }
    else
    {
        double const scaled = cot * m_Distance;
        reach = (scaled < 2.0) ? 2.0f : (float)scaled;
    }

    Transform eye;
    Vector focus;
    if (placeMode == 1)
    {
        // The instance transform turned -pi/2 about its x axis, the focus through the untouched
        // engine transform.
        eye = *DALib::g_Engine->GetInstanceTransform(m_Instance);
        double const cosValue = cos(-1.5707963705062866); // DAT_005d8ec0, a float's pi/2 as double
        double const sinValue = sin(-1.5707963705062866);
        for (int row = 0; row < 3; ++row)
        {
            double const m1 = eye.rotation.e[row][1];
            double const m2 = eye.rotation.e[row][2];
            eye.rotation.e[row][1] = (float)(sinValue * m2 + m1 * cosValue);
            eye.rotation.e[row][2] = (float)(cosValue * m2 - m1 * sinValue);
        }
        Vector centerVec;
        centerVec = m_Center;
        GetShipViewMath()->TransformXform(
            focus,
            *DALib::g_Engine->GetInstanceTransform(m_Instance),
            centerVec);
    }
    else if (placeMode == 0)
    {
        eye = *DALib::g_Engine->GetInstanceTransform(m_Instance);
        Vector centerVec;
        centerVec = m_Center;
        GetShipViewMath()->TransformXform(focus, eye, centerVec);
    }
    else
    {
        return;
    }

    // Eye = focus + Reach * column 2.
    float const backX = eye.rotation.e[0][2] * reach;
    float const backY = eye.rotation.e[1][2] * reach;
    float const backZ = eye.rotation.e[2][2] * reach;
    eye.translation.x = focus.x + backX;
    eye.translation.y = focus.y + backY;
    eye.translation.z = focus.z + backZ;
    m_Camera.MarkViewDirty();                         // +0x3bc
    m_Camera.SetWorld(eye.rotation);                    // +0x38c
    m_Camera.SetWorldPos(eye.translation);              // +0x3b0
}

bool CShipViewControl::LoadMesh(char const* path, char const* materialPath, bool fixedDistance,
                               bool dpConnect)
{
    // FUN_00585890 (RET 0x10).
    if (path == nullptr || path[0] == '\0')
        return m_Instance != -1;

    m_ShipHolder.ReleaseWithAnim();
    m_ShipHolder.LoadFromPath(path, materialPath, false);
    // The player ship's damaged parts.
    if (dpConnect)
        GFShipApplyCollisionDamage(m_ShipHolder.GetEngineInstance());
    SetInstance(m_ShipHolder.GetEngineInstance(), fixedDistance);

    // Move the ship so that its sphere centre sits at the origin of the framed transform.
    float radius;
    Vector extentCentre;
    DALib::g_Engine->GetInstanceExtent(m_Instance, 0, &radius, &extentCentre);
    Transform framed;
    framed = *DALib::g_Engine->GetInstanceTransform(m_Instance);
    Vector delta;
    delta.x = extentCentre.x - framed.translation.x;
    delta.y = extentCentre.y - framed.translation.y;
    delta.z = extentCentre.z - framed.translation.z;
    Vector local;
    GetShipViewMath()->TransposeTransform(local, framed.rotation, delta);
    Transform placed;
    SetIdentity9(&placed.rotation);
    placed.translation = local;
    DALib::g_Engine->SetInstanceMatrix(m_ShipHolder.GetEngineInstance(), &placed);
    DALib::g_Engine->UpdateInstance(m_ShipHolder.GetEngineInstance(), 0, nullptr);
    return m_Instance != -1;
}

bool CShipViewControl::LoadShip(IDString const* newShipID, bool fixedDistance, bool dpConnect)
{
    // FUN_00585a90 (RET 0xc).
    LoadEquipment(nullptr);
    m_ShipID.ID = newShipID->ID;
    Archetype::CShipArchetype* const ship = Archetype::GetShip(m_ShipID.ID);

    // The ship's material libraries stay referenced while the mesh loads.
    Archetype::CliMaterialEntry* entries[4];
    int const entryCount = Archetype::ResolveMaterialEntryList(
        Archetype::CliObjMaterialPaths(ship->Companion), entries, 4);
    LoadMesh(ship->DAArchetype.Value, 0, fixedDistance, dpConnect);
    for (int index = 0; index < entryCount; ++index)
        Archetype::ReleaseMaterialEntrySlot(&entries[index]);
    return true;
}

void CShipViewControl::SelectInstance(long newSelection, bool flag, int unused)
{
    // FUN_00585bd0 (RET 0xc); the third argument's slot only serves as scratch.
    (void)unused;
    if (newSelection == -1)
        return;
    m_ViewFlags = (unsigned char)((m_ViewFlags & ~0x10) | (flag ? 0x10 : 0));
    m_SelInstance = newSelection;
    float radius;
    Vector centre;
    DALib::g_Engine->GetInstanceExtent(newSelection, 0, &radius, &centre);
    m_SelRadius = radius;
    m_SelExtent = radius;
    const ArchetypeIndex arch = DALib::g_Engine->GetInstanceArchetype(newSelection);
    if (arch == -1)
        return;
    float box[6];
    box[0] = 0.0f;
    box[1] = 0.0f;
    box[2] = 0.0f;
    box[3] = 0.0f;
    box[4] = 0.0f;
    box[5] = 0.0f;
    DALib::g_Renderer->GetBounds(arch, 1.0f, box);
    // Unordered gives the x span.
    float const spanX = box[0] - box[1];
    m_SelRadius = (radius < spanX) ? radius : spanX;
    DALib::g_Engine->ReleaseHandle(arch);
}

void CShipViewControl::SelectHPClass(int hpClass, Archetype::CEquipmentArchetype const* weapon,
                                    Archetype::CEquipmentArchetype const* shield, bool flag)
{
    // FUN_00585cd0 (RET 0x10).
    m_SelHPClass = hpClass;
    m_SelWeapon = weapon;
    m_SelShield = shield;
    m_ViewFlags = (unsigned char)((m_ViewFlags & 0xcf) | (flag ? 0x20 : 0));
    m_SelInstance = -1;
}

void CShipViewControl::SelectEquipDesc(EquipDesc const* desc, bool flag)
{
    // FUN_00585d20 (RET 8).
    Archetype::CEquipmentArchetype const* weapon = nullptr;
    Archetype::CEquipmentArchetype const* shield = nullptr;
    int const hpClass = ShipViewEquipmentHPClass(desc->ArchID, &weapon, &shield);
    m_SelHPClass = hpClass;
    m_SelWeapon = weapon;
    m_SelShield = shield;
    m_ViewFlags = (unsigned char)((m_ViewFlags & 0xcf) | (flag ? 0x20 : 0));
    m_SelInstance = -1;
}

void CShipViewControl::SelectGood(unsigned goodID, bool flag)
{
    // FUN_00585d90 (RET 8).
    Archetype::CEquipmentArchetype const* weapon = nullptr;
    Archetype::CEquipmentArchetype const* shield = nullptr;
    int hpClass = 0;
    if (goodID != 0)
    {
        CGoodInfo const* const good = GoodList::FindByID(goodID);
        if (good != nullptr)
            hpClass = ShipViewEquipmentHPClass(good->ArchID, &weapon, &shield);
    }
    m_SelShield = shield;
    m_SelHPClass = hpClass;
    m_SelWeapon = weapon;
    m_ViewFlags = (unsigned char)((m_ViewFlags & 0xcf) | (flag ? 0x20 : 0));
    m_SelInstance = -1;
}

char const* CShipViewControl::GetHardpointOfInstance(long itemInstance) const
{
    // FUN_00585e20 (RET 4).
    if (itemInstance == -1 || m_Visuals == nullptr)
        return nullptr;
    for (int index = 0; index < m_Visuals->GetCount(); ++index)
    {
        if (m_Visuals->GetInstance(index) == itemInstance && m_Visuals->GetSummary() != nullptr)
            return m_Visuals->GetSummary()->GetName(index);
    }
    return nullptr;
}

long CShipViewControl::GetInstanceOnHardpoint(char const* name) const
{
    // FUN_00585e80 (RET 4).
    if (m_Visuals == nullptr)
        return -1;
    CHardpointSummary const* const summary = m_Visuals->GetSummary();
    if (summary == nullptr)
        return -1;
    for (int index = 0; index < summary->GetCount(); ++index)
    {
        if (_stricmp(summary->GetName(index), name) == 0) // DACOM stricmp
            return m_Visuals->GetInstance(index);
    }
    return -1;
}

char const* CShipViewControl::FindHardpointForEquipDesc(EquipDesc const* desc,
                                                       bool firstMatch) const
{
    // FUN_00585ef0 (RET 8).
    if (desc == nullptr)
        return nullptr;
    return FindHardpointForGood(Arch2Good(desc->ArchID), firstMatch);
}

char const* CShipViewControl::FindHardpointForGood(unsigned goodID, bool firstMatch) const
{
    // FUN_00585f20 (RET 8).
    if (m_Visuals == nullptr || goodID == 0)
        return nullptr;

    Archetype::CEquipmentArchetype const* weapon = nullptr;
    Archetype::CEquipmentArchetype const* shield = nullptr;
    CGoodInfo const* const good = GoodList::FindByID(goodID);
    int const hpClass =
        (good != nullptr) ? ShipViewEquipmentHPClass(good->ArchID, &weapon, &shield) : 0;

    Archetype::CShipArchetype const* const ship = Archetype::GetShipByName(m_ShipID);
    CHardpointSummary const* const summary = m_Visuals->GetSummary();
    std::vector<char const*> names; // the free weapon hardpoints

    int const entryCount = (int)ship->LegalHps.size();
    for (int entryIndex = 0; entryIndex < entryCount; ++entryIndex)
    {
        Archetype::LegalHPTypes const& entry = ship->LegalHps[entryIndex];
        int const type = (int)entry.Type;

        // A weapon whose Gun hp types include this entry's type. Retail calls Gun's accessors on
        // whatever class-4 equipment it got (hp types 4, 0xa, 0xd).
        bool weaponMatch = false;
        if (hpClass == HP_TYPE_GUN && weapon != nullptr)
        {
            Archetype::CGunArchetype const* const gun = static_cast<Archetype::CGunArchetype const*>(weapon);
            int const typeCount = gun->GetNumberOfHPTypes();
            for (int typeIndex = 0; typeIndex < typeCount; ++typeIndex)
            {
                if (type == (int)gun->GetHPTypeByIndex(typeIndex))
                {
                    weaponMatch = true;
                    break;
                }
            }
        }

        // The same for a shield generator of class 5..8.
        bool shieldMatch = false;
        if (shield != nullptr &&
            (hpClass == HP_TYPE_SHIELD_GENERATOR || hpClass == HP_TYPE_FIGHTER_SHIELD_GENERATOR ||
             hpClass == HP_TYPE_ELITE_SHIELD_GENERATOR || hpClass == HP_TYPE_FREIGHTER_SHIELD_GENERATOR))
        {
            Archetype::CShieldGeneratorArchetype const* const generator =
                static_cast<Archetype::CShieldGeneratorArchetype const*>(shield);
            int const typeCount = generator->GetNumberOfHPTypes();
            for (int typeIndex = 0; typeIndex < typeCount; ++typeIndex)
            {
                if (type == (int)generator->GetHPTypeByIndex(typeIndex))
                {
                    shieldMatch = true;
                    break;
                }
            }
        }

        if (type != hpClass && !weaponMatch && !shieldMatch)
            continue;

        // Every legal hardpoint of the entry the summary knows.
        int const hardpointCount = (int)entry.Hardpoints.size();
        for (int hardpointIndex = 0; hardpointIndex < hardpointCount; ++hardpointIndex)
        {
            char const* const legalName = entry.Hardpoints[hardpointIndex].Value;
            if (summary == nullptr)
                continue;
            for (int summaryIndex = 0; summaryIndex < summary->GetCount(); ++summaryIndex)
            {
                char const* const hpName = summary->GetName(summaryIndex);
                if (hpName == nullptr || _stricmp(hpName, legalName) != 0)
                    continue;
                if (firstMatch)
                    return hpName;
                if (m_Visuals->GetInstance(summaryIndex) != -1)
                    continue;
                if (!weaponMatch)
                    return hpName;
                names.push_back(hpName);
            }
        }

        // An exact hp class match ends the search.
        if (!weaponMatch && !shieldMatch)
            break;
    }

    // One candidate is the answer; among several, the one listed first in m_HPList.
    int const nameCount = (int)names.size();
    if (nameCount <= 0)
        return nullptr;
    if (nameCount == 1)
        return names[0];
    int best = 0;
    int bestRank = 9999;
    int const listCount = (int)m_HPList.size();
    for (int nameIndex = 0; nameIndex < nameCount; ++nameIndex)
    {
        for (int listIndex = 0; listIndex < listCount; ++listIndex)
        {
            if (_stricmp(m_HPList[(size_t)listIndex].Name.c_str(), names[nameIndex]) !=
                0)
                continue;
            if (listIndex < bestRank)
            {
                bestRank = listIndex;
                best = nameIndex;
            }
            break;
        }
    }
    return names[(size_t)best];
}

void CShipViewControl::ComputeScreenRect(float const* where, bool setCamera)
{
    // FUN_00586310 (RET 8): the corners projected by the Win3D camera and truncated.
    float const baseX = m_AttachPos.x + m_ViewOffset.x;
    float const baseY = m_AttachPos.y + m_ViewOffset.y;
    float const baseZ = m_AttachPos.z + m_ViewOffset.z;
    float const pointX = baseX + where[0];
    float const pointY = baseY + where[1];
    float const pointZ = baseZ + where[2];
    ICamera* const winCamera = AsCamera(Win3DGetCamera());

    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
    Vector corner;
    corner.x = pointX - m_ViewSize.x;
    corner.y = pointY - m_ViewSize.y;
    corner.z = pointZ - m_ViewSize.z;
    winCamera->Project(&x, &y, &z, &corner);
    m_ScreenRect[0] = (int)x;
    m_ScreenRect[1] = (int)y;
    corner.x = pointX + m_ViewSize.x;
    corner.y = pointY + m_ViewSize.y;
    corner.z = pointZ + m_ViewSize.z;
    winCamera->Project(&x, &y, &z, &corner);
    m_ScreenRect[2] = (int)x;
    m_ScreenRect[3] = (int)y;

    if (m_ScreenRect[0] < 0 || m_ScreenRect[1] < 0 || m_ScreenRect[2] < 0 || m_ScreenRect[3] < 0)
    {
        m_ScreenRect[3] = 0;
        m_ScreenRect[2] = 0;
        m_ScreenRect[1] = 0;
        m_ScreenRect[0] = 0;
        return;
    }
    if (!setCamera)
        return;

    m_Camera.SetViewportEx(m_ScreenRect, 1);
    // CSpaceCamera::SetNearFar's two stores, inlined.
    m_Camera.SetZNear(0.1f);
    m_Camera.SetZFar(10000.0f);
}

intptr_t CShipViewControl::SetProperty(int msg, uintptr_t a, uintptr_t b)
{
    // LAB_005864c0 (RET 0xc).
    if (msg == WIN_PROP_RENDER_FLAGS)
    {
        // Only the low word of A is tested.
        unsigned char const bit = ((unsigned short)a != 0) ? SHIP_VIEW_SHOW_WIREFRAME : 0;
        m_ViewFlags = (unsigned char)((m_ViewFlags & ~SHIP_VIEW_SHOW_WIREFRAME) | bit);
        return 0;
    }
    if (msg == SHIP_VIEW_PROP_MODE)
    {
        m_Mode = (int)a;
        return 0;
    }
    return CWinControl::SetProperty(msg, a, b);
}

bool CShipViewControl::HasHPType(int hpType) const
{
    // FUN_00586510 (RET 4).
    for (size_t index = 0; index < m_HPTypes.size(); ++index)
    {
        if (m_HPTypes[index] == hpType)
            return true;
    }
    return false;
}

void CShipViewControl::CollectHPTypes(char const* hpName)
{
    // FUN_00586560 (RET 4).
    m_HPTypes.clear();
    if (hpName == nullptr || m_ShipID.IsEmpty())
        return;
    Archetype::CShipArchetype const* const ship = Archetype::GetShipByName(m_ShipID);
    int const entryCount = (int)ship->LegalHps.size();
    for (int entryIndex = 0; entryIndex < entryCount; ++entryIndex)
    {
        Archetype::LegalHPTypes const& entry = ship->LegalHps[entryIndex];
        int const hardpointCount = (int)entry.Hardpoints.size();
        for (int hardpointIndex = 0; hardpointIndex < hardpointCount; ++hardpointIndex)
        {
            if (_stricmp(hpName, entry.Hardpoints[hardpointIndex].Value) == 0)
                m_HPTypes.push_back((int)entry.Type);
        }
    }
}

bool CShipViewControl::HasHPTypeGroup(int group) const
{
    // FUN_00586800 (RET 4).
    for (size_t index = 0; index < m_HPTypes.size(); ++index)
    {
        if (HPTypeGroup(m_HPTypes[index]) == group)
            return true;
    }
    return false;
}

void CShipViewControl::SetViewSize(float const* newViewSize)
{
    // FUN_005868c0 (RET 4).
    m_ViewSize = {newViewSize[0], newViewSize[1], newViewSize[2]};
}

void CShipViewControl::SetRotSpeed(Vector const* newRotSpeed)
{
    // FUN_005868e0 (RET 4).
    m_RotSpeed = *newRotSpeed;
}

void CShipViewControl::SetObjectYpr(Vector const* newYpr)
{
    // FUN_00586900 (RET 4).
    m_ObjectYpr = *newYpr;
    BuildYprOrientation(&m_ObjectOrientation, &m_ObjectYpr);
}

void CShipViewControl::SetAttachPosition(Vector const* newPosition)
{
    // FUN_00586a10 (RET 4).
    m_AttachPos = *newPosition;
}

void CShipViewControl::SetShowRect(bool show)
{
    // FUN_00586a30 (RET 4).
    m_ViewFlags = (unsigned char)((m_ViewFlags & ~SHIP_VIEW_SHOW_RECT) | (show ? SHIP_VIEW_SHOW_RECT : 0));
}

void CShipViewControl::SetShowWireframe(bool show)
{
    // FUN_00586a50 (RET 4).
    m_ViewFlags = (unsigned char)((m_ViewFlags & ~SHIP_VIEW_SHOW_WIREFRAME) | (show ? SHIP_VIEW_SHOW_WIREFRAME : 0));
}

void CShipViewControl::SetRectColor(float const* rgba)
{
    // FUN_00586a70 (RET 4): converted 3, 2, 1, 0, as retail.
    unsigned char const b3 = ColorByte(rgba[3]);
    unsigned char const b2 = ColorByte(rgba[2]);
    unsigned char const b1 = ColorByte(rgba[1]);
    unsigned char const b0 = ColorByte(rgba[0]);
    m_RectColor[0] = b0;
    m_RectColor[3] = b3;
    m_RectColor[1] = b1;
    m_RectColor[2] = b2;
}

void CShipViewControl::SetWireColor(float const* rgba)
{
    // FUN_00586af0 (RET 4).
    unsigned char const b3 = ColorByte(rgba[3]);
    unsigned char const b2 = ColorByte(rgba[2]);
    unsigned char const b1 = ColorByte(rgba[1]);
    unsigned char const b0 = ColorByte(rgba[0]);
    m_WireColor[0] = b0;
    m_WireColor[3] = b3;
    m_WireColor[1] = b1;
    m_WireColor[2] = b2;
}

void CShipViewControl::BuildHardpointList()
{
    // FUN_00586b70.
    m_HPList.clear();
    if (m_Visuals == nullptr)
        return;

    // Per hardpoint the highest hp type (by value) the caption table lists among its legal
    // types.
    CHardpointSummary const* const summary = m_Visuals->GetSummary();
    std::vector<ShipViewHPEntry> collected;
    if (summary != nullptr)
    {
        for (int index = 0; index < summary->GetCount(); ++index)
        {
            summary->GetInfo(index); // the result is not used
            char const* const name = summary->GetName(index);
            CollectHPTypes(name);
            if (m_HPTypes.empty())
                continue;
            int bestRow = -1;
            int bestType = 0;
            for (int row = 0; row < 0x3c; ++row)
            {
                int const rowType = g_ShipViewHPTypeCaptions[row].HPType;
                for (size_t typeIndex = 0; typeIndex < m_HPTypes.size(); ++typeIndex)
                {
                    if (rowType == m_HPTypes[typeIndex] && rowType > bestType)
                    {
                        bestType = rowType;
                        bestRow = row;
                    }
                }
            }
            if (bestRow < 0)
                continue;
            ShipViewHPEntry entry;
            entry.IDs = g_ShipViewHPTypeCaptions[bestRow].IDs;
            entry.Name = name;
            entry.SortKey = bestRow;
            entry.Group = HPTypeGroup(bestType);
            entry.ClassValue = ShipViewHPTypeClass(bestType);
            collected.push_back(entry);
        }
    }

    // An index list bubble-sorted by row descending, then by name descending.
    std::vector<int> order;
    int const collectedCount = (int)collected.size();
    for (int index = 0; index < collectedCount; ++index)
        order.push_back(index);
    int const last = collectedCount - 1;
    bool sorted = true;
    do
    {
        if (last <= 0)
            break;
        sorted = true;
        for (int index = 0; index < last; ++index)
        {
            ShipViewHPEntry const& left = collected[(size_t)order[index]];
            ShipViewHPEntry const& right = collected[(size_t)order[index + 1]];
            bool swap = false;
            if (left.SortKey < right.SortKey)
                swap = true;
            else if (left.SortKey == right.SortKey &&
                     _stricmp(left.Name.c_str(), right.Name.c_str()) < 0)
                swap = true;
            if (!swap)
                continue;

            int const swapped = order[index];
            order[index] = order[index + 1];
            order[index + 1] = swapped;
            sorted = false;
        }
    } while (!sorted);

    // Stored from the back of the sorted order (ascending), each copy with sortKey 0.
    for (int index = last; index >= 0; --index)
    {
        ShipViewHPEntry const& source = collected[(size_t)order[index]];
        ShipViewHPEntry copy;
        copy.IDs = source.IDs;
        copy.Name = source.Name;
        copy.SortKey = 0;
        copy.Group = source.Group;
        copy.ClassValue = source.ClassValue;
        m_HPList.push_back(copy);
    }
}

int CShipViewControl::GetHardpointListCount() const
{
    // FUN_00587050.
    return (int)m_HPList.size();
}

ShipViewHPEntry const* CShipViewControl::GetHardpointListEntry(int index) const
{
    // FUN_00587070 (RET 4).
    if (index < 0 || (size_t)index >= m_HPList.size())
        return nullptr;
    return &m_HPList[(size_t)index];
}

CShipViewControl* CWinControl::CreateShipViewControl(char const* name, Vector const* rotSpeed,
                                                   Vector const* newOffset, Vector const* ypr,
                                                   Vector const* newViewSize, char const* hardpoint,
                                                   bool showRect, bool showWire,
                                                   unsigned const* rectColor,
                                                   unsigned const* wireColor)
{
    // FUN_005a1020 (RET 0x28).
    CWin3D* const created = WinFactoryCreate(name, "ShipViewControl", this, nullptr);
    if (created != nullptr)
    {
        static_cast<CShipViewControl*>(created)->Init(rotSpeed, newOffset, ypr, newViewSize,
                                                     hardpoint, showRect, showWire, rectColor,
                                                     wireColor);
    }
    return static_cast<CShipViewControl*>(created);
}
