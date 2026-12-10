// Implementation of IVP_Material_Simple (ivp_material.h): the material with friction and
// elasticity values that IVP_Real_Object::material points at.
//
// Retail: Common.dll (Ipion physics), IVP_Material_Simple.

#include "ivp_material.h"
#include "../ivp_collision/ivp_mindist.h"

// ============================================================================
// Field_0x04 is not written.
// ============================================================================
// Retail: 0x0634bec0
IVP_Material_Simple::IVP_Material_Simple(float FrictionValue, float ElasticityValue)
{
    FrictionFactor = FrictionValue;
    SecondFrictionXEnabled = 0;
    SecondFrictionFactor = 0.0f;
    Elasticity = ElasticityValue;
    Adhesion = 0.0f;
}

// ============================================================================
// Both arguments unread. A function-local static; no atexit
// is registered, so the material is never freed.
// ============================================================================
// Retail: 0x0634be10
IVP_Material* IVP_Material_Manager::get_material_by_index(const IVP_U_Point* WorldPosition, int Index)
{
    (void)WorldPosition;
    (void)Index;
    static IVP_Material_Simple* DefaultMaterial = new IVP_Material_Simple(0.5f, 0.5f);
    return DefaultMaterial;
}

// ============================================================================
// The second side (Materials[1]) is asked first and spilled to float.
// ============================================================================
// Retail: 0x0634bcf0
float IVP_Material_Manager::get_friction_factor(IVP_Impact_Solver_Long_Term* Contact)
{
    const float SecondSide = Contact->Materials[1]->get_friction_factor();
    return Contact->Materials[0]->get_friction_factor() * SecondSide;
}

// ============================================================================
// As get_friction_factor, but the first side (Materials[0]) is asked first.
// ============================================================================
// Retail: 0x0634bd20
float IVP_Material_Manager::get_elasticity(IVP_Impact_Solver_Long_Term* Contact)
{
    const float FirstSide = Contact->Materials[0]->get_elasticity();
    return Contact->Materials[1]->get_elasticity() * FirstSide;
}

// ============================================================================
// First side first, summed.
// ============================================================================
// Retail: 0x0634bd50
float IVP_Material_Manager::get_adhesion(IVP_Impact_Solver_Long_Term* Contact)
{
    const float FirstSide = Contact->Materials[0]->get_adhesion();
    return Contact->Materials[1]->get_adhesion() + FirstSide;
}

// ============================================================================
// Deletes through the virtual destructor; the original's `this != null` test is the
// delete expression's own.
// ============================================================================
// Retail: 0x0634bda0
void IVP_Material_Manager::environment_will_be_deleted(IVP_Environment* Environment)
{
    (void)Environment;
    if (DeleteOnEnvDelete != 0)
    {
        delete this;
    }
}
