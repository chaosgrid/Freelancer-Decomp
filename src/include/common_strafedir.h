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
    StrafeNone = 0,
    StrafeLeft = 1,
    StrafeRight = 2,
    StrafeUp = 3,
    StrafeDown = 4
};
