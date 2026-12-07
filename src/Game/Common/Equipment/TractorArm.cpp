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
        return &target->GetSelfWatchable();
    }
} // namespace

TractorArm::TractorArm(CETractor* ownerTractor)
    : Owner(ownerTractor)
    , State(MODE_OFF)
    , PullOffset{0.0f, 0.0f, 0.0f}
    , Timer(0.0f)
    , ErrorCode(TRACTOR_OK)
{
    // FUN_0629db80. m_TargetWatch (+0x08/+0x0c) default-constructs unlinked.
}

TractorArm::TractorArm(TractorArm const& other)
    : Owner(other.Owner)
    , State(other.State)
    , PullOffset(other.PullOffset)
    , Timer(other.Timer)
    , ErrorCode(other.ErrorCode)
{
    // FUN_0629d890. Retail relinks through the CLoot round trip (W - 0x9c, then + 0x9c, each
    // step tested), so a watched pointer equal to 0x9c is not relinked.
    CLoot* target = other.GetTarget();
    if (target != nullptr)
        TargetWatch.Set(LootWatchable(target));
}

TractorArm& TractorArm::operator=(TractorArm const& other)
{
    // FUN_0629d920. Same CLoot round trip as the copy ctor.
    Owner = other.Owner;
    State = other.State;
    TargetWatch.Set(LootWatchable(other.GetTarget()));
    PullOffset = other.PullOffset;
    Timer = other.Timer;
    ErrorCode = other.ErrorCode;
    return *this;
}

TractorArm::~TractorArm()
{
    // FUN_0629dbd0. Retail unwatches here and then again in the BaseWatcher member destructor.
    TargetWatch.Set(nullptr);
    State = MODE_OFF;
    PullOffset = Vector{0.0f, 0.0f, 0.0f};
    Timer = 0.0f;
    ErrorCode = TRACTOR_OK;
}

CLoot* TractorArm::GetTarget() const
{
    // FUN_0629d870
    CWatchable const* watched = TargetWatch.Target();
    if (watched == nullptr)
        return nullptr;
    // The CSimple whose m_SelfWatchable member is watched (no base class to cast to).
    CSimple* const ownerObject = CSimple::FromSelfWatchable(watched);
    return static_cast<CLoot*>(ownerObject);
}

void TractorArm::SetTarget(CLoot* target)
{
    // FUN_0629ded0
    TargetWatch.Set(LootWatchable(target));
    PullOffset = Vector{0.0f, 0.0f, 0.0f};
    Timer = 0.0f;
    ErrorCode = TRACTOR_OK;
    State = MODE_REACHING;
}

void TractorArm::TurnOff()
{
    // FUN_0629dea0
    TargetWatch.Set(nullptr);
    State = MODE_OFF;
    PullOffset = Vector{0.0f, 0.0f, 0.0f};
    Timer = 0.0f;
    ErrorCode = TRACTOR_OK;
}

void TractorArm::Update(float dt)
{
    // FUN_0629dc40. Retail's FUN_0629de50 is CETractor::GetSourcePos here. MODE_REACHING
    // extends the tip toward the target at up to reachSpeed units/sec; when this frame's step
    // reaches it, pullOffset snaps onto the target and MODE_HOLDING counts ACQUIRE_DELAY down to
    // TRACTOR_ARM_ACQUIRE_TIME_UP.
    if (State == MODE_OFF)
        return;

    CLoot* target = GetTarget();
    TractorFailureCode const code = Owner->VerifyTarget(target);
    if (code != TRACTOR_OK)
    {
        ErrorCode = code;
        Owner->Notify(INotify::TRACTOR_ARM_FAILED, this);
        TurnOff();
        return;
    }

    if (State == MODE_REACHING)
    {
        Vector const sourcePos = Owner->GetSourcePos();
        Vector const candidate{sourcePos.x + PullOffset.x, sourcePos.y + PullOffset.y,
                                sourcePos.z + PullOffset.z};
        Vector const delta{target->GetPosition().x - candidate.x, target->GetPosition().y - candidate.y,
                            target->GetPosition().z - candidate.z};

        // x87 precision: dx and dz are rounded to float, dy, MaxStep, the sum and Frac are not.
        // Only "greater" pulls; equal or unordered snap. dx * Frac is added unrounded, the y and
        // z steps are rounded to float first.
        double const dx = delta.x;
        double const dy = (double)target->GetPosition().y - candidate.y;
        double const dz = delta.z;
        double const maxStep = (double)dt * static_cast<Archetype::CTractorArchetype const*>(Owner->EquipArch())->ReachSpeed;
        double const distSq = dz * dz + dy * dy + dx * dx;
        if (distSq > maxStep * maxStep)
        {
            double const frac = maxStep / sqrt(distSq);
            float const stepY = (float)(dy * frac);
            float const stepZ = (float)(dz * frac);
            PullOffset.x = (float)(dx * frac + PullOffset.x);
            PullOffset.y = stepY + PullOffset.y;
            PullOffset.z = stepZ + PullOffset.z;
            return;
        }

        PullOffset.x = target->GetPosition().x - sourcePos.x;
        PullOffset.y = target->GetPosition().y - sourcePos.y;
        PullOffset.z = target->GetPosition().z - sourcePos.z;
        Owner->Notify(INotify::TRACTOR_ARM_REACHED_TARGET, this);
        State = MODE_HOLDING;
        Timer = ACQUIRE_DELAY;
        return;
    }

    if (State == MODE_HOLDING)
    {
        Timer -= dt;
        if (Timer < 0.0f)
            Owner->Notify(INotify::TRACTOR_ARM_ACQUIRE_TIME_UP, this);
    }
}

Vector TractorArm::GetTipPos() const
{
    // FUN_0629df10. MODE_REACHING: source + pullOffset. MODE_HOLDING: the target's position, or
    // the source if it is gone. Otherwise the source. Retail's read of the literal
    // 0x2c/0x30/0x34 sits behind a re-test of an already non-null pointer, so it is dead.
    if (State == MODE_REACHING)
    {
        Vector const source = Owner->GetSourcePos();
        return Vector{source.x + PullOffset.x, source.y + PullOffset.y, source.z + PullOffset.z};
    }

    if (State == MODE_HOLDING)
    {
        CLoot* target = GetTarget();
        if (target != nullptr)
            return target->GetPosition();
    }

    return Owner->GetSourcePos();
}

// Ordinals 1174 and 1481, .rdata 0x0639d80c / 0x0639d810. ACQUIRE_DELAY is the MODE_HOLDING
// countdown (TractorArm+0x1c) before the towed CLoot is consumed. GRAB_TOLERANCE_SQUARED has no
// reader in Common.dll; exported for symbol parity only.
float const TractorArm::ACQUIRE_DELAY = 1.0f;
float const TractorArm::GRAB_TOLERANCE_SQUARED = 1.0f;
