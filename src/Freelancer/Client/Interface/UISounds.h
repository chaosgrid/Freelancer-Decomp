// The UI sound table of the post-DataConfig bootstrap: the slot enumeration and the functions
// that start, rewind and stop a slot's sound.
//
// Retail: freelancer.exe, UI sound table (DAT_0067a4a8, FUN_00564520 and neighbours).

#pragma once

// The slots of the UI sound table (DAT_006149e8, FUN_00564520 ..): the sound nickname each slot
// resolves to is in the comment.
enum UISoundSlot
{
    UI_SOUND_SELECT_ITEM = 0,                   // "ui_select_item"
    UI_SOUND_ITEM_SELECT = 1,                   // "ui_item_select"
    UI_SOUND_WINDOW_OPEN = 2,                   // "ui_window_open"
    UI_SOUND_OPEN_INFOCARD = 3,                 // "ui_open_infocard"
    UI_SOUND_FILTER_SELECT = 4,                 // "ui_filter_select"
    UI_SOUND_NAV_MAP_EXPAND = 5,                 // "ui_nav_map_expand"
    UI_SOUND_HUD_ZOOM_IN = 6,                    // "hud_zoom_in"
    UI_SOUND_HUD_ZOOM_OUT = 7,                   // "hud_zoom_out"
    UI_SOUND_NAV_MAP_FADE = 8,                   // "ui_nav_map_fade"
    UI_SOUND_NAV_MAP_SUBMENU = 9,                // "ui_nav_map_submenu"
    UI_SOUND_HUD_WAYPOINT = 10,                 // "hud_waypoint"
    UI_SOUND_TYPING_CHARACTERS = 11,            // "ui_typing_characters"
    UI_SOUND_NN_EXPANSIONCONTRACTION = 12,      // "ui_nn_expansioncontraction"
    UI_SOUND_BEGIN_SCAN = 13,                   // "ui_begin_scan"
    UI_SOUND_END_SCAN = 14,                     // "ui_end_scan"
    UI_SOUND_NEW_STORY_STAR = 15,                // "ui_new_story_star"
    UI_SOUND_LOAD_CARGO = 16,                   // "ui_load_cargo"
    UI_SOUND_EQUIP_DETACH = 17,                 // "ui_equip_detach"
    UI_SOUND_EQUIP_MOUNT01 = 18,                // "ui_equip_mount01"
    UI_SOUND_EQUIP_MOUNT02 = 19,                // "ui_equip_mount02"
    UI_SOUND_EQUIP_MOUNT03 = 20,                // "ui_equip_mount03"
    UI_SOUND_EQUIP_MOUNT04 = 21,                // "ui_equip_mount04"
    UI_SOUND_EQUIP_MOUNT05 = 22,                // "ui_equip_mount05"
    UI_SOUND_HUD_WEAPON_SELECT = 23,             // "hud_weapon_select"
    UI_SOUND_HUD_SUBTARGET = 24,                // "hud_subtarget"
    UI_SOUND_INCOMING_MISSILE = 25,             // "ui_incoming_missile"
    UI_SOUND_EXECUTE_TRANSACTION = 26,          // "ui_execute_transaction"
    UI_SOUND_MOTION_SWISH = 27,                 // "ui_motion_swish"
    UI_SOUND_TOGGLE_MOUSE_FLIGHT = 28,           // "ui_toggle_mouse_flight"
    UI_SOUND_ROLLOVER = 29,                    // "ui_rollover"
    UI_SOUND_VOICE_TEST = 30,                   // "ui_voice_test"
    UI_SOUND_EFFECTS_TEST = 31,                 // "ui_effects_test"
    UI_SOUND_MUSIC_TEST = 32,                   // "ui_music_test"
    UI_SOUND_INTERFACE_TEST = 33,               // "ui_interface_test"
    UI_SOUND_AMBIANCE_TEST = 34,                // "ui_ambiance_test"
    UI_SOUND_TARGET_CHANGE = 35,                // "ui_target_change"
    UI_SOUND_TARGET_EXPAND_BRACKETS = 36,        // "ui_target_expand_brackets"
    UI_SOUND_BUY_COMMODITY = 37,                // "ui_buy_commodity"
    UI_SOUND_RECEIVE_MONEY = 38,                // "ui_receive_money"
    UI_SOUND_GAIN_LEVEL = 39,                   // "ui_gain_level"
    UI_SOUND_USE_NANOBOTS_SUCCESS = 40,          // "ui_use_nanobots_success"
    UI_SOUND_USE_SHIELD_BATTERY_SUCCESS = 41,     // "ui_use_shield_battery_success"
    UI_SOUND_USE_NANOBOTS_FAILURE = 42,          // "ui_use_nanobots_failure"
    UI_SOUND_USE_SHIELD_BATTERY_FAILURE = 43,     // "ui_use_shield_battery_failure"
    UI_SOUND_HUD_COMM_WINDOW = 44                // "hud_comm_window"
};

// FUN_00564520.
void InitUISoundTable();
// FUN_00564610.
int FindUISoundSlot(const char* name);
// FUN_00564570 -- start only if no live source plays this slot.
void PlayUISoundSlot(unsigned int slot);
// FUN_00564650 -- as PlayUISoundSlot, with a play key whose +4 flag byte has bit 0 set.
// Callers: NN_Preferences::SetSliderOption and one more site (0x0058b147).
void PlayUISoundSlotLooped(unsigned int slot);
// FUN_005645c0 -- rewind a live source of this slot, else start one.
void PlayOrRewindUISoundSlot(unsigned int slot);
// FUN_005646e0 -- stop every live source of the cached archetype (an empty slot is passed
// through as null, like retail).
void StopUISoundSlot(unsigned int slot);
// FUN_00564700 -- "ui_rollover" (slot 0x1d), only while the intro menu is the current state or
// the local server tick is held.
void PlayUIRolloverSound();
// FUN_00564760 -- true when a live source plays any cached UI archetype. Caller: the
// MissionBriefing state's update.
bool IsAnyUISoundPlaying();
// FUN_00564540 -- release every cached archetype reference and null the table.
void ShutdownUISoundTable();
