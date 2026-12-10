// CDodgeIdea: the idea that jinks the ship in a weighted random direction at random intervals,
// with the DodgeStyle values Update switches on. Its DirectionPicker is declared in Idea.h.
//
// Retail: Common.dll, class DodgeIdea.

#pragma once

#include "Idea.h"

#include <cstddef>

// CDodgeIdea::m_DodgeStyle, named after the EvadeDodgeStyleWeight* personality keys
// CEvadeBehavior::PickDodgeStyle draws it from.
enum DodgeStyle
{
    DODGE_STYLE_WAGGLE = 0,
    DODGE_STYLE_WAGGLE_RANDOM = 1,
    DODGE_STYLE_SLIDE = 2,
    DODGE_STYLE_CORKSCREW = 3,
};

// Jinks the ship: at random intervals it draws a new direction and steers or slides along it in
// the way m_DodgeStyle says. CEvadeBehavior and CBuzzBehavior embed one.
class CDodgeIdea : public CBaseIdea  // retail: DodgeIdea
{
public:
    CDodgeIdea();

    // Counts the interval down, draws a new dodge when it runs out, and steers for one tick.
    // Always IDEA_RESULT_RUNNING once an object is bound.
    int Update(float deltaTime) override;

    short GetKind() const override { return 0x12; }

    // Clears the interval, the nudge, the axis throttle, the thrusters and the distance scale.
    void Commit() override;

    // The forward direction the waggle styles build their frame around, instead of the ship's
    // own. CEvadeBehavior and CBuzzBehavior set it.
    void SetPreferredForward(Vector const& value);

    // The setters below take the behavior's personality keys of the same name.
    void SetIntervalTime(float value) { m_IntervalTime = value; }
    void SetIntervalTimeVariancePercent(float value) { m_IntervalTimeVariancePercent = value; }
    void SetConeAngle(float value) { m_ConeAngle = value; }
    void SetConeAngleVariancePercent(float value) { m_ConeAngleVariancePercent = value; }
    void SetWaggleAxisConeAngle(float value) { m_WaggleAxisConeAngle = value; }
    void SetRollAngle(float value) { m_RollAngle = value; }
    void SetDodgeDistance(float value) { m_DodgeDistance = value; }
    void SetTurnThrottle(float value) { m_TurnThrottle = value; }
    void SetThrottle(float value) { m_Throttle = value; }
    void SetDodgeStyle(int value) { m_DodgeStyle = value; }
    void SetSlideThrottle(float value) { m_SlideThrottle = value; }
    void SetCorkscrewTurnThrottle(float value) { m_CorkscrewThrottle.x = value; }
    void SetCorkscrewRollThrottle(float value) { m_CorkscrewThrottle.z = value; }
    void SetRollFlipDirection(unsigned char value) { m_RollFlipDirection = value; }

    // The picker's watcher, weights and watched object.
    void ClearWatcher() { m_Picker.Watcher.Set(nullptr); }
    void SetPickerWeights(float left, float right, float up, float down) { m_Picker.SetWeights(left, right, up, down); }
    void SetPickerWatchObject(IObjRW const* object) { m_Picker.SetWatchObject(object); }

private:
    // The direction draw and the watched object; AlongWatchedHeading starts clear.
    DirectionPicker m_Picker;
    // The members from here on are named after the personality keys CEvadeBehavior
    // ([EvadeDodgeBlock]) and CBuzzBehavior ([BuzzHeadTowardBlock]) copy in.
    float m_IntervalTime;                // seconds between dodges; 5 at first
    // Each interval is m_IntervalTime shortened by up to this fraction, drawn at random.
    float m_IntervalTimeVariancePercent;
    // The spread angle of the waggle styles; pi/3 at first.
    float m_ConeAngle;
    // Each cone angle is m_ConeAngle shortened by up to this fraction, drawn at random.
    float m_ConeAngleVariancePercent;
    // DODGE_STYLE_WAGGLE: the second rotation is drawn between minus and plus this angle.
    float m_WaggleAxisConeAngle;
    float m_RollAngle;                   // DODGE_STYLE_WAGGLE_RANDOM: the bank of the spread
    // The distance to the watched object Update aims to keep while following it, times
    // m_DodgeDistanceScale; 150 at first. CEvadeBehavior's SetContext sets 50.
    float m_DodgeDistance;
    // 1 plus a random part of m_DodgeDistanceVariance, drawn each interval; Commit zeroes it.
    float m_DodgeDistanceScale;
    float m_DodgeDistanceVariance;       // 0.2 at first
    Vector m_PreferredForward;           // set by SetPreferredForward
    unsigned char m_HasPreferredForward;  // set by SetPreferredForward
    // The frame the waggle styles steer toward, rebuilt each interval.
    Matrix m_WorkingFrame;
    // The time left until the next dodge; Commit zeroes it.
    float m_IntervalTimeLeft;
    float m_TurnThrottle;                // scales the axis throttle of the waggle styles; 1 at first
    // The engine throttle Update sets. CEvadeBehavior passes the ship's own throttle,
    // CBuzzBehavior its buzzHeadTowardEngineThrottle key.
    float m_Throttle;
    // Only the constructor writes it. In the original it picks a point that nothing then
    // uses.
    unsigned char m_Field98;
    unsigned char m_Opaque99[0xb4 - 0x99];  // no code touches these bytes
    // A DodgeStyle; DODGE_STYLE_WAGGLE_RANDOM at first. CEvadeBehavior::PickDodgeStyle draws
    // it from the EvadeDodgeStyleWeight* keys. CBuzzBehavior sets DODGE_STYLE_SLIDE with the
    // BuzzSlide* keys, DODGE_STYLE_WAGGLE, or DODGE_STYLE_CORKSCREW when
    // buzzHeadTowardRollThrottle is not 0.
    int m_DodgeStyle;
    // DODGE_STYLE_SLIDE: the slide direction, a random unit vector drawn each interval.
    Vector m_VectorB8;
    // The original has a float here that the constructor sets to 30.0f; nothing reads it.
    float m_SlideThrottle;               // DODGE_STYLE_SLIDE: scales the nudge; 1 at first
    // DODGE_STYLE_CORKSCREW: the axis throttle in the ship's frame; {0.1, 0, 1} at first.
    // .x is the corkscrew turn throttle, .z the roll throttle.
    Vector m_CorkscrewThrottle;
    // Set: each interval of DODGE_STYLE_CORKSCREW reverses the roll (m_CorkscrewThrottle.z).
    unsigned char m_RollFlipDirection;
    // Only the constructor writes it.
    unsigned char m_FlagD9;
    // Set while the afterburner-damage timer forces the thrusters on; once it runs out, Update
    // switches them off and clears this.
    unsigned char m_DamageAfterburner;
    // Following the watched object from too far away, Update scales its speed by this; 1 at
    // first.
    float m_ChaseSpeedScale;
};
