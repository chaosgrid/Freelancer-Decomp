// CDodgeMissileIdea: the idea that dodges one incoming missile, with the DodgeMissileMode values
// CEvadeBehavior selects.
//
// Retail: Common.dll, class DodgeMissileIdea.

#pragma once

#include "Idea.h"

#include <cstddef>

// CDodgeMissileIdea::m_Mode. CEvadeBehavior::OnUpdate sets it from the personality's
// MissileReaction EvadeBreak / EvadeSlide / EvadeAfterburn reaction time the incoming missile
// is inside (SystemManagerTimerTable::IsMissileWithinEvade*Time).
enum DodgeMissileMode
{
    DODGE_MISSILE_AFTERBURN = 0,   // zero steering command, thrusters on
    DODGE_MISSILE_BREAK = 1,       // fly the perpendicular escape frame
    DODGE_MISSILE_SLIDE = 2,       // nudge sideways
};

// Dodges the watched missile. The dodge direction is normalize(dirToMissile x axis), the axis
// being the ship's up or forward column depending on how head-on the missile comes.
// CEvadeBehavior embeds one.
class CDodgeMissileIdea : public CBaseIdea  // retail: DodgeMissileIdea
{
public:
    CDodgeMissileIdea();

    // Returns IDEA_RESULT_NO_TARGET without an object, IDEA_RESULT_DONE when no missile is
    // watched, else IDEA_RESULT_RUNNING.
    int Update(float deltaTime) override;

    short GetKind() const override { return 0x56; }

    // Zeroes the nudge and the axis throttle and switches the thrusters off.
    void Commit() override;

    // Watches the missile, or nothing for null. CEvadeBehavior calls it.
    void SetWatchObject(IObjRW const* object);

    void SetMode(DodgeMissileMode value) { m_Mode = value; }

private:
    // The missile to dodge; a plain BaseWatcher, not a DirectionPicker.
    BaseWatcher m_MissileWatcher;

    // A DodgeMissileMode; any other value makes Update return at once. The original's
    // constructor leaves it uninitialised; here it starts at DODGE_MISSILE_AFTERBURN.
    DodgeMissileMode m_Mode;
};
