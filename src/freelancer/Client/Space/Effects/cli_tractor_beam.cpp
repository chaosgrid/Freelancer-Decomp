// The tractor beam effect: construction, visibility test and the beam geometry draw.
//
// The class is declared in cli_tractor_beam.h.
//
// Retail: freelancer.exe, the tractor beam effect (Client\space; no source path survives).

#include "Space/Effects/cli_tractor_beam.h"

#include "Space/Effects/client_equip_fx.h"   // CClientEquip
#include "Space/Effects/effect_type_info.h"  // EFT_TRACTORBEAM
#include "Space/Cameras/space_camera.h"      // CSpaceCamera
#include "Common/Graphics/texture_shapes.h"    // g_EffectShapeDB (DAT_00674f24)
#include "Interface/win3d_immediate.h"   // Win3DDrawFuzzyLine (FUN_00423be0), state setters
#include "Interface/win3d_render.h"      // Win3DApplyCamera (FUN_00422950)

#include "Common/Equip.h"     // CETractor, CEquip::IsFunctioning
#include "Common/Archetype.h"  // Archetype::Tractor::m_MaxLength (+0x70)
#include "Common/Object.h"    // CLoot
#include "Common/Csys.h"       // LookMatrixYup, Acquire3DMathEngine (FUN_005b73e0)
#include "X86Math/X86Math.h"

#include <cmath>
#include <cstdlib>
#include <cstring>
#include <new>
#include <vector>

namespace
{
    // DAT_005c7f68 (0x3b808081): 1/255.
    constexpr float BYTE_TO_UNIT = 1.0f / 255.0f;

    // The tractor effect's type bucket, EFT_TRACTORBEAM.
    constexpr unsigned TRACTOR_BEAM_EFFECT_TYPE = EFT_TRACTORBEAM;

    // LAB_00512da0's constants: DAT_005cf100 (0.2 as a double), DAT_005db708 (0.8 pi as a
    // double), DAT_005d3e08 (0.3f); the rest are immediates.
    constexpr float LINE_JITTER_SCALE = 0.2f;
    constexpr float BEAM_WIDTH = 5.0f;
    constexpr double LOOT_RADIUS_SCALE = 0.2;
    constexpr float END_JITTER = 0.5f;
    constexpr double SPARK_SPREAD_SCALE = 2.5132741928100586;
    constexpr float SPARK_PULL_BACK = 0.3f;
    constexpr float TWO_PI = 6.2831855f;

    // DAT_005da778: 1/32767 as a float.
    constexpr float RAND_UNIT = 1.0f / 32767.0f;

    // DAT_006751b0 -- the beam draw's 3DMathEngine, acquired on first use.
    CI3DMathEngine* g_TractorBeamMath = nullptr;

    // FUN_0053ebe0: `rand() * Scale * DAT_005da778`, unrounded. Its only callers are in
    // LAB_00512da0.
    double RandomScaled(float scale)
    {
        return (double)rand() * scale * RAND_UNIT;
    }

    // [[this+0x6c]+4]: the wrapper's equipment, used as the CETractor without a cast.
    CETractor* BeamTractor(CCliTractorBeam const* self)
    {
        return static_cast<CETractor*>(self->m_Owner->m_Equip);
    }
}

float CCliTractorBeam::GetWorldPos(Vector* out)
{
    CCliTractorBeam* const self = this;
    // LAB_005133b0: the source position; the radius is the arch's max_length (+0x70).
    CETractor* const tractor = BeamTractor(self);
    Vector const source = tractor->GetSourcePos();
    *out = source;
    return tractor->TractorArch()->m_MaxLength;
}

unsigned char CCliTractorBeam::UpdateVisibility(float dt, CSpaceCamera* cam)
{
    CCliTractorBeam* const self = this;
    // LAB_005133f0: FUN_004f7b50 with the camera only.
    return self->InCameraView(cam);
}

unsigned char CCliTractorBeam::BuildGeometry(CSpaceCamera* cam)
{
    CCliTractorBeam* const self = this;
    // LAB_00512da0.
    CETractor* const tractor = BeamTractor(self);
    if (!tractor->IsFunctioning())
        return 0;

    // The line record's fixed fields (the "line" texture without a null test). Retail leaves
    // the rest of its stack record unwritten until each draw fills it; the port
    // value-initialises it (no field is read before it is written).
    Vector const source = tractor->GetSourcePos();
    Win3DFuzzyLine line = {};
    line.color.r = self->m_Color.r;
    line.color.g = self->m_Color.g;
    line.color.b = self->m_Color.b;
    line.texture = self->m_LineShape->m_Texture;
    line.jitterScale = LINE_JITTER_SCALE;
    const Vector* const eye = AsCamera(cam)->GetPosition();
    line.eyePos = *eye;
    line.sideScale = 1.0f;

    Win3DSetDepthWrite(0);
    Win3DDisable(WIN3D_CULL_FACE);
    Win3DApplyCamera(AsCamera(cam));

    // The drawn-arm count is tested before every arm (> 10), so at most eleven are drawn.
    std::vector<TractorArm> const& arms = tractor->GetTractorArms();
    int drawn = 0;
    for (size_t armIndex = 0; armIndex < arms.size(); ++armIndex)
    {
        if (drawn > 10)
            break;
        TractorArm const& arm = arms[armIndex];

        // The watcher's Watchable and the CLoot 0x9c before it (GetTarget inlined); either null
        // skips the arm without counting it.
        if (arm.m_TargetWatch.Target() == nullptr)
            continue;
        CLoot* const loot = arm.GetTarget();
        if (loot == nullptr)
            continue;

        // The source -> tip distance (rounded to float) and the unit direction.
        Vector const tip = arm.GetTipPos();
        float const toTip[3] = {tip.x - source.x, tip.y - source.y, tip.z - source.z};
        float const tipDistance = (float)(
            sqrt((double)toTip[1] * toTip[1] +
                 (double)toTip[2] * toTip[2] +
                 (double)toTip[0] * toTip[0]));
        double const invTipDistance = 1.0 / tipDistance;
        float const tipDir[3] = {(float)(toTip[0] * invTipDistance),
                                 (float)(toTip[1] * invTipDistance),
                                 (float)(toTip[2] * invTipDistance)};

        Vector const lootPos = loot->m_WorldPosition;
        float const toLoot[3] = {lootPos.x - source.x, lootPos.y - source.y,
                                 lootPos.z - source.z};
        float const lootDistance = (float)(
            sqrt((double)toLoot[1] * toLoot[1] +
                 (double)toLoot[2] * toLoot[2] +
                 (double)toLoot[0] * toLoot[0]));

        // Reach = distance to the loot's shell (0.2 x its physical radius), Excess = how far the
        // tip is beyond it.
        Vector radiusCentre;
        float const radius =
            (float)(loot->GetPhysicalRadiusR(radiusCentre) * LOOT_RADIUS_SCALE);
        float const reach = lootDistance - radius;
        Vector endPoint = {tip.x, tip.y, tip.z};
        float const excess = tipDistance - reach;

        // Strictly past the shell (not NaN) the end stops on it -- unscaled when |ToLoot|^2 is
        // exactly 0. z keeps its product unrounded into the sum; x and y are rounded first.
        if (excess > 0.0f)
        {
            double const lootDistanceSq = (double)toLoot[1] * toLoot[1] +
                                          (double)toLoot[2] * toLoot[2] +
                                          (double)toLoot[0] * toLoot[0];
            float shellX = toLoot[0];
            float shellY = toLoot[1];
            double shellZ = toLoot[2];
            if (lootDistanceSq != 0.0)
            {
                double const scale = reach / sqrt(lootDistanceSq);
                shellX = (float)(toLoot[0] * scale);
                shellY = (float)(toLoot[1] * scale);
                shellZ = toLoot[2] * scale;
            }
            endPoint.x = shellX + source.x;
            endPoint.y = shellY + source.y;
            endPoint.z = (float)(shellZ + source.z);
        }

        // Two draws: the first (rounded) moves y, the second (unrounded) moves x.
        float const jitterY = (float)RandomScaled(END_JITTER);
        double const jitterX = RandomScaled(END_JITTER);
        endPoint.x = (float)(endPoint.x + jitterX);
        endPoint.y = endPoint.y + jitterY;

        // The straight beam, source -> end.
        line.curved = 0;
        line.start = source;
        line.end = endPoint;
        line.width = BEAM_WIDTH;
        Win3DDrawFuzzyLine(&line);

        // The same Excess test again for the sparks.
        if (excess > 0.0f)
        {
            // The spread Excess / Radius * 0.8 pi.
            float const spread = (float)((double)excess / radius *
                                                    SPARK_SPREAD_SCALE);
            Vector lookDir;
            lookDir = {toLoot[0], toLoot[1], toLoot[2]};
            Matrix const look = LookMatrixYup(lookDir);
            Matrix lookMatrix;
            for (int row = 0; row < 3; ++row)
            {
                for (int col = 0; col < 3; ++col)
                    lookMatrix.e[row][col] = look.e[row][col];
            }

            // The spark centre, 0.3f back along the beam from the loot; x and y subtract the
            // unrounded product, z the rounded one.
            float const centre[3] = {
                (float)(lootPos.x - (double)tipDir[0] * SPARK_PULL_BACK),
                (float)(lootPos.y - (double)tipDir[1] * SPARK_PULL_BACK),
                lootPos.z - tipDir[2] * SPARK_PULL_BACK};

            // sin kept as a double, cos rounded to float.
            double const sinSpread = sin((double)spread);
            float const cosSpread = (float)cos((double)spread);

            for (int spark = 0; spark < 5; ++spark)
            {
                // A direction on the cone about the look axis.
                double const theta = RandomScaled(TWO_PI);
                Vector coneDir;
                coneDir.x = (float)(cos(theta) * sinSpread);
                coneDir.y = (float)(sin(theta) * sinSpread);
                coneDir.z = cosSpread;

                if (g_TractorBeamMath == nullptr)
                    g_TractorBeamMath = Acquire3DMathEngine();
                Vector local;
                g_TractorBeamMath->TransformMatrix(local, lookMatrix, coneDir);

                // The arc from the beam end to Centre + Local, bent about Centre.
                line.end.x = local.x + centre[0];
                line.end.y = local.y + centre[1];
                line.end.z = local.z + centre[2];
                line.control = {centre[0], centre[1], centre[2]};
                line.start = endPoint;
                line.width = 1.0f;
                line.curved = 1;
                Win3DDrawFuzzyLine(&line);
            }
        }

        ++drawn;
    }

    Win3DSetDepthWrite(1);
    Win3DEnable(WIN3D_CULL_FACE);
    Win3DDisable(WIN3D_BLEND);
    return 1;
}

CCliTractorBeam::CCliTractorBeam() : CEffectBase(TRACTOR_BEAM_EFFECT_TYPE)
{
    m_Owner = nullptr;
    m_Color.r = 0.0f;
    m_Color.g = 0.0f;
    m_Color.b = 0.0f;
    m_LineShape = nullptr;
    m_BulbShape = nullptr;
}

CCliTractorBeam* CliTractorBeamCreate()
{
    // Inlined in the tractor's equip FX (0x0052fa2b).
    CCliTractorBeam* const beam = static_cast<CCliTractorBeam*>(EffectAlloc(0x84));
    if (beam == nullptr)
        return nullptr;
    ::new (beam) CCliTractorBeam();
    return beam;
}

unsigned char CCliTractorBeam::Init(CClientEquip* owner)
{
    // FUN_00512be0.
    this->m_Owner = owner;

    // The CliEQTractor companion's colour bytes +0x54..+0x56 (no tests), scaled by 1/255.
    unsigned char const* const comp =
        reinterpret_cast<unsigned char const*>(owner->m_Equip->m_Arch->m_Companion);
    m_Color.r = (float)comp[0x54] * BYTE_TO_UNIT;
    m_Color.g = (float)comp[0x55] * BYTE_TO_UNIT;
    m_Color.b = (float)comp[0x56] * BYTE_TO_UNIT;

    // The inlined ShapeDB find FDUMPs a miss (cmn\ShapeDB.h line 0xf2).
    m_LineShape = g_EffectShapeDB.Find("line");
    if (m_LineShape == nullptr)
        return 0;

    m_BulbShape = g_EffectShapeDB.Find("bulb");
    if (m_BulbShape == nullptr)
        return 0;

    LinkToTypeList();
    return 1;
}
