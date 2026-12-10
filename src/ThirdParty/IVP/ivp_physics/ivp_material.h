// Declarations of the IVP materials: the abstract IVP_Material that IVP_Real_Object::material
// points at, and IVP_Material_Simple with its friction, elasticity and adhesion values.
//
// Retail: Common.dll (Ipion physics), IVP_Material, IVP_Material_Simple.

#pragma once

#include <cstdint>
#include <cstddef>

// ============================================================================
// IVP materials: IVP_Material is what IVP_Real_Object::material points
// at. The names are the IVP SDK's:
//
//   IVP_Material          abstract base.
//   IVP_Material_Simple   PhySys::Startup creates the game's only material
//                         (with PhySys::MATERIAL_FRICTION /
//                         MATERIAL_ELASTICITY); the material manager's
//                         default is another (0.5f, 0.5f).
//   IVP_Material_Manager  the environment owns one.
// ============================================================================

class IVP_Environment;
class IVP_Impact_Solver_Long_Term;
struct IVP_U_Point; // ivp_math.h

// Base. The method meanings are fixed by IVP_Material_Simple's bodies and by
// PhySys::Startup's arguments: get_friction_factor returns the ctor's first
// float (MATERIAL_FRICTION), get_elasticity its second (MATERIAL_ELASTICITY);
// get_second_friction_factor and get_adhesion return fields the ctor zeroes,
// combined multiplicatively (get_second_friction_factor, by
// ClampTangentDirection) and additively (get_adhesion, by the manager's
// get_adhesion). The names are the SDK's.
class IVP_Material
{
public:
    // Written by no constructor (left uninitialized) and read by no known
    // function.
    uint32_t Field_0x04;

    // SDK second_friction_x_enabled. Tested where the contact point's
    // SolverMode is computed and by ClampTangentDirection; zeroed by the
    // IVP_Material_Simple constructor.
    int32_t SecondFrictionXEnabled;

    virtual float get_friction_factor() = 0;
    virtual float get_second_friction_factor() = 0;
    virtual float get_elasticity() = 0;
    virtual float get_adhesion() = 0;
    virtual const char* get_name() = 0;
    virtual ~IVP_Material() {}
};

class IVP_Material_Simple : public IVP_Material
{
public:
    float FrictionFactor;
    float SecondFrictionFactor;
    float Elasticity;
    float Adhesion;

    IVP_Material_Simple(float FrictionValue, float ElasticityValue);
    virtual ~IVP_Material_Simple() {}

    virtual float get_friction_factor() override { return FrictionFactor; }
    virtual float get_second_friction_factor() override { return SecondFrictionFactor; }
    virtual float get_elasticity() override { return Elasticity; }
    virtual float get_adhesion() override { return Adhesion; }
    virtual const char* get_name() override { return "Simple material"; }
};

// The pair-interaction side. get_friction_factor, get_elasticity and
// get_adhesion take the contact (the IVP_Impact_Solver_Long_Term a friction
// dist owns, whose Materials hold the two sides' materials) and combine the
// two materials' values.
class IVP_Material_Manager
{
public:
    // The ctor argument; environment_will_be_deleted deletes the manager when
    // it is set.
    int32_t DeleteOnEnvDelete;

    explicit IVP_Material_Manager(int32_t DeleteOnEnvDeleteIn)
        : DeleteOnEnvDelete(DeleteOnEnvDeleteIn)
    {
    }

    // Both arguments ignored; returns one process-wide
    // IVP_Material_Simple(0.5f, 0.5f), created on first use.
    virtual IVP_Material* get_material_by_index(const IVP_U_Point* WorldPosition, int Index);
    // Product of both sides' get_friction_factor.
    virtual float get_friction_factor(IVP_Impact_Solver_Long_Term* Contact);
    // Product of both sides' get_elasticity.
    virtual float get_elasticity(IVP_Impact_Solver_Long_Term* Contact);
    // Sum of both sides' get_adhesion.
    virtual float get_adhesion(IVP_Impact_Solver_Long_Term* Contact);
    // Scalar deleting destructor.
    virtual ~IVP_Material_Manager() {}
    virtual void environment_will_be_deleted(IVP_Environment* Environment);
};
