// StrafeDir, the direction of a ship's sideways thrust: none, left, right, up or down.
//
// The argument of IBehaviorManager::update_current_behavior_slide_strafe_burst, of
// ThrustManager::SetStrafeDir, CShip::set_strafe_dir and IObjInspect::get_strafe_dir, and of the
// client's SetPlayerStrafeBurst. Declared outside common_cequip.h so that headers which only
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
