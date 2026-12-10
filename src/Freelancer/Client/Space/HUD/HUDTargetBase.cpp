// CHUDTargetBase: the private 3D view of one object, the sub-target pick and tool tip, and the
// HUD helpers (point transforms, instance bounds, sphere pick, damage colour) used by the target
// panel and the other HUD elements.
//
// The class is declared in HUDTargetBase.h; the target panel itself is in HUDTarget.cpp.
//
// Retail: freelancer.exe, Client\Space\HUD_Target_Base.cpp.

#include "HUDTargetBase.h"

#include "Core/Player.h"
#include "Space/Objects/ClientShipGameobj.h"
#include "Common/Loot.h"
#include "Common/Solar.h"
#include "Space/Objects/ClientObjDB.h"
#include "Common/Fonts/FontString.h"
#include "Core/FrameTimer.h"
#include "Common/Fonts/IDsStrings.h"
#include "Common/Mouse.h"
#include "GameFlow/LocationController.h"
#include "Common/MiscUtil.h"
#include "NeuroNet/NNModal.h"
#include "Interface/Controls/TextScratch.h"
#include "Interface/Controls/UIPulse.h"
#include "Common/ClientMath.h"
#include "Space/PlayerBehavior.h"
#include "Space/PlayerSpawn.h"
#include "Space/Cameras/SpaceCamera.h"
#include "Common/Graphics/OpenGL.h"
#include "Space/Letterbox.h"
#include "Interface/Controls/ToolTipHoverInfo.h"
#include "Interface/Win3D.h"

#include "Common/Equip.h"
#include "Common/ELauncher.h"
#include "Common/Object.h"
#include "Common/Csys.h"
#include "Common/IObjInspectImpl.h"
#include "Common/CmnMisc.h"
#include "Common/Reputation.h"
#include "Common/Universe.h"

#include "DALib/DALib.h"
#include "EngBase/EngBase.h"
#include "Resources/StringIDs.h"
#include "Common/FLIDMaker.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

// Types and helpers local to this file.
namespace
{
    // The 3DMathEngine this file acquires lazily in the HUDInstanceBounds helpers and
    // PickSubTarget.
    CI3DMathEngine* g_HUDTargetMath = nullptr;

    // HUDRaySphereClosest's own lazily acquired 3DMathEngine.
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
        // The instance's 12-float transform.
        return DALib::g_Engine->GetInstanceTransform(instance);
    }

    // The slack PickSubTarget hands HUDSpherePick::Test.
    float const SUB_TARGET_PICK_SLACK = 0.4f;

    // The chrome dimming factor of SetViewObject's wireframe colour.
    float const VIEW_WIRE_DIM = 0.7f;

    // The equipment families of the attached (hardpoint-mounted) equipment, without and with the shield.
    constexpr int ATTACHED_NO_SHIELD_MASK = EQUIP_TYPE_MINE_DROPPER | EQUIP_TYPE_CM_DROPPER | EQUIP_TYPE_GUN | EQUIP_TYPE_SHIELD_GEN |
                                          EQUIP_TYPE_THRUSTER | EQUIP_TYPE_CARGO_POD | EQUIP_TYPE_CLOAK;
    constexpr int ATTACHED_EQUIP_MASK = ATTACHED_NO_SHIELD_MASK | EQUIP_TYPE_SHIELD;

    // HUDCollisionGroupTypeIDs's 0x15 {type, ids_name} pairs.
    struct CollisionTypeIDs
    {
        unsigned Type;
        unsigned IDs;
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

    // The CObject behind a watcher: watched -> IObjRW -> IObjInspectImpl's CBase ->
    // CBase::Cobject(), null anywhere along it -> null.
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

    // Clamp to 0..255.
    // Retail: 0x004104c0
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

// Retail: 0x004e6880
Vector* HUDInverseTransformPoint(Transform const* xform, Vector* out, Vector const* in)
{
    Vector local;
    HUDTargetMath()->InverseTransform(local, *xform, *in);
    *out = local;
    return out;
}

// Retail: 0x004e65d0
HUDInstanceBounds::HUDInstanceBounds(InstanceIndex instance, Transform const* xform,
                                       bool includeShieldParts)
{
    // The root part's sphere.
    float radius = 0.0f;
    Vector center;
    DALib::g_Engine->GetInstanceExtent(instance, 0, &radius, &center);
    Transform const* const instanceXform = InstanceTransform(instance);
    Vector world;
    HUDTargetMath()->TransformXform(world, *instanceXform, center);
    center = world;

    // InverseTransform runs twice, once for Min and once for Max, as in the original.
    Vector local;
    HUDTargetMath()->InverseTransform(local, *xform, center);
    Min.x = local.x - radius;
    Min.y = local.y - radius;
    Min.z = local.z - radius;

    HUDTargetMath()->InverseTransform(local, *xform, center);
    Max.x = local.x + radius;
    Max.y = local.y + radius;
    Max.z = local.z + radius;

    ExpandChildren(instance, xform, includeShieldParts);
}

// Retail: 0x004e6580
Vector* HUDInstanceBounds::GetCenter(Vector* out) const
{
    out->x = (Min.x + Max.x) * 0.5f;
    out->y = (Min.y + Max.y) * 0.5f;
    out->z = (Min.z + Max.z) * 0.5f;
    return out;
}

// Retail: 0x004e69c0
void HUDInstanceBounds::ExpandChildren(InstanceIndex instance, Transform const* xform,
                                        bool includeShieldParts)
{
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
            if (low.x < Min.x)
            {
                Min.x = low.x;
            }
            if (low.y < Min.y)
            {
                Min.y = low.y;
            }
            if (low.z < Min.z)
            {
                Min.z = low.z;
            }

            // Max: the transform again; a component moves only when strictly above.
            HUDInverseTransformPoint(xform, &local, &center);
            Vector high;
            high.x = local.x + radius;
            high.y = local.y + radius;
            high.z = local.z + radius;
            if (high.x > Max.x)
            {
                Max.x = high.x;
            }
            if (high.y > Max.y)
            {
                Max.y = high.y;
            }
            if (high.z > Max.z)
            {
                Max.z = high.z;
            }

            ExpandChildren(child, xform, includeShieldParts);
        }
        child = DALib::g_Engine->GetRelatedInstance(instance, 1, child);
    }
}

// Retail: 0x004e68d0
float HUDInstanceBounds::GetPartSphere(InstanceIndex instance, Vector* outCenter) const
{
    float radius = 0.0f;
    DALib::g_Engine->GetInstanceExtent(instance, 0, &radius, outCenter);
    Transform const* const xform = InstanceTransform(instance);
    Vector world;
    HUDTargetMath()->TransformXform(world, *xform, *outCenter);
    *outCenter = world;
    return radius;
}

// Retail: 0x004e6960
bool HUDInstanceBounds::IsShieldPart(InstanceIndex instance) const
{
    // The instance's user data is its CObject; it is not tested for null, as in the original.
    CObject const* const object = static_cast<CObject const*>(
        DALib::g_Engine->GetInstanceUserData(instance));
    long const engineInst = instance;
    return object->IsShieldPart(object->InstToPart(engineInst));
}

// =============================================================================================
// HUDSpherePick
// =============================================================================================

// Retail: 0x00422ba0
HUDSpherePick::HUDSpherePick(unsigned char /*Flag*/)
    : HitCount(0)
{
    BestKey = 0.0f;
}

// Retail: 0x00422bc0
void HUDSpherePick::Setup(Vector const* from, Vector const* to)
{
    // One reciprocal of the double-precision length, then each component scaled.
    Origin = *from;
    Dir.x = to->x - Origin.x;
    Dir.y = to->y - Origin.y;
    Dir.z = to->z - Origin.z;
    double const inverse = 1.0 / sqrt((double)Dir.x * Dir.x +
                                      (double)Dir.y * Dir.y +
                                      (double)Dir.z * Dir.z);
    Dir.x = (float)(inverse * Dir.x);
    Dir.y = (float)(inverse * Dir.y);
    Dir.z = (float)(inverse * Dir.z);
    HitCount = 0;
    BestKey = 0.0f;
}

// Retail: 0x00422c70
float HUDRaySphereClosest(Vector const* origin, Vector const* dir, Vector const* center,
                          float radius, Vector* outRay, Vector* outSurface,
                          Transform const* xform)
{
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

    // t = V.D summed x, z, y, in the original's order.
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

// Retail: 0x00422e30
bool HUDSpherePick::Test(InstanceIndex instance, float slack)
{
    // Every child first.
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
    float const cosine = HUDRaySphereClosest(&Origin, &Dir, &center, radius, &rayPoint,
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
    if (HitCount != 0 && !(key < BestKey))
    {
        return hit;
    }
    BestKey = key;
    HitPoint = rayPoint;
    HitSurface = surfacePoint;
    ++HitCount;
    return true;
}

// =============================================================================================
// Free helpers
// =============================================================================================

// Retail: 0x0045a740
bool HUDIsMousePickBlocked()
{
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
    if (IsClientLocationInTransition())
    {
        return true;
    }
    // Docked.
    if ((GetPlayerBaseID() & FLIDMaker::ID_VALUE_MASK) != 0)
    {
        return false;
    }
    return GetPlayerObjRW() == nullptr;
}

// Retail: 0x0045a7c0
unsigned HUDCollisionGroupTypeIDs(unsigned collisionGroupType)
{
    for (int index = 0; index < 0x15; ++index)
    {
        if (g_CollisionTypeIDs[index].Type == collisionGroupType)
        {
            return g_CollisionTypeIDs[index].IDs;
        }
    }
    return 0;
}

// Retail: 0x0045a1a0
unsigned long* HUDDamageColorARGB(unsigned long* outARGB, float damage)
{
    // A NaN damage skips the first two bands and takes the third.
    if (damage < 0.25f)
    {
        memcpy(outARGB, g_HUDChromeColorRGBA, sizeof(g_HUDChromeColorRGBA));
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

// Retail: 0x004c71b0
int* HUDProjectScreenRect(int* outRect4, Vector const* a, Vector const* b)
{
    // Project writes nothing when it fails. The original then leaves that corner with
    // undefined values; here a failed corner is 0, 0. The HUD's own points (z -1) always
    // project; only a modded hud.ini comm position at or behind the near plane fails.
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

// Retail: 0x004e7090
Vector* HUDTransformPoint(Transform const* xform, Vector* out, Vector const* in)
{
    Vector result;
    HUDTargetMath()->TransformXform(result, *xform, *in);
    *out = result;
    return out;
}

// Retail: 0x00543320
CShip* HUDShipOfObjRw(IObjRW* objRw)
{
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
    // The CObject behind an IObjInspectImpl through its CBase, null anywhere -> null.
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

    // CShip::GroupID, the multiplayer group id, read from a CObject with no class test.
    unsigned HUDShipGroupID(CObject const* ship)
    {
        return static_cast<CShip const*>(ship)->GroupID;
    }
} // namespace

// Retail: 0x004d4c70
bool HUDIsUnvisitedSolar(CSimple const* object)
{
    // A watch-listed client object of a matching type is known.
    CClientGameobj* const gameobj = ClientObjDB_FindObject(object->GetID(), 0);
    if (gameobj != nullptr)
    {
        unsigned type = 0;
        gameobj->GetType(type); // the return value is not looked at
        if ((type & (OBJ_SOLAR_NO_WAYPOINT_MASK | OBJ_SHIP_MASK | OBJ_LOOT)) != 0 && gameobj->GetWatchListed() != 0)
            return false;
    }
    if (!IsObjectClass(object, CObject::CLASS_SOLAR))
        return false;
    // The solar's own visit byte OR the visit-map flags (zero when the id has no entry:
    // GetPlayerVisitFlags leaves the pre-cleared byte alone); bit 0 means visited.
    unsigned char const ownVisit = static_cast<CSolar const*>(object)->GetVisitValue();
    unsigned char mapFlags = 0;
    GetPlayerVisitFlags(object->GetID(), &mapFlags, 0, 0);
    return ((mapFlags | ownVisit) & 1) == 0;
}

// Retail: 0x004d4d00
unsigned char HUDObjectVisitFlags(CObject const* object)
{
    if (object == nullptr)
        return 1;
    if (!IsObjectClass(object, CObject::CLASS_SOLAR))
        return 1;
    CSolar const* const solar = static_cast<CSolar const*>(object);
    unsigned char const ownVisit = solar->GetVisitValue();
    unsigned char mapFlags = 0;
    GetPlayerVisitFlags(solar->GetID(), &mapFlags, 0, 0);
    return (unsigned char)(mapFlags | ownVisit);
}

// Retail: 0x004d4d50
unsigned HUDObjectTypeIDs(CSimple const* object)
{
    unsigned const bits = object->GetType();
    if ((bits & OBJ_MOON) != 0)
        return IDS_UNKNOWN_MOON;
    if ((bits & OBJ_PLANET) != 0)
        return IDS_UNKNOWN_PLANET;
    if ((bits & OBJ_SUN) != 0)
        return IDS_UNKNOWN_SUN;
    if ((bits & (OBJ_SATELLITE | OBJ_MISSION_SATELLITE)) != 0)
        return IDS_UNKNOWN;
    if ((bits & OBJ_JUMP_GATE) != 0)
        return IDS_UNKNOWN_JUMP_GATE;
    if ((bits & OBJ_TRADELANE_RING) != 0)
        return IDS_UNKNOWN_TRADE_LANE_RING;
    if ((bits & OBJ_STATION) != 0)
        return IDS_UNKNOWN_STATION;
    return IDS_UNKNOWN_OBJECT;
}

CI3DMathEngine* g_HUDObjectsMath = nullptr;

// Helpers local to this file.
namespace
{
    // The last docking-ring owner base HUDBuildObjectCaption resolved and the ids_name it found
    // for it.
    unsigned g_CaptionOwnerBaseID = 0;
    unsigned g_CaptionOwnerIDsName = 0;

    // The copy every HUDBuildObjectCaption / GetShipPilotName exit ends with.
    void HUDWideTextAssign(HUDWideText* out, wchar_t const* source, size_t length)
    {
        out->Reserve((unsigned)(length + 1));
        wcsncpy(out->Text, source, length);
        out->Text[length] = 0;
    }

    // HUDBuildObjectCaption's exits: the caption built in g_NNTextScratchB goes to out, true.
    bool HUDCaptionFinish(HUDWideText* out)
    {
        HUDWideTextAssign(out, g_NNTextScratchB, wcslen(g_NNTextScratchB));
        return true;
    }

    // The system's strid_name and IDS_SYSTEM_COMMA when the player's system resolves, then the
    // nav-map sector of the object. The original also passes the capacity to NavMapSectorName,
    // which never reads it.
    void HUDCaptionAppendLocation(CSimple const* object)
    {
        Universe::ISystem const* const system =
            Universe::GetSystem(GetPlayerStarSystemID());
        if (system != nullptr)
        {
            GetIDsStringWWithRawFallback((unsigned)system->GetStridName(),
                                         g_NNTextScratchA, g_NNTextScratchCapacity);
            wcscat(g_NNTextScratchB, g_NNTextScratchA);
            GetIDsStringWWithRawFallback(IDS_SYSTEM_COMMA, g_NNTextScratchA, g_NNTextScratchCapacity);
            wcscat(g_NNTextScratchB, g_NNTextScratchA);
        }
        NavMapSectorName(&object->GetPosition(), g_NNTextScratchA);
        wcscat(g_NNTextScratchB, g_NNTextScratchA);
    }

    // " (%d)" for a loot object of more than one unit (CLoot::GetUnits).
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

    // An object that is not a CEqObj, and a CEqObj without a faction: the ids_name as the name
    // line; a loot-type object (typeBits == OBJ_LOOT) answers only for CAPTION_NAME /
    // CAPTION_NAME_AND_LOCATION and takes the unit count instead of a location.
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

// Retail: 0x005472a0
unsigned GetObjectIDsName(CObject const* object)
{
    if (object == nullptr)
    {
        return 0;
    }
    if (IsObjectClass(object, CObject::CLASS_SHIP))
    {
        // No null test on the archetype, as in the original.
        return (unsigned)object->GetArchetype()->IDsName;
    }
    return static_cast<CSimple const*>(object)->GetName();
}

// Retail: 0x005472d0
unsigned GetShipPilotName(CObject const* object, HUDWideText* out)
{
    // out = "" first.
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
            if (out->Text == nullptr)
            {
                return 0;
            }
            if (out->Text[0] != 0)
            {
                out->Text[0] = 0;
            }
        }
    }
    if (out->Text == nullptr)
    {
        return 0;
    }
    return (unsigned)wcslen(out->Text);
}

// Retail: 0x0048dc10
void NavMapSectorName(Vector const* pos, wchar_t* out)
{
    float scale = 1.0f;
    Universe::ISystem const* const system =
        Universe::GetSystem(GetPlayerStarSystemID());
    if (system != nullptr)
    {
        scale = system->GetNavMapScale();
    }
    float const rowCoord = scale * pos->z + 2700.0f;
    float const columnCoord = scale * pos->x;
    wchar_t format[0x40];
    GetIDsStringWWithRawFallback(IDS_SECTOR_FORMAT, format, 0x40);

    // The first band (from -99999, step 33333) the coordinate lies below, capped at 8; equal
    // and NaN step on.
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

    // The legacy unbounded swprintf of msvcrt, as in the original (no bound on out).
    wchar_t rowText[0x10];
    wchar_t columnText[0x10];
    GetIDsStringWWithRawFallback(IDS_SECTOR_ROW_1 + row, rowText, 0x10);
    GetIDsStringWWithRawFallback(IDS_SECTOR_COLUMN_A + column, columnText, 0x10);
    _swprintf(out, format, rowText, columnText);
}

// Retail: 0x004e8060
unsigned HUDObjectKindIDs(unsigned typeBits)
{
    if ((typeBits & OBJ_MOON) != 0)
        return IDS_MOON;
    if ((typeBits & OBJ_PLANET) != 0)
        return IDS_PLANET;
    if ((typeBits & OBJ_SUN) != 0)
        return IDS_SUN;
    if ((typeBits & OBJ_BLACKHOLE) != 0)
        return IDS_BLACK_HOLE;
    if ((typeBits & (OBJ_SATELLITE | OBJ_MISSION_SATELLITE)) != 0)
        return IDS_SATELLITE;
    if ((typeBits & OBJ_DOCKING_RING) != 0)
        return IDS_DOCKING_RING;
    if ((typeBits & OBJ_JUMP_GATE) != 0)
        return IDS_JUMP_GATE;
    if ((typeBits & OBJ_TRADELANE_RING) != 0)
        return IDS_TRADE_LANE_RING;
    if ((typeBits & OBJ_STATION) != 0)
        return IDS_STATION;
    if ((typeBits & OBJ_WAYPOINT) != 0)
        return IDS_WAYPOINT;
    if ((typeBits & OBJ_AIRLOCK_GATE) != 0)
        return IDS_AIRLOCK;
    if ((typeBits & OBJ_JUMP_HOLE) != 0)
        return IDS_JUMP_HOLE;
    if ((typeBits & OBJ_WEAPONS_PLATFORM) != 0)
        return IDS_WEAPONS_PLATFORM;
    return (typeBits & OBJ_DESTROYABLE_DEPOT) != 0 ? (unsigned)IDS_DEPOT : 0u;
}

// Retail: 0x004e8d30
bool HUDTradelaneCaption(CSimple const* object, wchar_t* out, int capacity)
{
    CSolar const* ring = nullptr;
    if (object != nullptr && IsObjectClass(object, CObject::CLASS_SOLAR))
    {
        ring = static_cast<CSolar const*>(object);
    }
    IObjRW* const player = GetPlayerObjRW();
    if (player == nullptr || ring == nullptr)
    {
        return false;
    }

    // The ring's -z axis (its orientation times (0, 0, -1)), normalised, and the plane
    // offset -(n . ring position).
    Matrix const orientation = object->GetOrientation();
    Vector const back = {0.0f, 0.0f, -1.0f};
    if (g_HUDObjectsMath == nullptr)
    {
        g_HUDObjectsMath = Acquire3DMathEngine();
    }
    Vector axis;
    g_HUDObjectsMath->TransformMatrix(axis, orientation, back);
    // Normalised inline: the reciprocal stays in double. X and Y are rounded to float;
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

    // Follow the previous rings to the first ring of the lane.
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

    // And the next rings to the last.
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

    // first "->" second, refused when the running length (+2 for the arrow) reaches capacity
    // (signed compare).
    wchar_t text[0x100];
    GetIDsStringWWithRawFallback(first, text, 0xff);
    int const firstLength = (int)wcslen(text) + 2;
    if (firstLength >= capacity)
    {
        return false;
    }
    wcscpy(out, text);
    wcscat(out, L"->");
    GetIDsStringWWithRawFallback(second, text, 0xff);
    if ((int)wcslen(text) + firstLength >= capacity)
    {
        return false;
    }
    wcscat(out, text);
    return true;
}

// Retail: 0x004e8100
bool HUDBuildObjectCaption(CSimple const* object, HUDWideText* out, int mode,
                           bool factionShortName)
{
    wchar_t* const line = g_NNTextScratchB;
    wchar_t* const scratch = g_NNTextScratchA;

    unsigned const typeBits = object->GetType();
    unsigned const name = GetObjectIDsName(object);
    line[0] = 0;
    unsigned char watched = 0;
    CClientGameobj* const gameobj = ClientObjDB_FindObject(object->GetID(), 0);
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

    // The faction of the object's reputation instance.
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
        // A player's display name, when the instance has one, is the whole caption. GetName
        // always writes displayName on success, so its initial value is never read.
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
            bool const noName1 = name1.GetMadLibID() == 0;
            if (mode == CAPTION_NAME || mode == CAPTION_NAME_AND_LOCATION)
            {
                if (!noName1)
                {
                    name1.Sprintf(line, g_NNTextScratchCapacity);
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
                            wcscat(line, L" - ");
                        }
                    }
                    name2.Sprintf(scratch, g_NNTextScratchCapacity);
                    wcscat(line, scratch);
                }
            }
            return HUDCaptionFinish(out);
        }
    }

    // Docked at a base with a faction short name: the short name + IDS_BASE_SUFFIX as the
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
        // The first word is the faction short name, or for a docking ring the ids_name of the
        // solar whose client gameobj owns its dock target base (the solar list walked through
        // GetBase; the owner through Cobject), cached.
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
                        int kind = (int)ClientGameobjKind::SOLAR; // re-stored every pass, as in the original
                        scan = scan != nullptr ? scan->GetListNext() : ClientObjDB_GetKindHead(&kind);
                        if (scan == nullptr)
                        {
                            break;
                        }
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
        wcscat(line, L" ");
        wcscat(line, scratch);
    }

    // A loot-type object answers only for CAPTION_NAME / CAPTION_NAME_AND_LOCATION, with its
    // count.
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

    // A trade-lane ring with an "A->B" caption.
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

// Retail: 0x0045a4e0
void HUDReputationColor(unsigned long* outARGB, IObjRW* player, IObjRW* other)
{
    if (other == nullptr || player == nullptr)
    {
        *outARGB = g_NNPaletteWhite;
        return;
    }

    CClientGameobj* const gameobj = ClientObjDB_FindObject(other->GetID(), 1);
    if (gameobj != nullptr)
    {
        // Lookup kind 1 holds ships only. SHIP_FLAG_TRADE_REQUEST marks a pending trade
        // request (set by RequestTrade in IClientImpl.cpp).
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
                    // A player object that is not a ship gives null, and the group id is then
                    // read through null, as in the original; the player in space is always a
                    // ship.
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

    // other's attitude towards the player; a failed query is white.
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
    // NaN ends white; both white exits are kept as in the original.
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

// Retail: 0x0045a6e0
int HUDReputationBand(float attitude)
{
    // NaN falls through to 2.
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

// Retail: 0x004e6020
CHUDTargetBase::CHUDTargetBase()
    : m_ViewObject()
    , m_PartCache()
    , m_SubTargetPickEnabled(0)
    , m_ViewPanel(nullptr)
    , m_Expanded(0)
{
    m_ViewCamera.Construct();
    m_SubTargetID = SUBOBJ_ID_NONE;
}

// Retail: 0x004da630
CHUDTargetBase::~CHUDTargetBase()
{
    // The camera's watcher cleared, then the part cache; the rest is member and base
    // destructors.
    m_ViewCamera.ClearWatched();
    m_PartCache.Clear();
}

// Retail: 0x004e6270
void CHUDTargetBase::SetViewObject(IObjRW* target)
{
    // The client object (lookup kind 0) of target's id, kept only when its CObject is a
    // CSimple.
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
    CWatchable const* const newWatched = (found != nullptr) ? static_cast<CWatchable*>(found) : nullptr;
    m_ViewObject.Set(newWatched);
    OnViewObjectChanged();

    IObjRW* const viewed = WatchedObject(m_ViewObject);
    if (viewed == nullptr)
    {
        m_PartCache.Clear();
        return;
    }

    Transform const* const xform = &viewed->GetTransform();
    const InstanceIndex instance = viewed->GetIndex();
    HUDInstanceBounds bounds(instance, xform, false);

    Vector center;
    m_ViewCenter = *bounds.GetCenter(&center);

    // |Max - Center| goes to m_ViewRadius and is overwritten below, as in the original.
    Vector reach;
    reach.x = bounds.Max.x - m_ViewCenter.x;
    reach.y = bounds.Max.y - m_ViewCenter.y;
    reach.z = bounds.Max.z - m_ViewCenter.z;
    m_ViewRadius = (float)Vec3Length(&reach);

    // The X span wins only when strictly larger (NaN takes Z); halved in double.
    float const spanX = bounds.Max.x - bounds.Min.x;
    float const spanZ = bounds.Max.z - bounds.Min.z;
    float const span = (spanX > spanZ) ? spanX : spanZ;
    m_ViewRadius = (float)((double)span * 0.5);

    // The chrome colour dimmed to 70 % per byte and clamped, packed as byte3 << 24 | byte0 << 16 | byte1 << 8 | byte2.
    unsigned char const* const chrome = g_HUDChromeColorRGBA;
    unsigned const byte0 = (unsigned)ClampByte(DimChromeByte(chrome[0]));
    unsigned const byte1 = (unsigned)ClampByte(DimChromeByte(chrome[1]));
    unsigned const byte2 = (unsigned)ClampByte(DimChromeByte(chrome[2]));
    unsigned const byte3 = (unsigned)ClampByte(DimChromeByte(chrome[3]));
    unsigned const tag = (byte3 << 24) | (byte0 << 16) | (byte1 << 8) | byte2;

    // GetIndex again; the renderer LODs pinned to 3 while the cache is built, then put back.
    const InstanceIndex buildInstance = viewed->GetIndex();
    RendererLODMap savedLods;
    BindRendererLods(buildInstance, 3, &savedLods);
    m_PartCache.Build(buildInstance, tag);
    ApplyRendererDetailQueue(buildInstance, &savedLods);
    HideGroupAndEquipParts();
}

// Retail: 0x00401e90
void CHUDTargetBase::ToggleExpanded()
{
}

// Retail: 0x0053e4a0
void CHUDTargetBase::HideExpandedControls(bool /*bHide*/)
{
}

// Retail: 0x00401e90
void CHUDTargetBase::DrawViewObject()
{
}

// Retail: 0x00401e90
void CHUDTargetBase::UpdateLabels()
{
}

// Retail: 0x00401e90
void CHUDTargetBase::OnViewObjectChanged()
{
}

CObject* CHUDTargetBase::GetViewCObject() const
{
    return CObjectOfWatcher(m_ViewObject);
}

// Retail: 0x004e6160
void CHUDTargetBase::HideGroupAndEquipParts()
{
    // Only for a CEqObj.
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
    ArchGroup* group = eqObj->GetArchGroups().Traverse(groupWalk);
    while (group != nullptr)
    {
        m_PartCache.MarkHidden(group->GetRootIndex(), false);
        group = eqObj->GetArchGroups().Traverse(groupWalk);
    }

    // Every attached equipment root other than -1, with recursion.
    EquipTraverser equipWalk(ATTACHED_EQUIP_MASK);
    CEquip* equip = eqObj->GetEquipManager().Traverse(equipWalk);
    while (equip != nullptr)
    {
        // CAttachedEquip::GetRootIndex, called on every traversed item.
        long const root = static_cast<CAttachedEquip*>(equip)->GetRootIndex();
        if (root != -1)
        {
            m_PartCache.MarkHidden(root, true);
        }
        equip = eqObj->GetEquipManager().Traverse(equipWalk);
    }
}

// Helpers local to this file.
namespace
{
    // The view camera's half fov x.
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
        memcpy(&colour, g_HUDChromeColorRGBA, sizeof(g_HUDChromeColorRGBA));
        return colour;
    }
} // namespace

// Retail: 0x004e70e0
void CHUDTargetBase::SetupViewCamera(bool fixedOrbit, float screenShift)
{
    // The hit box's top-left and bottom-right corners through the Win3D camera.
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

    // Moved screenShift Win3D-camera viewport widths sideways, then inset by an eighth of the
    // box: its width on the left and the right, its height at the top -- and its WIDTH again
    // at the bottom, as in the original. The products and sums stay in double, as on the x87
    // stack.
    int const* const screen = Win3DGetCamera()->Viewport;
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

    // 1 / tan(35 degrees), computed once.
    static float const invTanHalfFov = (float)(
        1.0 / tan((double)VIEW_HALF_FOV_X * (double)0.0174533f));
    m_ViewCamera.SetHalfFovX(VIEW_HALF_FOV_X);

    IObjRW* const viewed = WatchedObject(m_ViewObject);
    Transform xform;
    if (!fixedOrbit)
    {
        // m_ViewRadius * 1.1 / tan(35) away from the object's centre.
        float const distance = (float)((double)invTanHalfFov *
                                                  (double)m_ViewRadius *
                                                  (double)1.1f);
        TransformSetIdentity(xform);

        // The CHUDItem target when it is a ship, else null -- which is not tested before use,
        // as in the original.
        CObject* ship = CObjectOfWatcher(CHUDItem::m_Target);
        if (ship != nullptr && !IsObjectClass(ship, CObject::CLASS_SHIP))
        {
            ship = nullptr;
        }
        Matrix const facing = GetDirectionMatrix(ship->GetTransform(), viewed->GetPosition());
        xform.rotation = facing;

        Transform const* const viewXform = &viewed->GetTransform();
        Vector center;
        HUDTransformPoint(viewXform, &center, &m_ViewCenter);
        float const axis[3] = {xform.rotation.e[0][2], xform.rotation.e[1][2],
                               xform.rotation.e[2][2]};
        Vector offset;
        ScaleVec3(&offset.x, axis, distance);
        // Loot stands four times as far.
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
        // The object's own orientation with its y / z columns turned by -90 degrees (the
        // float -pi/2 widened to double): per row,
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
        // The same transform as HUDTransformPoint, written out.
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
    m_ViewCamera.WorldXform.rotation = xform.rotation;
    m_ViewCamera.WorldXform.translation = xform.translation;
    Win3DSetViewport(AsCamera(&m_ViewCamera),
                     "E:\\FL\\Scratch\\Source\\Client\\Space\\HUD_Target_Base.cpp", 0x16b);
    Win3DApplyCameraPerspective(AsCamera(&m_ViewCamera));
    m_SubTargetPickEnabled = 1;
}

// Retail: 0x004e7070
void CHUDTargetBase::ColourViewParts()
{
    m_PartCache.ClearHiddenActive();
    ColourGroupParts();
    ColourEquipParts();
}

// Retail: 0x004e6cb0
void CHUDTargetBase::ColourGroupParts()
{
    // Only for a CEqObj.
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
    ArchGroup* group = eqObj->GetArchGroups().Traverse(groupWalk);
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

        // The sub-target pulses unless the mouse may not pick.
        if (m_SubTargetID == group->GetID() && !HUDIsMousePickBlocked())
        {
            unsigned long pulsed = 0;
            NNUIPulseBlendFromARGB(&pulsed, colour);
            colour = pulsed;
        }

        // Re-activated without recursion; the root index is not tested against -1.
        m_PartCache.ActivatePart(group->GetRootIndex(), false,
                               PackPartTag(colour));
        group = eqObj->GetArchGroups().Traverse(groupWalk);
    }
}

// Retail: 0x004e6ec0
void CHUDTargetBase::ColourEquipParts()
{
    // Only for a CEqObj.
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

    // Called with its result ignored, as in the original.
    IsPlayerShipID(eqObj->GetID());

    EquipTraverser equipWalk(ATTACHED_EQUIP_MASK);
    CEquip* equip = eqObj->GetEquipManager().Traverse(equipWalk);
    while (equip != nullptr)
    {
        unsigned long colour = g_NNPaletteBlue;
        float const damage = 1.0f - equip->GetRelativeHealth();
        if (damage > 0.0f)
        {
            unsigned long damaged = 0;
            colour = *HUDDamageColorARGB(&damaged, damage);
        }

        // A launcher that is a gun without auto_turret: amber while active, else the
        // chrome colour -- in place of the damage colour.
        if (CELauncher::Cast(equip) != nullptr)
        {
            CEGun* const gun = CEGun::Cast(equip);
            if (gun != nullptr)
            {
                Archetype::CGunArchetype const* const arch = gun->GunArch();
                if (arch != nullptr && !arch->AutoTurret)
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
        equip = eqObj->GetEquipManager().Traverse(equipWalk);
    }
}

// Retail: 0x004e75b0
void CHUDTargetBase::UpdateSubTargetToolTip()
{
    if (HUDIsMousePickBlocked())
    {
        m_SubTargetID = SUBOBJ_ID_NONE;
        return;
    }

    int cursorX = 0;
    int cursorY = 0;
    int cursorZ = 0;
    GetClientSoftwareCursor(&cursorX, &cursorY, &cursorZ);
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

        // The hover record: key = m_SubTargetID, no tooltip id, caption = text. The original
        // leaves the rest of the record uninitialised; here it starts at zero (as in
        // CWinControl::ShowToolTip).
        ToolTipHoverInfo info;
        info.IDsAlt = 0;
        info.IDs = -1;
        info.AuxField = 0;
        // Clear the (still null) caption.
        if (info.CaptionW != nullptr && info.CaptionW[0] != 0)
        {
            info.CaptionW[0] = 0;
        }
        info.Live = 0;
        info.IDs = (int)m_SubTargetID;

        size_t const length = wcslen(text);
        unsigned const need = (unsigned)(length + 1);
        if (need > info.CaptionCapacity)
        {
            if (info.CaptionW != nullptr)
            {
                info.CaptionW = static_cast<wchar_t*>(realloc(info.CaptionW, need * sizeof(wchar_t)));
            }
            else
            {
                info.CaptionW = static_cast<wchar_t*>(malloc(need * sizeof(wchar_t)));
                info.CaptionW[0] = 0;
            }
            info.CaptionCapacity = need;
        }
        wcsncpy(info.CaptionW, text, length);
        info.CaptionW[length] = 0;
        NNToolTipFeedHover(&info);
        return;
    }

    // One part: key = m_SubTargetID, tooltip id = the part's ids_name, no caption.
    ToolTipHoverInfo info;
    info.IDsAlt = 0;
    info.IDs = -1;
    info.AuxField = 0;
    info.Live = 0;
    info.IDs = (int)m_SubTargetID;
    info.IDsAlt = (int)ids;
    NNToolTipFeedHover(&info);
}

// Retail: 0x004e79f0
unsigned CHUDTargetBase::PickSubTarget(int x, int y, unsigned short* outSubID, int* outCount)
{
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

    // The view camera's unprojection of (x, y), offset by its position.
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

    // The same screen point on the Win3D camera's near plane, rotated by its orientation --
    // the direction the CWinControl face's HitTest takes.
    CSpaceCamera const* const uiCamera = Win3DGetCamera();
    Vector nearObject;
    nearObject.x = (float)(((double)screenX - uiCamera->ScreenCenterX) *
                                ((double)uiCamera->ZNear / uiCamera->XScale));
    nearObject.y = (float)(((double)screenY - uiCamera->ScreenCenterY) *
                                ((double)uiCamera->ZNear / uiCamera->YScale));
    nearObject.z = -uiCamera->ZNear;
    Matrix orientation;
    orientation = uiCamera->WorldXform.rotation;
    Vector direction;
    HUDTargetMath()->TransformMatrix(direction, orientation, nearObject);
    if (!HitTest(&direction))
    {
        return 0;
    }

    HUDSpherePick pick(1);
    pick.Setup(camera->GetPosition(), &rayEnd);

    unsigned result = 0;

    // Attached equipment other than the shield.
    EquipTraverser equipWalk(ATTACHED_NO_SHIELD_MASK);
    CEquip* equip = eqObj->GetEquipManager().Traverse(equipWalk);
    while (equip != nullptr)
    {
        CAttachedEquip* const attached = static_cast<CAttachedEquip*>(equip);
        if (attached->IsConnected() &&
            pick.Test(attached->GetRootIndex(), SUB_TARGET_PICK_SLACK))
        {
            *outSubID = equip->GetID();
            result = (unsigned)equip->EquipArch()->IDsName;
            CELauncher* const launcher = CELauncher::Cast(equip);
            *outCount = (launcher != nullptr) ? launcher->GetAmmoCount() : 1;
        }
        equip = eqObj->GetEquipManager().Traverse(equipWalk);
    }

    // Collision groups: root != -1 (GetRootIndex asked twice), then the group's type name.
    ArchGrpTraverser groupWalk;
    ArchGroup* group = eqObj->GetArchGroups().Traverse(groupWalk);
    while (group != nullptr)
    {
        if (group->GetRootIndex() != -1 &&
            pick.Test(group->GetRootIndex(), SUB_TARGET_PICK_SLACK))
        {
            *outSubID = group->GetID();
            result = HUDCollisionGroupTypeIDs(group->GetCollisionGroupType());
            *outCount = 1;
        }
        group = eqObj->GetArchGroups().Traverse(groupWalk);
    }
    return result;
}

// Retail: 0x004e7d20
bool CHUDTargetBase::HitTest(Vector const* ray)
{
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
        // Each test falls through to the base on false or unordered.
        if (dx > 0.0f && dx < m_HitHalfWidth + m_HitHalfWidth && dy > 0.0f &&
            m_HitHalfHeight + m_HitHalfHeight > dy)
        {
            return true;
        }
    }
    return CWinControl::HitTest(ray);
}

// Retail: 0x004e7980
void CHUDTargetBase::Update()
{
    CWin3D::Update();
    CButtonMover::Update();
    if (m_Expanded != 0)
    {
        UpdateSubTargetToolTip();
    }
}

// Retail: 0x004e7890
void CHUDTargetBase::Draw()
{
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
        // Visible children (WIN3D_VISIBLE); DrawViewObject right after the view panel.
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
    PostDraw();
}

// Retail: 0x004e7950
intptr_t CHUDTargetBase::SetProperty(int msg, uintptr_t a, uintptr_t /*B*/)
{
    // Always 0; the base is not called.
    if (msg == WIN_NOTIFY_CLICK && a == reinterpret_cast<uintptr_t>(m_ToggleButton))
    {
        ToggleExpanded();
    }
    return 0;
}

// Retail: 0x004e79b0
void CHUDTargetBase::OnMoveFinished()
{
    // Still collapsed means the opening slide just ended, so un-hide the panel
    // controls.
    if (m_Expanded == 0)
    {
        HideExpandedControls(false);
    }
    m_Expanded = (m_Expanded == 0) ? 1 : 0;
}

// Retail: 0x004e7e20
CEquip* CHUDTargetBase::FindTargetEquip(unsigned short subID)
{
    // On the CHUDItem target, not the view object.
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
    return static_cast<CEqObj*>(object)->GetEquipManager().FindByID(subID);
}
