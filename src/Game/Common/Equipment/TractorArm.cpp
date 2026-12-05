// TractorArm: one grab arm of a CETractor, with its target, state, timer and error code.
//
// Declared in UtilityEquip.h; the tractor equipment itself is in ETractor.cpp.
//
// Retail: Common.dll, class TractorArm (CETractor).

#include "Common/Equip.h"
#include "Common/UtilityEquip.h"
#include "Common/Object.h"
#include "Common/Loot.h"   // CLoot
#include "Common/Archetype.h"

#include <cmath>
#include <cstddef>

// Helpers local to this file.
namespace
{
    // CLoot* -> its CSimple::m_SelfWatchable; null stays null, as retail tests it.
    CWatchable const* LootWatchable(CLoot* target)
    {
        if (target == nullptr)
            return nullptr;
        return &target->m_SelfWatchable;
    }
} // namespace

TractorArm::TractorArm(CETractor* ownerTractor)
    : m_Owner(ownerTractor)
    , m_State(MODE_OFF)
    , m_PullOffset{0.0f, 0.0f, 0.0f}
    , m_Timer(0.0f)
    , m_ErrorCode(TRACTOR_OK)
{
    // FUN_0629db80. m_TargetWatch (+0x08/+0x0c) default-constructs unlinked.
}

TractorArm::TractorArm(TractorArm const& other)
    : m_Owner(other.m_Owner)
    , m_State(other.m_State)
    , m_PullOffset(other.m_PullOffset)
    , m_Timer(other.m_Timer)
    , m_ErrorCode(other.m_ErrorCode)
{
    // FUN_0629d890. Retail relinks through the CLoot round trip (W - 0x9c, then + 0x9c, each
    // step tested), so a watched pointer equal to 0x9c is not relinked.
    CLoot* target = other.GetTarget();
    if (target != nullptr)
        m_TargetWatch.Set(LootWatchable(target));
}

TractorArm& TractorArm::operator=(TractorArm const& other)
{
    // FUN_0629d920. Same CLoot round trip as the copy ctor.
    m_Owner = other.m_Owner;
    m_State = other.m_State;
    m_TargetWatch.Set(LootWatchable(other.GetTarget()));
    m_PullOffset = other.m_PullOffset;
    m_Timer = other.m_Timer;
    m_ErrorCode = other.m_ErrorCode;
    return *this;
}

TractorArm::~TractorArm()
{
    // FUN_0629dbd0. Retail unwatches here and then again in the BaseWatcher member destructor.
    m_TargetWatch.Set(nullptr);
    m_State = MODE_OFF;
    m_PullOffset = Vector{0.0f, 0.0f, 0.0f};
    m_Timer = 0.0f;
    m_ErrorCode = TRACTOR_OK;
}

CLoot* TractorArm::GetTarget() const
{
    // FUN_0629d870
    CWatchable const* watched = m_TargetWatch.Target();
    if (watched == nullptr)
        return nullptr;
    // The CSimple whose m_SelfWatchable member is watched (no base class to cast to).
    CSimple* const owner = reinterpret_cast<CSimple*>(
        reinterpret_cast<char*>(const_cast<CWatchable*>(watched)) - offsetof(CSimple, m_SelfWatchable));
    return static_cast<CLoot*>(owner);
}

void TractorArm::SetTarget(CLoot* target)
{
    // FUN_0629ded0
    m_TargetWatch.Set(LootWatchable(target));
    m_PullOffset = Vector{0.0f, 0.0f, 0.0f};
    m_Timer = 0.0f;
    m_ErrorCode = TRACTOR_OK;
    m_State = MODE_REACHING;
}

void TractorArm::TurnOff()
{
    // FUN_0629dea0
    m_TargetWatch.Set(nullptr);
    m_State = MODE_OFF;
    m_PullOffset = Vector{0.0f, 0.0f, 0.0f};
    m_Timer = 0.0f;
    m_ErrorCode = TRACTOR_OK;
}

void TractorArm::Update(float dt)
{
    // FUN_0629dc40. Retail's FUN_0629de50 is CETractor::GetSourcePos here. MODE_REACHING
    // extends the tip toward the target at up to m_ReachSpeed units/sec; when this frame's step
    // reaches it, m_PullOffset snaps onto the target and MODE_HOLDING counts ACQUIRE_DELAY down to
    // TRACTOR_ARM_ACQUIRE_TIME_UP.
    if (m_State == MODE_OFF)
        return;

    CLoot* target = GetTarget();
    TractorFailureCode const code = m_Owner->VerifyTarget(target);
    if (code != TRACTOR_OK)
    {
        m_ErrorCode = code;
        m_Owner->Notify(INotify::TRACTOR_ARM_FAILED, this);
        TurnOff();
        return;
    }

    if (m_State == MODE_REACHING)
    {
        Vector const sourcePos = m_Owner->GetSourcePos();
        Vector const candidate{sourcePos.x + m_PullOffset.x, sourcePos.y + m_PullOffset.y,
                                sourcePos.z + m_PullOffset.z};
        Vector const delta{target->m_WorldPosition.x - candidate.x, target->m_WorldPosition.y - candidate.y,
                            target->m_WorldPosition.z - candidate.z};

        // x87 precision: dx and dz are rounded to float, dy, MaxStep, the sum and Frac are not.
        // Only "greater" pulls; equal or unordered snap. dx * Frac is added unrounded, the y and
        // z steps are rounded to float first.
        double const dx = delta.x;
        double const dy = (double)target->m_WorldPosition.y - candidate.y;
        double const dz = delta.z;
        double const maxStep = (double)dt * static_cast<Archetype::CTractorArchetype const*>(m_Owner->EquipArch())->m_ReachSpeed;
        double const distSq = dz * dz + dy * dy + dx * dx;
        if (distSq > maxStep * maxStep)
        {
            double const frac = maxStep / sqrt(distSq);
            float const stepY = (float)(dy * frac);
            float const stepZ = (float)(dz * frac);
            m_PullOffset.x = (float)(dx * frac + m_PullOffset.x);
            m_PullOffset.y = stepY + m_PullOffset.y;
            m_PullOffset.z = stepZ + m_PullOffset.z;
            return;
        }

        m_PullOffset.x = target->m_WorldPosition.x - sourcePos.x;
        m_PullOffset.y = target->m_WorldPosition.y - sourcePos.y;
        m_PullOffset.z = target->m_WorldPosition.z - sourcePos.z;
        m_Owner->Notify(INotify::TRACTOR_ARM_REACHED_TARGET, this);
        m_State = MODE_HOLDING;
        m_Timer = ACQUIRE_DELAY;
        return;
    }

    if (m_State == MODE_HOLDING)
    {
        m_Timer -= dt;
        if (m_Timer < 0.0f)
            m_Owner->Notify(INotify::TRACTOR_ARM_ACQUIRE_TIME_UP, this);
    }
}

Vector TractorArm::GetTipPos() const
{
    // FUN_0629df10. MODE_REACHING: source + m_PullOffset. MODE_HOLDING: the target's position, or
    // the source if it is gone. Otherwise the source. Retail's read of the literal
    // 0x2c/0x30/0x34 sits behind a re-test of an already non-null pointer, so it is dead.
    if (m_State == MODE_REACHING)
    {
        Vector const source = m_Owner->GetSourcePos();
        return Vector{source.x + m_PullOffset.x, source.y + m_PullOffset.y, source.z + m_PullOffset.z};
    }

    if (m_State == MODE_HOLDING)
    {
        CLoot* target = GetTarget();
        if (target != nullptr)
            return target->m_WorldPosition;
    }

    return m_Owner->GetSourcePos();
}

// Ordinals 1174 and 1481, .rdata 0x0639d80c / 0x0639d810. ACQUIRE_DELAY is the MODE_HOLDING
// countdown (TractorArm+0x1c) before the towed CLoot is consumed. GRAB_TOLERANCE_SQUARED has no
// reader in Common.dll; exported for symbol parity only.
float const TractorArm::ACQUIRE_DELAY = 1.0f;
float const TractorArm::GRAB_TOLERANCE_SQUARED = 1.0f;
