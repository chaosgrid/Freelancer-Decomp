// TractorArm: one grab arm of a CETractor, with its target, state, timer and error code.
//
// Declared in UtilityEquip.h; the tractor equipment itself is in ETractor.cpp.
//
// Retail: Common.dll, class TractorArm (CETractor).

#include "Common/Equip.h"
#include "Common/UtilityEquip.h"
#include "Common/Object.h"
#include "Common/Loot.h"
#include "Common/Archetype.h"

#include <cmath>
#include <cstddef>

// Helpers local to this file.
namespace
{
    // CLoot* -> its CSimple::m_SelfWatchable; null stays null, as in the original.
    CWatchable const* LootWatchable(CLoot* target)
    {
        if (target == nullptr)
            return nullptr;
        return &target->GetSelfWatchable();
    }
} // namespace

// Retail: 0x0629db80
TractorArm::TractorArm(CETractor* ownerTractor)
    : Owner(ownerTractor)
    , State(MODE_OFF)
    , PullOffset{0.0f, 0.0f, 0.0f}
    , Timer(0.0f)
    , ErrorCode(TRACTOR_OK)
{
    // TargetWatch default-constructs unlinked.
}

// Retail: 0x0629d890
TractorArm::TractorArm(TractorArm const& other)
    : Owner(other.Owner)
    , State(other.State)
    , PullOffset(other.PullOffset)
    , Timer(other.Timer)
    , ErrorCode(other.ErrorCode)
{
    // The target is relinked through the CLoot round trip (watchable to CLoot and back, each
    // step tested).
    CLoot* target = other.GetTarget();
    if (target != nullptr)
        TargetWatch.Set(LootWatchable(target));
}

// Retail: 0x0629d920
TractorArm& TractorArm::operator=(TractorArm const& other)
{
    // Same CLoot round trip as the copy ctor.
    Owner = other.Owner;
    State = other.State;
    TargetWatch.Set(LootWatchable(other.GetTarget()));
    PullOffset = other.PullOffset;
    Timer = other.Timer;
    ErrorCode = other.ErrorCode;
    return *this;
}

// Retail: 0x0629dbd0
TractorArm::~TractorArm()
{
    // As in the original, the target is unwatched here and then again in the BaseWatcher
    // member destructor.
    TargetWatch.Set(nullptr);
    State = MODE_OFF;
    PullOffset = Vector{0.0f, 0.0f, 0.0f};
    Timer = 0.0f;
    ErrorCode = TRACTOR_OK;
}

// Retail: 0x0629d870
CLoot* TractorArm::GetTarget() const
{
    CWatchable const* watched = TargetWatch.Target();
    if (watched == nullptr)
        return nullptr;
    // The CSimple whose m_SelfWatchable member is watched (no base class to cast to).
    CSimple* const ownerObject = CSimple::FromSelfWatchable(watched);
    return static_cast<CLoot*>(ownerObject);
}

// Retail: 0x0629ded0
void TractorArm::SetTarget(CLoot* target)
{
    TargetWatch.Set(LootWatchable(target));
    PullOffset = Vector{0.0f, 0.0f, 0.0f};
    Timer = 0.0f;
    ErrorCode = TRACTOR_OK;
    State = MODE_REACHING;
}

// Retail: 0x0629dea0
void TractorArm::TurnOff()
{
    TargetWatch.Set(nullptr);
    State = MODE_OFF;
    PullOffset = Vector{0.0f, 0.0f, 0.0f};
    Timer = 0.0f;
    ErrorCode = TRACTOR_OK;
}

// Retail: 0x0629dc40
void TractorArm::Update(float dt)
{
    // MODE_REACHING extends the tip toward the target at up to ReachSpeed units/sec; when this
    // frame's step reaches it, PullOffset snaps onto the target and MODE_HOLDING counts
    // ACQUIRE_DELAY down to TRACTOR_ARM_ACQUIRE_TIME_UP.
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

        // x87 precision: dx and dz are rounded to float, dy, maxStep, the sum and frac are not.
        // Only "greater" pulls; equal or unordered snap. dx * frac is added unrounded, the y and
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

// Retail: 0x0629df10
Vector TractorArm::GetTipPos() const
{
    // MODE_REACHING: source + PullOffset. MODE_HOLDING: the target's position, or the source if
    // it is gone. Otherwise the source.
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

// ACQUIRE_DELAY is the MODE_HOLDING countdown before the towed CLoot is consumed.
// GRAB_TOLERANCE_SQUARED has no reader in Common.dll; exported for symbol parity only.
float const TractorArm::ACQUIRE_DELAY = 1.0f;
float const TractorArm::GRAB_TOLERANCE_SQUARED = 1.0f;
