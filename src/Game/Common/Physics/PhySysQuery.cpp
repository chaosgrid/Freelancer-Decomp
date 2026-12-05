// PhySys object queries and impulses: mass, inertia, damping, velocity, impulses, collision
// state and group, centre of mass and radius, and the ray, sphere and beam collision searches.
//
// Each function takes the CObject whose Ipion body it reads or changes. Other PhySys source
// files are listed in PhySys.cpp.
//
// Retail: Common.dll, Common\physys.cpp and Common\PhyObj.cpp.

#include "PhySysInternal.h"
#include "Common/RemotePhysics.h"
#include "Common/PhyCollisionStateManager.h"
#include "Port/BitCast.h"  // BitCast
#include "ivp_utility/ivp_core_trap.h"      // IVP_CoreTrap -- retail's `MOV [0],0`

using namespace CmnPhySys;

// ============================================================================
// Mass / Inertia
// ============================================================================

// FUN_062841c0. No pointer is tested. change_mass scales the inertia by NewMass / Mass, then
// the saved pre-scale inertia is written back: only the mass changes.
void __cdecl PhySys::SetMass(CObject* object, float mass)
{
    IVP_Core* const core = object->m_BodyPtr->core;
    Vector const savedInertia = core->RotInertia;
    object->m_BodyPtr->change_mass(mass);
    object->m_BodyPtr->core->set_rotation_inertia(&savedInertia);
}

// FUN_06284220. Nothing tested.
float __cdecl PhySys::GetMass(CObject const* object)
{
    return object->m_BodyPtr->core->Mass;
}

// FUN_06284240. Nothing tested.
void __cdecl PhySys::SetMomentOfInertia(CObject* object, Vector const& inertia)
{
    Vector const copy = inertia;
    object->m_BodyPtr->core->set_rotation_inertia(&copy);
}

// FUN_06284290. Nothing tested.
Vector __cdecl PhySys::GetMomentOfInertia(CObject const* object)
{
    IVP_Core const* const core = object->m_BodyPtr->core;
    Vector result;
    result.x = core->RotInertia.x;
    result.y = core->RotInertia.y;
    result.z = core->RotInertia.z;
    return result;
}

// ============================================================================
// Damping
// ============================================================================

// FUN_06285570. Nothing tested.
void __cdecl PhySys::GetDamping(CObject const* object, float& outLinear, Vector& outAngular)
{
    IVP_Core const* const core = object->m_BodyPtr->core;
    outLinear = core->SpeedDamp;
    outAngular.x = core->RotSpeedDamp.x;
    outAngular.y = core->RotSpeedDamp.y;
    outAngular.z = core->RotSpeedDamp.z;
}

// FUN_062855c0. The angular triple is copied as four dwords; retail's fourth (+0x30) is an
// unwritten stack slot, the port stores 0.
void __cdecl PhySys::SetDamping(CObject* object, float linear, Vector const& angular)
{
    IVP_Core* const core = object->m_BodyPtr->core;
    core->SpeedDamp = linear;
    core->RotSpeedDamp.x = angular.x;
    core->RotSpeedDamp.y = angular.y;
    core->RotSpeedDamp.z = angular.z;
    core->CenterOfMassX = 0.0f;               // garbage in retail
}

// ============================================================================
// Velocity / Angular velocity
// ============================================================================

Vector __cdecl PhySys::GetVelocity(CObject const* object)
{
    // FUN_062857f0. Neither Object nor the body's core is tested.
    Vector result;
    result.x = 0.0f;
    result.y = 0.0f;
    result.z = 0.0f;

    if (!SinglePlayer())
    {
        // A CRemotePhysicsController (dynamic_cast, as retail's __RTDynamicCast) answers with
        // its own velocity; any other controller, or none, falls through to the core.
        IVP_Controller* const rc = object->m_GolemController;
        if (rc != nullptr)
        {
            CRemotePhysicsController* const remote = dynamic_cast<CRemotePhysicsController*>(rc);
            if (remote != nullptr)
                return remote->m_Velocity;                                 // this+0x348
        }
    }

    // A null body gives zero.
    IVP_Real_Object const* const body = object->m_BodyPtr;
    if (body != nullptr)
    {
        result.x = body->core->Speed.x;
        result.y = body->core->Speed.y;
        result.z = body->core->Speed.z;
    }
    return result;
}

void __cdecl PhySys::AddToVelocity(CObject* object, Vector const& delta)
{
    // FUN_06285740: async_add_speed_object_ws (fourth dword unwritten). Nothing is tested.
    IVP_U_Point speedWs;
    speedWs.set(delta.x, delta.y, delta.z);
    object->m_BodyPtr->async_add_speed_object_ws(&speedWs);
}

// FUN_062857a0. Nothing tested.
Vector __cdecl PhySys::GetAngularVelocityOS(CObject const* object)
{
    IVP_Core const* const core = object->m_BodyPtr->core;
    Vector result;
    result.x = core->RotSpeed.x;
    result.y = core->RotSpeed.y;
    result.z = core->RotSpeed.z;
    return result;
}

void __cdecl PhySys::AddToAngularVelocityOS(CObject* object, Vector const& delta)
{
    // FUN_06285770: the same shape as AddToVelocity, into async_add_rot_speed_object_cs.
    // Nothing is tested.
    IVP_U_Point rotSpeedCs;
    rotSpeedCs.set(delta.x, delta.y, delta.z);
    object->m_BodyPtr->async_add_rot_speed_object_cs(&rotSpeedCs);
}

// ============================================================================
// Impulses
// ============================================================================

void __cdecl PhySys::AddImpulseAtPoint(CObject* object, Vector const& impulse, Vector const& point)
{
    // FUN_06285630: the fourth dword of each copy is left unwritten. Nothing is tested.
    IVP_U_Point impulseWs;
    impulseWs.set(impulse.x, impulse.y, impulse.z);
    IVP_U_Point pointWs;
    pointWs.set(point.x, point.y, point.z);
    object->m_BodyPtr->async_push_object_ws(&pointWs, &impulseWs);
}

// FUN_06285680. Nothing tested.
void __cdecl PhySys::LinearImpulse(CObject* object, Vector const& direction, float magnitude)
{
    Vector const copy = direction;
    object->m_BodyPtr->core->push_core_linear(&copy, magnitude);
}

// FUN_062856c0
void __cdecl PhySys::AngularImpulse(CObject* object, Vector const& axis, float magnitude)
{
    Vector const copy = axis;
    object->m_BodyPtr->core->push_core_angular_ws(&copy, magnitude);
}

// FUN_06285700
void __cdecl PhySys::AngularImpulseOS(CObject* object, Vector const& axis, float magnitude)
{
    Vector const copy = axis;
    object->m_BodyPtr->core->push_core_angular_cs(&copy, magnitude);
}

// ============================================================================
// Activation
// ============================================================================

void __cdecl PhySys::Wakeup(CObject* object)
{
    // FUN_06285620. Neither pointer is tested.
    object->m_BodyPtr->EnsureInSimulation();
}

// ============================================================================
// Collision state
// ============================================================================

// FUN_062858c0: the manager is not tested.
bool __cdecl PhySys::GetCollisionState(CObject const* object)
{
    if (object->m_BodyPtr == nullptr)
        return false;
    return object->m_CollisionStateMgr->GetDesiredCollisionState();
}

// FUN_062858e0
void __cdecl PhySys::SetCollisionState(CObject* object, bool enable)
{
    if (object->m_BodyPtr == nullptr)
        return;
    object->m_CollisionStateMgr->EnableCollisions(enable, true);
}

// FUN_06284e10. Nothing tested.
char const* __cdecl PhySys::GetCollisionGroup(CObject const* object)
{
    return object->m_BodyPtr->name;
}

// FUN_06284e20: then the body rechecks its collision filter. Nothing tested.
void __cdecl PhySys::SetCollisionGroup(CObject* object, char const* const group)
{
    IVP_Real_Object* const body = object->m_BodyPtr;
    SafeStrcpy(body->name, 8, group);
    object->m_BodyPtr->recheck_collision_filter();
}

// ============================================================================
// Center of mass / Radius
// ============================================================================

// FUN_06284570. No null tests.
Vector __cdecl PhySys::GetCenterOfMass(CObject const* object)
{
    IVP_U_Matrix world;
    object->m_BodyPtr->get_m_world_f_object_AT(&world);

    Vector result;
    IVP_SurfaceManager* const manager = object->m_SurfaceManager;
    if (manager == nullptr)
    {
        // The body origin.
        result.x = world.vv.k[0];
        result.y = world.vv.k[1];
        result.z = world.vv.k[2];
        return result;
    }

    // The surface's mass centre in object space.
    float center[3];
    manager->get_mass_center(center);

    // x87: X0, Y0 and Z1 stay on the stack; Z0, X1 and Y1 are stored as floats; each result
    // is rounded once.
    IVP_U_Point const* const rows = world.rows;
    double const x0 = (double)(rows[0].k[0]) * center[0];
    double const y0 = (double)(rows[1].k[0]) * center[0];
    float const z0 = (float)((double)(rows[2].k[0]) * center[0]);
    float const x1 = (float)((double)(rows[0].k[1]) * center[1] + x0);
    float const y1 = (float)((double)(rows[1].k[1]) * center[1] + y0);
    double const z1 = (double)(rows[2].k[1]) * center[1] + z0;
    result.x = (float)((double)(rows[0].k[2]) * center[2] + x1 + world.vv.k[0]);
    result.y = (float)((double)(rows[1].k[2]) * center[2] + y1 + world.vv.k[1]);
    result.z = (float)((double)(rows[2].k[2]) * center[2] + z1 + world.vv.k[2]);
    return result;
}

// Helpers local to this file.
namespace
{
    // FUN_062842e0 (cdecl): the radius of Object's own body. False without a body. A body with
    // a phantom controller answers true and leaves *OutRadius alone. Otherwise *OutRadius =
    // extra_radius + the shape radius: object_type 2 asks the surface manager for the radius around
    // its mass centre, object_type 3 takes |shift_core_f_object|.
    bool PhySys_GetBodyRadius(CObject const* object, float* outRadius)
    {
        IVP_Real_Object* const body = object->m_BodyPtr;
        if (body == nullptr)
            return false;
        if (body->controller_phantom != nullptr)
            return true;

        float shapeRadius = 0.0f;
        if (body->object_type == IVP_POLYGON)
        {
            float massCenter[3];
            float radiusDeviation;
            object->m_SurfaceManager->get_mass_center(massCenter);
            object->m_SurfaceManager->get_radius_and_radius_dev_to_given_center(massCenter, &shapeRadius,
                                                                              &radiusDeviation);
        }
        else if (body->object_type == IVP_BALL)
        {
            // x87: the length stays unrounded until stored.
            IVP_U_Point const& shift = body->shift_core_f_object;
            double const x = shift.k[0];
            double const y = shift.k[1];
            double const z = shift.k[2];
            shapeRadius = (float)(sqrt((x * x + y * y) + z * z));
        }
        else
        {
            // Retail's `MOV dword ptr [0],0`, a trap in every build.
            IVP_CoreTrap();
        }

        *outRadius = (float)((double)(body->extra_radius) + shapeRadius);
        return true;
    }

    float PhySys_GetChildrenRadius(Vector const& center, CObject const* owner, long instance,
                                   bool includeChildren, uint32_t useHullSlot);

    // FUN_06284390 (cdecl).
    // Retail quirk kept: the radius lives in the UseHull argument's own stack slot and the hull
    // flag in the low byte of the Object argument's slot. A path that writes neither
    // (GetBodyRadius without a body or for a phantom body, an unknown mode) keeps the argument
    // bits: the radius is UseHullSlot read as a float (1.4e-45f from GetRadiusR), the flag the
    // Object pointer's low byte. On the recursive calls those bits are an object address, so
    // the values differ from retail's.
    float PhySys_GetRadius(CObject const* object, bool includeChildren, uint32_t useHullSlot, Vector& outCenter)
    {
        float radius;                                       // the UseHull slot
        BitCopy(radius, useHullSlot);
        uint32_t objectSlot = (uint32_t)(uintptr_t)object; // its low byte is the flag
        switch (object->m_PhysicsControlMode)
        {
        case PhySys::ANIM_TECHNIQUE_NONE:
            // With phantoms attached the body radius, else the core's.
            if (!object->m_Phantoms.empty())
            {
                PhySys_GetBodyRadius(object, &radius);
                objectSlot = (objectSlot & ~0xffu) | 1u;
            }
            else
            {
                radius = object->m_BodyPtr->get_upper_limit_radius();
                objectSlot &= ~0xffu;
            }
            break;
        case PhySys::ANIM_TECHNIQUE_GOLEM:
            if (includeChildren)
                radius = object->m_BodyPtr->get_upper_limit_radius();
            else
                radius = 0.0f;
            objectSlot &= ~0xffu;
            break;
        case PhySys::ANIM_TECHNIQUE_MERGED:
            if ((uint8_t)useHullSlot != 0)
            {
                PhySys_GetBodyRadius(object, &radius);
                objectSlot = (objectSlot & ~0xffu) | 1u;
            }
            else
            {
                radius = 0.0f;
                objectSlot &= ~0xffu;
            }
            break;
        default:
            // Neither slot is written.
            g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s", g_PhySysSource, 0xc8,
                  "PhySys::GetRadiusR(): Unknown anim_technique!");
            break;
        }

        outCenter = PhySys::GetCenterOfMass(object);

        // Without children and without the flag byte, the body radius stands. Otherwise the
        // farthest child sphere wins when strictly larger; the whole Object slot dword is passed
        // as the callee's UseHull argument.
        if (!includeChildren && (uint8_t)objectSlot == 0)
            return radius;

        float const childRadius = PhySys_GetChildrenRadius(outCenter, object, object->m_EngineInstanceID,
                                                           includeChildren, objectSlot);
        if (childRadius > radius)
            return childRadius;
        return radius;
    }

    // FUN_06284480 (cdecl): the largest `child radius + distance(child centre, Center)` over
    // Instance's children; instances of Owner itself are descended into.
    float PhySys_GetChildrenRadius(Vector const& center, CObject const* owner, long instance,
                                   bool includeChildren, uint32_t useHullSlot)
    {
        float maximum = 0.0f;
        for (long child = PhySys_RelatedInstance(instance, 1, -1); child != -1;
             child = PhySys_RelatedInstance(instance, 1, child))
        {
            CObject const* const childObject = PhySys_InstanceObject(child);
            double candidate;
            if (childObject == owner)
            {
                candidate = PhySys_GetChildrenRadius(center, owner, child, includeChildren, useHullSlot);
            }
            else
            {
                // x87: the squares summed z, x, then y, all unrounded.
                Vector childCenter;
                float const childRadius = PhySys_GetRadius(childObject, includeChildren, useHullSlot, childCenter);
                double const dx = (double)(childCenter.x) - center.x;
                double const dy = (double)(childCenter.y) - center.y;
                double const dz = (double)(childCenter.z) - center.z;
                candidate = childRadius + sqrt((dz * dz + dx * dx) + dy * dy);
            }

            // Only a strictly greater candidate is taken.
            if (candidate > maximum)
                maximum = (float)(candidate);
        }
        return maximum;
    }
} // namespace

// FUN_06284370
float __cdecl PhySys::GetRadiusR(CObject const* object, bool includeChildren, Vector& outCenter)
{
    return PhySys_GetRadius(object, includeChildren, 1, outCenter);
}

// ============================================================================
// BeamR
// ============================================================================

// Helpers local to this file.
namespace
{
    // The object's Orientation (+0x08) and m_WorldPosition (+0x2c) as one 12-float transform,
    // as retail copies it.
    Transform& PhySys_ObjectTransform(CObject* object)
    {
        static_assert(offsetof(CObject, m_WorldPosition) == offsetof(CObject, m_Orientation) + sizeof(Matrix),
                      "CObject: Orientation and WorldPosition are one Transform");
        return *reinterpret_cast<Transform*>(&object->m_Orientation);
    }

    // FUN_06284f70, called with the nine elements pushed in column order: the transpose.
    Matrix PhySys_Transpose(Matrix const& m)
    {
        Matrix out;
        for (int row = 0; row < 3; ++row)
        {
            for (int column = 0; column < 3; ++column)
                out.e[row][column] = m.e[column][row];
        }
        return out;
    }

    // FUN_06284fc0 (cdecl): beams Object's body to NewXform, carries every attached phantom
    // along (its offset kept in the object's old frame), then the object takes NewXform and its
    // jointed children are re-posed.
    void PhySys_BeamObject(CObject* object, Transform const* newXform, bool optimize)
    {
        CI3DMathEngine* const math = Acquire3DMathEngine();

        IVP_U_Point position;
        position.set(newXform->translation.x, newXform->translation.y, newXform->translation.z);

        // The engine's (W, X, Y, Z) stored as IVP's (x, y, z, w).
        Quaternion quat;
        math->MatrixToQuaternion(quat, newXform->rotation);
        IVP_U_Quat rotation;
        rotation.x = quat.x;
        rotation.y = quat.y;
        rotation.z = quat.z;
        rotation.w = quat.w;

        // The body is not tested.
        object->m_BodyPtr->beam_object_to_new_position(&rotation, &position, optimize ? 1 : 0);

        // Each attached phantom keeps its offset: Local = transpose(old Orientation) *
        // (PhantomPos - old m_WorldPosition), NewPos = NewXform * Local.
        if (!object->m_Phantoms.empty())
        {
            Matrix const invRotation = PhySys_Transpose(object->m_Orientation);
            for (std::list<void*>::iterator it = object->m_Phantoms.begin(); it != object->m_Phantoms.end(); ++it)
            {
                Vector phantomPosition;
                PhySys_GetPhantomPosition(*it, &phantomPosition);
                Vector offset;
                offset.x = (float)((double)(phantomPosition.x) - object->m_WorldPosition.x);
                offset.y = (float)((double)(phantomPosition.y) - object->m_WorldPosition.y);
                offset.z = (float)((double)(phantomPosition.z) - object->m_WorldPosition.z);

                Vector local;
                math->TransformMatrix(local, invRotation, offset);

                Vector newPosition;
                math->TransformXform(newPosition, *newXform, local);
                Vector target;
                target.x = newPosition.x;
                target.y = newPosition.y;
                target.z = newPosition.z;
                PhySys_SetPhantomPosition(*it, &target);
            }
        }

        PhySys_ObjectTransform(object) = *newXform;
        PhySys_UpdateJointedChildren(object->m_EngineInstanceID, object);
    }

    // FUN_06285190 (cdecl; PhySys::_BeamR_Children in PhyObj.cpp): a child whose user data is
    // Object itself is only recursed into. Any other child object gets ChildNew = NewXform *
    // (InvXform * ChildOld), then by its control mode: 1 -> the body is beamed, 2 -> the
    // transform is stored and the jointed children re-posed, else an error; then it is
    // recursed into. The child object is not tested for null.
    void PhySys_BeamR_Children(CObject* object, long instance, Transform const* newXform,
                               Transform const* invXform, bool optimize)
    {
        for (long childInstance = PhySys_RelatedInstance(instance, 1, -1); childInstance != -1;
             childInstance = PhySys_RelatedInstance(instance, 1, childInstance))
        {
            CObject* const childObject = PhySys_InstanceObject(childInstance);
            if (childObject == object)
            {
                PhySys_BeamR_Children(object, childInstance, newXform, invXform, optimize);
                continue;
            }

            CI3DMathEngine* const math = Acquire3DMathEngine();
            Transform const childOld = PhySys_ObjectTransform(childObject);
            Transform relative;
            math->MulTransform(relative, *invXform, childOld);
            Transform childNew;
            math->MulTransform(childNew, *newXform, relative);

            if (childObject->m_PhysicsControlMode == PhySys::ANIM_TECHNIQUE_GOLEM)
            {
                PhySys_BeamObject(childObject, &childNew, optimize);
            }
            else if (childObject->m_PhysicsControlMode == PhySys::ANIM_TECHNIQUE_MERGED)
            {
                PhySys_ObjectTransform(childObject) = childNew;
                PhySys_UpdateJointedChildren(childInstance, childObject);
            }
            else
            {
                g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s", g_PhyObjSource, 0x21d,
                      "Unknown anim_technique in PhySys::_BeamR_Children()");
            }

            PhySys_BeamR_Children(childObject, childInstance, newXform, invXform, optimize);
        }
    }
} // namespace

// FUN_06284e50
void __cdecl PhySys::BeamR(CObject* object, Vector const& pos, Matrix const& orient, bool flag)
{
    Transform newXform;
    newXform.rotation = orient;
    newXform.translation.x = pos.x;
    newXform.translation.y = pos.y;
    newXform.translation.z = pos.z;

    // The inverse of Object's current transform. Object is not tested.
    Vector rotated;
    Acquire3DMathEngine()->TransposeTransform(rotated, object->m_Orientation, object->m_WorldPosition);
    Transform invXform;
    invXform.rotation = PhySys_Transpose(object->m_Orientation);
    invXform.translation.x = -rotated.x;
    invXform.translation.y = -rotated.y;
    invXform.translation.z = -rotated.z;

    PhySys_BeamObject(object, &newXform, flag);
    PhySys_BeamR_Children(object, object->m_EngineInstanceID, &newXform, &invXform, flag);
}

// Helpers local to this file.
namespace
{
    // FUN_06289c90 (cdecl): Template's ray against Object's body only; nearest hit first, at
    // most MaxHits, client-less hits skipped. Unlike PhysicalSystem::FindRayCollisions, x stays
    // on the x87 stack and no normal is written.
    int PhySys_FindRayIntersectObject(CObject* object, IVP_Ray_Solver_Template const* vpRaySolverTemplate,
                                      PhySys::RayHit* hits, int maxHits)
    {
        IVP_Ray_Solver_Min_Hash solver(vpRaySolverTemplate);
        solver.check_ray_against_object(object->m_BodyPtr);

        const float startX = vpRaySolverTemplate->ray_start_point.x;
        const float startY = vpRaySolverTemplate->ray_start_point.y;
        const float startZ = vpRaySolverTemplate->ray_start_point.z;
        const float dirX = vpRaySolverTemplate->ray_normized_direction.x;
        const float dirY = vpRaySolverTemplate->ray_normized_direction.y;
        const float dirZ = vpRaySolverTemplate->ray_normized_direction.z;

        int count = 0;
        PhySys::RayHit* out = hits;
        for (;;)
        {
            IVP_Ray_Hit* const hit = static_cast<IVP_Ray_Hit*>(solver.min_hash.find_min_elem());
            if (hit == nullptr || count >= maxHits)
                break;

            CObject* const client = static_cast<CObject*>(hit->hit_real_object->client_data);
            if (client != nullptr)
            {
                out->object = client;

                // x87: x * distance stays unrounded; the y / z products are stored first.
                const double distance = hit->hit_distance;
                const double scaledX = dirX * distance;
                const float scaledY = (float)(dirY * distance);
                const float scaledZ = (float)(dirZ * distance);
                out->point.x = (float)(scaledX + startX);
                out->point.y = (float)((double)(scaledY) + startY);
                out->point.z = (float)((double)(scaledZ) + startZ);

                out->partID = (hit->hit_compact_ledge != nullptr)
                                  ? (unsigned)hit->hit_compact_ledge->ClientData
                                  : 0;
                ++count;
                ++out;
            }

            solver.min_hash.remove(hit);
        }
        return count;
    }
} // namespace

int __cdecl PhySys::FindRayCollisions(unsigned systemID, Vector const& from, Vector const& to,
                                       RayHit* hits, int maxHits)
{
    // FUN_06289c20: a miss returns 0.
    std::map<unsigned, CPhysicalSystem>::iterator systemIt = g_PhysicalSystems.find(systemID);
    if (systemIt == g_PhysicalSystems.end())
        return 0;

    return systemIt->second.FindRayCollisions(from, to, hits, maxHits);
}

// FUN_06289ef0
int __cdecl PhySys::FindRayIntersect(CObject* object, Vector const& from, Vector const& to,
                                      RayHit* hits, int maxHits)
{
    // x87: z is stored but its unrounded value is used for its own square, and InvLength * dz
    // stays on the stack until stored.
    const float dx = (float)((double)(to.x) - from.x);
    const float dy = (float)((double)(to.y) - from.y);
    const double dzExact = (double)(to.z) - from.z;
    const float dz = (float)(dzExact);

    const double length = sqrt((dzExact * dz + (double)(dx) * dx) + (double)(dy) * dy);
    const double invLength = 1.0 / length;
    const float dirX = (float)(dx * invLength);
    const float dirY = (float)(dy * invLength);
    const float dirZ = (float)(invLength * dz);

    // Retail leaves both fourth floats as stack garbage; the port stores 0.
    IVP_Ray_Solver_Template vpRaySolverTemplate;
    vpRaySolverTemplate.ray_start_point.set(from.x, from.y, from.z);
    vpRaySolverTemplate.ray_start_point.hesse = 0.0f;
    vpRaySolverTemplate.ray_normized_direction.set(dirX, dirY, dirZ);
    vpRaySolverTemplate.ray_normized_direction.hesse = 0.0f;
    vpRaySolverTemplate.ray_length = (float)(length);
    vpRaySolverTemplate.ray_flags = 0;

    return PhySys_FindRayIntersectObject(object, &vpRaySolverTemplate, hits, maxHits);
}

// FUN_06289ff0 (cdecl). No miss test, unlike PhySys::FindRayCollisions: a miss queries the
// head node's unconstructed storage (retail quirk, see PhySys_FindSystem).
int __cdecl PhySys::FindSphereCollisions(unsigned systemID, Vector const& center, float radius,
                                          CObject** outObjects, int maxObjects)
{
    return PhySys_FindSystem(systemID).FindSphereCollisions(center, radius, outObjects, maxObjects);
}

void __cdecl PhySys::GenerateCollisions(CBeam* beam)
{
    // FUN_06289b20. x87: z is stored but stays unrounded on the stack.
    Vector const& source = (beam->m_Moved != 0) ? beam->m_LastPos : beam->m_WorldPosition;
    Vector delta;
    delta.x = (float)((double)(beam->m_WorldPosition.x) - source.x);
    delta.y = (float)((double)(beam->m_WorldPosition.y) - source.y);
    double const deltaZExact = (double)(beam->m_WorldPosition.z) - source.z;
    delta.z = (float)(deltaZExact);

    // The length is compared unrounded; the stored float is what is used afterwards. Returns
    // unless strictly greater than 0.0001 (NaN returns).
    double const lengthX87 = sqrt((deltaZExact * delta.z + (double)(delta.x) * delta.x) +
                                  (double)(delta.y) * delta.y);
    float const length = (float)(lengthX87);
    if (!(lengthX87 > 0.0001))
        return;

    // The system id is the beam's object database zone.
    Universe::ISystem const* const system = beam->m_ObjectDB->GetZoneDB();
    unsigned const systemID = system->GetID();

    // A miss is not tested (retail quirk, see PhySys_FindSystem).
    CPhysicalSystem& physSystem = PhySys_FindSystem(systemID);

    double const invLength = 1.0 / (double)(length);
    delta.x = (float)(delta.x * invLength);
    delta.y = (float)(delta.y * invLength);
    delta.z = (float)(delta.z * invLength);

    physSystem.GenerateCollisions(beam, delta, length);
}

void __cdecl PhySys::GetCollisions(unsigned systemID, CollisionEvent const*& begin,
                                    CollisionEvent const*& end)
{
    // FUN_06289a20. A miss is not tested (retail quirk, see PhySys_FindSystem).
    std::vector<CollisionEvent> const& collisions = PhySys_FindSystem(systemID).m_Collisions;
    begin = collisions.data();
    end = collisions.data() + collisions.size();
}

// ============================================================================
// Misc
// ============================================================================

bool __cdecl PhySys::AnyActive()
{
    // FUN_06288960: the world map's size.
    return !g_PhysicalSystems.empty();
}

unsigned __cdecl PhySys::MovingObjectCount(unsigned systemID)
{
    // FUN_06289ad0. A miss is not tested (retail quirk, see PhySys_FindSystem).
    return (unsigned)PhySys_FindSystem(systemID).m_MovingObjects.size();
}

IVP_Time __cdecl PhySys::GetCurrentTime(unsigned systemID)
{
    // FUN_06289a70: the environment's split-precision time stamp, copied verbatim as two raw
    // dwords. Neither the lookup (retail quirk, see PhySys_FindSystem) nor the environment
    // pointer is tested.
    IVP_Environment* const environment = PhySys_FindSystem(systemID).m_Environment;
    IVP_Time result;
    result.time_base = environment->current_time.time_base;
    result.time_offset = environment->current_time.time_offset;
    return result;
}

