// PhySys: the physics layer of Common.dll, the controllers, collision callbacks and the hull and
// surface setup that put the game objects on the IVP physics engine.
//
// Retail's physics is IVP (Innovative Physics, the Ipion library). See docs/re/common_physys.md.
//
// Retail: Common.dll, namespace PhySys.

#pragma once

#include "Exports.h"

#include "INIReader.h"
#include "Csys.h"

#include <cstddef>

struct CObject;
struct CSimple;
struct CBeam;

struct IObjDB;

namespace PhyArch
{
    struct Part;
}

// The two IVP SDK types the collision filter is spelled in. Neither is dereferenced here; they
// give g_CollisionFilter the original's exported type. IVP_BOOL is IVP's own boolean enum,
// IVP_Real_Object its rigid body.
enum IVP_BOOL
{
    IVP_FALSE = 0,
    IVP_TRUE = 1
};

class IVP_Real_Object;

// CController is an IVP controller, so more SDK types appear in its signatures. Only the names
// are needed here.
class IVP_Core;
template <class T> class IVP_U_Vector;

// IVP's time stamp, which GetCurrentTime returns (defined in ivp_core.h).
class IVP_Time;
// The event every controller's do_simulation_controller receives; defined in
// ivp_controller.h (only the name is needed here).
class IVP_Event_Sim;

// The golem force controller held in CObject::GolemController. It lives at global scope, as in
// the original. Defined in FLControllerGolem.cpp.
class CFLControllerGolem;

// IVP_Controller_Dependent, CController's base, and the IVP_CONTROLLER_PRIORITY enum that
// get_controller_priority returns.
#include "IVP/ivp_controller.h"
#include "Math/Math3D.h"

namespace PhySys
{
    // ---- Constants (read by ReadConstants in Constants.cpp) ----
    // retail: PHYSICAL_SIM_RATE
    COMMON_API extern float g_PhysicalSimRate;
    // retail: MAX_SPAWNED_MINDIST_COUNT
    COMMON_API extern int g_MaxSpawnedMindistCount;
    // retail: ANOM_LIMITS_MAX_VELOCITY
    COMMON_API extern float g_AnomLimitsMaxVelocity;
    // retail: ANOM_LIMITS_MAX_ANGULAR_VELOCITY_PER_PSI
    COMMON_API extern float g_AnomLimitsMaxAngularVelocityPerPsi;
    // retail: MATERIAL_FRICTION
    COMMON_API extern double g_MaterialFriction;
    // retail: MATERIAL_ELASTICITY
    COMMON_API extern double g_MaterialElasticity;
    // retail: MIN_TIME_BETWEEN_COLLISIONS
    COMMON_API extern double g_MinTimeBetweenCollisions;
    // retail: RMGR_LOOK_AHEAD_TIME_WORLD
    COMMON_API extern float g_RmgrLookAheadTimeWorld;
    // retail: RMGR_LOOK_AHEAD_MAX_RADIUS_WORLD
    COMMON_API extern float g_RmgrLookAheadMaxRadiusWorld;
    // retail: RMGR_LOOK_AHEAD_MIN_DISTANCE_WORLD
    COMMON_API extern float g_RmgrLookAheadMinDistanceWorld;
    // retail: RMGR_LOOK_AHEAD_MAX_DISTANCE_WORLD
    COMMON_API extern float g_RmgrLookAheadMaxDistanceWorld;
    // retail: RMGR_LOOK_AHEAD_MIN_SECONDS_WORLD
    COMMON_API extern float g_RmgrLookAheadMinSecondsWorld;
    // retail: RMGR_LOOK_AHEAD_TIME_INTRA
    COMMON_API extern float g_RmgrLookAheadTimeIntra;
    // retail: RMGR_LOOK_AHEAD_MAX_RADIUS_INTRA
    COMMON_API extern float g_RmgrLookAheadMaxRadiusIntra;
    // retail: RMGR_LOOK_AHEAD_MIN_DISTANCE_INTRA
    COMMON_API extern float g_RmgrLookAheadMinDistanceIntra;
    // retail: RMGR_LOOK_AHEAD_MAX_DISTANCE_INTRA
    COMMON_API extern float g_RmgrLookAheadMaxDistanceIntra;
    // retail: RMGR_LOOK_AHEAD_MIN_SECONDS_INTRA
    COMMON_API extern float g_RmgrLookAheadMinSecondsIntra;
    // retail: DEFAULT_LINEAR_DAMPING
    COMMON_API extern float g_DefaultLinearDamping;
    // retail: DEFAULT_ANGULAR_DAMPING
    COMMON_API extern Vector g_DefaultAngularDamping;
    // retail: GOLEM_CHILD_MASS
    COMMON_API extern float g_GolemChildMass;
    // retail: GOLEM_CHILD_LINEAR_DAMP
    COMMON_API extern float g_GolemChildLinearDamp;
    // retail: GOLEM_CHILD_ANGULAR_DAMP
    COMMON_API extern Vector g_GolemChildAngularDamp;
    // retail: GOLEM_MAX_DELTA_POSITION
    COMMON_API extern float g_GolemMaxDeltaPosition;
    // retail: GOLEM_DELTA_ORIENTATION
    COMMON_API extern float g_GolemDeltaOrientation;
    // retail: GOLEM_MAX_TORQUE
    COMMON_API extern float g_GolemMaxTorque;
    // retail: GOLEM_FORCE_FACTOR
    COMMON_API extern float g_GolemForceFactor;
    // retail: GOLEM_DAMP_FACTOR
    COMMON_API extern float g_GolemDampFactor;
    // retail: GOLEM_TORQUE_FACTOR
    COMMON_API extern float g_GolemTorqueFactor;
    // retail: GOLEM_ANGULAR_DAMP_FACTOR
    COMMON_API extern float g_GolemAngularDampFactor;
    // retail: RC_MAX_DELTA_POSITION
    COMMON_API extern float g_RcMaxDeltaPosition;
    // retail: RC_MAX_DELTA_ORIENTATION
    COMMON_API extern float g_RcMaxDeltaOrientation;
    // retail: GOLEM_MAX_TRANSLATION_FORCE
    COMMON_API extern Vector g_GolemMaxTranslationForce;
    // retail: BULLET_LENGTH_FUDGE
    COMMON_API extern float g_BulletLengthFudge;

    // The global collision filter function pointer, with the original's exported type.
    typedef IVP_BOOL(__cdecl* CollisionFilterFn)(IVP_Real_Object* a, IVP_Real_Object* b);
    COMMON_API extern CollisionFilterFn g_CollisionFilter;  // retail: m_pCollisionFilter

    // How a child part follows its root, kept per CObject and in CreateParms::Type; retail:
    // anim_technique. Golem: the part is driven by a CFLControllerGolem; merged: the part's
    // body is merged into its root's core.
    enum AnimTechnique
    {
        ANIM_TECHNIQUE_NONE = 0,
        ANIM_TECHNIQUE_GOLEM = 1,
        ANIM_TECHNIQUE_MERGED = 2,
    };

    // ---- CreateParms ----
    // The parameters for building a physics body (BuildIVPReal, BuildIVPSphere,
    // ReMakePhysicalR). A default-constructed record holds the values every builder starts
    // from: mass 1, the INI default dampings, system 0, merged child parts, movable, collisions
    // on, empty name, no inertia. The dampings are read from the globals at construction.
    struct CreateParms
    {
        float Mass = 1.0f;
        float LinearDamping = g_DefaultLinearDamping;
        Vector AngularDamping = g_DefaultAngularDamping;
        // The star-system id. BuildIVPSphere and ReMakePhysicalR copy it onto
        // CObject::PhysicsSystemID, the key into the systems map that GetCurrentTime, Startup
        // and Update take.
        unsigned SystemID = 0;

        int Type = ANIM_TECHNIQUE_MERGED; // AnimTechnique for the child parts

        unsigned char PhysicalUnmoveable = 0;
        unsigned char EnableCollisions = 1; // BuildIVPReal reads this
        char Name[8] = {};           // the object id as decimal text
        unsigned char HasInertia = 0;
        Vector Inertia{0.0f, 0.0f, 0.0f};
    };

    // ---- DetachParms ----
    // The parameters for Detach, which hands them unchanged to the body builder; the name, mass
    // and inertia fields work as in CreateParms. Both callers in the original fill the same
    // values: the default dampings, an empty name, mass 1 (the explosion's piece detach then
    // sets radius * 200) and no inertia. A default-constructed record holds these values
    // (dampings read from the globals at construction).
    struct DetachParms
    {
        float LinearDamping = g_DefaultLinearDamping;
        Vector AngularDamping = g_DefaultAngularDamping;
        char Name[8] = {};           // NUL-terminated
        float Mass = 1.0f;
        unsigned char HasInertia = 0;
        Vector Inertia{0.0f, 0.0f, 0.0f};
    };

    // ---- CObjectCB ----
    // The phantom intruder callback that PhantomParms carries. CreatePhantom stores it with the
    // phantom; the phantom's listener calls Added when an intruder's CObject enters the phantom
    // and Deleted when it leaves, and drops the callback without a call when the phantom goes
    // away. Implemented by Server's CSrvMedMine and by CEShieldGenerator and
    // CSphereIntruderChecker. It has no virtual destructor, as in the original.
    struct CObjectCB
    {
        virtual void Added(CObject* obj) = 0;     // an intruder entered the phantom
        virtual void Deleted(CObject* obj) = 0;   // an intruder left it
    };

    // ---- PhantomParms ----
    // The parameters of the three CreatePhantom overloads. Both builders in the original fill
    // every field, with the identity as Orientation.
    struct PhantomParms
    {
        unsigned SystemID;
        // Goes to the body template's flags, as CreateParms::PhysicalUnmoveable does.
        unsigned char PhysicalUnmoveable;

        // The phantom's client data: 1 = a recursive (compound) mindist is resolved to its
        // ledge pair and not tracked.
        unsigned char ResolveCompoundMindists;
        char Name[10];              // collision-group name
        Vector Position;
        Matrix Orientation;
        CObjectCB* Listener;        // phantom enter/leave listener (see CObjectCB above)
    };

    // ---- RayHit ----
    // FindRayCollisions / FindRayIntersect output.
    struct RayHit
    {
        CObject* Object;
        Vector Point;
        Vector Normal;
        // The id of the hit part, or 0 when the hit has none. The exe's camera ray pick matches
        // it against the part ids in the CObject's PartMap.
        unsigned PartID;
    };

    // ---- CollisionEvent ----
    // One collision of a system's last step; GetCollisions returns the system's events as the
    // range [begin, end). Server reads Point as the shared contact point and negates
    // SurfaceNormal and RelativeVelocity for side B.
    struct CollisionEvent
    {
        CObject* ObjectA;
        CObject* ObjectB;
        unsigned PartIDA;
        unsigned PartIDB;
        Vector Point;
        // The IVP collision situation's surf_normal (GenerateCollisions) or the beam contact's
        // world normal.
        Vector SurfaceNormal;
        // The situation's relative speed, or beam velocity minus surface speed.
        Vector RelativeVelocity;
    };

    // ---- IVP_Time ----
    // GetCurrentTime returns the global class IVP_Time, IVP's split-precision time stamp
    // (src/ThirdParty/IVP/ivp_physics/ivp_core.h); callers include ivp_core.h for the
    // complete type.

    // ---- Controller ----
    // The base of the game's IVP force controllers (CShip, CEEngine, CEThruster, CSteering,
    // CNudgeEngine, CStrafeEngine, CJumpInAction, CLaunchAction, LaneAction). Its direct base
    // is IVP_Controller_Dependent, as in the original, which adds no virtual function and no
    // field. get_minimum_simulation_frequency and reset_time keep IVP_Controller's defaults.
    // C4275: IVP_Controller_Dependent is not exported; Common.dll exports no IVP symbol either,
    // only CController's own members.
#pragma warning(push)
#pragma warning(disable : 4275)
    struct COMMON_API CController : public IVP_Controller_Dependent  // retail: Controller
    {
    public:
        CController();
        CController(CController const& other);
        // Overrides IVP_Controller's virtual destructor.
        virtual ~CController();

        CController& operator=(CController const& other);

        static void __cdecl Register(CController* ctrl, CObject* object);
        static void __cdecl UnRegister(CController* ctrl);

        void Push(Vector const& force, float dt);  // retail: push
        void Rotate(Vector const& torque, float dt);  // retail: rotate

    protected:
        // All four are protected, as in the original. get_associated_controlled_cores hands
        // IVP the m_Cores vector.
        void core_is_going_to_be_deleted_event(IVP_Core* core) override;
        IVP_U_Vector<IVP_Core>* get_associated_controlled_cores() override;
        // Pure, as in the original, so CController is abstract; every concrete controller
        // overrides it. IVP's simulation unit calls it once per PSI.
        void do_simulation_controller(IVP_Event_Sim* eventSim,
                                      IVP_U_Vector<IVP_Core>* coreList) override = 0;
        IVP_CONTROLLER_PRIORITY get_controller_priority() override;
        void Wakeup();  // retail: wakeup

    private:
        // The controlled cores, the vector get_associated_controlled_cores hands to IVP.
        // Register adds the object's core; the destructor, UnRegister and
        // core_is_going_to_be_deleted_event detach the controller and empty it.
        IVP_U_Vector<IVP_Core> m_Cores;
        // The original has a dword here that only the copy constructor and operator= copy;
        // nothing else writes or reads it, and the port leaves it out. Clear() still compares elems with
        // the address just past the vector (IVP's inline-buffer test), which elems never holds
        // here.
    };
#pragma warning(pop)

    // ---- Startup / Shutdown ----
    COMMON_API void __cdecl Startup(unsigned systemID);
    COMMON_API void __cdecl Shutdown(unsigned systemID);

    // ---- Update ----
    // Looks up the system's world and runs one IVP environment simulation step of dt.
    COMMON_API void __cdecl Update(unsigned systemID, float dt);

    // ---- Build hulls ----
    // retail: BuildIVP_Real
    COMMON_API void __cdecl BuildIVPReal(CObject* object, CreateParms const& parms);
    // retail: BuildIVP_Sphere
    COMMON_API void __cdecl BuildIVPSphere(CObject* object, float radius, CreateParms const& parms);

    // ---- Golem controller (CObject::GolemController) ----
    // CFLControllerGolem is an IVP controller: its constructor registers it with the body's
    // core and its destructor detaches it. Its full definition is in FLControllerGolem.cpp. Its
    // two target setters, set_target_position and set_target_quaternion, are members of the base
    // IVP_Controller_Golem (ivp_controller.h); AnimDB::Update calls them on the controller
    // directly. None of the functions below is exported, so none is COMMON_API.

    // Beams a body onto an absolute world pose by re-seating its fixed offset inside its own
    // IVP_Core; see the definition in FLControllerGolem.cpp.
    //
    // The original takes a fifth argument that both callers push and the body never reads; it
    // is dropped here.
    //
    // referenceBodyOrNull is an IVP_Real_Object whose cached narrow-phase world transform
    // pre-multiplies the requested pose. Both callers pass null.
    //
    // worldQuat is an IVP_U_Quat in IVP's (x, y, z, w) order, the same convention as
    // IVP_Controller_Golem::set_target_quaternion.
    // Always returns 1, as in the original; neither caller inspects the result.
    bool __cdecl BeamBodyToWorldPose(IVP_Real_Object* referenceBodyOrNull,
                                     IVP_Real_Object* body,
                                     IVP_U_Quat const* worldQuat,
                                     Vector const& worldPosition);

    // The per-child-part physics finalize: switches on CreateParms::Type, builds and primes the
    // golem for ANIM_TECHNIQUE_GOLEM, and for ANIM_TECHNIQUE_MERGED welds the child body into
    // its root's core. See its definition in FLControllerGolem.cpp for what is and is not
    // ported.
    void __cdecl AttachGolemController(CObject* object, CreateParms const& parms);

    // ---- Attach / Detach ----
    COMMON_API void __cdecl Attach(CObject* parent, CObject* child);
    COMMON_API void __cdecl Detach(CObject* object, DetachParms const& parms);

    // ---- Mass / inertia ----
    COMMON_API void __cdecl SetMass(CObject* object, float mass);
    COMMON_API float __cdecl GetMass(CObject const* object);
    COMMON_API void __cdecl SetMomentOfInertia(CObject* object, Vector const& inertia);
    COMMON_API Vector __cdecl GetMomentOfInertia(CObject const* object);

    // ---- Damping ----
    COMMON_API void __cdecl GetDamping(CObject const* object, float& outLinear, Vector& outAngular);
    COMMON_API void __cdecl SetDamping(CObject* object, float linear, Vector const& angular);

    // ---- Velocity / angular velocity ----
    COMMON_API Vector __cdecl GetVelocity(CObject const* object);
    COMMON_API void __cdecl AddToVelocity(CObject* object, Vector const& delta);
    COMMON_API Vector __cdecl GetAngularVelocityOS(CObject const* object);
    COMMON_API void __cdecl AddToAngularVelocityOS(CObject* object, Vector const& delta);

    // ---- Impulses ----
    COMMON_API void __cdecl AddImpulseAtPoint(CObject* object, Vector const& impulse, Vector const& point);
    COMMON_API void __cdecl LinearImpulse(CObject* object, Vector const& direction, float magnitude);
    COMMON_API void __cdecl AngularImpulse(CObject* object, Vector const& axis, float magnitude);
    COMMON_API void __cdecl AngularImpulseOS(CObject* object, Vector const& axis, float magnitude);

    // ---- Activation ----
    COMMON_API void __cdecl Wakeup(CObject* object);
    COMMON_API void __cdecl DeactivatePhysics(CObject* object);
    COMMON_API void __cdecl DeactivatePhysicsR(CObject* object);

    // ---- Collision state ----
    COMMON_API bool __cdecl GetCollisionState(CObject const* object);
    COMMON_API void __cdecl SetCollisionState(CObject* object, bool enable);
    COMMON_API char const* __cdecl GetCollisionGroup(CObject const* object);
    COMMON_API void __cdecl SetCollisionGroup(CObject* object, char const* const group);

    // ---- Center of mass / radius ----
    COMMON_API Vector __cdecl GetCenterOfMass(CObject const* object);
    COMMON_API float __cdecl GetRadiusR(CObject const* object, bool includeChildren, Vector& outCenter);

    // ---- BeamR ----
    COMMON_API void __cdecl BeamR(CObject* object, Vector const& pos, Matrix const& orient, bool flag);

    // ---- Remote correction (RC) ----
    COMMON_API void __cdecl RCBegin(CSimple* object, Vector const& pos, Vector const& vel,
                          Quaternion const& orient, Vector const& angVel);
    COMMON_API void __cdecl RCSet(CSimple* object, Vector const& pos, Quaternion const& orient, double time);
    COMMON_API void __cdecl RCEnd(CSimple* object);

    // ---- ReMake / UnMake ----
    COMMON_API void __cdecl ReMakePhysicalR(CObject* object, CreateParms const& parms, float radius);
    COMMON_API void __cdecl UnMakePhysicalR(CObject* object);

    // ---- Phantoms ----
    COMMON_API int __cdecl CreatePhantom(PhantomParms const& parms, Vector const& pos, void*& outHandle);
    COMMON_API int __cdecl CreatePhantom(PhantomParms const& parms, float radius, void*& outHandle);
    COMMON_API int __cdecl CreatePhantom(PhantomParms const& parms, PhyArch::Part const& part, void*& outHandle);
    COMMON_API void __cdecl DestroyPhantom(void* handle);
    COMMON_API int __cdecl AttachPhantom(CObject* object, void* handle);
    COMMON_API int __cdecl DetachPhantom(void* handle);
    COMMON_API bool __cdecl GetCollisionStatePhantom(void* const handle);
    COMMON_API void __cdecl SetCollisionStatePhantom(void* handle, bool enable);
    COMMON_API bool __cdecl GetClosestPhantomIntruderPos(void* handle, unsigned filterA, unsigned filterB,
                                               CSimple*& outObject, Vector& outPos);

    // ---- Queries ----
    COMMON_API int __cdecl FindRayCollisions(unsigned systemID, Vector const& from, Vector const& to,
                                   RayHit* hits, int maxHits);
    COMMON_API int __cdecl FindRayIntersect(CObject* object, Vector const& from, Vector const& to,
                                  RayHit* hits, int maxHits);
    COMMON_API int __cdecl FindSphereCollisions(unsigned systemID, Vector const& center, float radius,
                                      CObject** outObjects, int maxObjects);
    COMMON_API void __cdecl GenerateCollisions(CBeam* beam);
    COMMON_API void __cdecl GetCollisions(unsigned systemID, CollisionEvent const*& begin,
                                CollisionEvent const*& end);

    // ---- Misc ----
    COMMON_API bool __cdecl AnyActive();
    COMMON_API unsigned __cdecl MovingObjectCount(unsigned systemID);
    // The number of simulation steps the system has run; 0 for a system that does not exist.
    COMMON_API unsigned __cdecl GetStepCount(unsigned systemID);
#ifdef GetCurrentTime
#undef GetCurrentTime
#endif
    COMMON_API IVP_Time __cdecl GetCurrentTime(unsigned systemID);
}

// ---- Collision (free functions, namespace Collision) ----
namespace Collision
{
    COMMON_API bool __cdecl Load(class INIReader& reader);
    COMMON_API void __cdecl Free();
    COMMON_API float __cdecl GetImpactDamageFromType(unsigned typeID);
    COMMON_API float __cdecl CalcCollisionDamage(unsigned typeID, Vector const& normal, Vector const& relVel);
    COMMON_API float __cdecl CalcCollisionDamage(float speed, float mass, float otherMass);
}

// ---- Instance detach helpers (not exported) ----
// Both unlink instanceID's joint from its parent instance. When the instance is its owning
// CObject's own root: DetachInstanceInPlace releases that object, DetachInstance makes it a free
// physics body (PhySys::Detach) and returns it. Otherwise the instance is a sub-part of the owner:
// DetachInstanceInPlace erases the PartMap entries below it and destroys the instance,
// DetachInstance splits it off into a new object (PhySys_SplitInstance).
// Bodies: src/Game/Common/Physics/PhySysBuild.cpp (end of file).
void __cdecl DetachInstanceInPlace(long instanceID);
CObject* __cdecl DetachInstance(long instanceID, PhySys::DetachParms const& parms);
