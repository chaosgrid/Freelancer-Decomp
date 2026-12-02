// PhySys basics: the physics constants read by ReadConstants, the collision damage table and
// the functions that compute damage from an impact, and the default PhyArch part.
//
// Collision::Load reads the [CollisionConsts] damage entries. Building bodies is in
// common_physys_build.cpp, the object queries and impulses are in common_physys_query.cpp and
// PhysicalSystem is in common_physicalsystem.cpp.
//
// Retail: Common.dll, Common\physys.cpp.

#include "Physics/common_physys_internal.h"
#include "Math/X87Trig.h"     // X87SinF / X87CosF (PhySys_UpdateJointedChildren)

using namespace CmnPhySys;

// ---- Collision globals (defined here, declared in common_goods.h) ----
extern float g_CollisionDamageFactor;

namespace CmnPhySys
{
    // DAT_063fc0bc: the game's single IVP material. PhySys::Startup creates it once; Shutdown
    // deletes it when the world map is empty. The construction templates' default material.
    IVP_Material* g_PhySysMaterial = nullptr;
}

namespace
{
    // ---- Collision damage table ----
    // DAT_063fcc58, a std::map<unsigned, float> (not multi): DecodeType(name) -> damage.
    std::map<unsigned, float> g_CollisionDamage;
    // DAT_063ed178; written only by Collision::Load.
    float g_CollisionMaxImpactSpeed = 250.0f;

    // ---- Default Part: DAT_063fc02c, see GetDefaultPart ----
    PhyArch::Part g_DefaultPartStorage;
}

// ============================================================================
// PhySys constants -- read by common_constants.cpp ReadConstants.
// ============================================================================
namespace PhySys
{
    float g_BulletLengthFudge = 0.0f;
    CollisionFilterFn g_CollisionFilter = nullptr;

    // Retail defaults: the scalars from .data (063eb360..063eb38c); the vectors are seeded by
    // the static initializers LAB_062908d0 / LAB_062908f0 / LAB_06290910.
    float g_DefaultLinearDamping = 1.0f;
    Vector g_DefaultAngularDamping = {2.0f, 2.0f, 2.0f};
    float g_GolemChildMass = 100000.0f;
    float g_GolemChildLinearDamp = 1.0f;
    Vector g_GolemChildAngularDamp = {1.0f, 1.0f, 1.0f};
    float g_GolemMaxDeltaPosition = 10.0f;
    float g_GolemDeltaOrientation = 1.5707964f;
    Vector g_GolemMaxTranslationForce = {1.0e12f, 1.0e12f, 1.0e12f};
    float g_GolemMaxTorque = 1.0E+12f;
    float g_GolemForceFactor = 0.8f;
    float g_GolemDampFactor = 1.0f;
    float g_GolemTorqueFactor = 0.8f;
    float g_GolemAngularDampFactor = 1.0f;
    float g_RcMaxDeltaPosition = 50.0f;
    float g_RcMaxDeltaOrientation = 5.0f;
}

namespace CmnPhySys
{
    // DAT_063fc098: the world map (PhySys::AnyActive tests its size).
    std::map<unsigned, CPhysicalSystem> g_PhysicalSystems;
}

namespace
{
    static_assert(sizeof(Transform) == 0x30, "the engine instance transform is 12 floats");

    // FUN_06288860 (thiscall on M): M = M * B through the math engine.
    void PhySys_MatrixMulInPlace(Matrix& m, Matrix const& b)
    {
        Matrix product;
        Acquire3DMathEngine()->MulMatrix(product, m, b);
        m = product;
    }

    // FUN_06288900 (cdecl): Out = A * B (+0x20).
    Matrix PhySys_MatrixMul(Matrix const& a, Matrix const& b)
    {
        Matrix product;
        Acquire3DMathEngine()->MulMatrix(product, a, b);
        return product;
    }

    // FUN_062888b0 (cdecl): Out = M * V (TransformMatrix, +0x2c).
    Vector PhySys_MatrixTransform(Matrix const& m, Vector const& v)
    {
        Vector out;
        Acquire3DMathEngine()->TransformMatrix(out, m, v);
        return out;
    }
}

namespace CmnPhySys
{
    // FUN_062883c0 (cdecl): re-pose every child instance of Instance whose user data is Object
    // from the child's joint block and joint parameter, then recurse into it. The vector
    // helpers are plain float arithmetic (one rounding per component).
    void PhySys_UpdateJointedChildren(long instance, CObject* object)
    {
        if (instance == -1)
            return;

        IEngine* const engine = DALib::g_Engine;

        // engbase.h types the result float*; it is the instance's 12-float Transform.
        Transform const* const parentTransform =
            engine->GetInstanceTransform(instance);

        for (long child = PhySys_RelatedInstance(instance, 1, -1); child != -1;
             child = PhySys_RelatedInstance(instance, 1, child))
        {
            if (PhySys_InstanceObject(child) != object)
                continue;

            // Called once with the result unused, as in retail.
            engine->GetInstanceRelative(child);

            // GetInstanceRelative hands back the child's joint block; FUN_062883c0 acts on
            // Type 0, 1 or 2 (anything else: the pose is left as the parent's).
            Transform local = *parentTransform;
            EngineJointBlock const* const joint = engine->GetInstanceRelative(child);
            Matrix const parentRotation = local.rotation;

            if (joint->type == JOINT_TYPE_FIX)
            {
                // R = R * Orient; T += ParentR * ChildPoint.
                PhySys_MatrixMulInPlace(local.rotation, joint->orient);
                Vector const offset = PhySys_MatrixTransform(parentRotation, joint->childPos);
                local.translation.x = local.translation.x + offset.x;
                local.translation.y = local.translation.y + offset.y;
                local.translation.z = local.translation.z + offset.z;
            }
            else if (joint->type == JOINT_TYPE_PRIS)
            {
                // Prismatic: the joint parameter slides along Axis.
                float parameter;
                engine->GetJointParams(child, 0, &parameter);

                PhySys_MatrixMulInPlace(local.rotation, joint->orient);
                Vector const childOffset = PhySys_MatrixTransform(local.rotation, joint->childPos);

                // Slid = ParentPoint + Axis * Parameter, each product rounded first.
                Vector scaled;
                scaled.x = joint->axis.x * parameter;
                scaled.y = joint->axis.y * parameter;
                scaled.z = joint->axis.z * parameter;
                Vector slid;
                slid.x = joint->parentPos.x + scaled.x;
                slid.y = joint->parentPos.y + scaled.y;
                slid.z = joint->parentPos.z + scaled.z;

                // T += (ParentR * Slid) - ChildOffset.
                Vector const parentOffset = PhySys_MatrixTransform(parentRotation, slid);
                Vector delta;
                delta.x = parentOffset.x - childOffset.x;
                delta.y = parentOffset.y - childOffset.y;
                delta.z = parentOffset.z - childOffset.z;
                local.translation.x = local.translation.x + delta.x;
                local.translation.y = local.translation.y + delta.y;
                local.translation.z = local.translation.z + delta.z;
            }
            else if (joint->type == JOINT_TYPE_REV)
            {
                // Revolute: the joint angle about Axis. x87: sin of the half angle is stored as
                // a float, divided by the unrounded axis length.
                float angle;
                engine->GetJointParams(child, 0, &angle);

                float const halfAngle = angle * 0.5f;
                float const sinHalf = X87SinF(halfAngle);
                double const axisLength = sqrt((double)(joint->axis.x) * joint->axis.x +
                                               (double)(joint->axis.y) * joint->axis.y +
                                               (double)(joint->axis.z) * joint->axis.z);
                float const axisScale = (float)((double)(sinHalf) / axisLength);

                Quaternion rotation;
                rotation.w = X87CosF(halfAngle);
                rotation.x = joint->axis.x * axisScale;
                rotation.y = joint->axis.y * axisScale;
                rotation.z = joint->axis.z * axisScale;

                // R = R * (JointR * Orient).
                Matrix jointRotation;
                Acquire3DMathEngine()->QuaternionToMatrix(jointRotation, rotation);
                PhySys_MatrixMulInPlace(local.rotation, PhySys_MatrixMul(jointRotation, joint->orient));

                // T += (ParentR * ParentPoint) - (R * ChildPoint).
                Vector const childOffset = PhySys_MatrixTransform(local.rotation, joint->childPos);
                Vector const parentOffset = PhySys_MatrixTransform(parentRotation, joint->parentPos);
                Vector delta;
                delta.x = parentOffset.x - childOffset.x;
                delta.y = parentOffset.y - childOffset.y;
                delta.z = parentOffset.z - childOffset.z;
                local.translation.x = local.translation.x + delta.x;
                local.translation.y = local.translation.y + delta.y;
                local.translation.z = local.translation.z + delta.z;
            }

            // Other joint types keep the parent's pose.
            engine->SetInstanceMatrix(child, &local);

            // Read the instance extent (flags 1) and write it back.
            float extent;
            Vector extentVector;
            engine->GetInstanceExtent(child, 1, &extent, &extentVector);
            engine->SetInstanceExtent(child, 1, extent, &extentVector);

            PhySys_UpdateJointedChildren(child, object);
        }
    }
}

// ============================================================================
// Collision namespace
// ============================================================================

// FUN_06302940. Not [CollisionConsts] -> false. A repeated "damage" type keeps its first
// value (map insert semantics). Returns true.
bool __cdecl Collision::Load(INIReader& reader)
{
    if (!reader.IsHeader("CollisionConsts"))
        return false;

    while (reader.ReadValue())
    {
        if (reader.IsValue("damage"))
        {
            // The amount is read before the TypeId test.
            unsigned typeID = DecodeType(reader.GetValueString(0));
            float amount = reader.GetValueFloat(1);
            if (typeID != 0)
            {
                g_CollisionDamage.insert(std::pair<const unsigned, float>(typeID, amount));
            }
        }
        else if (reader.IsValue("max_impact_speed"))
        {
            g_CollisionMaxImpactSpeed = reader.GetValueFloat(0);
        }
    }
    return true;
}

// FUN_06302aa0. max_impact_speed is not touched.
void __cdecl Collision::Free()
{
    g_CollisionDamage.clear();
}

// FUN_06302b50: a miss gives 0.0f.
float __cdecl Collision::GetImpactDamageFromType(unsigned typeID)
{
    std::map<unsigned, float>::const_iterator found = g_CollisionDamage.find(typeID);
    if (found != g_CollisionDamage.end())
    {
        return found->second;
    }
    return 0.0f;
}

// FUN_06302ba0: type damage * (|RelVel| / max_impact_speed) * |Normal . unit(RelVel)|. No
// retail binary calls it; the third argument is the velocity (its length is the one divided by
// max_impact_speed). x87: the length stays unrounded; AbsDot and Ratio are stored as floats.
// Returns 0 for a zero or NaN RelVel length.
float __cdecl Collision::CalcCollisionDamage(unsigned typeID, Vector const& normal,
                                              Vector const& relVel)
{
    const double relVelX = (double)(relVel.x);
    const double relVelY = (double)(relVel.y);
    const double relVelZ = (double)(relVel.z);
    const double len = sqrt((relVelX * relVelX + relVelY * relVelY) + relVelZ * relVelZ);
    if (!(len > 0.0))
    {
        return 0.0f;
    }

    const double inv = 1.0 / len;
    const double dot = ((relVelZ * inv) * (double)(normal.z) +
                        (relVelY * inv) * (double)(normal.y)) +
                       (relVelX * inv) * (double)(normal.x);
    const float absDot = (float)(fabs(dot));
    const float ratio = (float)(len / (double)(g_CollisionMaxImpactSpeed));

    double damage = 0.0;
    std::map<unsigned, float>::const_iterator found = g_CollisionDamage.find(typeID);
    if (found != g_CollisionDamage.end())
    {
        damage = (double)(found->second);
    }
    return (float)(damage * ((double)(ratio) * (double)(absDot)));
}

// FUN_06302cb0: COLLISION_DAMAGE_FACTOR * Speed, scaled by OtherMass / Mass only when
// Mass > OtherMass (NaN takes 1.0). Every retail caller passes the relative speed and two
// get_mass results. x87: Scaled stays unrounded.
float __cdecl Collision::CalcCollisionDamage(float speed, float mass, float otherMass)
{
    const double scaled = (double)(g_CollisionDamageFactor) * (double)(speed);
    if (mass > otherMass)
    {
        return (float)(scaled * ((double)(otherMass) / (double)(mass)));
    }
    return (float)(scaled * 1.0);
}

// ============================================================================
// CollisionGroupDesc operators
// ============================================================================

// CollisionGroupDesc (common_cobject.h) compares by Id (ushort at +0x00) only; the struct
// definition provides the operators. Retail: FUN_0626c550 / FUN_0626c570 / FUN_0626c590 /
// FUN_0626c5b0 (<, >, ==, !=); operator= is ICF-folded with option_spec::operator=
// (FUN_06280ee0, an 8-byte copy).

// ============================================================================
// PhyArch additions
// ============================================================================

// FUN_062802d0. The default part gets its surface on the first call; the test is the surface
// pointer itself, there is no separate "initialised" flag.
PhyArch::Part const* __cdecl PhyArch::GetDefaultPart()
{
    if (g_DefaultPartStorage.m_Surface == nullptr)
    {
        IVP_SurfaceBuilder_Ledge_Soup soup;
        IVP_U_Vector<IVP_U_Float_Point> points;

        // A pyramid: the four corners of the z = +0.5 face and the apex (0, 0, -0.5). Retail
        // leaves the fourth floats as stack garbage; the port stores 0.
        IVP_U_Float_Point pyramid[5] = {
            { -0.5f, -0.5f,  0.5f, 0.0f },
            {  0.5f, -0.5f,  0.5f, 0.0f },
            {  0.5f,  0.5f,  0.5f, 0.0f },
            { -0.5f,  0.5f,  0.5f, 0.0f },
            {  0.0f,  0.0f, -0.5f, 0.0f },
        };
        for (int index = 0; index < 5; ++index)
            points.Add(&pyramid[index]);

        // Compiled with options {0, 1, 0, 1}.
        IVP_Compact_Ledge* const hull = IVP_SurfaceBuilder_Pointsoup::convert_pointsoup_to_compact_ledge(&points);
        soup.InsertLedge(hull);
        const int32_t compileOptions[4] = { 0, 1, 0, 1 };
        g_DefaultPartStorage.m_Surface = static_cast<IVP_Compact_Surface*>(soup.Compile(compileOptions));

        // m_NotFixed keeps the constructor's 1; the hardpoint list stays empty.
        g_DefaultPartStorage.m_ExtentsMin.x = -0.5f;
        g_DefaultPartStorage.m_ExtentsMin.y = -0.5f;
        g_DefaultPartStorage.m_ExtentsMin.z = -0.5f;
        g_DefaultPartStorage.m_ExtentsMax.x = 0.5f;
        g_DefaultPartStorage.m_ExtentsMax.y = 0.5f;
        g_DefaultPartStorage.m_ExtentsMax.z = 0.5f;
    }
    return &g_DefaultPartStorage;
}

