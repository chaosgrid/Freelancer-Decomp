// HUD_Target_Base: the private 3D view of one object, the sub-target pick and tool tip, and the
// HUD helpers (point transforms, instance bounds, sphere pick, damage colour) used by the target
// panel and the other HUD elements.
//
// The class is declared in HUDTargetBase.h; the target panel itself is in HUDTarget.cpp.
//
// Retail: freelancer.exe, Client\Space\HUD_Target_Base.cpp.

#include "HUDTargetBase.h"

#include "Core/Player.h" // GetPlayerBaseIDRetail (DAT_00673358)
#include "Space/Objects/ClientShipGameobj.h" // CClientShipGameobj, SHIP_FLAG_TRADE_REQUEST
#include "Common/Loot.h"
#include "Common/Solar.h"
#include "Space/Objects/ClientObjDB.h"           // ClientObjDB_FindObject (FUN_005416c0)
#include "Common/Fonts/FontString.h"
#include "Core/FrameTimer.h"             // IsClientServerTickPaused (FUN_0042d730)
#include "Common/Fonts/IDsStrings.h"            // GetIDsStringWWithRawFallback (FUN_004347e0)
#include "Common/Mouse.h"          // GetClientMouseCursorDrawFlag, GetClientSoftwareCursor
#include "GameFlow/LocationController.h"     // IsClientLocationInTransition (DAT_00668761)
#include "Common/MiscUtil.h"
#include "NeuroNet/NNModal.h"               // g_NNScreenUp (DAT_0067dcc8)
#include "Interface/Controls/TextScratch.h"        // g_NNTextScratchA/B (DAT_0066dc60 / DAT_0066fc60)
#include "Interface/Controls/UIPulse.h"            // g_HUDChromeColorRGBA (DAT_00679bb4)
#include "Common/ClientMath.h"                      // ScaleVec3 (FUN_00411d60)
#include "Space/PlayerBehavior.h"        // GetPlayerObjRW (FUN_0054baf0)
#include "Space/PlayerSpawn.h"           // IsPlayerShipID (FUN_00548eb0)
#include "Space/Cameras/SpaceCamera.h"           // AsCamera
#include "Common/Graphics/OpenGL.h"        // Win3DSetViewport (FUN_00422610), FUN_00422910
#include "Space/Letterbox.h"        // IsLetterboxVisible (FUN_0041a3e0)
#include "Interface/Controls/ToolTipHoverInfo.h"          // ToolTipHoverInfo, NNToolTipFeedHover (FUN_004be370)
#include "Interface/Win3D.h"                  // Win3DGetCamera (DAT_0067dbf8)

#include "Common/Equip.h"
#include "Common/ELauncher.h"
#include "Common/Object.h"
#include "Common/Csys.h"            // Acquire3DMathEngine (FUN_005b73e0)
#include "Common/IObjInspectImpl.h"           // IObjRW, IObjInspectImpl, ObjRwFromWatchable
#include "Common/CmnMisc.h"            // SUBOBJ_ID_NONE, ICamera
#include "Common/Reputation.h"      // Reputation::Vibe::GetAffiliation / GetName, get_short_name
#include "Common/Universe.h"        // Universe::get_system

#include "DALib/DALib.h"
#include "EngBase/EngBase.h"
#include "Resources/StringIDs.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

// Types and helpers local to this file.
namespace
{
    // DAT_00674b1c -- the 3DMathEngine HUD_Target_Base.cpp acquires lazily (FUN_005b73e0) in
    // the HUDInstanceBounds helpers and PickSubTarget.
    CI3DMathEngine* g_HUDTargetMath = nullptr;

    // DAT_006649c0 -- FUN_00422c70's own lazily acquired 3DMathEngine.
    CI3DMathEngine* g_HUDPickMath = nullptr;

    CI3DMathEngine* HUDTargetMath()
    {
        if (g_HUDTargetMath == nullptr)
        {
            g_HUDTargetMath = Acquire3DMathEngine();
        }
        return g_HUDTargetMath;
    }

    Transform const* InstanceTransform(InstanceIndex instance)
    {
        // IEngine slot 40 (+0xa0) returns the instance's 12-float transform.
        return DALib::g_Engine->GetInstanceTransform(instance);
    }

    // DAT_006127b8 -- the slack PickSubTarget hands HUDSpherePick::Test (0x3ecccccd).
    float const SUB_TARGET_PICK_SLACK = 0.4f;

    // .rdata 0x3f333333 -- the chrome dimming factor of SetViewObject's wireframe colour.
    float const VIEW_WIRE_DIM = 0.7f;

    // The equipment families of the attached (hardpoint-mounted) equipment, without and with the shield.
    constexpr int ATTACHED_NO_SHIELD_MASK = EQUIP_TYPE_MINE_DROPPER | EQUIP_TYPE_CM_DROPPER | EQUIP_TYPE_GUN | EQUIP_TYPE_SHIELD_GEN |
                                          EQUIP_TYPE_THRUSTER | EQUIP_TYPE_CARGO_POD | EQUIP_TYPE_CLOAK;
    constexpr int ATTACHED_EQUIP_MASK = ATTACHED_NO_SHIELD_MASK | EQUIP_TYPE_SHIELD;

    // DAT_00611400 -- FUN_0045a7c0's 0x15 {type, ids_name} pairs.
    struct CollisionTypeIDs
    {
        unsigned type;
        unsigned ids;
    };

    typedef Archetype::CollisionGroup CollisionGroup;

    CollisionTypeIDs const g_CollisionTypeIDs[0x15] = {
        {0x00000000u, 0x708u}, {0x00000001u, 0x708u},
        {CollisionGroup::GROUP_TYPE_FIN, 0x709u}, {CollisionGroup::GROUP_TYPE_TOP_FIN, 0x70au},
        {CollisionGroup::GROUP_TYPE_PORT_FIN, 0x70bu}, {CollisionGroup::GROUP_TYPE_STARBOARD_FIN, 0x70cu},
        {CollisionGroup::GROUP_TYPE_PORT_WING, 0x70du}, {CollisionGroup::GROUP_TYPE_STARBOARD_WING, 0x70eu},
        {CollisionGroup::GROUP_TYPE_MIDDLE_WING, 0x70fu}, {CollisionGroup::GROUP_TYPE_ENGINE, 0x710u},
        {CollisionGroup::GROUP_TYPE_PORT_ENGINE, 0x711u}, {CollisionGroup::GROUP_TYPE_MIDDLE_ENGINE, 0x712u},
        {CollisionGroup::GROUP_TYPE_STARBOARD_ENGINE, 0x713u}, {CollisionGroup::GROUP_TYPE_TOP_ENGINE, 0x714u},
        {CollisionGroup::GROUP_TYPE_BOTTOM_ENGINE, 0x715u}, {CollisionGroup::GROUP_TYPE_SPOILER, 0x716u},
        {CollisionGroup::GROUP_TYPE_TAIL, 0x717u}, {CollisionGroup::GROUP_TYPE_PORT_SIDE_PANEL, 0x718u},
        {CollisionGroup::GROUP_TYPE_STARBOARD_SIDE_PANEL, 0x719u}, {CollisionGroup::GROUP_TYPE_PORT_ARM, 0x71au},
        {CollisionGroup::GROUP_TYPE_STARBOARD_ARM, 0x71bu},
    };

    // The inlined chain retail spells out at every use: watched -> -8 (IObjRW) -> +0xc
    // (IObjInspectImpl's CBase) -> +4 (CBase::Object), null anywhere along it -> null.
    CObject* CObjectOfWatcher(BaseWatcher const& watcher)
    {
        CWatchable const* const watched = watcher.Target();
        if (watched == nullptr)
        {
            return nullptr;
        }
        IObjRW* const rw = ObjRwFromWatchable(watched);
        if (rw == nullptr)
        {
            return nullptr;
        }
        IObjInspectImpl* const impl = static_cast<IObjInspectImpl*>(rw);
        CBase const* const base = impl;
        return base->Cobject();
    }

    // FUN_004104c0 (cdecl) -- clamp to 0..255.
    int ClampByte(int value)
    {
        if (value < 0)
        {
            return 0;
        }
        if (value > 0xff)
        {
            return 0xff;
        }
        return value;
    }

    // The product of an 8-bit integer and a float is exact in double, and ftol truncates.
    int DimChromeByte(unsigned char byte)
    {
        return (int)((double)byte * (double)VIEW_WIRE_DIM);
    }
} // namespace

// =============================================================================================
// HUDInstanceBounds
// =============================================================================================

Vector* HUDInverseTransformPoint(Transform const* xform, Vector* out, Vector const* in)
{
    // FUN_004e6880.
    Vector local;
    HUDTargetMath()->InverseTransform(local, *xform, *in);
    *out = local;
    return out;
}

HUDInstanceBounds::HUDInstanceBounds(InstanceIndex instance, Transform const* xform,
                                       bool includeShieldParts)
{
    // FUN_004e65d0: the root part's sphere.
    float radius = 0.0f;
    Vector center;
    DALib::g_Engine->GetInstanceExtent(instance, 0, &radius, &center);
    Transform const* const instanceXform = InstanceTransform(instance);
    Vector world;
    HUDTargetMath()->TransformXform(world, *instanceXform, center);
    center = world;

    // Retail calls InverseTransform twice, once for Min and once for Max.
    Vector local;
    HUDTargetMath()->InverseTransform(local, *xform, center);
    m_Min.x = local.x - radius;
    m_Min.y = local.y - radius;
    m_Min.z = local.z - radius;

    HUDTargetMath()->InverseTransform(local, *xform, center);
    m_Max.x = local.x + radius;
    m_Max.y = local.y + radius;
    m_Max.z = local.z + radius;

    ExpandChildren(instance, xform, includeShieldParts);
}

Vector* HUDInstanceBounds::GetCenter(Vector* out) const
{
    // FUN_004e6580 (DAT_005c75e0 = 0.5f).
    out->x = (m_Min.x + m_Max.x) * 0.5f;
    out->y = (m_Min.y + m_Max.y) * 0.5f;
    out->z = (m_Min.z + m_Max.z) * 0.5f;
    return out;
}

void HUDInstanceBounds::ExpandChildren(InstanceIndex instance, Transform const* xform,
                                        bool includeShieldParts)
{
    // FUN_004e69c0.
    InstanceIndex child = DALib::g_Engine->GetRelatedInstance(instance, 1, INVALID_INSTANCE_INDEX);
    while (child != INVALID_INSTANCE_INDEX)
    {
        if (includeShieldParts || !IsShieldPart(child))
        {
            Vector center;
            float const radius = GetPartSphere(child, &center);

            // Min: a component moves only when strictly below.
            Vector local;
            HUDInverseTransformPoint(xform, &local, &center);
            Vector low;
            low.x = local.x - radius;
            low.y = local.y - radius;
            low.z = local.z - radius;
            if (low.x < m_Min.x)
            {
                m_Min.x = low.x;
            }
            if (low.y < m_Min.y)
            {
                m_Min.y = low.y;
            }
            if (low.z < m_Min.z)
            {
                m_Min.z = low.z;
            }

            // Max: the transform again; a component moves only when strictly above.
            HUDInverseTransformPoint(xform, &local, &center);
            Vector high;
            high.x = local.x + radius;
            high.y = local.y + radius;
            high.z = local.z + radius;
            if (high.x > m_Max.x)
            {
                m_Max.x = high.x;
            }
            if (high.y > m_Max.y)
            {
                m_Max.y = high.y;
            }
            if (high.z > m_Max.z)
            {
                m_Max.z = high.z;
            }

            ExpandChildren(child, xform, includeShieldParts);
        }
        child = DALib::g_Engine->GetRelatedInstance(instance, 1, child);
    }
}

float HUDInstanceBounds::GetPartSphere(InstanceIndex instance, Vector* outCenter) const
{
    // FUN_004e68d0.
    float radius = 0.0f;
    DALib::g_Engine->GetInstanceExtent(instance, 0, &radius, outCenter);
    Transform const* const xform = InstanceTransform(instance);
    Vector world;
    HUDTargetMath()->TransformXform(world, *xform, *outCenter);
    *outCenter = world;
    return radius;
}

bool HUDInstanceBounds::IsShieldPart(InstanceIndex instance) const
{
    // FUN_004e6960: the instance's user data is its CObject; retail inlines inst_to_part and
    // is_shield_part over the +0x68..+0x6c part map (no null test on the user data).
    CObject const* const object = static_cast<CObject const*>(
        DALib::g_Engine->GetInstanceUserData(instance));
    long const engineInst = instance;
    return object->IsShieldPart(object->InstToPart(engineInst));
}

// =============================================================================================
// HUDSpherePick
// =============================================================================================

HUDSpherePick::HUDSpherePick(unsigned char flag)
    : m_HitCount(0)
{
    // FUN_00422ba0.
    m_BestKey = 0.0f;
    m_Field50 = -1;
    m_Field4c = flag;
}

void HUDSpherePick::Setup(Vector const* from, Vector const* to)
{
    // FUN_00422bc0: one reciprocal of the double-precision length, then each component scaled.
    m_Origin = *from;
    m_Dir.x = to->x - m_Origin.x;
    m_Dir.y = to->y - m_Origin.y;
    m_Dir.z = to->z - m_Origin.z;
    double const inverse = 1.0 / sqrt((double)m_Dir.x * m_Dir.x +
                                      (double)m_Dir.y * m_Dir.y +
                                      (double)m_Dir.z * m_Dir.z);
    m_Dir.x = (float)(inverse * m_Dir.x);
    m_Dir.y = (float)(inverse * m_Dir.y);
    m_Dir.z = (float)(inverse * m_Dir.z);
    m_Field18 = -1.0f;
    m_HitCount = 0;
    m_Field50 = -1;
    m_BestKey = 0.0f;
}

float HUDRaySphereClosest(Vector const* origin, Vector const* dir, Vector const* center,
                          float radius, Vector* outRay, Vector* outSurface,
                          Transform const* xform)
{
    // FUN_00422c70.
    if (g_HUDPickMath == nullptr)
    {
        g_HUDPickMath = Acquire3DMathEngine();
    }
    Vector world;
    g_HUDPickMath->TransformXform(world, *xform, *center);

    Vector toCenter;
    toCenter.x = world.x - origin->x;
    toCenter.y = world.y - origin->y;
    toCenter.z = world.z - origin->z;

    // t = V.D summed x, z, y, in retail's order.
    float const along = toCenter.x * dir->x + toCenter.z * dir->z + toCenter.y * dir->y;
    float cosine = 1.0f;
    if (along < 0.0f)
    {
        *outRay = *origin;
    }
    else
    {
        outRay->x = along * dir->x + origin->x;
        outRay->y = along * dir->y + origin->y;
        outRay->z = along * dir->z + origin->z;
        cosine = along / sqrtf(toCenter.z * toCenter.z + toCenter.y * toCenter.y +
                               toCenter.x * toCenter.x);
    }

    Vector gap;
    gap.x = outRay->x - world.x;
    gap.y = outRay->y - world.y;
    gap.z = outRay->z - world.z;
    float const distance = sqrtf(gap.z * gap.z + gap.y * gap.y + gap.x * gap.x);
    float const scale = radius / distance;
    outSurface->x = world.x + gap.x * scale;
    outSurface->y = world.y + gap.y * scale;
    outSurface->z = world.z + gap.z * scale;

    // The ray point snaps to the surface only when inside.
    if (distance < radius)
    {
        *outRay = *outSurface;
    }
    return cosine;
}

bool HUDSpherePick::Test(InstanceIndex instance, float slack)
{
    // FUN_00422e30: every child first.
    bool hit = false;
    InstanceIndex child = DALib::g_Engine->GetRelatedInstance(instance, 1, INVALID_INSTANCE_INDEX);
    while (child != INVALID_INSTANCE_INDEX)
    {
        if (Test(child, slack))
        {
            hit = true;
        }
        child = DALib::g_Engine->GetRelatedInstance(instance, 1, child);
    }

    // Then this instance's extent-flag-1 sphere.
    float radius;
    Vector center;
    DALib::g_Engine->GetInstanceExtent(instance, 1, &radius, &center);
    Transform const* const xform = InstanceTransform(instance);
    Vector rayPoint;
    Vector surfacePoint;
    float const cosine = HUDRaySphereClosest(&m_Origin, &m_Dir, &center, radius, &rayPoint,
                                             &surfacePoint, xform);

    // Compared against a double 0.5; only a cosine strictly above goes on (NaN stops).
    if (!(cosine > 0.5))
    {
        return hit;
    }
    float const key = -cosine;
    float const dx = rayPoint.x - surfacePoint.x;
    float const dy = rayPoint.y - surfacePoint.y;
    float const dz = rayPoint.z - surfacePoint.z;
    float const gap = sqrtf(dx * dx + dz * dz + dy * dy);
    // NaN stops here too.
    if (!(gap <= slack))
    {
        return hit;
    }
    // A later hit must be strictly better.
    if (m_HitCount != 0 && !(key < m_BestKey))
    {
        return hit;
    }
    m_BestKey = key;
    m_HitPoint = rayPoint;
    m_HitSurface = surfacePoint;
    ++m_HitCount;
    return true;
}

// =============================================================================================
// Free helpers
// =============================================================================================

bool HUDIsMousePickBlocked()
{
    // FUN_0045a740.
    if (g_NNScreenUp)
    {
        return true;
    }
    if (GetClientMouseCursorDrawFlag() == 0)
    {
        return true;
    }
    if (IsClientServerTickPaused())
    {
        return true;
    }
    if (IsClientLocationInTransition()) // DAT_00668761
    {
        return true;
    }
    // Docked (FUN_004c4810).
    if ((GetPlayerBaseIDRetail() & 0x3fffffff) != 0)
    {
        return false;
    }
    return GetPlayerObjRW() == nullptr;
}

unsigned HUDCollisionGroupTypeIDs(unsigned collisionGroupType)
{
    // FUN_0045a7c0.
    for (int index = 0; index < 0x15; ++index)
    {
        if (g_CollisionTypeIDs[index].type == collisionGroupType)
        {
            return g_CollisionTypeIDs[index].ids;
        }
    }
    return 0;
}

unsigned long* HUDDamageColorARGB(unsigned long* outARGB, float damage)
{
    // FUN_0045a1a0. A NaN Damage skips the first two bands and takes the third.
    if (damage < 0.25f)
    {
        memcpy(outARGB, g_HUDChromeColorRGBA, sizeof(g_HUDChromeColorRGBA)); // DAT_00679bb4
        return outARGB;
    }
    if (damage < 0.5f)
    {
        *outARGB = 0xff4080ff; // bytes ff, 80, 40, ff
        return outARGB;
    }
    if (!(damage > 0.75f))
    {
        *outARGB = 0xff4040ff; // bytes ff, 40, 40, ff
        return outARGB;
    }

    // The pulse phase is rounded to float, then flipped by the direction byte; R = ftol(255 * t)
    // and G = ftol(R * t) are computed in double.
    float const phase = NNUIPulsePhaseNorm();
    double const level = (NNUIPulseDirection() != 0) ? 1.0 - (double)phase
                                                      : (double)phase;
    unsigned char const red = (unsigned char)(int)(255.0 * level);
    unsigned char const green =
        (unsigned char)(int)((double)red * level);
    *outARGB = 0xff000000 | ((unsigned long)green << 16) |
               ((unsigned long)green << 8) | (unsigned long)red;
    return outARGB;
}

int* HUDProjectScreenRect(int* outRect4, Vector const* a, Vector const* b)
{
    // FUN_004c71b0. Retail's Project outputs x / y / z and the rectangle's fallback values share
    // four stack dwords; Project writes nothing when it fails, so a failed corner takes raw
    // stack bits (left / top from the x / y slots, right / bottom from the z slot and a dword
    // nothing writes). The port gives a failed corner 0, 0 instead. The HUD's own points (z -1)
    // always project; only a modded hud.ini comm position at or behind the near plane fails.
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
    ICamera* const camera = AsCamera(Win3DGetCamera());

    int left = 0;
    int top = 0;
    if ((unsigned char)camera->Project(&x, &y, &z, a) != 0)
    {
        left = (int)x;
        top = (int)y;
    }

    int right = 0;
    int bottom = 0;
    if ((unsigned char)camera->Project(&x, &y, &z, b) != 0)
    {
        right = (int)x;
        bottom = (int)y;
    }

    outRect4[0] = left;
    outRect4[1] = top;
    outRect4[2] = right;
    outRect4[3] = bottom;
    return outRect4;
}

Vector* HUDTransformPoint(Transform const* xform, Vector* out, Vector const* in)
{
    // FUN_004e7090.
    Vector result;
    HUDTargetMath()->TransformXform(result, *xform, *in);
    *out = result;
    return out;
}

CShip* HUDShipOfObjRw(IObjRW* objRw)
{
    // FUN_00543320.
    if (objRw == nullptr)
    {
        return nullptr;
    }
    IObjInspectImpl* const impl = static_cast<IObjInspectImpl*>(objRw);
    CBase* const base = impl;
    if (base == nullptr)
    {
        return nullptr;
    }
    CObject* const object = base->Cobject();
    if (object == nullptr)
    {
        return nullptr;
    }
    if (!IsObjectClass(object, CObject::CLASS_SHIP))
    {
        return nullptr;
    }
    return static_cast<CShip*>(object);
}

// Helpers local to this file.
namespace
{
    // The inlined `IObjRW + 0xc (CBase) -> +4 (Object)` chain of FUN_0045a4e0, null anywhere
    // -> null.
    CObject* HUDCObjectOf(IObjInspectImpl* impl)
    {
        if (impl == nullptr)
        {
            return nullptr;
        }
        CBase* const base = impl;
        if (base == nullptr)
        {
            return nullptr;
        }
        return base->Cobject();
    }

    // CShip::GroupId (+0x1b4), the multiplayer group id, read from a CObject with no class test.
    unsigned HUDShipGroupID(CObject const* ship)
    {
        return static_cast<CShip const*>(ship)->GetGroupID();
    }
} // namespace

bool HUDIsUnvisitedSolar(CSimple const* object)
{
    // FUN_004d4c70. A watch-listed client object of a matching type is known.
    CClientGameobj* const gameobj = ClientObjDB_FindObject(object->GetID(), 0); // FUN_005416c0
    if (gameobj != nullptr)
    {
        unsigned type = 0;
        gameobj->GetType(type); // vt+0x88; the return value is not looked at
        if ((type & (OBJ_SOLAR_NO_WAYPOINT_MASK | OBJ_SHIP_MASK | OBJ_LOOT)) != 0 && gameobj->GetWatchListed() != 0)
            return false;
    }
    if (!IsObjectClass(object, CObject::CLASS_SOLAR))
        return false;
    // The solar's own visit byte OR the visit-map flags (zero when the id has no entry:
    // FUN_004c4da0 leaves the pre-cleared byte alone); bit 0 means visited.
    unsigned char const ownVisit = static_cast<CSolar const*>(object)->GetVisitValue();
    unsigned char mapFlags = 0;
    GetPlayerVisitFlagsRetail(object->GetID(), &mapFlags, 0, 0);
    return ((mapFlags | ownVisit) & 1) == 0;
}

unsigned char HUDObjectVisitFlags(CObject const* object)
{
    // FUN_004d4d00.
    if (object == nullptr)
        return 1;
    if (!IsObjectClass(object, CObject::CLASS_SOLAR))
        return 1;
    CSolar const* const solar = static_cast<CSolar const*>(object);
    unsigned char const ownVisit = solar->GetVisitValue();
    unsigned char mapFlags = 0;
    GetPlayerVisitFlagsRetail(solar->GetID(), &mapFlags, 0, 0);
    return (unsigned char)(mapFlags | ownVisit);
}

unsigned HUDObjectTypeIDs(CSimple const* object)
{
    // FUN_004d4d50.
    unsigned const bits = object->GetType();
    if ((bits & OBJ_MOON) != 0)
        return 0x4a0;
    if ((bits & OBJ_PLANET) != 0)
        return 0x4a1;
    if ((bits & OBJ_SUN) != 0)
        return 0x4a2;
    if ((bits & (OBJ_SATELLITE | OBJ_MISSION_SATELLITE)) != 0)
        return 0x4a3;
    if ((bits & OBJ_JUMP_GATE) != 0)
        return 0x4a4;
    if ((bits & OBJ_TRADELANE_RING) != 0)
        return 0x4a5;
    if ((bits & OBJ_STATION) != 0)
        return 0x4a6;
    return 0x4a7;
}

CI3DMathEngine* g_HUDObjectsMath = nullptr;

// Helpers local to this file.
namespace
{
    // DAT_00674b80 / DAT_00674b84 (.data, zero at load; only FUN_004e8100 touches them): the
    // last docking-ring owner base FUN_004e8100 resolved and the ids_name it found for it.
    unsigned g_CaptionOwnerBaseID = 0;
    unsigned g_CaptionOwnerIDsName = 0;

    // The copy every FUN_004e8100 / FUN_005472d0 exit ends with. The reserve is FUN_004142a0
    // (HUDWideText::Reserve, FontString.cpp), which retail inlines.
    void HUDWideTextAssign(HUDWideText* out, wchar_t const* source, size_t length)
    {
        out->Reserve((unsigned)(length + 1));
        wcsncpy(out->m_Text, source, length);
        out->m_Text[length] = 0;
    }

    // FUN_004e8100's exits: the caption built in g_NNTextScratchB goes to Out, true.
    bool HUDCaptionFinish(HUDWideText* out)
    {
        HUDWideTextAssign(out, g_NNTextScratchB, wcslen(g_NNTextScratchB));
        return true;
    }

    // The system's strid_name (ISystem slot 3) and ids 0x561 when the player's system resolves,
    // then the nav-map sector of the object. Retail passes the capacity to FUN_0048dc10 as a
    // third argument it never reads.
    void HUDCaptionAppendLocation(CSimple const* object)
    {
        Universe::ISystem const* const system =
            Universe::GetSystem(GetPlayerStarSystemIDRetail()); // FUN_004c4830
        if (system != nullptr)
        {
            GetIDsStringWWithRawFallback((unsigned)system->GetStridName(),
                                         g_NNTextScratchA, g_NNTextScratchCapacity);
            wcscat(g_NNTextScratchB, g_NNTextScratchA);
            GetIDsStringWWithRawFallback(IDS_SYSTEM_COMMA, g_NNTextScratchA, g_NNTextScratchCapacity);
            wcscat(g_NNTextScratchB, g_NNTextScratchA);
        }
        NavMapSectorName(&object->GetPosition(), g_NNTextScratchA); // FUN_0048dc10
        wcscat(g_NNTextScratchB, g_NNTextScratchA);
    }

    // " (%d)" (u" (%d)" 0x005cfb88) for a loot object ((class & 0x803) == 0x803) of more than one unit (CLoot +0xf0).
    void HUDCaptionAppendLootCount(CSimple const* object)
    {
        if (!IsObjectClass(object, CObject::CLASS_LOOT))
        {
            return;
        }
        unsigned const units = static_cast<CLoot const*>(object)->GetUnits();
        if (units <= 1)
        {
            return;
        }
        wchar_t count[0x80];
        swprintf(count, 0x80, L" (%d)", (int)units);
        wcscat(g_NNTextScratchB, count);
    }

    // "\n" is 0x005d0254.
    bool HUDCaptionLocationTail(CSimple const* object, HUDWideText* out, int mode)
    {
        if (mode == CAPTION_NAME_AND_LOCATION)
        {
            wcscat(g_NNTextScratchB, L"\n");
            HUDCaptionAppendLocation(object);
        }
        else if (mode == CAPTION_LOCATION)
        {
            HUDCaptionAppendLocation(object);
        }
        return HUDCaptionFinish(out);
    }

    // An object that is not a CEqObj, and (a second retail copy) a CEqObj without a faction:
    // the ids_name as the name line; a loot-type object (TypeBits == 0x10000000) answers only
    // in Mode 0 / 2 and takes the unit count instead of a location.
    bool HUDCaptionPlain(CSimple const* object, unsigned name, unsigned typeBits,
                         HUDWideText* out, int mode)
    {
        if (mode == CAPTION_NAME || mode == CAPTION_NAME_AND_LOCATION)
        {
            GetIDsStringWWithRawFallback(name, g_NNTextScratchB, g_NNTextScratchCapacity);
        }
        if (typeBits != OBJ_LOOT)
        {
            return HUDCaptionLocationTail(object, out, mode);
        }
        if (mode != CAPTION_NAME && mode != CAPTION_NAME_AND_LOCATION)
        {
            return false;
        }
        HUDCaptionAppendLootCount(object);
        return HUDCaptionFinish(out);
    }
} // namespace

unsigned GetObjectIDsName(CObject const* object)
{
    // FUN_005472a0 (cdecl).
    if (object == nullptr)
    {
        return 0;
    }
    if (IsObjectClass(object, CObject::CLASS_SHIP))
    {
        // No null test on Archetype, as retail.
        return (unsigned)object->GetArchetype()->m_IDsName;
    }
    return static_cast<CSimple const*>(object)->GetName();
}

unsigned GetShipPilotName(CObject const* object, HUDWideText* out)
{
    // FUN_005472d0. Out = "" (DAT_005c8ce0) first.
    wchar_t const* const empty = L"";
    HUDWideTextAssign(out, empty, wcslen(empty));
    if (object != nullptr && IsObjectClass(object, CObject::CLASS_SHIP))
    {
        wchar_t const* const pilot = static_cast<CShip const*>(object)->GetPilotName();
        if (pilot != nullptr)
        {
            HUDWideTextAssign(out, pilot, wcslen(pilot));
        }
        else
        {
            if (out->m_Text == nullptr)
            {
                return 0;
            }
            if (out->m_Text[0] != 0)
            {
                out->m_Text[0] = 0;
            }
        }
    }
    if (out->m_Text == nullptr)
    {
        return 0;
    }
    return (unsigned)wcslen(out->m_Text);
}

void NavMapSectorName(Vector const* pos, wchar_t* out)
{
    // FUN_0048dc10.
    float scale = 1.0f;
    Universe::ISystem const* const system =
        Universe::GetSystem(GetPlayerStarSystemIDRetail()); // FUN_004c4830
    if (system != nullptr)
    {
        scale = system->GetNavMapScale();
    }
    float const rowCoord = scale * pos->z + 2700.0f; // DAT_005d2ef4
    float const columnCoord = scale * pos->x;
    wchar_t format[0x40];
    GetIDsStringWWithRawFallback(IDS_SECTOR_FORMAT, format, 0x40);

    // The first band (from -99999, DAT_005d2ef0, step 33333, DAT_005d2eec) the coordinate lies
    // below, capped at 8; equal and NaN step on.
    int row = 0;
    float bound = -99999.0f;
    for (row = 0; row < 8; ++row)
    {
        if (rowCoord < bound)
        {
            break;
        }
        bound += 33333.0f;
    }
    int column = 0;
    bound = -99999.0f;
    for (column = 0; column < 8; ++column)
    {
        if (columnCoord < bound)
        {
            break;
        }
        bound += 33333.0f;
    }

    // The legacy unbounded swprintf of msvcrt, as retail (no bound on Out).
    wchar_t rowText[0x10];
    wchar_t columnText[0x10];
    GetIDsStringWWithRawFallback(0x515 + row, rowText, 0x10);
    GetIDsStringWWithRawFallback(0x506 + column, columnText, 0x10);
    _swprintf(out, format, rowText, columnText);
}

unsigned HUDObjectKindIDs(unsigned typeBits)
{
    // FUN_004e8060.
    if ((typeBits & OBJ_MOON) != 0)
        return 0x563;
    if ((typeBits & OBJ_PLANET) != 0)
        return 0x44b;
    if ((typeBits & OBJ_SUN) != 0)
        return 0x564;
    if ((typeBits & OBJ_BLACKHOLE) != 0)
        return 0x565;
    if ((typeBits & (OBJ_SATELLITE | OBJ_MISSION_SATELLITE)) != 0)
        return 0x566;
    if ((typeBits & OBJ_DOCKING_RING) != 0)
        return 0x567;
    if ((typeBits & OBJ_JUMP_GATE) != 0)
        return 0x568;
    if ((typeBits & OBJ_TRADELANE_RING) != 0)
        return 0x4fa;
    if ((typeBits & OBJ_STATION) != 0)
        return 0x44c;
    if ((typeBits & OBJ_WAYPOINT) != 0)
        return 0x442;
    if ((typeBits & OBJ_AIRLOCK_GATE) != 0)
        return 0x56a;
    if ((typeBits & OBJ_JUMP_HOLE) != 0)
        return 0x56b;
    if ((typeBits & OBJ_WEAPONS_PLATFORM) != 0)
        return 0x56c;
    return (typeBits & OBJ_DESTROYABLE_DEPOT) != 0 ? 0x56du : 0u;
}

bool HUDTradelaneCaption(CSimple const* object, wchar_t* out, int capacity)
{
    // FUN_004e8d30.
    CSolar const* ring = nullptr;
    if (object != nullptr && IsObjectClass(object, CObject::CLASS_SOLAR))
    {
        ring = static_cast<CSolar const*>(object);
    }
    IObjRW* const player = GetPlayerObjRW(); // FUN_0054baf0
    if (player == nullptr || ring == nullptr)
    {
        return false;
    }

    // The ring's -z axis (its orientation, +0x08, times (0, 0, -1)), normalised, and the plane
    // offset -(n . ring position).
    Matrix const orientation = object->GetOrientation();
    Vector const back = {0.0f, 0.0f, -1.0f};
    if (g_HUDObjectsMath == nullptr)
    {
        g_HUDObjectsMath = Acquire3DMathEngine(); // FUN_005b73e0
    }
    Vector axis;
    g_HUDObjectsMath->TransformMatrix(axis, orientation, back); // vt+0x2c
    // Inline, not FUN_00410190: the reciprocal stays in double. X and Y are rounded to float;
    // Z is too, but the unrounded product feeds the plane offset.
    double const inverse = 1.0 / sqrt((double)axis.x * axis.x +
                                      (double)axis.y * axis.y +
                                      (double)axis.z * axis.z);
    float const normalX = (float)(axis.x * inverse);
    float const normalY = (float)(axis.y * inverse);
    double const normalZExact = inverse * axis.z;
    float const normalZ = (float)normalZExact;
    Vector const& ringPos = object->GetPosition();
    float const planeOffset = (float)(
        -(normalZExact * ringPos.z + (double)normalY * ringPos.y +
          (double)normalX * ringPos.x));

    // The player's side of that plane.
    Vector const playerPos = player->GetPosition();
    bool const swapFlag =
        (playerPos.z * normalZ + playerPos.y * normalY + playerPos.x * normalX) + planeOffset >
        0.0f;

    // Follow PrevRing (+0x1d8) to the first ring of the lane.
    CSolar const* head = ring;
    while (head->GetPrevTradeRing() != 0)
    {
        CObject* const next = HUDCObjectOf(ClientObjDB_FindObject(head->GetPrevTradeRing(), 0));
        if (next == nullptr || !IsObjectClass(next, CObject::CLASS_SOLAR))
        {
            return false;
        }
        head = static_cast<CSolar const*>(next);
    }
    unsigned first = head->GetTradelaneSpaceName();

    // And NextRing (+0x1dc) to the last.
    CSolar const* tail = ring;
    while (tail->GetNextTradeRing() != 0)
    {
        CObject* const next = HUDCObjectOf(ClientObjDB_FindObject(tail->GetNextTradeRing(), 0));
        if (next == nullptr || !IsObjectClass(next, CObject::CLASS_SOLAR))
        {
            return false;
        }
        tail = static_cast<CSolar const*>(next);
    }
    unsigned second = tail->GetTradelaneSpaceName();
    if (first == 0 || second == 0)
    {
        return false;
    }
    if (swapFlag)
    {
        unsigned const swap = first;
        first = second;
        second = swap;
    }

    // First "->" Second, refused when the running length (+2 for the arrow) reaches Capacity
    // (signed compare).
    wchar_t text[0x100];
    GetIDsStringWWithRawFallback(first, text, 0xff);
    int const firstLength = (int)wcslen(text) + 2;
    if (firstLength >= capacity)
    {
        return false;
    }
    wcscpy(out, text);
    wcscat(out, L"->"); // DAT_005cef58
    GetIDsStringWWithRawFallback(second, text, 0xff);
    if ((int)wcslen(text) + firstLength >= capacity)
    {
        return false;
    }
    wcscat(out, text);
    return true;
}

bool HUDBuildObjectCaption(CSimple const* object, HUDWideText* out, int mode,
                           bool factionShortName)
{
    // FUN_004e8100.
    wchar_t* const line = g_NNTextScratchB;    // DAT_0066fc60
    wchar_t* const scratch = g_NNTextScratchA; // DAT_0066dc60

    unsigned const typeBits = object->GetType();
    unsigned const name = GetObjectIDsName(object); // FUN_005472a0
    line[0] = 0;
    unsigned char watched = 0;
    CClientGameobj* const gameobj = ClientObjDB_FindObject(object->GetID(), 0); // FUN_005416c0
    if (gameobj != nullptr && (typeBits & OBJ_SOLAR_NO_WAYPOINT_MASK) != 0)
    {
        watched = gameobj->GetWatchListed();
    }

    if (((typeBits & OBJ_MISSION_SATELLITE) != 0 || watched != 0) && name != 0)
    {
        if (mode == CAPTION_NAME || mode == CAPTION_NAME_AND_LOCATION)
        {
            GetIDsStringWWithRawFallback(name, line, g_NNTextScratchCapacity);
        }
        return HUDCaptionLocationTail(object, out, mode);
    }

    // Anything but a CEqObj.
    if (!IsObjectClass(object, CObject::CLASS_EQ_OBJ))
    {
        if (name == 0)
        {
            return false;
        }
        return HUDCaptionPlain(object, name, typeBits, out, mode);
    }

    // The faction of the object's reputation instance (+0x104).
    CEqObj const* const eqObj = static_cast<CEqObj const*>(object);
    int const vibeID = (int)eqObj->GetVibe();
    unsigned affiliation = 0;
    if (Reputation::Vibe::GetAffiliation(vibeID, affiliation, false) != 0 ||
        affiliation == NO_AFFILIATION)
    {
        if (name == 0)
        {
            return false;
        }
        if ((typeBits & OBJ_SHIP_MASK) == 0)
        {
            return HUDCaptionPlain(object, name, typeBits, out, mode);
        }
        if (mode != CAPTION_LOCATION && mode != CAPTION_NAME_AND_LOCATION)
        {
            return false;
        }
        // A player's display name, when the instance has one, is the whole caption. Retail
        // points GetName's out argument at the Name slot (+0x4c); GetName always writes it on
        // success, so the initial value is never read.
        FmtStr name1;
        FmtStr name2;
        wchar_t const* displayName = nullptr;
        if (Reputation::Vibe::GetName(vibeID, name1, name2, displayName) == 0 &&
            eqObj->GetOwnerPlayer() != 0 && displayName != nullptr)
        {
            HUDWideTextAssign(out, displayName, wcslen(displayName));
            return true;
        }
        return false;
    }

    unsigned const shortName = Reputation::GetShortName(affiliation);
    if ((typeBits & OBJ_SHIP_MASK) != 0)
    {
        // The instance's two FmtStr names.
        FmtStr name1;
        FmtStr name2;
        wchar_t const* displayName = nullptr; // GetName writes it on success
        if (Reputation::Vibe::GetName(vibeID, name1, name2, displayName) == 0)
        {
            bool const noName1 = name1.m_MadLibID == 0;
            if (mode == CAPTION_NAME || mode == CAPTION_NAME_AND_LOCATION)
            {
                if (!noName1)
                {
                    name1.Sprintf(line, g_NNTextScratchCapacity); // FUN_0041c970
                }
                if (mode == CAPTION_NAME_AND_LOCATION && !noName1)
                {
                    wcscat(line, L"\n");
                }
            }
            if (mode == CAPTION_LOCATION || mode == CAPTION_NAME_AND_LOCATION)
            {
                if (eqObj->GetOwnerPlayer() != 0 && displayName != nullptr)
                {
                    wcscat(line, displayName);
                }
                else
                {
                    if (noName1 && shortName != 0 && shortName != 0xffffffff &&
                        factionShortName)
                    {
                        wchar_t shortObject[0x80];
                        if (GetIDsStringWWithRawFallback(shortName, shortObject, 0x80) == 0)
                        {
                            shortObject[0] = 0;
                        }
                        if (wcslen(shortObject) > 1 || shortObject[0] != L' ')
                        {
                            wcscat(line, shortObject);
                            wcscat(line, L" - "); // DAT_005d01f4
                        }
                    }
                    name2.Sprintf(scratch, g_NNTextScratchCapacity); // FUN_0041c970
                    wcscat(line, scratch);
                }
            }
            return HUDCaptionFinish(out);
        }
    }

    // Docked at a base (+0x160) with a faction short name: the short name + ids 0x562 as the
    // name line, the ids_name as the location line.
    if (eqObj->GetBase() != 0 && shortName != 0)
    {
        if (mode == CAPTION_NAME || mode == CAPTION_NAME_AND_LOCATION)
        {
            GetIDsStringWWithRawFallback(shortName, line, g_NNTextScratchCapacity);
            GetIDsStringWWithRawFallback(IDS_BASE_SUFFIX, scratch, g_NNTextScratchCapacity);
            wcscat(line, scratch);
            if (mode == CAPTION_NAME_AND_LOCATION)
            {
                wcscat(line, L"\n");
            }
        }
        if (mode == CAPTION_LOCATION || mode == CAPTION_NAME_AND_LOCATION)
        {
            GetIDsStringWWithRawFallback(name, scratch, g_NNTextScratchCapacity);
            wcscat(line, scratch);
        }
        return HUDCaptionFinish(out);
    }

    // The object-kind ids, else the ids_name, as the second word.
    unsigned const kindIDs = HUDObjectKindIDs(typeBits);
    unsigned const secondIDs = kindIDs != 0 ? kindIDs : name;
    if (mode == CAPTION_NAME || mode == CAPTION_NAME_AND_LOCATION)
    {
        // The first word is the faction short name, or for TypeBits
        // 0x20 the ids_name of the solar whose client gameobj owns the base at +0x164 (bucket 2
        // walked through get_base, slot 35; the owner through cobject, slot 84), cached.
        unsigned firstIDs = shortName;
        if ((typeBits & OBJ_DOCKING_RING) != 0)
        {
            unsigned const ownerBase = eqObj->GetDockTarget();
            if (ownerBase != 0)
            {
                if (ownerBase == g_CaptionOwnerBaseID)
                {
                    firstIDs = g_CaptionOwnerIDsName;
                }
                else
                {
                    CClientGameobj* scan = nullptr;
                    for (;;)
                    {
                        int kind = (int)ClientGameobjKind::SOLAR; // re-stored every pass, as retail
                        scan = scan != nullptr ? scan->GetListNext() : ClientObjDB_GetKindHead(&kind);
                        if (scan == nullptr)
                        {
                            break;
                        }
                        // Retail reuses the short-name stack slot for this; the short name
                        // is already held elsewhere and the slot is not read again.
                        unsigned base = 0;
                        scan->GetBase(base);
                        if (base != ownerBase)
                        {
                            continue;
                        }
                        CObject const* const owner = scan->Cobject();
                        if (owner != nullptr &&
                            IsObjectClass(owner, CObject::CLASS_SIMPLE))
                        {
                            firstIDs = GetObjectIDsName(owner);
                            g_CaptionOwnerBaseID = ownerBase;
                            g_CaptionOwnerIDsName = firstIDs;
                        }
                        break;
                    }
                }
            }
        }
        GetIDsStringWWithRawFallback(firstIDs, line, g_NNTextScratchCapacity);
        GetIDsStringWWithRawFallback(secondIDs, scratch, g_NNTextScratchCapacity);
        wcscat(line, L" "); // DAT_005cef90
        wcscat(line, scratch);
    }

    // A loot-type object answers only in Mode 0 / 2, with its count.
    if (typeBits == OBJ_LOOT)
    {
        if (mode != CAPTION_NAME && mode != CAPTION_NAME_AND_LOCATION)
        {
            return false;
        }
        HUDCaptionAppendLootCount(object);
        return HUDCaptionFinish(out);
    }

    if (mode == CAPTION_NAME_AND_LOCATION)
    {
        wcscat(line, L"\n");
    }
    else if (mode != CAPTION_LOCATION)
    {
        return HUDCaptionFinish(out);
    }

    // A trade-lane ring (TypeBits bit 7) with an "A->B" caption.
    if ((typeBits & OBJ_TRADELANE_RING) != 0 &&
        HUDTradelaneCaption(object, scratch, g_NNTextScratchCapacity))
    {
        wcscat(line, scratch);
        return HUDCaptionFinish(out);
    }
    if ((typeBits & (OBJ_JUMP_GATE | OBJ_TRADELANE_RING | OBJ_JUMP_HOLE)) != 0)
    {
        GetIDsStringWWithRawFallback(name, scratch, g_NNTextScratchCapacity);
        wcscat(line, scratch);
        return HUDCaptionFinish(out);
    }
    HUDCaptionAppendLocation(object);
    return HUDCaptionFinish(out);
}

void HUDReputationColor(unsigned long* outARGB, IObjRW* player, IObjRW* other)
{
    // FUN_0045a4e0.
    if (other == nullptr || player == nullptr)
    {
        *outARGB = g_NNPaletteWhite;
        return;
    }

    CClientGameobj* const gameobj = ClientObjDB_FindObject(other->GetID(), 1);
    if (gameobj != nullptr)
    {
        // Ship gameobj byte +0x18c bit 2 (bucket 1 holds ships only): a pending trade request.
        // FUN_005a61c0 (IClientImpl.cpp, RequestTrade) sets it and FUN_005a6200 clears it.
        if ((static_cast<CClientShipGameobj*>(gameobj)->GetShipFlags() & SHIP_FLAG_TRADE_REQUEST) != 0)
        {
            *outARGB = g_NNPalettePurple;
            return;
        }
        // A player ship with a non-zero group id that the player's ship shares.
        if (gameobj->IsPlayer())
        {
            CObject* const object = HUDCObjectOf(gameobj);
            if (object != nullptr && IsObjectClass(object, CObject::CLASS_SHIP) &&
                HUDShipGroupID(object) != 0)
            {
                IObjRW* const playerRw = GetPlayerObjRW();
                if (playerRw != nullptr)
                {
                    // A player object that is not a ship gives null and retail reads
                    // [0 + 0x1b4]; the player in space is always a ship, and the port keeps
                    // that read unguarded, as retail does.
                    CObject* playerShip = HUDCObjectOf(static_cast<IObjInspectImpl*>(playerRw));
                    if (playerShip != nullptr &&
                        !IsObjectClass(playerShip, CObject::CLASS_SHIP))
                    {
                        playerShip = nullptr;
                    }
                    if (HUDShipGroupID(playerShip) == HUDShipGroupID(object))
                    {
                        *outARGB = g_NNPalettePink;
                        return;
                    }
                }
            }
        }
    }

    // Other's attitude towards the player (vt+0x68); a failed query is white.
    float attitude = 0.0f;
    if (other->GetAttitudeTowards(attitude, player) != 0)
    {
        *outARGB = g_NNPaletteWhite;
        return;
    }
    if (attitude <= -0.6f)
    {
        *outARGB = g_NNPaletteRed;
        return;
    }
    // -0.2f is DAT_005ce7f0. NaN ends white; both white exits are kept as retail spells them.
    if (attitude <= -0.2f)
    {
        *outARGB = g_NNPaletteWhite;
        return;
    }
    if (!(attitude >= 0.6f))
    {
        *outARGB = g_NNPaletteWhite;
        return;
    }
    *outARGB = g_NNPaletteGreen;
}

int HUDReputationBand(float attitude)
{
    // FUN_0045a6e0. Bounds DAT_005ce7ec / DAT_005ce7f0 / DAT_005ce7f8 / DAT_005ce7f4; NaN
    // falls through to 2.
    if (attitude <= -0.6f)
        return 0;
    if (attitude <= -0.2f)
        return 1;
    if (attitude >= 0.6f)
        return 4;
    if (attitude > 0.2f)
        return 3;
    return 2;
}

// =============================================================================================
// CHUDTargetBase
// =============================================================================================

CHUDTargetBase::CHUDTargetBase()
    : m_ViewObject()
    , m_PartCache()
    , m_SubTargetPickEnabled(0)
    , m_ViewPanel(nullptr)
    , m_Expanded(0)
{
    // FUN_004e6020; the GameCamera ctor is FUN_0051b2f0.
    m_ViewCamera.Construct();
    m_SubTargetID = SUBOBJ_ID_NONE;
}

CHUDTargetBase::~CHUDTargetBase()
{
    // FUN_004da630: the camera's watcher cleared, then the part cache; the rest is member and
    // base destructors. Retail inlines `if (watched != 0) set_pointer(0)`; set_pointer is
    // protected in Common, and the same test-and-call is the body of Common's public
    // BaseWatcher::set, which the port calls.
    m_ViewCamera.ClearWatched();
    m_PartCache.Clear();
}

void CHUDTargetBase::SetViewObject(IObjRW* target)
{
    // LAB_004e6270. The client object (FUN_005416c0, kind 0) of Target's id, kept only when its
    // CObject has class bits 3 (& 3 == 3).
    IObjRW* found = nullptr;
    if (target != nullptr)
    {
        CClientGameobj* const gameobj = ClientObjDB_FindObject(target->GetID(), 0);
        found = gameobj;
        if (gameobj != nullptr)
        {
            CObject const* const object = gameobj->Cobject();
            if (object == nullptr || !IsObjectClass(object, CObject::CLASS_SIMPLE))
            {
                found = nullptr;
            }
        }
    }

    IObjRW* const current = WatchedObject(m_ViewObject);
    if (current == found)
    {
        return;
    }
    // Retail's inlined test-and-set_pointer; see the destructor for why the port calls set.
    CWatchable const* const newWatched = (found != nullptr) ? static_cast<CWatchable*>(found) : nullptr;
    m_ViewObject.Set(newWatched);
    OnViewObjectChanged();

    IObjRW* const viewed = WatchedObject(m_ViewObject);
    if (viewed == nullptr)
    {
        m_PartCache.Clear();
        return;
    }

    // Retail calls slot 4 (+0x10) get_orientation, whose body is ICF-folded with slot 3
    // get_transform -- the pointer is the object's whole Transform, and FUN_004e65d0 uses it as
    // one. The port asks for the transform by its own name.
    Transform const* const xform = &viewed->GetTransform();
    const InstanceIndex instance = viewed->GetIndex();
    HUDInstanceBounds bounds(instance, xform, false);

    Vector center;
    m_ViewCenter = *bounds.GetCenter(&center);

    // Retail stores |Max - Center| (FUN_00423b60, FUN_00410190) to m_ViewRadius and then
    // overwrites it below.
    Vector reach;
    reach.x = bounds.m_Max.x - m_ViewCenter.x;
    reach.y = bounds.m_Max.y - m_ViewCenter.y;
    reach.z = bounds.m_Max.z - m_ViewCenter.z;
    m_ViewRadius = (float)Vec3Length(&reach);

    // The X span wins only when strictly larger (NaN takes Z); * 0.5 is DAT_005c75e8, double.
    float const spanX = bounds.m_Max.x - bounds.m_Min.x;
    float const spanZ = bounds.m_Max.z - bounds.m_Min.z;
    float const span = (spanX > spanZ) ? spanX : spanZ;
    m_ViewRadius = (float)((double)span * 0.5);

    // The chrome colour DAT_00679bb4 dimmed to 70 % per byte (byte 0 clamped inline,
    // bytes 1..3 through FUN_004104c0), packed as byte3 << 24 | byte0 << 16 | byte1 << 8 | byte2.
    unsigned char const* const chrome = g_HUDChromeColorRGBA;
    unsigned const byte0 = (unsigned)ClampByte(DimChromeByte(chrome[0]));
    unsigned const byte1 = (unsigned)ClampByte(DimChromeByte(chrome[1]));
    unsigned const byte2 = (unsigned)ClampByte(DimChromeByte(chrome[2]));
    unsigned const byte3 = (unsigned)ClampByte(DimChromeByte(chrome[3]));
    unsigned const tag = (byte3 << 24) | (byte0 << 16) | (byte1 << 8) | byte2;

    // get_index again; the renderer LODs pinned to 3 while the cache is built, then put back
    // (FUN_00402580 / FUN_00405b10 / FUN_00402720).
    const InstanceIndex buildInstance = viewed->GetIndex();
    RendererLODMap savedLods;
    BindRendererLods(buildInstance, 3, &savedLods);
    m_PartCache.Build(buildInstance, tag);
    ApplyRendererDetailQueue(buildInstance, &savedLods);
    HideGroupAndEquipParts();
}

void CHUDTargetBase::ToggleExpanded()
{
    // FUN_00401e90.
}

void CHUDTargetBase::HideExpandedControls(bool /*bHide*/)
{
    // FUN_0053e4a0.
}

void CHUDTargetBase::DrawViewObject()
{
    // FUN_00401e90.
}

void CHUDTargetBase::UpdateLabels()
{
    // FUN_00401e90.
}

void CHUDTargetBase::OnViewObjectChanged()
{
    // FUN_00401e90.
}

CObject* CHUDTargetBase::GetViewCObject() const
{
    return CObjectOfWatcher(m_ViewObject);
}

void CHUDTargetBase::HideGroupAndEquipParts()
{
    // FUN_004e6160: only for a CEqObj (class & 0x103 == 0x103).
    CObject* const object = GetViewCObject();
    if (object == nullptr)
    {
        return;
    }
    if (!IsObjectClass(object, CObject::CLASS_EQ_OBJ))
    {
        return;
    }
    CEqObj* const eqObj = static_cast<CEqObj*>(object);

    // Every collision group root, without recursion; the root index is not tested against -1.
    ArchGrpTraverser groupWalk;
    ArchGroup* group = eqObj->GetMutableArchGroups().Traverse(groupWalk);
    while (group != nullptr)
    {
        m_PartCache.MarkHidden(group->GetRootIndex(), false);
        group = eqObj->GetMutableArchGroups().Traverse(groupWalk);
    }

    // Every attached equipment (mask 0x1fe0) root other than -1, with recursion.
    EquipTraverser equipWalk(ATTACHED_EQUIP_MASK);
    CEquip* equip = eqObj->GetMutableEquipManager().Traverse(equipWalk);
    while (equip != nullptr)
    {
        // vt+0x84 CAttachedEquip::GetRootIndex, called on every traversed item.
        long const root = static_cast<CAttachedEquip*>(equip)->GetRootIndex();
        if (root != -1)
        {
            m_PartCache.MarkHidden(root, true);
        }
        equip = eqObj->GetMutableEquipManager().Traverse(equipWalk);
    }
}

// Helpers local to this file.
namespace
{
    // DAT_006127b4 -- the view camera's half fov x (0x420c0000, read-only in the PE).
    float const VIEW_HALF_FOV_X = 35.0f;

    // The part tag both colouring passes build from a colour's four memory bytes.
    unsigned PackPartTag(unsigned long colour)
    {
        unsigned const byte0 = (unsigned)(colour & 0xff);
        unsigned const byte1 = (unsigned)((colour >> 8) & 0xff);
        unsigned const byte2 = (unsigned)((colour >> 16) & 0xff);
        unsigned const byte3 = (unsigned)((colour >> 24) & 0xff);
        return (byte3 << 24) | (byte0 << 16) | (byte1 << 8) | byte2;
    }

    unsigned long ChromeColourARGB()
    {
        unsigned long colour = 0;
        memcpy(&colour, g_HUDChromeColorRGBA, sizeof(g_HUDChromeColorRGBA)); // DAT_00679bb4
        return colour;
    }
} // namespace

void CHUDTargetBase::SetupViewCamera(bool fixedOrbit, float screenShift)
{
    // FUN_004e70e0. The hit box's top-left and bottom-right corners through the Win3D camera.
    Vector corner0;
    corner0.x = m_HitCenter.x - m_HitHalfWidth;
    corner0.y = m_HitCenter.y + m_HitHalfHeight;
    corner0.z = m_HitCenter.z;
    Vector corner1;
    corner1.x = m_HitCenter.x + m_HitHalfWidth;
    corner1.y = m_HitCenter.y - m_HitHalfHeight;
    corner1.z = m_HitCenter.z;
    int box[4];
    int const* const projected = HUDProjectScreenRect(box, &corner0, &corner1);
    int const left = projected[0];
    int const top = projected[1];
    int const right = projected[2];
    int const bottom = projected[3];

    // Moved ScreenShift Win3D-camera widths sideways (DAT_0067dca4 / DAT_0067dcac, the left and
    // right of that camera's viewport), then inset by an eighth of the box: its width on the
    // left and the right, its height at the top -- and its WIDTH again at the bottom (retail
    // quirk: it subtracts the width term still on the FPU stack). The products and sums stay in
    // double, as on the x87 stack.
    int const* const screen = Win3DGetCamera()->GetStoredViewport();
    double const screenWidth = (double)(screen[2] - screen[0] + 1);
    double const widthInset = (double)(right - left) * 0.125;
    double const heightInset = (double)(bottom - top) * 0.125;
    int const shiftedLeft =
        (int)(screenWidth * (double)screenShift + (double)left);
    int const shiftedRight =
        (int)(screenWidth * (double)screenShift + (double)right);
    int viewport[4];
    viewport[0] = (int)((double)shiftedLeft + widthInset);
    viewport[1] = (int)(heightInset + (double)top);
    viewport[2] = (int)((double)shiftedRight - widthInset);
    viewport[3] = (int)((double)bottom - widthInset);
    m_ViewCamera.SetViewportEx(viewport, 1);

    // DAT_00674b08 -- 1 / tan(35 degrees), computed once (bit 0 of DAT_00674b0c); the degree
    // factor 0.0174533f is DAT_005c77f4.
    static float const invTanHalfFov = (float)(
        1.0 / tan((double)VIEW_HALF_FOV_X * (double)0.0174533f));
    m_ViewCamera.SetHalfFovX(VIEW_HALF_FOV_X);

    IObjRW* const viewed = WatchedObject(m_ViewObject);
    Transform xform;
    if (!fixedOrbit)
    {
        // m_ViewRadius * 1.1 (DAT_005d8468) / tan(35) away from the object's centre.
        float const distance = (float)((double)invTanHalfFov *
                                                  (double)m_ViewRadius *
                                                  (double)1.1f);
        TransformSetIdentity(xform);

        // The HUDItem target (+0x28) when it is a ship, else null -- which retail does not test:
        // GetDirectionMatrix is handed null + 8 (EngineObject::get_transform inlined).
        CObject* ship = CObjectOfWatcher(CHUDItem::m_Target);
        if (ship != nullptr && !IsObjectClass(ship, CObject::CLASS_SHIP))
        {
            ship = nullptr;
        }
        Matrix const facing = GetDirectionMatrix(ship->GetTransform(), viewed->GetPosition());
        xform.rotation = facing;

        // Slot 4 (+0x10), ICF-folded with get_transform -- see SetViewObject.
        Transform const* const viewXform = &viewed->GetTransform();
        Vector center;
        HUDTransformPoint(viewXform, &center, &m_ViewCenter);
        float const axis[3] = {xform.rotation.e[0][2], xform.rotation.e[1][2],
                               xform.rotation.e[2][2]};
        Vector offset;
        ScaleVec3(&offset.x, axis, distance);
        // Loot (class & 0x803) stands four times as far (DAT_005cfc9c).
        CObject* const viewedObject = GetViewCObject();
        if (viewedObject != nullptr &&
            IsObjectClass(viewedObject, CObject::CLASS_LOOT))
        {
            offset.x = offset.x * 4.0f;
            offset.y = offset.y * 4.0f;
            offset.z = offset.z * 4.0f;
        }
        xform.translation.x = center.x + offset.x;
        xform.translation.y = center.y + offset.y;
        xform.translation.z = center.z + offset.z;
    }
    else
    {
        // The object's own orientation (slot 3, +0xc) with its y / z columns turned
        // by -90 degrees (the double DAT_005d8ec0 = (double)-1.57079637f): per row,
        // m1' = m1 cos + sin m2 and m2' = cos m2 - m1 sin.
        Transform const* const objectXform = &viewed->GetTransform();
        xform.rotation = objectXform->rotation;
        xform.translation = {0.0f, 0.0f, 0.0f};
        double const angle = (double)(-1.57079637f);
        double const cosValue = cos(angle);
        double const sinValue = sin(angle);
        for (int row = 0; row < 3; ++row)
        {
            double const m1 = (double)xform.rotation.e[row][1];
            double const m2 = (double)xform.rotation.e[row][2];
            xform.rotation.e[row][1] = (float)(m1 * cosValue + sinValue * m2);
            xform.rotation.e[row][2] = (float)(cosValue * m2 - m1 * sinValue);
        }

        float const distance = (float)((double)invTanHalfFov *
                                                  (double)m_ViewRadius *
                                                  (double)1.1f);
        // Slot 4 (+0x10) through DAT_00674b1c directly (FUN_004e7090 inlined).
        Transform const* const viewXform = &viewed->GetTransform();
        Vector center;
        HUDTargetMath()->TransformXform(center, *viewXform, m_ViewCenter);
        float const offsetX = xform.rotation.e[0][2] * distance;
        float const offsetY = xform.rotation.e[1][2] * distance;
        float const offsetZ = xform.rotation.e[2][2] * distance;
        xform.translation.x = center.x + offsetX;
        xform.translation.y = center.y + offsetY;
        xform.translation.z = center.z + offsetZ;
    }

    m_ViewCamera.MarkViewDirty();
    m_ViewCamera.SetWorld(xform.rotation);
    m_ViewCamera.SetWorldPos(xform.translation);
    Win3DSetViewport(AsCamera(&m_ViewCamera),
                     "E:\\FL\\Scratch\\Source\\Client\\Space\\HUD_Target_Base.cpp", 0x16b);
    Win3DApplyCameraPerspective(AsCamera(&m_ViewCamera));
    m_SubTargetPickEnabled = 1;
}

void CHUDTargetBase::ColourViewParts()
{
    // FUN_004e7070.
    m_PartCache.ClearHiddenActive();
    ColourGroupParts();
    ColourEquipParts();
}

void CHUDTargetBase::ColourGroupParts()
{
    // FUN_004e6cb0: only for a CEqObj (class & 0x103 == 0x103).
    CObject* const object = GetViewCObject();
    if (object == nullptr)
    {
        return;
    }
    if (!IsObjectClass(object, CObject::CLASS_EQ_OBJ))
    {
        return;
    }
    CEqObj* const eqObj = static_cast<CEqObj*>(object);

    ArchGrpTraverser groupWalk;
    ArchGroup* group = eqObj->GetMutableArchGroups().Traverse(groupWalk);
    while (group != nullptr)
    {
        // The chrome colour, or the damage colour while damaged.
        unsigned long colour = ChromeColourARGB();
        float const damage = 1.0f - group->GetRelativeHealth();
        if (damage > 0.0f)
        {
            unsigned long damaged = 0;
            colour = *HUDDamageColorARGB(&damaged, damage);
        }

        unsigned long const dim0 = (unsigned long)(
            ClampByte(DimChromeByte((unsigned char)colour)));
        unsigned long const dim1 = (unsigned long)(
            ClampByte(DimChromeByte((unsigned char)(colour >> 8))));
        unsigned long const dim2 = (unsigned long)(
            ClampByte(DimChromeByte((unsigned char)(colour >> 16))));
        unsigned long const dim3 = (unsigned long)(
            ClampByte(DimChromeByte((unsigned char)(colour >> 24))));
        colour = dim0 | (dim1 << 8) | (dim2 << 16) | (dim3 << 24);

        // The sub-target pulses (FUN_00561f20) unless the mouse may not pick.
        if (m_SubTargetID == group->GetID() && !HUDIsMousePickBlocked())
        {
            unsigned long pulsed = 0;
            NNUIPulseBlendFromARGB(&pulsed, colour);
            colour = pulsed;
        }

        // Re-activated without recursion; the root index is not tested against -1.
        m_PartCache.ActivatePart(group->GetRootIndex(), false,
                               PackPartTag(colour));
        group = eqObj->GetMutableArchGroups().Traverse(groupWalk);
    }
}

void CHUDTargetBase::ColourEquipParts()
{
    // FUN_004e6ec0: only for a CEqObj (class & 0x103 == 0x103).
    CObject* const object = GetViewCObject();
    if (object == nullptr)
    {
        return;
    }
    if (!IsObjectClass(object, CObject::CLASS_EQ_OBJ))
    {
        return;
    }
    CEqObj* const eqObj = static_cast<CEqObj*>(object);

    // Retail calls FUN_00548eb0 here and ignores the result.
    IsPlayerShipID(eqObj->GetID());

    EquipTraverser equipWalk(ATTACHED_EQUIP_MASK);
    CEquip* equip = eqObj->GetMutableEquipManager().Traverse(equipWalk);
    while (equip != nullptr)
    {
        unsigned long colour = g_NNPaletteBlue;
        float const damage = 1.0f - equip->GetRelativeHealth();
        if (damage > 0.0f)
        {
            unsigned long damaged = 0;
            colour = *HUDDamageColorARGB(&damaged, damage);
        }

        // A launcher that is a gun without auto_turret (Gun +0xba): amber while active, else the
        // chrome colour -- in place of the damage colour.
        if (CELauncher::Cast(equip) != nullptr)
        {
            CEGun* const gun = CEGun::Cast(equip);
            if (gun != nullptr)
            {
                Archetype::CGunArchetype const* const arch = gun->GunArch();
                if (arch != nullptr && !arch->m_AutoTurret)
                {
                    colour = equip->IsActive() ? g_NNPaletteAmber : ChromeColourARGB();
                }
            }
        }

        if (m_SubTargetID == equip->GetID() && !HUDIsMousePickBlocked())
        {
            unsigned long pulsed = 0;
            NNUIPulseBlendFromARGB(&pulsed, colour);
            colour = pulsed;
        }

        // Re-activated with recursion.
        long const root = static_cast<CAttachedEquip*>(equip)->GetRootIndex();
        if (root != -1)
        {
            m_PartCache.ActivatePart(root, true, PackPartTag(colour));
        }
        equip = eqObj->GetMutableEquipManager().Traverse(equipWalk);
    }
}

void CHUDTargetBase::UpdateSubTargetToolTip()
{
    // FUN_004e75b0.
    if (HUDIsMousePickBlocked())
    {
        m_SubTargetID = SUBOBJ_ID_NONE;
        return;
    }

    int cursorX = 0;
    int cursorY = 0;
    int cursorZ = 0;
    GetClientSoftwareCursor(&cursorX, &cursorY, &cursorZ); // DAT_00616840 / DAT_00616844
    unsigned short pickedSub = 0;
    int pickedCount = 0;
    unsigned const ids = PickSubTarget(cursorX, cursorY, &pickedSub, &pickedCount);
    if (ids == 0)
    {
        m_SubTargetID = SUBOBJ_ID_NONE;
        return;
    }
    m_SubTargetID = pickedSub;

    if (pickedCount > 1)
    {
        wchar_t name[0x40];
        if (GetIDsStringWWithRawFallback(ids, name, 0x40) == 0)
        {
            name[0] = 0;
        }
        wchar_t text[0x80];
        swprintf(text, 0x80, L"(%d) %s", pickedCount, name);

        // The hover record: key = m_SubTargetID, no tooltip id, caption = Text. Retail leaves
        // +0x48..+0x5f as stack garbage; the port zeroes them (same as WinControl::ShowToolTip).
        // The caption zeroing and FUN_004144b0 are the record's constructor.
        ToolTipHoverInfo info;
        info.m_IDsAlt = 0;
        info.m_IDs = -1;
        info.m_AuxField = 0;
        // FUN_00414280 -- clear the (still null) caption.
        if (info.m_CaptionW != nullptr && info.m_CaptionW[0] != 0)
        {
            info.m_CaptionW[0] = 0;
        }
        info.m_Live = 0;
        info.m_IDs = (int)m_SubTargetID;

        size_t const length = wcslen(text);
        unsigned const need = (unsigned)(length + 1);
        if (need > info.m_CaptionCapacity)
        {
            // FUN_004142a0
            if (info.m_CaptionW != nullptr)
            {
                info.m_CaptionW = static_cast<wchar_t*>(realloc(info.m_CaptionW, need * sizeof(wchar_t)));
            }
            else
            {
                info.m_CaptionW = static_cast<wchar_t*>(malloc(need * sizeof(wchar_t)));
                info.m_CaptionW[0] = 0;
            }
            info.m_CaptionCapacity = need;
        }
        wcsncpy(info.m_CaptionW, text, length);
        info.m_CaptionW[length] = 0;
        NNToolTipFeedHover(&info);
        return;
    }

    // One part: key = m_SubTargetID, tooltip id = the part's ids_name, no caption.
    ToolTipHoverInfo info;
    info.m_IDsAlt = 0;
    info.m_IDs = -1;
    info.m_AuxField = 0;
    info.m_Live = 0;
    info.m_IDs = (int)m_SubTargetID;
    info.m_IDsAlt = (int)ids;
    NNToolTipFeedHover(&info);
}

unsigned CHUDTargetBase::PickSubTarget(int x, int y, unsigned short* outSubID, int* outCount)
{
    // FUN_004e79f0.
    *outSubID = 0;
    *outCount = 0;
    if (m_SubTargetPickEnabled == 0)
    {
        return 0;
    }
    CObject* const object = GetViewCObject();
    if (object == nullptr)
    {
        return 0;
    }
    if (!IsObjectClass(object, CObject::CLASS_EQ_OBJ))
    {
        return 0;
    }
    CEqObj* const eqObj = static_cast<CEqObj*>(object);

    // The view camera's unprojection of (X, Y) (slot 0x38), offset by its position (slot 0x0c).
    float const screenX = (float)x;
    float const screenY = (float)y;
    ICamera* const camera = AsCamera(&m_ViewCamera);
    Vector unprojected;
    camera->Unproject(&unprojected, screenX, screenY);
    const Vector* const cameraPos = camera->GetPosition();
    Vector rayEnd;
    rayEnd.x = unprojected.x + cameraPos->x;
    rayEnd.y = unprojected.y + cameraPos->y;
    rayEnd.z = unprojected.z + cameraPos->z;

    // The same screen point on the Win3D camera's near plane (DAT_0067dbf8: +0x68 / +0x6c
    // centre, +0x78 / +0x7c scales, +0xa4 near), rotated by its orientation (+0x04) -- the
    // direction the WinControl face's HitTest (slot 4) takes.
    CSpaceCamera const* const uiCamera = Win3DGetCamera();
    Vector nearObject;
    nearObject.x = (float)(((double)screenX - uiCamera->GetScreenCenterX()) *
                                ((double)uiCamera->GetStoredZNear() / uiCamera->GetXScale()));
    nearObject.y = (float)(((double)screenY - uiCamera->GetScreenCenterY()) *
                                ((double)uiCamera->GetStoredZNear() / uiCamera->GetYScale()));
    nearObject.z = -uiCamera->GetStoredZNear();
    Matrix orientation;
    orientation = uiCamera->GetWorld();
    Vector direction;
    HUDTargetMath()->TransformMatrix(direction, orientation, nearObject);
    if (!HitTest(&direction))
    {
        return 0;
    }

    HUDSpherePick pick(1);
    pick.Setup(camera->GetPosition(), &rayEnd);

    unsigned result = 0;

    // Attached equipment (mask 0x1ee0).
    EquipTraverser equipWalk(ATTACHED_NO_SHIELD_MASK);
    CEquip* equip = eqObj->GetMutableEquipManager().Traverse(equipWalk);
    while (equip != nullptr)
    {
        CAttachedEquip* const attached = static_cast<CAttachedEquip*>(equip);
        if (attached->IsConnected() &&
            pick.Test(attached->GetRootIndex(), SUB_TARGET_PICK_SLACK))
        {
            *outSubID = equip->GetID();
            result = (unsigned)equip->EquipArch()->m_IDsName;
            CELauncher* const launcher = CELauncher::Cast(equip);
            *outCount = (launcher != nullptr) ? launcher->GetAmmoCount() : 1;
        }
        equip = eqObj->GetMutableEquipManager().Traverse(equipWalk);
    }

    // Collision groups: root != -1 (GetRootIndex asked twice), then the group's type name.
    ArchGrpTraverser groupWalk;
    ArchGroup* group = eqObj->GetMutableArchGroups().Traverse(groupWalk);
    while (group != nullptr)
    {
        if (group->GetRootIndex() != -1 &&
            pick.Test(group->GetRootIndex(), SUB_TARGET_PICK_SLACK))
        {
            *outSubID = group->GetID();
            result = HUDCollisionGroupTypeIDs(group->GetCollisionGroupType());
            *outCount = 1;
        }
        group = eqObj->GetMutableArchGroups().Traverse(groupWalk);
    }
    return result;
}

bool CHUDTargetBase::HitTest(Vector const* ray)
{
    // LAB_004e7d20.
    if (GetClientMouseCursorDrawFlag() == 0)
    {
        return false;
    }
    if (GetPlayerObjRW() == nullptr)
    {
        return false;
    }
    if (IsLetterboxVisible())
    {
        return false;
    }

    if (m_Expanded != 0)
    {
        // The ray scaled to the hit plane's depth, tested against the box around m_HitCenter.
        float const scale = m_HitCenter.z / ray->z;
        float const planeX = scale * ray->x;
        float const planeY = scale * ray->y;
        float const dx = planeX - (m_HitCenter.x - m_HitHalfWidth);
        float const dy = (m_HitCenter.y + m_HitHalfHeight) - planeY;
        // DAT_005c7474 = 0.0f. Each test falls through to the base on false or unordered.
        if (dx > 0.0f && dx < m_HitHalfWidth + m_HitHalfWidth && dy > 0.0f &&
            m_HitHalfHeight + m_HitHalfHeight > dy)
        {
            return true;
        }
    }
    // FUN_005a0340
    return CWinControl::HitTest(ray);
}

void CHUDTargetBase::Update()
{
    // FUN_004e7980.
    CWin3D::Update();
    CButtonMover::Update();
    if (m_Expanded != 0)
    {
        UpdateSubTargetToolTip();
    }
}

void CHUDTargetBase::Draw()
{
    // FUN_004e7890.
    if (GetClientMouseCursorDrawFlag() == 0)
    {
        return;
    }
    if (GetPlayerObjRW() == nullptr)
    {
        return;
    }
    if (IsLetterboxVisible())
    {
        return;
    }

    if (m_Expanded != 0 && !CButtonMover::IsActive())
    {
        // Visible children (flag bit 1); DrawViewObject right after the view panel.
        for (CWin3D* child = m_ChildHead; child != nullptr; child = child->GetNextSibling())
        {
            if (!child->HasFlag(WIN3D_VISIBLE))
            {
                continue;
            }
            CWinControl* const asControl = child->AsWinControl();
            child->Draw();
            if (asControl == m_ViewPanel)
            {
                DrawViewObject();
            }
        }
    }
    else
    {
        for (CWin3D* child = m_ChildHead; child != nullptr; child = child->GetNextSibling())
        {
            if (!child->HasFlag(WIN3D_VISIBLE))
            {
                continue;
            }
            child->AsWinControl();
            child->Draw();
        }
    }
    // Tail jump through the WinControl face's slot 39 (+0x9c).
    PostDraw();
}

intptr_t CHUDTargetBase::SetProperty(int msg, uintptr_t a, uintptr_t /*B*/)
{
    // FUN_004e7950: always 0; the base is not called.
    if (msg == WIN_NOTIFY_CLICK && a == reinterpret_cast<uintptr_t>(m_ToggleButton))
    {
        ToggleExpanded();
    }
    return 0;
}

void CHUDTargetBase::OnMoveFinished()
{
    // FUN_004e79b0: still collapsed means the opening slide just ended, so un-hide the panel
    // controls.
    if (m_Expanded == 0)
    {
        HideExpandedControls(false);
    }
    m_Expanded = (m_Expanded == 0) ? 1 : 0;
}

CEquip* CHUDTargetBase::FindTargetEquip(unsigned short subID)
{
    // FUN_004e7e20 -- on the HUDItem target (+0x28), not the view object.
    if (subID == SUBOBJ_ID_NONE)
    {
        return nullptr;
    }
    CObject* const object = CObjectOfWatcher(CHUDItem::m_Target);
    if (object == nullptr)
    {
        return nullptr;
    }
    if (!IsObjectClass(object, CObject::CLASS_SHIP))
    {
        return nullptr;
    }
    return static_cast<CEqObj*>(object)->GetMutableEquipManager().FindByID(subID);
}
