// The Action_Land action: flies a landing ship into its dock for three seconds.
//
// The class is declared in client_land_action.h.
//
// Retail: freelancer.exe, Client\space\ship.cpp.

#include "Space/client_land_action.h"

#include "Space/client_gameobj.h"
#include "common_archetype.h"   // Archetype::EqObj::m_DockingCamera
#include "common_cobject.h"     // CEqObj, CShip
#include "Space/Effects/jump_effect.h"        // JumpShipEffect (the Ship's +0x188)
#include "Space/space_app.h"        // SetPendingLandBase (FUN_00548ef0)
#include "Space/player_behavior.h"    // GetPlayerObjRW (FUN_0054baf0)

#include <cmath>
#include <cstring>

static_assert(sizeof(CAction_Land) == 0x4c, "CAction_Land 0x4c (retail IAction::operator new(0x50))");
static_assert(sizeof(CAction_JumpOut) == 0x60, "CAction_JumpOut 0x60 (retail IAction::operator new(0x64))");

namespace
{
    // DAT_00678b68 -- ship.cpp's 3DMathEngine, acquired on first use at every site.
    CI3DMathEngine* g_ShipMath = nullptr;

    CI3DMathEngine* ShipMath()
    {
        if (g_ShipMath == nullptr)
            g_ShipMath = Acquire3DMathEngine();
        return g_ShipMath;
    }

    // DAT_005c75dc: the eased fraction's cap.
    constexpr float JUMP_OUT_MAX_FRACTION = 1.0f;

    // DAT_005dfb34: the landing run's length in seconds (the Ship's land request hands the same
    // constant to the docking camera).
    constexpr float LAND_SECONDS = 3.0f;
    // DAT_005d440c: the speed gained per second of the run.
    constexpr float LAND_ACCELERATION = 50.0f;
    // DAT_005ca230: the speed cap.
    constexpr float LAND_MAX_SPEED = 100.0f;
}

CI3DMathEngine* GetShipMathEngine()
{
    return ShipMath();
}

CAction_Land::CAction_Land(CClientShipGameobj* inShip, CEqObj* dock)
{
    // FUN_00542b70. With no Ship nothing else is written.
    m_Elapsed = 0.0f;
    m_Gameobj = inShip;
    if (m_Gameobj == nullptr)
        return;

    // None of the calls below tests the narrowed CShip.
    CObject* const object = m_Gameobj->m_Object;
    CShip* ship = nullptr;
    if (object != nullptr && IsObjectClass(object, CObject::CLASS_SHIP))
        ship = static_cast<CShip*>(object);

    // Control exclusion 7 -- with a set_control_exclusion(0) first when 7 is already excluded.
    PhySys::CController::Register(this, ship);
    ship->EnableCollisionsR(false);
    if (ship->IsControlExcluded(7))
        ship->SetControlExclusion(0);
    ship->SetControlExclusion(7);

    // Launch point 0: the position is dropped, the orientation kept.
    m_BaseID = dock->m_DockingPointBaseID;
    Vector launchPos;
    dock->LaunchPos(launchPos, m_Orient, 0);

    // Columns 0 and 2 negated -- the launch orientation turned half way round its Y axis,
    // facing into the dock.
    m_Orient.e[0][0] = -m_Orient.e[0][0];
    m_Orient.e[1][0] = -m_Orient.e[1][0];
    m_Orient.e[2][0] = -m_Orient.e[2][0];
    m_Orient.e[0][2] = -m_Orient.e[0][2];
    m_Orient.e[1][2] = -m_Orient.e[1][2];
    m_Orient.e[2][2] = -m_Orient.e[2][2];

    Vector const velocity = m_Gameobj->GetVelocity();
    m_Speed = std::sqrt(velocity.x * velocity.x + velocity.y * velocity.y + velocity.z * velocity.z);

    m_NoDockingCamera = !dock->Eqobjarch()->m_DockingCamera;

    ship->SetThrottle(0.0f);
}

CAction_Land::~CAction_Land()
{
    // FUN_00542d40: the compiler's own sequence for this class.
}

char const* CAction_Land::GetID() const
{
    // LAB_00542d10
    return "Land";
}

bool CAction_Land::Update(float dt)
{
    // LAB_00542da0. The clock advances even with no Ship.
    m_Elapsed += dt;
    if (m_Gameobj == nullptr)
        return true;

    // Without a docking camera the landing ends at once; with one it waits for the run (below
    // 3 or unordered keeps waiting).
    if (!m_NoDockingCamera && !(m_Elapsed >= LAND_SECONDS))
        return true;

    // The player's Ship asks the space frame for the base (FUN_00548ef0); any other Ship is
    // removed. The action stays on the list either way.
    if (static_cast<IObjRW*>(m_Gameobj) == GetPlayerObjRW())
        SetPendingLandBase(&m_BaseID);
    else
        m_Gameobj->MarkForRemoval(true);
    return true;
}

void CAction_Land::do_simulation_controller(IVP_Event_Sim* eventSim, IVP_U_Vector<IVP_Core>* coreList)
{
    // LAB_00542e10; CoreList is never read.
    (void)coreList;
    if (m_Gameobj == nullptr)
        return;

    // Fetched before the tests.
    CObject* const object = const_cast<CObject*>(m_Gameobj->Cobject());

    // Only a docking-camera landing, and only during the run (unordered stops).
    if (m_NoDockingCamera)
        return;
    if (!(m_Elapsed < LAND_SECONDS))
        return;

    float runSpeed = m_Elapsed * LAND_ACCELERATION + m_Speed;
    if (runSpeed > LAND_MAX_SPEED)
        runSpeed = LAND_MAX_SPEED;

    // Along the negated column 2 of the dock-facing orientation.
    float const dt = eventSim->delta_time;
    float const stepX = (-m_Orient.e[0][2] * runSpeed) * dt;
    float const stepY = (-m_Orient.e[1][2] * runSpeed) * dt;
    float const stepZ = (runSpeed * -m_Orient.e[2][2]) * dt;

    // Beamed with its own orientation, not attached.
    Vector const& position = m_Gameobj->GetPosition();
    Vector newPosition;
    newPosition.z = stepZ + position.z;
    newPosition.y = stepY + position.y;
    newPosition.x = stepX + position.x;
    object->BeamObject(newPosition, object->m_Orientation, false);
}

CAction_JumpOut::CAction_JumpOut(CClientShipGameobj* inShip, float inDuration, unsigned inGateType)
{
    // FUN_00542f10
    m_Ship = inShip;
    m_Done = false;
    m_Elapsed = 0.0f;
    m_Duration = inDuration;
    m_GateType = inGateType;

    // Only a ship whose object has all of class 0x103; otherwise the rest of the object stays
    // unwritten, as retail leaves it.
    if (m_Ship == nullptr)
        return;
    CObject* const object = m_Ship->GetObject();
    if (object == nullptr || !IsObjectClass(object, CObject::CLASS_EQ_OBJ))
        return;

    object->EnableCollisionsR(false);
    static_cast<IObjAffect*>(m_Ship)->SetThrottle(1.0f);
    Vector zeroAxis;
    zeroAxis = {0.0f, 0.0f, 0.0f};
    static_cast<IObjAffect*>(m_Ship)->SetAxisThrottle(zeroAxis);

    // get_orientation is ICF-folded with get_transform: the pointer is the whole Transform.
    // With a jump effect the end frame is its gate hardpoint frame (+0xa8) instead.
    Transform startXform;
    Transform endXform;
    Transform const& shipXform =
        reinterpret_cast<Transform const&>(m_Ship->GetOrientation());
    startXform = shipXform;
    endXform = shipXform;
    JumpShipEffect* const effect = m_Ship->m_JumpEffect;
    if (effect != nullptr)
        endXform = effect->m_GateHardpointFrame;

    // Retail converts the start frame a second time into a local nothing reads.
    ShipMath()->MatrixToQuaternion(m_StartRotation,
                                   startXform.rotation);
    ShipMath()->MatrixToQuaternion(m_EndRotation,
                                   endXform.rotation);
    Quaternion unused;
    ShipMath()->MatrixToQuaternion(unused, startXform.rotation);

    m_StartPosition = startXform.translation;
    m_EndPosition = endXform.translation;

    PhySys::CController::Register(this, object);
}

CAction_JumpOut::~CAction_JumpOut()
{
    // FUN_00543130: the compiler's own sequence for this class.
}

char const* CAction_JumpOut::GetID() const
{
    // LAB_00543100
    return "JumpOut";
}

bool CAction_JumpOut::Update(float dt)
{
    // FUN_00543190: the action stays until the controller has marked it done (re-read after
    // the wakeup).
    (void)dt;
    if (!m_Done)
        PhySys::CController::Wakeup();
    return !m_Done;
}

void CAction_JumpOut::do_simulation_controller(IVP_Event_Sim* eventSim,
                                              IVP_U_Vector<IVP_Core>* coreList)
{
    // LAB_005431c0; CoreList is never read.
    (void)coreList;

    // Past the duration (compared unrounded) the action is done and nothing moves.
    double const clock = (double)eventSim->delta_time + (double)m_Elapsed;
    m_Elapsed = (float)clock;
    if (clock > (double)m_Duration)
    {
        m_Done = true;
        return;
    }

    // Eased to t * t, stored as a float.
    double const fraction = clock / (double)m_Duration;
    float eased = (float)(fraction * fraction);
    if (eased > JUMP_OUT_MAX_FRACTION)
        eased = JUMP_OUT_MAX_FRACTION;

    // A gate type with bit 0x800 keeps the start orientation.
    Quaternion rotation;
    if ((m_GateType & OBJ_JUMP_HOLE) != 0)
    {
        rotation = m_StartRotation;
    }
    else
    {
        Quaternion slerped;
        ShipMath()->QuatSlerp(slerped, m_StartRotation, m_EndRotation, eased);
        rotation = slerped;
    }

    Vector position;
    position.x = (m_EndPosition.x - m_StartPosition.x) * eased + m_StartPosition.x;
    position.y = (m_EndPosition.y - m_StartPosition.y) * eased + m_StartPosition.y;
    position.z = (m_EndPosition.z - m_StartPosition.z) * eased + m_StartPosition.z;

    // Only a CShip is beamed, not attached.
    if (m_Ship == nullptr)
        return;
    CObject* const object = m_Ship->GetObject();
    if (object == nullptr || !IsObjectClass(object, CObject::CLASS_SHIP))
        return;
    Matrix orientation;
    ShipMath()->QuaternionToMatrix(orientation, rotation);
    object->BeamObject(position, orientation, false);
}
