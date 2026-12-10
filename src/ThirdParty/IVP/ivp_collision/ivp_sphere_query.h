// The sphere-overlap query behind CPhysicalSystem::FindSphereCollisions: collects the real objects
// of an IVP environment whose volume overlaps a sphere.
//
// The query object lives on the caller's stack: an IVP_U_Vector with a 0x80-entry inline buffer
// filled by collect_objects, which recurses over the object volume tree. Class and member names
// are port-local.
//
// Retail: Common.dll (Ipion physics), sphere query.

#pragma once

#include <cstdint>

#include "Math/Math3D.h"
#include "../ivp_utility/ivp_math.h"
#include "../ivp_utility/ivp_u_vector.h"

class IVP_Real_Object;
class IVP_Environment;
class IVP_OV_Node;
class IVP_OV_Tree_Manager;

// The sphere CPhysicalSystem::FindSphereCollisions builds and hands to collect_objects.
struct FIVP_Sphere_Query_Record
{
    Vector Center;
    // The original copies an uninitialised value here; collect_objects never reads it.
    float Unwritten_0x0c;
    float Radius;
    int32_t MaxLedgeTreeDepth;  // FindSphereCollisions passes 4
};

// Collects the real objects whose volume overlaps a sphere.
class IVP_Sphere_Object_Query
{
public:
    IVP_U_Vector_Fixed<IVP_Real_Object, 0x80> Found; // header + 0x80 inline slots
    IVP_U_Point Center;                    // hesse is never written
    float Radius;
    int32_t MaxLedgeTreeDepth;
    IVP_OV_Tree_Manager* TreeManager;

    void collect_objects(const FIVP_Sphere_Query_Record* Record, IVP_Environment* Environment);

    // Recursive over the OV tree.
    void collect_objects_in_node(IVP_OV_Node* Node, const IVP_U_Point* HalfSize, const IVP_U_Point* QueryCenter);
};
