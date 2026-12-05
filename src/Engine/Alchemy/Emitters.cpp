// The shared emitter body and the three generic emitters (cone, cube, sphere): property
// evaluation, lifetime, and particle spawning. Declared in Emitters.h.
//
// Values that stay on the x87 stack in retail are double here, and every float store is a cast
// to float. The properties are the ramps of the emitter's property set (shared with clones).
//
// Retail: alchemy.dll.

#include "Emitters.h"

#include "Shared.h"
#include "MathKernels.h"
#include "Ramp.h"
#include "Port/BitCast.h"

#include <cmath>
#include <cstring>

namespace AlchemyImpl
{
    // Helpers local to this file.
    namespace
    {

        // Emitter property hashes (descriptor table 0x06257700, records of
        // {name, hash, kind, min, max}); descriptor-inner slot in parentheses.
        const unsigned long EMITTER_LOD_CURVE_HASH = 0xFE077E05;          // +0x68, kind 0x200
        const unsigned long EMITTER_INITIAL_PARTICLES_HASH = 0x0F9A9D52;  // +0x64, kind 2 (int)
        const unsigned long EMITTER_FREQUENCY_HASH = 0x023C350C;         // +0x4c
        const unsigned long EMITTER_MAX_PARTICLES_HASH = 0xF5042852;      // +0x50
        const unsigned long EMITTER_EMIT_COUNT_HASH = 0xE7221F95;         // +0x5c (keyed bursts)
        const unsigned long EMITTER_INIT_LIFE_SPAN_HASH = 0x0A635880;      // +0x54
        const unsigned long EMITTER_PRESSURE_HASH = 0x0AB180C5;          // +0x58
        const unsigned long EMITTER_VELOCITY_APPROACH_HASH = 0x0681233E;  // +0x60

        // Shape properties (per-type property sets, slots +0x6c..).
        const unsigned long CONE_MIN_RADIUS_HASH = 0x1C73D16B;   // +0x6c
        const unsigned long CONE_MAX_RADIUS_HASH = 0xF636F07F;   // +0x70
        const unsigned long CONE_MIN_SPREAD_HASH = 0x100E7F55;   // +0x74 (degrees)
        const unsigned long CONE_MAX_SPREAD_HASH = 0xFA4B5E41;   // +0x78 (degrees)
        const unsigned long CUBE_WIDTH_HASH = 0xFD22A11C;       // +0x6c
        const unsigned long CUBE_HEIGHT_HASH = 0xEFB0F8CF;      // +0x70
        const unsigned long CUBE_DEPTH_HASH = 0x14B74EB2;       // +0x74
        const unsigned long CUBE_MIN_SPREAD_HASH = 0xE282006B;   // +0x78 (degrees)
        const unsigned long CUBE_MAX_SPREAD_HASH = 0x08C7217F;   // +0x7c (degrees)
        const unsigned long SPHERE_MIN_RADIUS_HASH = 0xF231FF60; // +0x6c
        const unsigned long SPHERE_MAX_RADIUS_HASH = 0x1874DE74; // +0x70

        // The property tables the sets enumerate (.data 0x06257700 emitter, 0x06255e28
        // cone, 0x06255f30 cube, 0x06256c4c sphere; {name, hash, kind, min, max}).
        const NodePropertyRow g_EmitterPropertyRows[] = {
            {"Emitter_LODCurve", 0xFE077E05, FX_PROP_SINGLE_RAMP_RAMP, 0.0f, 1.0f},
            {"Emitter_InitialParticles", 0x0F9A9D52U, FX_PROP_INT, 0.0f, 1000.0f},
            {"Emitter_Frequency", 0x023C350CU, FX_PROP_ANIMATED_SINGLE_RAMP, 0.0f, NODE_PROPERTY_ROW_MAX},
            {"Emitter_MaxParticles", 0xF5042852, FX_PROP_ANIMATED_SINGLE_RAMP, 0.0f, NODE_PROPERTY_ROW_MAX},
            {"Emitter_EmitCount", 0xE7221F95, FX_PROP_ANIMATED_SINGLE_RAMP, 0.0f, 5000.0f},
            {"Emitter_InitLifeSpan", 0x0A635880U, FX_PROP_ANIMATED_SINGLE_RAMP, 0.0f, NODE_PROPERTY_ROW_MAX},
            {"Emitter_Pressure", 0x0AB180C5U, FX_PROP_ANIMATED_SINGLE_RAMP, -NODE_PROPERTY_ROW_MAX, NODE_PROPERTY_ROW_MAX},
            {"Emitter_VelocityApproach", 0x0681233EU, FX_PROP_ANIMATED_SINGLE_RAMP, 0.0f, 1.0f},
            {nullptr, 0, 0, 0.0f, 1.0f},
        };
        const NodePropertyRow g_ConePropertyRows[] = {
            {"ConeEmitter_MinRadius", 0x1C73D16BU, FX_PROP_ANIMATED_SINGLE_RAMP, 0.0f, NODE_PROPERTY_ROW_MAX},
            {"ConeEmitter_MaxRadius", 0xF636F07F, FX_PROP_ANIMATED_SINGLE_RAMP, 0.0f, NODE_PROPERTY_ROW_MAX},
            {"ConeEmitter_MinSpread", 0x100E7F55U, FX_PROP_ANIMATED_SINGLE_RAMP, 0.0f, 90.0f},
            {"ConeEmitter_MaxSpread", 0xFA4B5E41, FX_PROP_ANIMATED_SINGLE_RAMP, 0.0f, 90.0f},
            {nullptr, 0, 0, 0.0f, 1.0f},
        };
        const NodePropertyRow g_CubePropertyRows[] = {
            {"CubeEmitter_Width", 0xFD22A11C, FX_PROP_ANIMATED_SINGLE_RAMP, 0.0f, NODE_PROPERTY_ROW_MAX},
            {"CubeEmitter_Height", 0xEFB0F8CF, FX_PROP_ANIMATED_SINGLE_RAMP, 0.0f, NODE_PROPERTY_ROW_MAX},
            {"CubeEmitter_Depth", 0x14B74EB2U, FX_PROP_ANIMATED_SINGLE_RAMP, 0.0f, NODE_PROPERTY_ROW_MAX},
            {"CubeEmitter_MinSpread", 0xE282006B, FX_PROP_ANIMATED_SINGLE_RAMP, 0.0f, 90.0f},
            {"CubeEmitter_MaxSpread", 0x08C7217FU, FX_PROP_ANIMATED_SINGLE_RAMP, 0.0f, 90.0f},
            {nullptr, 0, 0, 0.0f, 1.0f},
        };
        const NodePropertyRow g_SpherePropertyRows[] = {
            {"SphereEmitter_MinRadius", 0xF231FF60, FX_PROP_ANIMATED_SINGLE_RAMP, 0.0f, NODE_PROPERTY_ROW_MAX},
            {"SphereEmitter_MaxRadius", 0x1874DE74U, FX_PROP_ANIMATED_SINGLE_RAMP, 0.0f, NODE_PROPERTY_ROW_MAX},
            {nullptr, 0, 0, 0.0f, 1.0f},
        };

        // The shared ramp-getter hit (e.g. in FUN_06245a20).
        Genresult HandOutRamp(INestedSingleRamp* ramp, INestedSingleRamp** out)
        {
            *out = ramp;
            ramp->AddRef();
            return GR_OK;
        }

        const float TWO_PI = 6.2831855f;     // DAT_0624d4c8
        const float DEG_TO_RAD = 0.017453292f; // DAT_0624d4c4

        // FUN_0623bf90 (thiscall on the vector): the length squared is stored as float; one
        // Newton step of the 0x5f3759df inverse square root (DAT_0624bab8 = 0.5,
        // DAT_0624bac0 = 1.5) stays in the FPU.
        __declspec(noinline) void FastNormalize3(float* vec)
        {
            float lengthSq;
            StoreAlchemyFpuFloat(lengthSq, (double)vec[0] * vec[0] +
                                              (double)vec[1] * vec[1] +
                                              (double)vec[2] * vec[2]);
            long bits = BitCast<long>(lengthSq);
            bits = 0x5F3759DF - (bits >> 1);
            const float guess = BitCast<float>(bits);
            const double scale =
                (1.5 - (double)guess * guess * lengthSq * 0.5) * guess;
            StoreAlchemyFpuFloat(vec[0], scale * vec[0]);
            StoreAlchemyFpuFloat(vec[1], scale * vec[1]);
            StoreAlchemyFpuFloat(vec[2], scale * vec[2]);
        }

        // The cone / cube direction (inlined in both samplers): the spread stays in the
        // FPU and its sine is reused for x and z.
        __declspec(noinline) void SpreadDirection(float azimuth, double spread, float* dir)
        {
            const double sinSpread = ComputeAlchemyFpuSine(spread);
            const double azimuthExt = azimuth;
            StoreAlchemyFpuFloat(dir[0], ComputeAlchemyFpuCosine(azimuthExt) * sinSpread);
            StoreAlchemyFpuFloat(dir[1], ComputeAlchemyFpuCosine(spread));
            StoreAlchemyFpuFloat(dir[2], -(ComputeAlchemyFpuSine(azimuthExt) * sinSpread));
        }
    } // namespace

    // ---- Emitter property sets ------------------------------------------------

    // FUN_062455b0 (after FUN_0623f7b0): +0x4c..+0x60 one-key FxAnimatedSingleRamps,
    // +0x64 = 0, +0x68 a one-key FxRampSingleRamp (FUN_06217c20).
    CFXEmitterPropertySet::CFXEmitterPropertySet()
        : m_FrequencyRamp(nullptr), m_MaxParticlesRamp(nullptr), m_InitLifeSpanRamp(nullptr),
          m_PressureRamp(nullptr), m_EmitCountRamp(nullptr), m_VelocityApproachRamp(nullptr),
          m_InitialParticles(0), m_LODCurveRamp(nullptr)
    {
        MakeAnimatedSingleRamp(100.0f, &m_FrequencyRamp);
        MakeAnimatedSingleRamp(10000.0f, &m_MaxParticlesRamp);
        MakeAnimatedSingleRamp(2.0f, &m_InitLifeSpanRamp);
        MakeAnimatedSingleRamp(10.0f, &m_PressureRamp);
        MakeAnimatedSingleRamp(0.0f, &m_EmitCountRamp);
        MakeAnimatedSingleRamp(0.0f, &m_VelocityApproachRamp);
        MakeRampSingleRamp(1.0f, &m_LODCurveRamp);
    }

    CFXEmitterPropertySet::~CFXEmitterPropertySet()
    {
        ReleaseDescriptorSlot(m_FrequencyRamp);
        ReleaseDescriptorSlot(m_MaxParticlesRamp);
        ReleaseDescriptorSlot(m_InitLifeSpanRamp);
        ReleaseDescriptorSlot(m_PressureRamp);
        ReleaseDescriptorSlot(m_EmitCountRamp);
        ReleaseDescriptorSlot(m_VelocityApproachRamp);
        ReleaseDescriptorSlot(m_LODCurveRamp);
    }

    // FUN_0621b490: four FxAnimatedSingleRamps keyed 0, 1, 0, 0.
    CFXConeEmitterPropertySet::CFXConeEmitterPropertySet()
        : m_MinRadiusRamp(nullptr), m_MaxRadiusRamp(nullptr), m_MinSpreadRamp(nullptr),
          m_MaxSpreadRamp(nullptr)
    {
        MakeAnimatedSingleRamp(0.0f, &m_MinRadiusRamp);
        MakeAnimatedSingleRamp(1.0f, &m_MaxRadiusRamp);
        MakeAnimatedSingleRamp(0.0f, &m_MinSpreadRamp);
        MakeAnimatedSingleRamp(0.0f, &m_MaxSpreadRamp);
    }

    CFXConeEmitterPropertySet::~CFXConeEmitterPropertySet()
    {
        ReleaseDescriptorSlot(m_MinRadiusRamp);
        ReleaseDescriptorSlot(m_MaxRadiusRamp);
        ReleaseDescriptorSlot(m_MinSpreadRamp);
        ReleaseDescriptorSlot(m_MaxSpreadRamp);
    }

    // FUN_0621cdd0: five FxAnimatedSingleRamps keyed 5, 5, 5, 0, 15.
    CFXCubeEmitterPropertySet::CFXCubeEmitterPropertySet()
        : m_WidthRamp(nullptr), m_HeightRamp(nullptr), m_DepthRamp(nullptr), m_MinSpreadRamp(nullptr),
          m_MaxSpreadRamp(nullptr)
    {
        MakeAnimatedSingleRamp(5.0f, &m_WidthRamp);
        MakeAnimatedSingleRamp(5.0f, &m_HeightRamp);
        MakeAnimatedSingleRamp(5.0f, &m_DepthRamp);
        MakeAnimatedSingleRamp(0.0f, &m_MinSpreadRamp);
        MakeAnimatedSingleRamp(15.0f, &m_MaxSpreadRamp);
    }

    CFXCubeEmitterPropertySet::~CFXCubeEmitterPropertySet()
    {
        ReleaseDescriptorSlot(m_WidthRamp);
        ReleaseDescriptorSlot(m_HeightRamp);
        ReleaseDescriptorSlot(m_DepthRamp);
        ReleaseDescriptorSlot(m_MinSpreadRamp);
        ReleaseDescriptorSlot(m_MaxSpreadRamp);
    }

    // Inlined in FUN_0623bb80: +0x6c keyed 0, +0x70 keyed 1.
    CFXSphereEmitterPropertySet::CFXSphereEmitterPropertySet()
        : m_MinRadiusRamp(nullptr), m_MaxRadiusRamp(nullptr)
    {
        MakeAnimatedSingleRamp(0.0f, &m_MinRadiusRamp);
        MakeAnimatedSingleRamp(1.0f, &m_MaxRadiusRamp);
    }

    CFXSphereEmitterPropertySet::~CFXSphereEmitterPropertySet()
    {
        ReleaseDescriptorSlot(m_MinRadiusRamp);
        ReleaseDescriptorSlot(m_MaxRadiusRamp);
    }

    // ---- CFXEmitterBase ------------------------------------------------------

    CFXEmitterBase::CFXEmitterBase(const char* primaryIID, const char* factoryName)
        : CGenericFXObjectBase(primaryIID, factoryName),
          m_LastEmitTime(0.0f),
          m_Pressure(0.0f),
          m_InitLifeSpan(0.0f),
          m_ResetEmitHistory(1),
          m_EmitFraction(0.0f)
    {
        m_PrevNodePos = {0.0f, 0.0f, 0.0f};
        // FUN_06206c70 on +0xbc (identity rotation), then +0xe0..+0xe8 = 0.
        FillIdentity3X3(&m_EmitterXform.rotation);
        m_EmitterXform.translation = {0.0f, 0.0f, 0.0f};
        m_IsEmitterNode = 1; // byte +0x95
    }

    CFXEmitterBase::~CFXEmitterBase()
    {
    }

    // FUN_06245ad0.
    Genresult DACOM_API CFXEmitterPropertySet::GetPropInt(unsigned long hash, unsigned long* out)
    {
        if (hash != EMITTER_INITIAL_PARTICLES_HASH)
            return GR_ALE_CREATE_FAIL;
        *out = m_InitialParticles;
        return GR_OK;
    }

    // FUN_06245b00.
    Genresult DACOM_API CFXEmitterPropertySet::SetPropInt(unsigned long hash, unsigned long value)
    {
        if (hash != EMITTER_INITIAL_PARTICLES_HASH)
            return GR_ALE_CREATE_FAIL;
        m_InitialParticles = value;
        return GR_OK;
    }

    // FUN_06245aa0.
    Genresult DACOM_API CFXEmitterPropertySet::GetPropSingleRampRamp(unsigned long hash,
                                                                     INestedSingleRamp** out)
    {
        if (hash != EMITTER_LOD_CURVE_HASH)
            return GR_ALE_CREATE_FAIL;
        return HandOutRamp(m_LODCurveRamp, out);
    }

    // FUN_06245a20, in retail's test order.
    Genresult DACOM_API CFXEmitterPropertySet::GetPropAnimatedSingleRamp(unsigned long hash,
                                                                         INestedSingleRamp** out)
    {
        if (hash == EMITTER_FREQUENCY_HASH)
            return HandOutRamp(m_FrequencyRamp, out);
        if (hash == EMITTER_MAX_PARTICLES_HASH)
            return HandOutRamp(m_MaxParticlesRamp, out);
        if (hash == EMITTER_EMIT_COUNT_HASH)
            return HandOutRamp(m_EmitCountRamp, out);
        if (hash == EMITTER_PRESSURE_HASH)
            return HandOutRamp(m_PressureRamp, out);
        if (hash == EMITTER_INIT_LIFE_SPAN_HASH)
            return HandOutRamp(m_InitLifeSpanRamp, out);
        if (hash == EMITTER_VELOCITY_APPROACH_HASH)
            return HandOutRamp(m_VelocityApproachRamp, out);
        return GR_ALE_CREATE_FAIL;
    }

    // FUN_062458f0: the base rows (FUN_0623f960); a non-zero result is returned, else the
    // emitter rows (FUN_0623f920 over .data 0x06257700).
    int DACOM_API CFXEmitterPropertySet::EnumerateProps(NodePropertyRowCallback callback,
                                                        void* context)
    {
        const int result = CFXNodePropertySet::EnumerateProps(callback, context);
        if (result != 0)
            return result;
        return WalkPropertyRows(g_EmitterPropertyRows, callback, context);
    }

    Genresult DACOM_API CFXEmitterBase::AssociateAppearance(IDAComponent* appearance)
    {
        if (m_AssociatedAppearance != appearance)
        {
            if (m_AssociatedAppearance != nullptr)
            {
                m_AssociatedAppearance->Release();
                m_AssociatedAppearance = nullptr;
            }
            m_AssociatedAppearance = appearance;
            if (appearance != nullptr)
                appearance->AddRef();
        }
        m_ResetEmitHistory = 1;
        if (m_AssociatedAppearance != nullptr)
            AsFXNode(m_AssociatedAppearance)->AddEmitterRef();
        return GR_OK;
    }

    Genresult DACOM_API CFXEmitterBase::SetNodeFlags(unsigned long flags)
    {
        if (m_AssociatedAppearance != nullptr && (long)flags < 0)
            AsFXNode(m_AssociatedAppearance)->ReleaseEmitterRef();
        m_NodeFlags = flags;
        return GR_OK;
    }

    // FUN_06245bf0 (node, Dt). Every ramp is evaluated at (node+0x8c, InnerTime).
    Genresult CFXEmitterBase::UpdateEmitter(float dt)
    {
        TickLifetime(dt);

        // A dead appearance or a dead emitter drops the association.
        if (m_AssociatedAppearance == nullptr)
            return GR_OK;
        IGenericFx* const appearance = AsFXNode(m_AssociatedAppearance);
        if ((unsigned char)appearance->IsNodeDead() != 0 ||
            (long)m_NodeFlags < 0)
        {
            m_AssociatedAppearance->Release();
            m_AssociatedAppearance = nullptr;
            return GR_OK;
        }

        // Node slot 7 (FUN_0623ffb0) into +0xbc.
        ComputeRelativeTransform(m_AssociatedAppearance, &m_EmitterXform);

        // Each stored as float.
        CFXEmitterPropertySet* const set = EmitterProps(); // node+0x9c
        m_Pressure = (float)set->GetPressureRamp()->Eval(m_AppearanceOuterTime, m_Age);
        m_InitLifeSpan =
            (float)set->GetInitLifeSpanRamp()->Eval(m_AppearanceOuterTime, m_Age);
        const float frequency =
            (float)set->GetFrequencyRamp()->Eval(m_AppearanceOuterTime, m_Age);

        // Elapsed is stored as float, but the product with the frequency uses the unrounded
        // difference; ftol truncates.
        const double elapsedExt = (double)m_Age - m_LastEmitTime;
        const float elapsed = (float)elapsedExt;
        long emitCount = (long)(elapsedExt * frequency);

        // First frame after construction / re-association: m_InitialParticles (+0x64) is
        // added (unsigned) and the previous position reset to the current translation.
        if (m_ResetEmitHistory != 0)
        {
            m_ResetEmitHistory = 0;
            emitCount =
                (long)((unsigned long)emitCount + set->GetInitialParticles());
            m_PrevNodePos = m_NodeWorldXform.translation;
        }

        // Keyed bursts (EmitCount +0x5c): every key with m_LastEmitTime <= time <= Age adds
        // its count. No null check on the key object.
        {
            IDAComponent* keyObject = nullptr;
            set->GetEmitCountRamp()->GetKeyValue(0, &keyObject);
            IFxAnimatedSingle* keys = static_cast<IFxAnimatedSingle*>(keyObject);
            const long keyCount = (long)keys->GetKeyCount();
            long keyIndex = 0;
            for (keyIndex = 0; keyIndex < keyCount; ++keyIndex)
            {
                float keyTime = 0.0f;
                if (keys->GetKeyTime((int)keyIndex, &keyTime) != GR_OK)
                    continue;
                // Ordered compares: NaN key times neither skip nor stop.
                if (keyTime < m_LastEmitTime)
                    continue;
                if (keyTime > m_Age)
                    break;
                float value[3] = { 0.0f, 0.0f, 0.0f };
                if (keys->GetKeyValue((int)keyIndex, value) != GR_OK)
                    continue;
                // The sum stays in double before the truncation.
                emitCount = (long)((double)emitCount + value[0]);
            }
            if (keys != nullptr)
                keys->Release();
        }

        // LodCurve (+0x68) at (+0x8c, LodInput +0x90). m_EmitFraction (+0xec) gets the rounded
        // sum, the truncation uses the unrounded one.
        const double fractionExt =
            set->GetLODCurveRamp()->Eval(m_AppearanceOuterTime, m_LODInput) * emitCount + m_EmitFraction;
        m_EmitFraction = (float)fractionExt;
        long emitNow = (long)fractionExt;
        const float emitNowF = (float)emitNow;
        m_EmitFraction = m_EmitFraction - emitNowF;

        // Nothing to emit; a frequency of exactly 0 settles the history at Age.
        if (emitNow == 0)
        {
            if (frequency == 0.0f)
                m_LastEmitTime = m_Age;
            return GR_OK;
        }

        // How far the emitter moved since the last emit, in this frame's local space;
        // 1.0f / EmitNowF stays in the FPU for the per-particle step and is rounded to float
        // for the time step.
        Vector delta = { 0.0f, 0.0f, 0.0f };
        Acquire3DMath()->InverseTransform(delta,
                                          m_NodeWorldXform,
                                          m_PrevNodePos); // +0x3C
        const double invCountExt = 1.0 / (double)emitNowF;
        float fullDelta[3] = { delta.x, delta.y, delta.z };
        float velocity[3] = { 0.0f, 0.0f, 0.0f };
        m_PrevNodePos = m_NodeWorldXform.translation;
        const float invCount = (float)invCountExt;
        float step[3] = { (float)(delta.x * invCountExt),
                          (float)(delta.y * invCountExt),
                          (float)(delta.z * invCountExt) };

        // Elapsed <= 0 (or unordered) skips. 1 / -Elapsed and the VelocityApproach Eval stay
        // double; the scaled delta is rounded to float.
        if (elapsed > 0.0f)
        {
            const double negInvElapsed = 1.0 / -(double)elapsed;
            const float scaled[3] = { (float)(delta.x * negInvElapsed),
                                      (float)(delta.y * negInvElapsed),
                                      (float)(delta.z * negInvElapsed) };
            const double approach = set->GetVelocityApproachRamp()->Eval(m_AppearanceOuterTime, m_Age);
            velocity[0] = (float)(scaled[0] * approach);
            velocity[1] = (float)(scaled[1] * approach);
            velocity[2] = (float)(scaled[2] * approach);
        }

        // Sub-frame spacing; no motion compensation when the appearance shares this
        // emitter's parent.
        float ageOffset = elapsed;
        const float timeStep = invCount * elapsed;
        if (appearance->GetAttachParent() == m_AttachParent)
        {
            step[0] = 0.0f;
            step[1] = 0.0f;
            step[2] = 0.0f;
            fullDelta[0] = 0.0f;
            fullDelta[1] = 0.0f;
            fullDelta[2] = 0.0f;
        }

        // Room = MaxParticles minus the appearance's live count (outer +0xCC), in double; an
        // ordered room < N clamps N to ftol(room).
        const float maxParticles =
            (float)set->GetMaxParticlesRamp()->Eval(m_AppearanceOuterTime, m_Age);
        unsigned long liveCount = 0;
        appearance->GetLiveInstanceCount(&liveCount);
        const double room =
            (double)maxParticles - (double)(long)liveCount;
        if (room < emitNowF)
            emitNow = (long)room;

        // Begin fields (outer +0xB4), N emits (node slot 20), end fields (outer +0xC0).
        appearance->BeginFields();
        if (emitNow > 0)
        {
            do
            {
                ageOffset = ageOffset - timeStep;
                fullDelta[0] = fullDelta[0] - step[0];
                fullDelta[1] = fullDelta[1] - step[1];
                fullDelta[2] = fullDelta[2] - step[2];
                EmitParticle(ageOffset, fullDelta, velocity);
                --emitNow;
            } while (emitNow != 0);
        }
        appearance->EndFields();

        m_LastEmitTime = elapsed + m_LastEmitTime;
        return GR_OK;
    }

    void CFXEmitterBase::SubmitParticle(const float* pos3, const float* vel3, const float& ageOffset,
                                       const float* posOffset3, const float* velIn3)
    {
        // Q = W * AgeOffset (FUN_06206ab0, each stored as float).
        Vector q;
        StoreAlchemyFpuFloat(q.z, (double)vel3[2] * ageOffset);
        StoreAlchemyFpuFloat(q.y, (double)vel3[1] * ageOffset);
        StoreAlchemyFpuFloat(q.x, (double)vel3[0] * ageOffset);
        // The common sampler tail (cone 0621bb88, cube 0621d541, sphere 0623be5c): x and y
        // sums stay in the FPU until + PosOffset; the z sum is rounded to float first.
        Vector pos;
        const double sumX = (double)q.x + pos3[0];
        const double sumY = (double)pos3[1] + q.y;
        float sumZ;
        StoreAlchemyFpuFloat(sumZ, (double)pos3[2] + q.z);
        StoreAlchemyFpuFloat(pos.x, sumX + posOffset3[0]);
        StoreAlchemyFpuFloat(pos.y, sumY + posOffset3[1]);
        StoreAlchemyFpuFloat(pos.z, (double)sumZ + posOffset3[2]);
        Vector vel;
        StoreAlchemyFpuFloat(vel.x, (double)vel3[0] + velIn3[0]);
        StoreAlchemyFpuFloat(vel.y, (double)vel3[1] + velIn3[1]);
        StoreAlchemyFpuFloat(vel.z, (double)vel3[2] + velIn3[2]);

        CI3DMathEngine* math = Shared3DMath();
        Vector rotated = { 0.0f, 0.0f, 0.0f };
        math->Rotate(rotated,
                     m_EmitterXform,
                     vel); // +0x30
        float six[6];
        std::memcpy(six + 3, &rotated, sizeof(rotated));
        Vector placed = { 0.0f, 0.0f, 0.0f };
        math->TransformXform(placed,
                             m_EmitterXform,
                             pos); // +0x28

        std::memcpy(six, &placed, sizeof(placed));
        IGenericFx* const appearance = AsFXNode(m_AssociatedAppearance);
        if (ForwardEmitterPad46(appearance, six, ageOffset, m_InitLifeSpan) >= 0)
            ForwardEmitterPad47(AsFXNode(m_AssociatedAppearance), six, ageOffset, m_InitLifeSpan);
    }

    // ---- CFXConeEmitter -------------------------------------------------------

    CFXConeEmitter::CFXConeEmitter(const char* primaryIID, const char* factoryName)
        : CFXEmitterBase(primaryIID, factoryName),
          m_MinSpreadRad(0.0f),
          m_SpreadRangeRad(0.0f),
          m_MinRadius(0.0f),
          m_RadiusRange(0.0f)
    {
    }

    CFXConeEmitter::~CFXConeEmitter()
    {
    }

    // FUN_0621b7b0: operator_new(0x84); cached at node +0x7c / +0x80 / +0x9c / +0xf0.
    void CFXConeEmitter::CreatePropertySet()
    {
        AdoptPropertySet(new CFXConeEmitterPropertySet());
    }

    // FUN_0621b890: operator_new(0x10c), the cone's constructor inline, then FUN_06245b30
    // (FUN_0623fc30 and the +0x9c set cache) and the +0xf0 set cache. Both caches are
    // m_PropertySet here.
    Genresult DACOM_API CFXConeEmitter::CloneNode(IDAComponent** out)
    {
        CFXConeEmitter* const node = new CFXConeEmitter(m_PrimaryIID, m_FactoryName);
        node->InitNodeFromArchetype(this);
        *out = node;
        return GR_OK;
    }

    // LAB_0621c030 (through the outer thunk); otherwise FUN_06245a20.
    Genresult DACOM_API CFXConeEmitterPropertySet::GetPropAnimatedSingleRamp(
        unsigned long hash, INestedSingleRamp** out)
    {
        if (hash == CONE_MIN_RADIUS_HASH)
            return HandOutRamp(m_MinRadiusRamp, out);
        if (hash == CONE_MAX_RADIUS_HASH)
            return HandOutRamp(m_MaxRadiusRamp, out);
        if (hash == CONE_MIN_SPREAD_HASH)
            return HandOutRamp(m_MinSpreadRamp, out);
        if (hash == CONE_MAX_SPREAD_HASH)
            return HandOutRamp(m_MaxSpreadRamp, out);
        return CFXEmitterPropertySet::GetPropAnimatedSingleRamp(hash, out);
    }

    // LAB_0621c0e0: FUN_062458f0, then .data 0x06255e28.
    int DACOM_API CFXConeEmitterPropertySet::EnumerateProps(NodePropertyRowCallback callback,
                                                            void* context)
    {
        const int result = CFXEmitterPropertySet::EnumerateProps(callback, context);
        if (result != 0)
            return result;
        return WalkPropertyRows(g_ConePropertyRows, callback, context);
    }

    // LAB_0621b9d0: the shape values are sampled at Age + Dt (float), then FUN_06245bf0.
    Genresult DACOM_API CFXConeEmitter::UpdateNode(float dt)
    {
        CFXConeEmitterPropertySet* const set = ConeProps();
        const float time = dt + m_Age;
        m_MinRadius = (float)set->GetMinRadiusRamp()->Eval(m_AppearanceOuterTime, time);
        m_RadiusRange = (float)(set->GetMaxRadiusRamp()->Eval(m_AppearanceOuterTime, time) -
                                          m_MinRadius);
        m_MinSpreadRad = (float)(set->GetMinSpreadRamp()->Eval(m_AppearanceOuterTime, time) *
                                           DEG_TO_RAD);
        m_SpreadRangeRad = (float)(
            set->GetMaxSpreadRamp()->Eval(m_AppearanceOuterTime, time) * DEG_TO_RAD - m_MinSpreadRad);
        return UpdateEmitter(dt);
    }

    // LAB_0621ba90 (thiscall): the spread and radius stay in the FPU; then the common tail.
    void CFXConeEmitter::EmitParticle(float ageOffset, const float* posOffset3, const float* vel3)
    {
        const float azimuth = (float)(AlchemyRand01() * TWO_PI);
        const double spread = AlchemyRand01() * m_SpreadRangeRad + m_MinSpreadRad;
        float dir[3];
        SpreadDirection(azimuth, spread, dir);
        const double radius = AlchemyRand01() * m_RadiusRange + m_MinRadius;
        float pos[3];
        StoreAlchemyFpuFloat(pos[2], dir[2] * radius);
        StoreAlchemyFpuFloat(pos[1], dir[1] * radius);
        StoreAlchemyFpuFloat(pos[0], dir[0] * radius);
        const float vel[3] = { dir[0] * m_Pressure, dir[1] * m_Pressure, dir[2] * m_Pressure };
        SubmitParticle(pos, vel, ageOffset, posOffset3, vel3);
    }

    // ---- CFXCubeEmitter -------------------------------------------------------

    CFXCubeEmitter::CFXCubeEmitter(const char* primaryIID, const char* factoryName)
        : CFXEmitterBase(primaryIID, factoryName),
          m_MinSpreadRad(0.0f),
          m_SpreadRangeRad(0.0f),
          m_Width(0.0f),
          m_Height(0.0f),
          m_Depth(0.0f)
    {
    }

    CFXCubeEmitter::~CFXCubeEmitter()
    {
    }

    // FUN_0621d140: operator_new(0x88).
    void CFXCubeEmitter::CreatePropertySet()
    {
        AdoptPropertySet(new CFXCubeEmitterPropertySet());
    }

    // FUN_0621d220: the cone's clone shape.
    Genresult DACOM_API CFXCubeEmitter::CloneNode(IDAComponent** out)
    {
        CFXCubeEmitter* const node = new CFXCubeEmitter(m_PrimaryIID, m_FactoryName);
        node->InitNodeFromArchetype(this);
        *out = node;
        return GR_OK;
    }

    // LAB_0621d080; otherwise FUN_06245a20.
    Genresult DACOM_API CFXCubeEmitterPropertySet::GetPropAnimatedSingleRamp(
        unsigned long hash, INestedSingleRamp** out)
    {
        if (hash == CUBE_WIDTH_HASH)
            return HandOutRamp(m_WidthRamp, out);
        if (hash == CUBE_HEIGHT_HASH)
            return HandOutRamp(m_HeightRamp, out);
        if (hash == CUBE_DEPTH_HASH)
            return HandOutRamp(m_DepthRamp, out);
        if (hash == CUBE_MIN_SPREAD_HASH)
            return HandOutRamp(m_MinSpreadRamp, out);
        if (hash == CUBE_MAX_SPREAD_HASH)
            return HandOutRamp(m_MaxSpreadRamp, out);
        return CFXEmitterPropertySet::GetPropAnimatedSingleRamp(hash, out);
    }

    // LAB_0621d8c0: FUN_062458f0, then .data 0x06255f30.
    int DACOM_API CFXCubeEmitterPropertySet::EnumerateProps(NodePropertyRowCallback callback,
                                                            void* context)
    {
        const int result = CFXEmitterPropertySet::EnumerateProps(callback, context);
        if (result != 0)
            return result;
        return WalkPropertyRows(g_CubePropertyRows, callback, context);
    }

    // LAB_0621d360: as the cone's.
    Genresult DACOM_API CFXCubeEmitter::UpdateNode(float dt)
    {
        CFXCubeEmitterPropertySet* const set = CubeProps();
        const float time = dt + m_Age;
        m_Width = (float)set->GetWidthRamp()->Eval(m_AppearanceOuterTime, time);
        m_Height = (float)set->GetHeightRamp()->Eval(m_AppearanceOuterTime, time);
        m_Depth = (float)set->GetDepthRamp()->Eval(m_AppearanceOuterTime, time);
        m_MinSpreadRad = (float)(set->GetMinSpreadRamp()->Eval(m_AppearanceOuterTime, time) *
                                           DEG_TO_RAD);
        m_SpreadRangeRad = (float)(
            set->GetMaxSpreadRamp()->Eval(m_AppearanceOuterTime, time) * DEG_TO_RAD - m_MinSpreadRad);
        return UpdateEmitter(dt);
    }

    // LAB_0621d430 (thiscall): direction as the cone; the three extent draws come in the
    // order height (y), width (x), depth (z).
    void CFXCubeEmitter::EmitParticle(float ageOffset, const float* posOffset3, const float* vel3)
    {
        const float azimuth = (float)(AlchemyRand01() * TWO_PI);
        const double spread = AlchemyRand01() * m_SpreadRangeRad + m_MinSpreadRad;
        float dir[3];
        SpreadDirection(azimuth, spread, dir);
        float pos[3];
        StoreAlchemyFpuFloat(pos[1], (AlchemyRand01() - 0.5) * m_Height * 2.0);
        StoreAlchemyFpuFloat(pos[0], (AlchemyRand01() - 0.5) * m_Width * 2.0);
        StoreAlchemyFpuFloat(pos[2], (AlchemyRand01() - 0.5) * m_Depth * 2.0);
        const float vel[3] = { dir[0] * m_Pressure, dir[1] * m_Pressure, dir[2] * m_Pressure };
        SubmitParticle(pos, vel, ageOffset, posOffset3, vel3);
    }

    // ---- CFXSphereEmitter -----------------------------------------------------

    CFXSphereEmitter::CFXSphereEmitter(const char* primaryIID, const char* factoryName)
        : CFXEmitterBase(primaryIID, factoryName), m_MinRadius(0.0f), m_RadiusRange(0.0f)
    {
    }

    CFXSphereEmitter::~CFXSphereEmitter()
    {
    }

    // FUN_0623bb80: operator_new(0x7c).
    void CFXSphereEmitter::CreatePropertySet()
    {
        AdoptPropertySet(new CFXSphereEmitterPropertySet());
    }

    // FUN_0623ba50: the cone's clone shape.
    Genresult DACOM_API CFXSphereEmitter::CloneNode(IDAComponent** out)
    {
        CFXSphereEmitter* const node = new CFXSphereEmitter(m_PrimaryIID, m_FactoryName);
        node->InitNodeFromArchetype(this);
        *out = node;
        return GR_OK;
    }

    // LAB_0623c210; otherwise FUN_06245a20.
    Genresult DACOM_API CFXSphereEmitterPropertySet::GetPropAnimatedSingleRamp(
        unsigned long hash, INestedSingleRamp** out)
    {
        if (hash == SPHERE_MIN_RADIUS_HASH)
            return HandOutRamp(m_MinRadiusRamp, out);
        if (hash == SPHERE_MAX_RADIUS_HASH)
            return HandOutRamp(m_MaxRadiusRamp, out);
        return CFXEmitterPropertySet::GetPropAnimatedSingleRamp(hash, out);
    }

    // LAB_0623c290: FUN_062458f0, then .data 0x06256c4c.
    int DACOM_API CFXSphereEmitterPropertySet::EnumerateProps(NodePropertyRowCallback callback,
                                                              void* context)
    {
        const int result = CFXEmitterPropertySet::EnumerateProps(callback, context);
        if (result != 0)
            return result;
        return WalkPropertyRows(g_SpherePropertyRows, callback, context);
    }

    // LAB_0623bcf0: as the cone's.
    Genresult DACOM_API CFXSphereEmitter::UpdateNode(float dt)
    {
        CFXSphereEmitterPropertySet* const set = SphereProps();
        const float time = dt + m_Age;
        m_MinRadius = (float)set->GetMinRadiusRamp()->Eval(m_AppearanceOuterTime, time);
        m_RadiusRange = (float)(set->GetMaxRadiusRamp()->Eval(m_AppearanceOuterTime, time) -
                                          m_MinRadius);
        return UpdateEmitter(dt);
    }

    // LAB_0623bd60 (thiscall): the three direction draws come in the order y, x, z.
    void CFXSphereEmitter::EmitParticle(float ageOffset, const float* posOffset3, const float* vel3)
    {
        float dir[3];
        StoreAlchemyFpuFloat(dir[1], (AlchemyRand01() - 0.5) * 2.0);
        StoreAlchemyFpuFloat(dir[0], (AlchemyRand01() - 0.5) * 2.0);
        StoreAlchemyFpuFloat(dir[2], (AlchemyRand01() - 0.5) * 2.0);
        FastNormalize3(dir);
        const double radius = AlchemyRand01() * m_RadiusRange + m_MinRadius;
        float pos[3];
        StoreAlchemyFpuFloat(pos[2], dir[2] * radius);
        StoreAlchemyFpuFloat(pos[1], dir[1] * radius);
        StoreAlchemyFpuFloat(pos[0], dir[0] * radius);
        const float vel[3] = { dir[0] * m_Pressure, dir[1] * m_Pressure, dir[2] * m_Pressure };
        SubmitParticle(pos, vel, ageOffset, posOffset3, vel3);
    }

} // namespace AlchemyImpl
