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
#include "Port/BitCast.h"
#include "ivp_utility/ivp_core_trap.h"

using namespace CmnPhySys;

// An object whose body could not be built (BuildIVPReal logs the part and the file, a .sph
// solar with no radius builds none) has no BodyPtr. The functions below test it: a query then
// gives zero, a change does nothing.

// ============================================================================
// Mass / Inertia
// ============================================================================

// The object is not tested. change_mass scales the inertia by NewMass / Mass, then the saved
// pre-scale inertia is written back: only the mass changes.
// Retail: 0x062841c0
void __cdecl PhySys::SetMass(CObject* object, float mass)
{
    if (object->BodyPtr == nullptr)
        return;
    IVP_Core* const core = object->BodyPtr->core;
    Vector const savedInertia = core->RotInertia;
    object->BodyPtr->change_mass(mass);
    object->BodyPtr->core->set_rotation_inertia(&savedInertia);
}

// The object is not tested.
// Retail: 0x06284220
float __cdecl PhySys::GetMass(CObject const* object)
{
    if (object->BodyPtr == nullptr)
        return 0.0f;
    return object->BodyPtr->core->Mass;
}

// The object is not tested.
// Retail: 0x06284240
void __cdecl PhySys::SetMomentOfInertia(CObject* object, Vector const& inertia)
{
    if (object->BodyPtr == nullptr)
        return;
    Vector const copy = inertia;
    object->BodyPtr->core->set_rotation_inertia(&copy);
}

// The object is not tested.
// Retail: 0x06284290
Vector __cdecl PhySys::GetMomentOfInertia(CObject const* object)
{
    Vector result;
    result.x = 0.0f;
    result.y = 0.0f;
    result.z = 0.0f;
    if (object->BodyPtr == nullptr)
        return result;
    IVP_Core const* const core = object->BodyPtr->core;
    result.x = core->RotInertia.x;
    result.y = core->RotInertia.y;
    result.z = core->RotInertia.z;
    return result;
}

// ============================================================================
// Damping
// ============================================================================

// The object is not tested.
// Retail: 0x06285570
void __cdecl PhySys::GetDamping(CObject const* object, float& outLinear, Vector& outAngular)
{
    if (object->BodyPtr == nullptr)
    {
        outLinear = 0.0f;
        outAngular.x = 0.0f;
        outAngular.y = 0.0f;
        outAngular.z = 0.0f;
        return;
    }
    IVP_Core const* const core = object->BodyPtr->core;
    outLinear = core->SpeedDamp;
    outAngular.x = core->RotSpeedDamp.x;
    outAngular.y = core->RotSpeedDamp.y;
    outAngular.z = core->RotSpeedDamp.z;
}

// The original copies the angular triple as four floats, so the word after RotSpeedDamp gets
// an uninitialised stack value; here it gets 0.
// Retail: 0x062855c0
void __cdecl PhySys::SetDamping(CObject* object, float linear, Vector const& angular)
{
    if (object->BodyPtr == nullptr)
        return;
    IVP_Core* const core = object->BodyPtr->core;
    core->SpeedDamp = linear;
    core->RotSpeedDamp.x = angular.x;
    core->RotSpeedDamp.y = angular.y;
    core->RotSpeedDamp.z = angular.z;
    core->CenterOfMassX = 0.0f;               // garbage in retail
}

// ============================================================================
// Velocity / Angular velocity
// ============================================================================

// Neither object nor the body's core is tested.
// Retail: 0x062857f0
Vector __cdecl PhySys::GetVelocity(CObject const* object)
{
    Vector result;
    result.x = 0.0f;
    result.y = 0.0f;
    result.z = 0.0f;

    if (!SinglePlayer())
    {
        // A CRemotePhysicsController (dynamic_cast, as in the original) answers with its own
        // velocity; any other controller, or none, falls through to the core.
        IVP_Controller* const rc = object->GolemController;
        if (rc != nullptr)
        {
            CRemotePhysicsController* const remote = dynamic_cast<CRemotePhysicsController*>(rc);
            if (remote != nullptr)
                return remote->GetVelocity();
        }
    }

    // A null body gives zero.
    IVP_Real_Object const* const body = object->BodyPtr;
    if (body != nullptr)
    {
        result.x = body->core->Speed.x;
        result.y = body->core->Speed.y;
        result.z = body->core->Speed.z;
    }
    return result;
}

// async_add_speed_object_ws; the original leaves the point's fourth float uninitialised.
// The object is not tested.
// Retail: 0x06285740
void __cdecl PhySys::AddToVelocity(CObject* object, Vector const& delta)
{
    if (object->BodyPtr == nullptr)
        return;
    IVP_U_Point speedWs;
    speedWs.set(delta.x, delta.y, delta.z);
    object->BodyPtr->async_add_speed_object_ws(&speedWs);
}

// The object is not tested.
// Retail: 0x062857a0
Vector __cdecl PhySys::GetAngularVelocityOS(CObject const* object)
{
    Vector result;
    result.x = 0.0f;
    result.y = 0.0f;
    result.z = 0.0f;
    if (object->BodyPtr == nullptr)
        return result;
    IVP_Core const* const core = object->BodyPtr->core;
    result.x = core->RotSpeed.x;
    result.y = core->RotSpeed.y;
    result.z = core->RotSpeed.z;
    return result;
}

// The same shape as AddToVelocity, into async_add_rot_speed_object_cs. The object is not
// tested.
// Retail: 0x06285770
void __cdecl PhySys::AddToAngularVelocityOS(CObject* object, Vector const& delta)
{
    if (object->BodyPtr == nullptr)
        return;
    IVP_U_Point rotSpeedCs;
    rotSpeedCs.set(delta.x, delta.y, delta.z);
    object->BodyPtr->async_add_rot_speed_object_cs(&rotSpeedCs);
}

// ============================================================================
// Impulses
// ============================================================================

// The original leaves the fourth float of each point uninitialised. The object is not tested.
// Retail: 0x06285630
void __cdecl PhySys::AddImpulseAtPoint(CObject* object, Vector const& impulse, Vector const& point)
{
    if (object->BodyPtr == nullptr)
        return;
    IVP_U_Point impulseWs;
    impulseWs.set(impulse.x, impulse.y, impulse.z);
    IVP_U_Point pointWs;
    pointWs.set(point.x, point.y, point.z);
    object->BodyPtr->async_push_object_ws(&pointWs, &impulseWs);
}

// The object is not tested.
// Retail: 0x06285680
void __cdecl PhySys::LinearImpulse(CObject* object, Vector const& direction, float magnitude)
{
    if (object->BodyPtr == nullptr)
        return;
    Vector const copy = direction;
    object->BodyPtr->core->push_core_linear(&copy, magnitude);
}

// Retail: 0x062856c0
void __cdecl PhySys::AngularImpulse(CObject* object, Vector const& axis, float magnitude)
{
    if (object->BodyPtr == nullptr)
        return;
    Vector const copy = axis;
    object->BodyPtr->core->push_core_angular_ws(&copy, magnitude);
}

// Retail: 0x06285700
void __cdecl PhySys::AngularImpulseOS(CObject* object, Vector const& axis, float magnitude)
{
    if (object->BodyPtr == nullptr)
        return;
    Vector const copy = axis;
    object->BodyPtr->core->push_core_angular_cs(&copy, magnitude);
}

// ============================================================================
// Activation
// ============================================================================

// The object is not tested.
// Retail: 0x06285620
void __cdecl PhySys::Wakeup(CObject* object)
{
    if (object->BodyPtr == nullptr)
        return;
    object->BodyPtr->EnsureInSimulation();
}

// ============================================================================
// Collision state
// ============================================================================

// The manager is not tested.
// Retail: 0x062858c0
bool __cdecl PhySys::GetCollisionState(CObject const* object)
{
    if (object->BodyPtr == nullptr)
        return false;
    return object->CollisionStateMgr->GetDesiredCollisionState();
}

// Retail: 0x062858e0
void __cdecl PhySys::SetCollisionState(CObject* object, bool enable)
{
    if (object->BodyPtr == nullptr)
        return;
    object->CollisionStateMgr->EnableCollisions(enable, true);
}

// The object is not tested. Without a body the group is the empty name.
// Retail: 0x06284e10
char const* __cdecl PhySys::GetCollisionGroup(CObject const* object)
{
    if (object->BodyPtr == nullptr)
        return "";
    return object->BodyPtr->name;
}

// Then the body rechecks its collision filter. The object is not tested.
// Retail: 0x06284e20
void __cdecl PhySys::SetCollisionGroup(CObject* object, char const* const group)
{
    IVP_Real_Object* const body = object->BodyPtr;
    if (body == nullptr)
        return;
    SafeStrcpy(body->name, 8, group);
    object->BodyPtr->recheck_collision_filter();
}

// ============================================================================
// Center of mass / Radius
// ============================================================================

// The object is not tested. Without a body the centre is the object's position.
// Retail: 0x06284570
Vector __cdecl PhySys::GetCenterOfMass(CObject const* object)
{
    if (object->BodyPtr == nullptr)
        return object->GetPosition();

    IVP_U_Matrix world;
    object->BodyPtr->get_m_world_f_object_AT(&world);

    Vector result;
    IVP_SurfaceManager* const manager = object->SurfaceManager;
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
    // The radius of object's own body. False without a body. A body with a phantom controller
    // answers true and leaves *outRadius alone. Otherwise *outRadius = extra_radius + the shape
    // radius: a polygon asks the surface manager for the radius around its mass centre, a ball
    // takes |shift_core_f_object|.
    // Retail: 0x062842e0
    bool PhySys_GetBodyRadius(CObject const* object, float* outRadius)
    {
        IVP_Real_Object* const body = object->BodyPtr;
        if (body == nullptr)
            return false;
        if (body->controller_phantom != nullptr)
            return true;

        float shapeRadius = 0.0f;
        if (body->object_type == IVP_POLYGON)
        {
            float massCenter[3];
            float radiusDeviation;
            object->SurfaceManager->get_mass_center(massCenter);
            object->SurfaceManager->get_radius_and_radius_dev_to_given_center(massCenter, &shapeRadius,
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
            // The original writes to address 0 here; IVP_CoreTrap traps in every build.
            IVP_CoreTrap();
        }

        *outRadius = (float)((double)(body->extra_radius) + shapeRadius);
        return true;
    }

    float PhySys_GetChildrenRadius(Vector const& center, CObject const* owner, long instance,
                                   bool includeChildren, uint32_t useHullSlot);

    // Kept as in the original: the radius starts as useHullSlot's bits read as a float and the
    // hull flag as the low byte of the object pointer. A path that writes neither
    // (PhySys_GetBodyRadius without a body or for a phantom body, an unknown mode) keeps those
    // values: the radius 1.4e-45f from GetRadiusR, the flag the pointer's low byte. On the
    // recursive calls those bits are an object address, so the values differ from the
    // original's.
    // Retail: 0x06284390
    float PhySys_GetRadius(CObject const* object, bool includeChildren, uint32_t useHullSlot, Vector& outCenter)
    {
        // An object with no body has no radius; its centre is its position.
        if (object->BodyPtr == nullptr)
        {
            outCenter = object->GetPosition();
            return 0.0f;
        }

        float radius;                                       // useHullSlot's bits
        BitCopy(radius, useHullSlot);
        uint32_t objectSlot = (uint32_t)(uintptr_t)object; // its low byte is the flag
        switch (object->PhysicsControlMode)
        {
        case PhySys::ANIM_TECHNIQUE_NONE:
            // With phantoms attached the body radius, else the core's.
            if (!object->Phantoms.empty())
            {
                PhySys_GetBodyRadius(object, &radius);
                objectSlot = (objectSlot & ~0xffu) | 1u;
            }
            else
            {
                radius = object->BodyPtr->get_upper_limit_radius();
                objectSlot &= ~0xffu;
            }
            break;
        case PhySys::ANIM_TECHNIQUE_GOLEM:
            if (includeChildren)
                radius = object->BodyPtr->get_upper_limit_radius();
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
        // farthest child sphere wins when strictly larger; the whole objectSlot is passed as the
        // callee's useHullSlot.
        if (!includeChildren && (uint8_t)objectSlot == 0)
            return radius;

        float const childRadius = PhySys_GetChildrenRadius(outCenter, object, object->GetIndex(),
                                                           includeChildren, objectSlot);
        if (childRadius > radius)
            return childRadius;
        return radius;
    }

    // The largest `child radius + distance(child centre, center)` over instance's children;
    // instances of owner itself are descended into.
    // Retail: 0x06284480
    float PhySys_GetChildrenRadius(Vector const& center, CObject const* owner, long instance,
                                   bool includeChildren, uint32_t useHullSlot)
    {
        float maximum = 0.0f;
        for (long child = PhySys_RelatedInstance(instance, RELATED_CHILDREN,-1); child != -1;
             child = PhySys_RelatedInstance(instance, RELATED_CHILDREN,child))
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

// Retail: 0x06284370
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
    // The transpose of m.
    // Retail: 0x06284f70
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

    // Beams object's body to newXform, carries every attached phantom along (its offset kept
    // in the object's old frame), then the object takes newXform and its jointed children are
    // re-posed.
    // Retail: 0x06284fc0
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

        // An object with no body only takes the new transform below.
        if (object->BodyPtr != nullptr)
            object->BodyPtr->beam_object_to_new_position(&rotation, &position, optimize ? 1 : 0);

        // Each attached phantom keeps its offset: local = transpose(old orientation) *
        // (phantom position - old position), new position = newXform * local.
        if (!object->Phantoms.empty())
        {
            Matrix const invRotation = PhySys_Transpose(object->GetOrientation());
            for (std::list<void*>::const_iterator it = object->Phantoms.begin(); it != object->Phantoms.end(); ++it)
            {
                Vector phantomPosition;
                PhySys_GetPhantomPosition(*it, &phantomPosition);
                Vector offset;
                offset.x = (float)((double)(phantomPosition.x) - object->GetPosition().x);
                offset.y = (float)((double)(phantomPosition.y) - object->GetPosition().y);
                offset.z = (float)((double)(phantomPosition.z) - object->GetPosition().z);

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

        object->SetTransform(*newXform);
        PhySys_UpdateJointedChildren(object->GetIndex(), object);
    }

    // retail: PhySys::_BeamR_Children
    // A child whose user data is object itself is only recursed into. Any other child object
    // gets childNew = newXform * (invXform * childOld), then by its control mode:
    // ANIM_TECHNIQUE_GOLEM -> the body is beamed, ANIM_TECHNIQUE_MERGED -> the transform is
    // stored and the jointed children re-posed, else an error; then it is recursed into. The
    // child object is not tested for null.
    // Retail: 0x06285190
    void PhySys_BeamR_Children(CObject* object, long instance, Transform const* newXform,
                               Transform const* invXform, bool optimize)
    {
        for (long childInstance = PhySys_RelatedInstance(instance, RELATED_CHILDREN,-1); childInstance != -1;
             childInstance = PhySys_RelatedInstance(instance, RELATED_CHILDREN,childInstance))
        {
            CObject* const childObject = PhySys_InstanceObject(childInstance);
            if (childObject == object)
            {
                PhySys_BeamR_Children(object, childInstance, newXform, invXform, optimize);
                continue;
            }

            CI3DMathEngine* const math = Acquire3DMathEngine();
            Transform const childOld = childObject->GetTransform();
            Transform relative;
            math->MulTransform(relative, *invXform, childOld);
            Transform childNew;
            math->MulTransform(childNew, *newXform, relative);

            if (childObject->PhysicsControlMode == PhySys::ANIM_TECHNIQUE_GOLEM)
            {
                PhySys_BeamObject(childObject, &childNew, optimize);
            }
            else if (childObject->PhysicsControlMode == PhySys::ANIM_TECHNIQUE_MERGED)
            {
                childObject->SetTransform(childNew);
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

// Retail: 0x06284e50
void __cdecl PhySys::BeamR(CObject* object, Vector const& pos, Matrix const& orient, bool flag)
{
    Transform newXform;
    newXform.rotation = orient;
    newXform.translation.x = pos.x;
    newXform.translation.y = pos.y;
    newXform.translation.z = pos.z;

    // The inverse of Object's current transform. Object is not tested.
    Vector rotated;
    Acquire3DMathEngine()->TransposeTransform(rotated, object->GetOrientation(), object->GetPosition());
    Transform invXform;
    invXform.rotation = PhySys_Transpose(object->GetOrientation());
    invXform.translation.x = -rotated.x;
    invXform.translation.y = -rotated.y;
    invXform.translation.z = -rotated.z;

    PhySys_BeamObject(object, &newXform, flag);
    PhySys_BeamR_Children(object, object->GetIndex(), &newXform, &invXform, flag);
}

// Helpers local to this file.
namespace
{
    // vpRaySolverTemplate's ray against object's body only; nearest hit first, at most
    // maxHits, client-less hits skipped. Unlike CPhysicalSystem::FindRayCollisions, the x
    // product stays unrounded (x87) and no normal is written.
    // Retail: 0x06289c90
    int PhySys_FindRayIntersectObject(CObject* object, IVP_Ray_Solver_Template const* vpRaySolverTemplate,
                                      PhySys::RayHit* hits, int maxHits)
    {
        // A ray meets no object that has no body.
        if (object->BodyPtr == nullptr)
            return 0;

        IVP_Ray_Solver_Min_Hash solver(vpRaySolverTemplate);
        solver.check_ray_against_object(object->BodyPtr);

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
                out->Object = client;

                // x87: x * distance stays unrounded; the y / z products are stored first.
                const double distance = hit->hit_distance;
                const double scaledX = dirX * distance;
                const float scaledY = (float)(dirY * distance);
                const float scaledZ = (float)(dirZ * distance);
                out->Point.x = (float)(scaledX + startX);
                out->Point.y = (float)((double)(scaledY) + startY);
                out->Point.z = (float)((double)(scaledZ) + startZ);

                out->PartID = (hit->hit_compact_ledge != nullptr)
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

// A miss returns 0.
// Retail: 0x06289c20
int __cdecl PhySys::FindRayCollisions(unsigned systemID, Vector const& from, Vector const& to,
                                       RayHit* hits, int maxHits)
{
    std::map<unsigned, CPhysicalSystem>::iterator systemIt = g_PhysicalSystems.find(systemID);
    if (systemIt == g_PhysicalSystems.end())
        return 0;

    return systemIt->second.FindRayCollisions(from, to, hits, maxHits);
}

// Retail: 0x06289ef0
int __cdecl PhySys::FindRayIntersect(CObject* object, Vector const& from, Vector const& to,
                                      RayHit* hits, int maxHits)
{
    // x87: z is stored but its unrounded value is used for its own square, and invLength * dz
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

    // The original leaves both hesse floats uninitialised; here they are 0.
    IVP_Ray_Solver_Template vpRaySolverTemplate;
    vpRaySolverTemplate.ray_start_point.set(from.x, from.y, from.z);
    vpRaySolverTemplate.ray_start_point.hesse = 0.0f;
    vpRaySolverTemplate.ray_normized_direction.set(dirX, dirY, dirZ);
    vpRaySolverTemplate.ray_normized_direction.hesse = 0.0f;
    vpRaySolverTemplate.ray_length = (float)(length);
    vpRaySolverTemplate.ray_flags = 0;

    return PhySys_FindRayIntersectObject(object, &vpRaySolverTemplate, hits, maxHits);
}

// No miss test, unlike PhySys::FindRayCollisions: a miss queries the
// head node's unconstructed storage (retail quirk, see PhySys_FindSystem).
// Retail: 0x06289ff0
int __cdecl PhySys::FindSphereCollisions(unsigned systemID, Vector const& center, float radius,
                                          CObject** outObjects, int maxObjects)
{
    return PhySys_FindSystem(systemID).FindSphereCollisions(center, radius, outObjects, maxObjects);
}

// Retail: 0x06289b20
void __cdecl PhySys::GenerateCollisions(CBeam* beam)
{
    // x87: z is stored but stays unrounded on the stack.
    Vector const& source = (beam->GetMoved() != 0) ? beam->GetStoredLastPos() : beam->GetPosition();
    Vector delta;
    delta.x = (float)((double)(beam->GetPosition().x) - source.x);
    delta.y = (float)((double)(beam->GetPosition().y) - source.y);
    double const deltaZExact = (double)(beam->GetPosition().z) - source.z;
    delta.z = (float)(deltaZExact);

    // The length is compared unrounded; the stored float is what is used afterwards. Returns
    // unless strictly greater than 0.0001 (NaN returns).
    double const lengthX87 = sqrt((deltaZExact * delta.z + (double)(delta.x) * delta.x) +
                                  (double)(delta.y) * delta.y);
    float const length = (float)(lengthX87);
    if (!(lengthX87 > 0.0001))
        return;

    // The system id is the beam's object database zone.
    Universe::ISystem const* const system = beam->GetObjectDatabase()->GetZoneDB();
    unsigned const systemID = system->GetID();

    // A miss is not tested (retail quirk, see PhySys_FindSystem).
    CPhysicalSystem& physSystem = PhySys_FindSystem(systemID);

    double const invLength = 1.0 / (double)(length);
    delta.x = (float)(delta.x * invLength);
    delta.y = (float)(delta.y * invLength);
    delta.z = (float)(delta.z * invLength);

    physSystem.GenerateCollisions(beam, delta, length);
}

// Retail: 0x06289a20
void __cdecl PhySys::GetCollisions(unsigned systemID, CollisionEvent const*& begin,
                                    CollisionEvent const*& end)
{
    // A miss is not tested (retail quirk, see PhySys_FindSystem).
    std::vector<CollisionEvent> const& collisions = PhySys_FindSystem(systemID).Collisions;
    begin = collisions.data();
    end = collisions.data() + collisions.size();
}

// ============================================================================
// Misc
// ============================================================================

// Whether the world map holds any system.
// Retail: 0x06288960
bool __cdecl PhySys::AnyActive()
{
    return !g_PhysicalSystems.empty();
}

// Retail: 0x06289ad0
unsigned __cdecl PhySys::MovingObjectCount(unsigned systemID)
{
    // A miss is not tested (retail quirk, see PhySys_FindSystem).
    return (unsigned)PhySys_FindSystem(systemID).MovingObjects.size();
}

unsigned __cdecl PhySys::GetStepCount(unsigned systemID)
{
    std::map<unsigned, CPhysicalSystem>::iterator systemIt = g_PhysicalSystems.find(systemID);
    if (systemIt == g_PhysicalSystems.end())
        return 0;

    return systemIt->second.m_StepCount;
}

// Retail: 0x06289a70
IVP_Time __cdecl PhySys::GetCurrentTime(unsigned systemID)
{
    // The environment's split-precision time stamp, copied verbatim as its two halves. Neither the lookup (retail quirk, see PhySys_FindSystem) nor the environment
    // pointer is tested.
    IVP_Environment* const environment = PhySys_FindSystem(systemID).Environment;
    IVP_Time result;
    result.time_base = environment->current_time.time_base;
    result.time_offset = environment->current_time.time_offset;
    return result;
}

