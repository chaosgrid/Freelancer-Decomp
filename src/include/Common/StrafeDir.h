// StrafeDir, the direction of a ship's sideways thrust: none, left, right, up or down.
//
// The argument of IBehaviorManager::UpdateCurrentBehaviorSlideStrafeBurst, of
// ThrustManager::SetStrafeDir, CShip::SetStrafeDir and IObjInspect::GetStrafeDir, and of the
// client's SetPlayerStrafeBurst. Declared outside Equip.h so that headers which only
// name the type need not include the equipment classes.
//
// Retail: Common.dll, enum StrafeDir.

#pragma once

enum StrafeDir
{
    STRAFE_NONE = 0,
    STRAFE_LEFT = 1,
    STRAFE_RIGHT = 2,
    STRAFE_UP = 3,
    STRAFE_DOWN = 4
};
