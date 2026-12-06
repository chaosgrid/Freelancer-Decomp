// LaneAction: the controller that carries a ship through a trade lane between two rings.
//
// Declared in LaneAction.h. Builds the transform of each ring, approaches the entrance,
// projects the traveller onto the lane segment and hops from ring to ring until the exit.
//
// Retail: Common.dll, class LaneAction.

#include "Common/Equip.h"
#include "Port/BitCast.h"  // BitCast
#include "X86Math/X86Math.h"

#include "Common/Object.h"
#include "Common/IObjDB.h"   // IObjDB::FindByID (the ring hop)
#include "Common/Csys.h"     // Acquire3DMathEngine, MatrixSetIdentity
#include "Common/IObjInspectImpl.h"    // IObjRW / IObjInspect / IObjAffect
#include "Common/INIReader.h"
#include "Common/CmnMisc.h"     // SinglePlayer
#include "Common/PhySys.h"
#include "Common/Universe.h"
#include "ivp_physics/ivp_controller.h"  // IVP_Event_Sim (do_simulation_controller)
#include "Math/X87Trig.h"        // retail's inline FSIN / FCOS (BuildRingTransform)

#include <math.h>
#include <string.h>
#include "LaneAction.h"

// Helpers local to this file.
namespace
{
    // FUN_0628b070: Out = MatrixToQuaternion(In) through the 3D math engine (slot 0x50, no
    // null test); returns &Out.
    Quaternion* MatrixToQuaternionViaMathEngine(Quaternion& out, Matrix const& in)
    {
        CI3DMathEngine* math = Acquire3DMathEngine();
        math->MatrixToQuaternion(out, in); // +0x50
        return &out;
    }
} // namespace

// Retail re-derives the watched traveller (`head ? head - 8 : 0`) at every use; TradelaneObj() is
// that expression, and nothing between two uses changes it.
IObjRW* CLaneAction::TradelaneObj() const
{
    return const_cast<IObjRW*>(static_cast<IObjRW const*>(m_TradelaneObjWatcher.Target()));
}

CLaneAction::CLaneAction(IObjInspect const* inEntranceRing, IObjInspect const* inExitRing, IObjRW* inTradelaneObj,
                       bool fastExit, float inSpeed)
{
    // FUN_062c1220. Deviation: retail leaves +0xcc..+0xe7 (filled by InitializeApproach) and
    // +0xf9..+0xfb (retail offsets) unwritten; the port zeroes them.
    m_CapturedShipPos = Vector{ 0.0f, 0.0f, 0.0f };
    memset(&m_CapturedShipOrient, 0, sizeof(m_CapturedShipOrient));
    m_OpaqueF8[1] = 0;
    m_OpaqueF8[2] = 0;
    m_OpaqueF8[3] = 0;

    // The ring slots are left for BuildRingTransform.
    MatrixSetIdentity(m_LegStartXform.orient);
    m_LegStartXform.pos = Vector{ 0.0f, 0.0f, 0.0f };
    MatrixSetIdentity(m_LegEndXform.orient);
    m_LegEndXform.pos = Vector{ 0.0f, 0.0f, 0.0f };
    TransformSetIdentity(m_LanePose);

    m_TradelaneObjWatcher.Set(inTradelaneObj);

    m_EntranceRing = inEntranceRing;   // +0x1c (retail +0x20)
    m_ExitRing = inExitRing;           // +0x20 (retail +0x24)

    // Set only when the ring after the entrance ring is the exit ring. No null tests.
    m_HPLeftLane = 1;
    unsigned nextRingID = 0;
    m_EntranceRing->TraverseRings(nextRingID, true);
    if (nextRingID != m_ExitRing->GetID())
        m_HPLeftLane = 0;
    m_Field95 = 0;
    m_OpaqueF8[0] = 0;

    BuildRingTransform(m_EntranceRing, m_LegStartXform);
    BuildRingTransform(m_ExitRing, m_LegEndXform);

    m_RingApproachValid = fastExit ? 1 : 0;   // +0x93 (retail +0x97)
    m_Speed = inSpeed;                          // +0x94 (retail +0x98)
    m_LaneState = LANE_STOPPED;
    m_ExitFlag = 0;
    m_TransitElapsed = 0.0f;
    m_TransitRamp = 0.0f;
    m_TransitRampTarget = 0.0f;
    m_ExitRampStart = 0.0f;

    InitializeApproach();
}

CLaneAction::~CLaneAction()
{
    // FUN_062c1420: member and base destructors only.
}

bool CLaneAction::Update(float dt)
{
    // FUN_062c13f0. m_LaneState is +0x8c, retail +0x90 (+0x80 from the IAction base).
    (void)dt;
    return m_LaneState != LANE_STOPPED;
}

void CLaneAction::RequestExit()
{
    // FUN_062c2300
    m_ExitFlag = 1;
    m_LaneState = LANE_LEAVING;
}

void CLaneAction::Stop(char skipStopTradelane)
{
    // FUN_062c2350
    if (m_LaneState == LANE_STOPPED)
        return;

    m_LaneState = LANE_STOPPED;
    PhySys::CController::UnRegister(this);

    if (m_TradelaneObjWatcher.Target() != nullptr)
    {
        IObjRW* const rw = TradelaneObj();
        if (rw != nullptr)
        {
            // The CEqObj narrowing is used without a further test.
            CObject* const obj = (CObject*)rw->Cobject();
            CEqObj* const eq = ObjectCast<CEqObj>(obj, CObject::CLASS_EQ_OBJ);
            eq->SetControlExclusion(0);
            eq->EnableCollisionsR(true);

            if (skipStopTradelane == 0)
                rw->StopTradelane();          // IObjAffect slot 26

            (void)rw->Cobject();               // result dropped
            rw->SetThrottle(1.0f);            // IObjAffect slot 0
        }
    }
    m_LaneState = LANE_STOPPED;
}

void CLaneAction::BuildRingTransform(IObjInspect const* ring, LaneRingTransform& outXform)
{
    // FUN_062c1880. Retail calls the traveller's get_orientation and drops the result.
    (void)TradelaneObj()->GetOrientation();

    outXform.ring = ring;

    // get_hardpoint is slot 48.
    Vector hpPos;
    Matrix hpRightOrient;
    ring->GetHardpoint("HpRightLane", &hpPos, &hpRightOrient);
    outXform.pos = hpPos;

    if (m_HPLeftLane != 0)   // +0x92 (retail +0x96)
    {
        outXform.orient = hpRightOrient;
        return;
    }

    // HpLeftLane supplies only the position; the right-lane orientation is turned by pi.
    Matrix hpLeftOrient;
    ring->GetHardpoint("HpLeftLane", &hpPos, &hpLeftOrient);
    outXform.pos = hpPos;

    // DAT_0639e2d0: float pi widened, not M_PI; cos and sin each rounded to float.
    double const angle = 3.1415927410125732;
    float const cosA = X87CosF(angle);
    float const sinA = X87SinF(angle);
    Matrix const rotY(cosA, 0.0f, sinA,
                      0.0f, 1.0f, 0.0f,
                      -sinA, 0.0f, cosA);

    // MulMatrix (slot 0x20), no null test.
    Matrix turned;
    Acquire3DMathEngine()->MulMatrix(turned, rotY, hpRightOrient);
    outXform.orient = turned;
}

void CLaneAction::InitializeApproach()
{
    // FUN_062c1490
    if (m_RingApproachValid != 0)
    {
        // LANE_CRUISE, or LANE_LAST_LEG when the exit ring has no ring after it.
        m_LaneState = LANE_CRUISE;
        unsigned nextRingID = 0;
        m_LegEndXform.ring->TraverseRings(nextRingID, m_HPLeftLane != 0);
        if (nextRingID == 0)
        {
            m_LaneState = LANE_LAST_LEG;
        }

        // DAT_0639f410 (80.0f) / DAT_0639f3cc (2500.0f).
        m_TransitRamp = 1.0f;
        m_TransitElapsed = 3.0f;
        m_TransitRampTarget = 80.0f / 2500.0f;
    }
    else
    {
        // LANE_SPIN_UP: the traveller's speed / 2500 through the inlined 0x5f3759df fast length.
        m_LaneState = LANE_SPIN_UP;

        Vector const vel = TradelaneObj()->GetVelocity();   // no null test

        // S stays unrounded; only its float image seeds the guess.
        double const speedSq = ((double)vel.x * vel.x + (double)vel.y * vel.y) + (double)vel.z * vel.z;
        float const speedSqImage = (float)speedSq;
        int bits = BitCast<int>(speedSqImage);
        bits = 0x5f3759df - (bits >> 1);
        float const guess = BitCast<float>(bits);
        // 1.5f DAT_0639e6d0, 0.5f DAT_0639c13c, 2500.0f DAT_0639f3cc; one rounding into each of
        // m_TransitRampTarget and m_TransitRamp.
        double const refine = 1.5 - (((double)guess * guess) * speedSq) * 0.5;
        double const ramp = ((speedSq / 2500.0) * refine) * guess;
        m_TransitRampTarget = (float)ramp;
        m_TransitRamp = (float)ramp;
    }

    IObjRW* const traveller = TradelaneObj();

    // No null tests on the cobject() result or the CEqObj narrowing.
    CObject* const dock = (CObject*)traveller->Cobject();                 // slot 84 (+0x150)
    dock->EnableCollisionsR(false);
    CEqObj* const dockEq = ObjectCast<CEqObj>(dock, CObject::CLASS_EQ_OBJ);
    dockEq->SetControlExclusion(3);
    PhySys::CController::Register(this, dock);

    Quaternion quatOut{};
    MatrixToQuaternionViaMathEngine(quatOut, traveller->GetTransform().rotation);
    m_CapturedShipOrient = quatOut;   // +0xd4 (retail +0xd8)

    m_CapturedShipPos = traveller->GetPosition();
}

void CLaneAction::ProjectOntoSegment(LaneRingTransform const& a, LaneRingTransform const& b, float* outProgress, Transform* outResult)
{
    // FUN_062c1660. No null test on the traveller. Delta is rounded per component; its length
    // (sum z, y, x) is tested unrounded and divided by as a float.
    Vector const objPos = TradelaneObj()->GetPosition();

    Vector const delta{ b.pos.x - a.pos.x, b.pos.y - a.pos.y, b.pos.z - a.pos.z };
    double const segLenUnrounded =
        sqrt(((double)delta.z * delta.z + (double)delta.y * delta.y) + (double)delta.x * delta.x);
    float const segLen = (float)segLenUnrounded;

    // DAT_0639f418; unordered takes the degenerate branch.
    if (!(segLenUnrounded > 1e-05))
    {
        *outProgress = 0.0f;
        outResult->translation = a.pos;
        outResult->rotation = a.orient;
        return;
    }

    // Retail recomputes the length; the reciprocal stays unrounded.
    double const invLen =
        1.0 / sqrt(((double)delta.z * delta.z + (double)delta.y * delta.y) + (double)delta.x * delta.x);
    Vector const dir{ (float)(delta.x * invLen), (float)(delta.y * invLen), (float)(delta.z * invLen) };

    Vector const rel{ objPos.x - a.pos.x, objPos.y - a.pos.y, objPos.z - a.pos.z };

    // Both sums z, y, x, unrounded; progress rounded once.
    double const dot = ((double)dir.z * rel.z + (double)dir.y * rel.y) + (double)rel.x * dir.x;
    double const dirLenSq = ((double)dir.z * dir.z + (double)dir.y * dir.y) + (double)dir.x * dir.x;
    double const along = dot / dirLenSq;
    *outProgress = (float)(along / segLen);

    Vector const scaled{ (float)(dir.x * along), (float)(dir.y * along), (float)(dir.z * along) };
    outResult->translation = Vector{ scaled.x + a.pos.x, scaled.y + a.pos.y, scaled.z + a.pos.z };
    outResult->rotation = a.orient;
}

void CLaneAction::do_simulation_controller(IVP_Event_Sim* eventSim, IVP_U_Vector<IVP_Core>* coreList)
{
    (void)coreList;

    // FUN_062c19d0
    if (m_TradelaneObjWatcher.Target() == nullptr || TradelaneObj() == nullptr || m_LaneState == LANE_DONE)
    {
        Stop(0);
        return;
    }

    // Slot 4 shares slot 3's body (IObjInspectImpl.h), so this is the full transform; read by
    // the formation-leader check below.
    Transform const snapshot = TradelaneObj()->GetTransform();

    float const dt = eventSim->delta_time;
    m_TransitElapsed = m_TransitElapsed + dt;

    // Retail also builds an identity transform on the stack (FUN_062748a0) that nothing reads.

    float progress = 0.0f;

    if (m_LaneState == LANE_LEAVING)
    {
        // Exiting: the lane pose follows the traveller's own transform.
        m_LanePose = TradelaneObj()->GetTransform();

        if (m_ExitRampStart == 0.0f)
        {
            m_ExitRampStart = m_TransitRamp;
        }

        if (m_ExitFlag != 0)
        {
            // A yaw of Dt * -0.56 (double DAT_0639f460); cos rounded to float, sin not.
            double const angle = (double)dt * -0.56;
            float const cosA = X87CosF(angle);
            double const sinA = X87Sin(angle);
            Matrix turn(1.0f, 0.0f, 0.0f,
                        0.0f, 1.0f, 0.0f,
                        0.0f, 0.0f, 1.0f);
            for (int row = 0; row < 3; ++row)
            {
                float const c0 = turn.e[row][0];
                float const c2 = turn.e[row][2];
                turn.e[row][0] = (float)((double)cosA * c0 - sinA * c2);
                turn.e[row][2] = (float)((double)c0 * sinA + (double)cosA * c2);
            }

            // MulMatrix (slot 0x20), no null test.
            Matrix turned;
            Acquire3DMathEngine()->MulMatrix(turned, turn, m_LanePose.rotation);
            m_LanePose.rotation = turned;
        }

        // 0.4 is DAT_0639f458. The unrounded value is compared; greater or unordered goes on.
        double const newRamp =
            (double)m_TransitRamp - ((double)m_ExitRampStart - (double)m_TransitRampTarget * 0.4) * dt;
        m_TransitRamp = (float)newRamp;

        if (newRamp <= (double)m_TransitRampTarget)
        {
            m_TransitRamp = m_TransitRampTarget;
            m_LaneState = LANE_DONE;
            Stop(0);
            return;
        }
    }
    else
    {
        ProjectOntoSegment(m_LegStartXform, m_LegEndXform, &progress, &m_LanePose);
    }

    // A damaged leg-end ring (health != 1.0f, NaN included) forces an exit once the traveller is
    // half way.
    if (m_LegEndXform.ring != nullptr)
    {
        float health = 1.0f;
        m_LegEndXform.ring->GetStatus(health);

        if (health != 1.0f && (double)progress >= 0.5)
        {
            if (TradelaneObj()->IsPlayer())
            {
                // IObjAffect slot 27, unnamed (see IObjInspectImpl.h).
                TradelaneObj()->Slot6C(SHIP_VOICE_TRADE_LANE_DISRUPTED, 0);
            }

            m_ExitFlag = 1;
            m_LaneState = LANE_LEAVING;
            return;
        }
    }

    if (m_LaneState == LANE_SPIN_UP || m_LaneState == LANE_CRUISE || m_LaneState == LANE_LAST_LEG)
    {
        // Ring hop; unordered skips.
        if (progress >= 1.0f)
        {
            // No null test on the CSimple narrowing (m_ObjectDB +0xac).
            CObject const* const resolved = TradelaneObj()->Cobject();
            CSimple const* const simple = ObjectCast<CSimple>(resolved, CObject::CLASS_SIMPLE);
            IObjDB* const objDB = simple->GetObjectDatabase();

            if (objDB != nullptr)
            {
                // The end frame becomes the start frame whatever the answer.
                unsigned nextRingID = 0;
                m_LegEndXform.ring->TraverseRings(nextRingID, m_HPLeftLane != 0);
                m_LegStartXform = m_LegEndXform;

                if (nextRingID != 0)
                {
                    BuildRingTransform(objDB->FindByID(&nextRingID), m_LegEndXform);   // IObjDB slot 1

                    progress = (float)fmod((double)progress, 1.0);   // _CIfmod

                    if (m_LaneState != LANE_LAST_LEG)
                    {
                        unsigned afterNextID = nextRingID;
                        m_LegEndXform.ring->TraverseRings(afterNextID, m_HPLeftLane != 0);
                        if (afterNextID == 0)
                            m_LaneState = LANE_LAST_LEG;
                    }
                }
                else
                {
                    m_LegEndXform.ring = nullptr;
                    m_LaneState = LANE_LEAVING;
                }
            }
        }

        // A formation leader other than the traveller gives the formation offset; otherwise a
        // non-player with a follow leader gives the follow offset.
        IObjRW* formationLeader = nullptr;
        TradelaneObj()->GetFormationLeader(formationLeader);

        bool haveOffset = false;
        Vector offset{ 0.0f, 0.0f, 0.0f };
        if (formationLeader != nullptr && formationLeader != TradelaneObj())
        {
            TradelaneObj()->GetFormationOffset(offset);
            haveOffset = true;
        }
        else if (!TradelaneObj()->IsPlayer())
        {
            IObjRW* followLeader = nullptr;
            TradelaneObj()->GetFollowLeader(followLeader);
            if (followLeader != nullptr)
            {
                TradelaneObj()->GetFollowOffset(offset);
                haveOffset = true;
            }
        }

        if (haveOffset)
        {
            // Math engine slot 0x30, no null test.
            offset.z = 0.0f;
            Vector rotated{ 0.0f, 0.0f, 0.0f };
            Acquire3DMathEngine()->Rotate(rotated, m_LanePose, offset);
            m_LanePose.translation.x = rotated.x + m_LanePose.translation.x;
            m_LanePose.translation.y = rotated.y + m_LanePose.translation.y;
            m_LanePose.translation.z = rotated.z + m_LanePose.translation.z;
        }

        // Multiplayer only: a formation leader (not the traveller) that has left the lane and
        // is no more than 500 behind along the traveller's backward axis starts the exit.
        if (!SinglePlayer() && formationLeader != nullptr && formationLeader != TradelaneObj())
        {
            bool leaderInLane = true;
            formationLeader->IsUsingTradelane(&leaderInLane);

            if (!leaderInLane)
            {
                Vector backward{ -snapshot.rotation.e[0][2], -snapshot.rotation.e[1][2], -snapshot.rotation.e[2][2] };
                Vector const& leaderPos = formationLeader->GetPosition();

                // FUN_06347e60 length, unrounded; each component rounded.
                double const invLen = 1.0 / sqrt(((double)backward.x * backward.x + (double)backward.y * backward.y)
                                                 + (double)backward.z * backward.z);
                backward.x = (float)(backward.x * invLen);
                backward.y = (float)(backward.y * invLen);
                backward.z = (float)(backward.z * invLen);

                // Retail's sum orders, unrounded.
                double const leaderAlong = ((double)backward.y * leaderPos.y + (double)backward.z * leaderPos.z)
                                           + (double)backward.x * leaderPos.x;
                double const selfAlong = ((double)snapshot.translation.x * backward.x
                                          + (double)backward.z * snapshot.translation.z)
                                         + (double)backward.y * snapshot.translation.y;

                // DAT_0639f450; unordered does not exit.
                if (selfAlong + -leaderAlong > -500.0)
                {
                    m_LaneState = LANE_LEAVING;
                    return;
                }
            }
        }
    }

    // Speed schedule.
    if (m_LaneState == LANE_SPIN_UP)
    {
        // 0.125 is DAT_0639f440; the unrounded sum is compared (unordered stays in LANE_SPIN_UP).
        double const ramped = (double)dt * 0.125 + m_TransitRamp;
        m_TransitRamp = (float)ramped;
        if (ramped >= 1.0)
        {
            m_LaneState = LANE_CRUISE;
            m_TransitRamp = 1.0f;
        }
    }
    else if (m_LaneState == LANE_CRUISE)
    {
        m_TransitRamp = 1.0f;
    }
    else if (m_LaneState == LANE_LAST_LEG)
    {
        // 400 is the double DAT_0639f448, 2500.0f DAT_0639f3cc.
        m_TransitRamp = (float)(1.0 - (1.0 - 400.0 / 2500.0) * progress);
    }

    // Advance along the lane pose's backward axis. x87: x and y are rounded before they are
    // added, z is added unrounded.
    float const laneSpeed = 2500.0f * m_TransitRamp;
    double const advance = (double)laneSpeed * dt;
    float const dx = (float)(-m_LanePose.rotation.e[0][2] * advance);
    float const dy = (float)(-m_LanePose.rotation.e[1][2] * advance);
    double const dz = -m_LanePose.rotation.e[2][2] * advance;

    m_LanePose.translation.x = dx + m_LanePose.translation.x;
    m_LanePose.translation.y = dy + m_LanePose.translation.y;
    m_LanePose.translation.z = (float)(dz + m_LanePose.translation.z);
    m_CapturedShipPos.x = dx + m_CapturedShipPos.x;
    m_CapturedShipPos.y = dy + m_CapturedShipPos.y;
    m_CapturedShipPos.z = (float)(dz + m_CapturedShipPos.z);

    // For the first 3 s (double DAT_0639f438) of LANE_SPIN_UP, blend from the captured pose.
    if (m_LaneState == LANE_SPIN_UP && m_TransitElapsed < 3.0)
    {
        CI3DMathEngine* const math = Acquire3DMathEngine();

        Quaternion laneQuat;
        math->MatrixToQuaternion(laneQuat, m_LanePose.rotation);   // slot 0x50

        // 1/3 is the double DAT_0639e0e8.
        float const blend = (float)((double)m_TransitElapsed * (1.0 / 3.0));

        Quaternion blended;
        math->QuatSlerp(blended, m_CapturedShipOrient,
                        laneQuat, blend);   // slot 0x58

        Matrix blendedRotation;
        math->QuaternionToMatrix(blendedRotation, blended);   // slot 0x54
        m_LanePose.rotation = blendedRotation;

        // x87: x keeps both products unrounded, y rounds the captured product, z rounds both.
        double const keep = 1.0 - blend;
        double const laneX = (double)blend * m_LanePose.translation.x;
        double const laneY = (double)blend * m_LanePose.translation.y;
        float const laneZ = (float)((double)blend * m_LanePose.translation.z);
        float const keepY = (float)(keep * m_CapturedShipPos.y);
        float const keepZ = (float)(keep * m_CapturedShipPos.z);
        m_LanePose.translation.x = (float)(keep * m_CapturedShipPos.x + laneX);
        m_LanePose.translation.y = (float)(keepY + laneY);
        m_LanePose.translation.z = keepZ + laneZ;
    }

    CObject* const committed = (CObject*)TradelaneObj()->Cobject();
    if (committed != nullptr && IsObjectClass(committed, CObject::CLASS_SHIP))
    {
        static_cast<CShip*>(committed)->SetTradelaneSpeed(laneSpeed);
    }

    // cobject() again, no null test; beam_object is CObject slot 0x7c.
    ((CObject*)TradelaneObj()->Cobject())->BeamObject(m_LanePose.translation, m_LanePose.rotation, true);
}
