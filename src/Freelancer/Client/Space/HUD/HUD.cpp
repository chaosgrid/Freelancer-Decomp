// The HUD element registry and the HUDItem base class, the HUDFACTORY registration chain, and
// HUD_Steer (the mouse-flight steering arrow).
//
// The classes are declared in HUD.h.
//
// Retail: freelancer.exe, Client\space\HUD.cpp.

#include "HUD.h"

#include "Common/Equip.h"
#include "Common/Object.h"
#include "Common/Csys.h"
#include "Common/IObjInspectImpl.h"
#include "Common/INIReader.h"
#include "Common/Fonts/FontString.h"
#include "Core/GameOptions.h"
#include "Core/RenderMgr.h"
#include "Core/FrameTimer.h"
#include "Core/Widescreen.h"   // port-only (widescreen)
#include "HUD_Status.h"
#include "Common/Mouse.h"
#include "Interface/Controls/UIPulse.h"
#include "Space/PlayerBehavior.h"
#include "Space/Letterbox.h"
#include "Common/Graphics/ShapeDB.h"
#include "Interface/Controls/ToolTipHoverInfo.h"
#include "Interface/Win3D.h"

#include "DALib/DALib.h"
#include "DACOM/DACOM.h"
#include "EngBase/EngBase.h"
#include "RendComp/RendComp.h"
#include "Shading/Shading.h"
#include "X86Math/X86Math.h"

#include <math.h>
#include <string.h>

// Helpers local to this file.
namespace
{
    CHUDItemFactory* g_HUDFactoryHead = nullptr; // DAT_00673510
    CHUDItemFactory* g_HUDFactoryTail = nullptr; // DAT_00673514

    CHUDItem* g_HUDItemHead = nullptr; // DAT_00673518
    CHUDItem* g_HUDItemTail = nullptr; // DAT_0067351c

    // DAT_00673408 / DAT_0067340c -- FUN_004c7370's copy of the hud.ini path (cap 0x103).
    unsigned g_HUDINIPathLength = 0;
    char g_HUDINIPath[0x104] = {};

    // DAT_00673570 -- the [HUD] static_txm texture (TextureRef's ctor is the static
    // initializer LAB_004cc950, its dtor the atexit thunk LAB_004cc970).
    TextureRef g_HUDStaticTexture;

    // DAT_00612374 -- [HUD] static_blend, initialised data 2.
    int g_HUDStaticBlend = 2;

    // DAT_00673548 -- HUD_Steer::Render's 3DMathEngine (FUN_005b73e0 on first use).
    CI3DMathEngine* g_HUDSteerMath = nullptr;

    char const g_HUDCpp[] = "E:\\FL\\Scratch\\Source\\Client\\space\\HUD.cpp"; // .rdata 0x005d6dcc

    // Inlined in HUD_Steer::Render and FUN_004c7cb0: the player's IObjRW, `+ 0xc` tested
    // against null, the CEqObj* at [+0x10], and the ship class test.
    CEqObj* HUDPlayerShip()
    {
        IObjRW* const objRW = GetPlayerObjRW();
        // Retail tests `ObjRW + 0xc`, so an IObjRW* of -0xc is the other "no object" value.
        if (objRW == nullptr || objRW == reinterpret_cast<IObjRW*>((intptr_t)(-0xc)))
            return nullptr;
        CEqObj* const eqObj =
            static_cast<CEqObj*>(static_cast<IObjInspectImpl*>(objRW)->m_Object);
        if (eqObj == nullptr)
            return nullptr;
        if (!IsObjectClass(eqObj, CObject::CLASS_SHIP))
            return nullptr;
        return eqObj;
    }

    // The cursor Y block Render repeats twice: with the mouse-flight lock on
    // (FUN_0045a470 clear and DAT_0067354c set) or the hold timer past 0.25s, "INVERSE MOUSE"
    // (option 0x17) flips the cursor against the laid-out surface height DAT_00610854.
    int HUDSteerCursorY(int cursorY)
    {
        bool const flightView = IsMouseFlightLocked() || IsMouseFlightHoldThresholdReached();
        if (flightView && GetGameOption(GAME_OPT_INVERSE_MOUSE) != 0)
            return (int)g_RenderSurfaceHeight - cursorY;
        return cursorY;
    }
} // namespace

void HUDVec3ScaleByInverse(Vector* out, Vector const* in, float length)
{
    // FUN_004c8b10: Z uses the unrounded reciprocal, Y and X the reciprocal rounded to float.
    double const invExact = 1.0 / static_cast<double>(length);
    float const inv = static_cast<float>(invExact);
    float const z = static_cast<float>(invExact * in->z);
    float const y = static_cast<float>(static_cast<double>(inv) * in->y);
    float const x = static_cast<float>(static_cast<double>(inv) * in->x);
    *out = {x, y, z};
}

void HUDMatrixRotationY(Matrix* m, float angle)
{
    // FUN_004c8b40.
    double const c = cos(static_cast<double>(angle));
    double const s = sin(static_cast<double>(angle));
    m->e[0][1] = 0.0f;
    m->e[1][0] = 0.0f;
    m->e[1][1] = 1.0f;
    m->e[1][2] = 0.0f;
    m->e[2][1] = 0.0f;
    m->e[0][0] = static_cast<float>(c);
    m->e[0][2] = static_cast<float>(s);
    m->e[2][0] = static_cast<float>(-s);
    m->e[2][2] = static_cast<float>(c);
}

void HUDMatrixRotateRows12(Matrix* m, float angle)
{
    // FUN_004c8b80.
    double const c = cos(static_cast<double>(angle));
    double const s = sin(static_cast<double>(angle));
    for (int col = 0; col < 3; ++col)
    {
        double const a = m->e[1][col];
        double const b = m->e[2][col];
        m->e[1][col] = static_cast<float>(a * c - s * b);
        m->e[2][col] = static_cast<float>(a * s + c * b);
    }
}

void HUDMatrixRotateRows01(Matrix* m, float angle)
{
    // FUN_004c8bc0.
    double const c = cos(static_cast<double>(angle));
    double const s = sin(static_cast<double>(angle));
    for (int col = 0; col < 3; ++col)
    {
        double const a = m->e[0][col];
        double const b = m->e[1][col];
        m->e[0][col] = static_cast<float>(a * c - s * b);
        m->e[1][col] = static_cast<float>(c * b + a * s);
    }
}

// ============================================================================================
// HUDItem
// ============================================================================================

CHUDItem::CHUDItem()
{
    // Always inlined in retail; the second set(nullptr) is the inlined SetTarget(0).
    m_Name.length = 0;
    m_Name.data[0] = '\0';
    m_Target.Set(nullptr);
    m_Next = nullptr;
    m_Target.Set(nullptr);
    m_ToolTipIDs = 0;
}

CHUDItem::~CHUDItem()
{
    // FUN_004c8630; the member's own destructor then finds nothing to unlink.
    if (m_Target.Target() != nullptr)
        m_Target.Set(nullptr);
}

bool CHUDItem::Slot1()
{
    // FUN_0044fd00.
    return false;
}

void CHUDItem::SetViewport(int const* viewRect4)
{
    // FUN_0053e4a0.
    (void)viewRect4;
}

bool CHUDItem::Init()
{
    // FUN_004b6c50.
    return true;
}

void CHUDItem::Shutdown()
{
    // FUN_00401e90.
}

void CHUDItem::SetTarget(IObjRW* newTarget)
{
    // FUN_004c81a0: the Watchable is IObjRW + 8 (null stays null).
    CWatchable const* const watched = (newTarget == nullptr)
        ? nullptr
        : reinterpret_cast<CWatchable const*>(reinterpret_cast<unsigned char const*>(newTarget) + 8);
    m_Target.Set(watched);
}

void CHUDItem::Render(CSpaceCamera* camera, float deltaSeconds)
{
    // FUN_0053aaa0.
    (void)camera;
    (void)deltaSeconds;
}

bool CHUDItem::Slot7(SpaceCommand* command)
{
    // FUN_0053f330.
    (void)command;
    return false;
}

bool CHUDItem::Slot8(SpaceCommand* command)
{
    // FUN_0053f330.
    (void)command;
    return false;
}

bool CHUDItem::Slot9(SpaceCommand* command)
{
    // FUN_0053f330.
    (void)command;
    return false;
}

void CHUDItem::Slot10()
{
    // FUN_00401e90.
}

void CHUDItem::ShowToolTip()
{
    // FUN_004c81d0.
    if (m_ToolTipIDs == 0)
        return;

    // The record's fields are reset, then filled: +0x04 = the id and +0x00 = this + id (the
    // ToolTip's "same source" key).
    ToolTipHoverInfo info;
    info.m_IDsAlt = 0;
    info.m_IDs = -1;
    info.m_AuxField = 0;
    info.m_Live = 0;
    info.m_IDsAlt = m_ToolTipIDs;
    info.m_IDs = (int)(reinterpret_cast<intptr_t>(this) + m_ToolTipIDs);
    NNToolTipFeedHover(&info); // FUN_004be370
}

// ============================================================================================
// HUDItem_Factory
// ============================================================================================

CHUDItemFactory::CHUDItemFactory(char const* name)
{
    // Always inlined in retail. A null name leaves it empty.
    m_SectionName.length = 0;
    m_SectionName.data[0] = '\0';
    m_Next = nullptr;
    m_SectionName = name;
    HUDElementFactoryListAdd(this);
}

CHUDItemFactory::~CHUDItemFactory()
{
    // LAB_004c8350 (FUN_004c72e0's body inlined).
    HUDElementFactoryListRemove(this);
}

CHUDItem* CHUDItemFactory::Create(INIReader& reader)
{
    // FUN_0053e180.
    (void)reader;
    return nullptr;
}

CHUDItem* CHUDItemFactory::Slot1(void* arg)
{
    // FUN_0053e180.
    (void)arg;
    return nullptr;
}

// ============================================================================================
// Registry
// ============================================================================================

void HUDElementFactoryListInit()
{
    // LAB_004c72a0.
    g_HUDFactoryHead = nullptr;
    g_HUDFactoryTail = nullptr;
}

void HUDElementFactoryListAdd(CHUDItemFactory* factory)
{
    // FUN_004c72b0: no null test on the argument.
    if (g_HUDFactoryTail != nullptr)
    {
        g_HUDFactoryTail->m_Next = factory;
        g_HUDFactoryTail = factory;
        return;
    }
    g_HUDFactoryHead = factory;
    g_HUDFactoryTail = factory;
}

void HUDElementFactoryListRemove(CHUDItemFactory* factory)
{
    // FUN_004c72e0.
    CHUDItemFactory* prev = nullptr;
    CHUDItemFactory* cur = g_HUDFactoryHead;
    if (cur == nullptr)
        return;
    while (cur != factory)
    {
        prev = cur;
        cur = cur->m_Next;
        if (cur == nullptr)
            return;
    }
    if (prev != nullptr)
        prev->m_Next = cur->m_Next;
    else
        g_HUDFactoryHead = cur->m_Next;
    if (cur == g_HUDFactoryTail)
        g_HUDFactoryTail = prev;
    factory->m_Next = nullptr;
}

void HUDElementListInit()
{
    // LAB_004c7260.
    g_HUDItemHead = nullptr;
    g_HUDItemTail = nullptr;
}

void HUDElementListSetTarget(IObjRW* newTarget)
{
    // FUN_004c7330.
    for (CHUDItem* item = g_HUDItemHead; item != nullptr; item = item->m_Next)
        item->SetTarget(newTarget);
}

void HUDElementListSetViewport(int const* viewRect4)
{
    // FUN_004c78a0.
    for (CHUDItem* item = g_HUDItemHead; item != nullptr; item = item->m_Next)
        item->SetViewport(viewRect4);
}

void HUDElementListRender(CSpaceCamera* camera, float deltaSeconds)
{
    // FUN_004c8090.
    DALib::g_MaterialBatcher->SetBinOrder(1, -1);
    for (CHUDItem* item = g_HUDItemHead; item != nullptr; item = item->m_Next)
        item->Render(camera, deltaSeconds);
    DALib::g_MaterialBatcher->SetBinOrder(1, 1);
}

bool HUDElementListAnySlot7(SpaceCommand* command)
{
    // FUN_004c7820.
    for (CHUDItem* item = g_HUDItemHead; item != nullptr; item = item->m_Next)
    {
        if (item->Slot7(command))
            return true;
    }
    return false;
}

bool HUDElementListAnySlot8(SpaceCommand* command)
{
    // FUN_004c7860.
    for (CHUDItem* item = g_HUDItemHead; item != nullptr; item = item->m_Next)
    {
        if (item->Slot8(command))
            return true;
    }
    return false;
}

void HUDElementListShutdown()
{
    // FUN_004c77a0.
    if (g_HUDStaticTexture.m_Texture != nullptr)
    {
        DALib::g_TextureLib->ReleaseTextureRecord(g_HUDStaticTexture.m_Texture);
        g_HUDStaticTexture.m_Texture = nullptr;
    }
    for (CHUDItem* item = g_HUDItemHead; item != nullptr; item = item->m_Next)
        item->Shutdown();
    CHUDItem* item = g_HUDItemHead;
    while (item != nullptr)
    {
        CHUDItem* const nextItem = item->m_Next;
        delete item;
        item = nextItem;
    }
    g_HUDItemTail = nullptr;
    g_HUDItemHead = nullptr;
    g_HUDShapeDB.Clear(); // FUN_00425a20 (tail jump)
}

void SetHUDINIPath(char const* path)
{
    // FUN_004c7370.
    if (path == nullptr)
    {
        g_HUDINIPathLength = 0;
        g_HUDINIPath[0] = '\0';
        return;
    }
    unsigned len = (unsigned)strlen(path);
    if (len >= 0x104)
        len = 0x103;
    memcpy(g_HUDINIPath, path, len);
    g_HUDINIPath[len] = '\0';
    g_HUDINIPathLength = len;
}

TextureRef* GetHUDStaticTexture()
{
    return &g_HUDStaticTexture;
}

int GetHUDStaticBlend()
{
    return g_HUDStaticBlend;
}

void LoadHUDElementsFromINI()
{
    // FUN_004c73d0.
    INIReader reader;
    if (!reader.Open(g_HUDINIPath, false))
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: hud file not found '%s'\n", g_HUDCpp, 0x13d,
              g_HUDINIPath);
    }
    else if (reader.ReadHeader())
    {
        do
        {
            if (reader.IsHeader("HUD"))
            {
                while (reader.ReadValue())
                {
                    if (reader.IsValue("shapes"))
                    {
                        g_HUDShapeDB.Load(reader.GetValueString(), DALib::g_Data); // FUN_00425b30
                    }
                    else if (reader.IsValue("static_txm"))
                    {
                        g_HUDStaticTexture.Load(reader.GetValueString()); // FUN_004255c0
                    }
                    else if (reader.IsValue("static_blend"))
                    {
                        // Read as a float, then truncated.
                        g_HUDStaticBlend = (int)reader.GetValueFloat(0);
                    }
                }
                continue;
            }

            // Every factory whose name matches the header is asked in chain order; the first one
            // that returns an element wins.
            CHUDItem* item = nullptr;
            for (CHUDItemFactory* factory = g_HUDFactoryHead; factory != nullptr;
                 factory = factory->m_Next)
            {
                if (!reader.IsHeader(factory->m_SectionName.data))
                    continue;
                item = factory->Create(reader);
                if (item != nullptr)
                    break;
            }

            if (item == nullptr)
            {
                g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: HUD - unknown INI entry '%s'\n", g_HUDCpp,
                      0x136, reader.GetHeaderPtr());
                continue;
            }

            if (item->Init())
            {
                if (g_HUDItemTail != nullptr)
                {
                    g_HUDItemTail->m_Next = item;
                    g_HUDItemTail = item;
                }
                else
                {
                    g_HUDItemHead = item;
                    g_HUDItemTail = item;
                }
            }
            else
            {
                delete item;
            }
        } while (reader.ReadHeader());
    }

    ResetMouseFlightState();
}

float HUDVectorAngle(float x, float y)
{
    // FUN_0053eb10.
    float const absX = fabsf(x);
    float const absY = fabsf(y);
    if (x == 0.0f && y == 0.0f)
        return 0.0f;

    double const halfPi = 1.5707963705062866;  // DAT_005dc88c
    double const pi = 3.1415927410125732;      // DAT_005c8a5c
    double const minusPi = -3.1415927410125732; // DAT_005df814

    if (absX > absY)
    {
        double const a = atan((double)y / absX);
        if (x > 0.0f)
            return (float)(a - halfPi);
        return (float)(halfPi - a);
    }

    double const a = atan(-((double)x / absY));
    if (!(y < 0.0f))
        return (float)a;
    if (a > 0.0)
        return (float)(pi - a);
    return (float)(minusPi - a);
}

// ============================================================================================
// HUD_Steer
// ============================================================================================

CHUD_Steer::CHUD_Steer(INIReader& reader)
{
    // Inlined in FUN_004c84a0 after operator new(0x74).
    ClientMeshHolderConstruct(&m_MeshHolder);
    m_MeshHolder.m_UserFloats[4] = 1.0f;
    m_MeshHolder.m_UserFloats[3] = 1.0f;
    m_MeshHolder.m_UserFloats[2] = 1.0f;
    m_MeshHolder.m_UserFloats[1] = 1.0f;
    m_MeshHolder.m_UserFloats[0] = 1.0f;
    m_MeshHolder.m_AnimOrArchIndex = -1;
    m_Name = "Steer";
    m_Byte38 = 0;
    m_Target.Set(nullptr);
    m_Field44 = 0.2f;
    m_Range = 200.0f;
    m_Radius = 40.0f;
    m_Byte48 = 0;
    m_MeshHolder.LoadFromPath("interface\\hud\\HUD_steeringarrow.3db", 0, true);

    while (reader.ReadValue())
    {
        if (reader.IsValue("radius"))
            m_Radius = reader.GetValueFloat(0);
        else if (reader.IsValue("range"))
            m_Range = reader.GetValueFloat(0);
    }
}

CHUD_Steer::~CHUD_Steer()
{
    // FUN_004c8c20; the holder's own destructor then runs the same release again and finds
    // nothing.
    if (m_MeshHolder.m_EngineInstance != INVALID_INSTANCE_INDEX)
        m_MeshHolder.ReleaseWithAnim();
}

bool CHUD_Steer::Slot1()
{
    // LAB_004c8670.
    return m_Byte38 != 0;
}

void CHUD_Steer::Render(CSpaceCamera* camera, float deltaSeconds)
{
    // LAB_004c8680. Neither argument is read.
    (void)camera;
    (void)deltaSeconds;

    // Shown unless the player's ship says otherwise -- its behaviour interface's steering
    // byte, then a tradelane ride or the letterbox hides it. Without a ship the arrow stays
    // enabled.
    unsigned char show = 1;
    CEqObj* const ship = HUDPlayerShip();
    if (ship != nullptr)
    {
        IBehaviorManager* const behavior = ship->GetBehaviorInterface();
        if (behavior != nullptr)
            show = behavior->m_AllowUserSteering;
        if (static_cast<CShip*>(ship)->IsUsingTradelane())
            show = 0;
        else if (IsLetterboxVisible())
            show = 0;
    }

    // Under the 0.25s hold, only a locked mouse-flight draws.
    if (!IsMouseFlightHoldThresholdReached() && !IsMouseFlightLocked())
        return;
    if (HUDStatusIsTurretView() || HUDStatusIsRearView())
        return;
    if (ShouldSkipLocalServerTick())
        return;
    if (show == 0)
        return;

    int cursorX = 0;
    int cursorY = 0;
    int cursorZ = 0;
    GetClientSoftwareCursor(&cursorX, &cursorY, &cursorZ);
    int const surfaceW = (int)g_RenderSurfaceWidth;   // DAT_00610850
    int const surfaceH = (int)g_RenderSurfaceHeight;  // DAT_00610854

    // The cursor's offset from the surface centre, divided by -(range * width * 0.00125), and
    // radius / range as the dead zone.
    float const cursorYf = (float)HUDSteerCursorY(cursorY);
    float const halfW = (float)(surfaceW / 2);
    float const halfH = (float)(surfaceH / 2);
    // Port-only Hor+: the steering circle is interface, scaled by height like the rest of it
    // (retail: the surface width SurfaceW).
    float const rangePixels = (float)(
        (double)m_Range * WidescreenEquivalentSurfaceWidth() * 0.0012499999720603228);
    int const cursorYi = (int)cursorYf;
    float const cursor[3] = {(float)cursorX, (float)cursorYi, 0.0f};
    Vector const offset = {cursor[0] - halfW, cursor[1] - halfH, 0.0f}; // FUN_00423b60
    Vector dir;
    HUDVec3ScaleByInverse(&dir, &offset, -rangePixels);
    float const deadZone = (float)((double)m_Radius / m_Range);

    // The length (FUN_00410190) clamped to 1, and zero inside the dead zone.
    double const lengthExact = sqrt((double)dir.x * dir.x +
                                    (double)dir.y * dir.y +
                                    (double)dir.z * dir.z);
    float length = (float)lengthExact;
    if (lengthExact > 1.0)
        length = 1.0f;
    // An unordered compare keeps the length.
    if (length <= deadZone)
        length = 0.0f;

    // The arrow's roll; retail recomputes the cursor Y here.
    int const cursorYi2 = (int)(float)HUDSteerCursorY(cursorY);
    float const dx = (float)(cursorX - surfaceW / 2);
    float const dy = (float)(surfaceH / 2 - cursorYi2);
    float const angle = -HUDVectorAngle(dx, dy);

    Win3DBeginDraw();

    // The HUD chrome colour into the holder's user floats.
    double const inv255 = 0.003921568859368563; // DAT_005c7f68
    m_MeshHolder.m_UserFloats[0] = (float)(g_HUDChromeColorRGBA[0] * inv255);
    m_MeshHolder.m_UserFloats[1] = (float)(g_HUDChromeColorRGBA[1] * inv255);
    m_MeshHolder.m_UserFloats[2] = (float)(g_HUDChromeColorRGBA[2] * inv255);
    m_MeshHolder.m_UserFloats[4] = (float)(g_HUDChromeColorRGBA[3] * inv255);

    // The roll is multiplied by -0.99999994f (DAT_005d6ee0), not negated.
    Matrix rotation;
    HUDMatrixRotationY(&rotation, 0.0f);
    HUDMatrixRotateRows12(&rotation, 0.0f);
    HUDMatrixRotateRows01(&rotation,
                          (float)((double)angle * -0.9999999403953552));

    // One arrow segment every 0.15 (DAT_005d6edc) while below the length: placed at
    // Rotation * (0, t * 0.265, 0) with z = -1, scaled by t * 0.5 + 0.1.
    float const step = 0.15000000596046448f;
    float t = step;
    if (step < length)
    {
        do
        {
            Vector local;
            local.x = 0.0f;
            local.y = (float)((double)t * 0.26499998569488525);
            local.z = 0.0f;
            if (g_HUDSteerMath == nullptr)
                g_HUDSteerMath = Acquire3DMathEngine();
            Vector placed;
            g_HUDSteerMath->TransformMatrix(placed, rotation, local);

            Transform xform;
            xform.rotation = rotation;
            xform.translation.x = placed.x;
            xform.translation.y = placed.y;
            xform.translation.z = -1.0f;
            if (g_HUDSteerMath == nullptr)
                g_HUDSteerMath = Acquire3DMathEngine();
            float const scale = (float)((double)t * 0.5 +
                                                   0.10000000149011612);
            g_HUDSteerMath->Scale(xform.rotation, xform.rotation, scale);

            DALib::g_Engine->SetInstanceMatrix(m_MeshHolder.m_EngineInstance, &xform);
            DALib::g_Engine->UpdateInstance(m_MeshHolder.m_EngineInstance, 0, nullptr);
            DALib::g_Renderer->RenderInstance(Win3DGetCamera(), m_MeshHolder.m_EngineInstance, 1.0f, 0, nullptr,
                                   nullptr);

            // The unrounded sum is compared against the length.
            double const sum = (double)t + step;
            t = (float)sum;
            if (!(sum < length))
                break;
        } while (true);
    }

    Win3DEndDraw();
}

CHUDItem* CHUD_SteerFactory::Create(INIReader& reader)
{
    // FUN_004c84a0: operator new(0x74); a failed allocation returns 0.
    return new CHUD_Steer(reader);
}

// Variables local to this file.
namespace
{
    // DAT_006733dc (XC entry LAB_004c82f0, atexit LAB_004c8310).
    CHUD_SteerFactory g_HUDSteerFactory("Steer");
} // namespace
