// Declaration of the turn-angle clamp used by the ship archetype's camera block.
//
// The camera block of a ship archetype's client companion (Archetype::FCliShip +0x68, in
// client_cliobj.h) is written by the ship ini value handler and read back by the third-person
// camera's attach.
//
// Retail: freelancer.exe, the ship ICliObj ini value handler.

#pragma once

// The camera block is written by the ship ini value handler at 0x0040763f, and read back by
// the third-person camera's attach (FUN_00518af0 at 0x00518b75).
//
// The three turn angles are clamped to [0, 90] DEGREES and then converted to radians
// (DAT_005c7474 = 0.0, DAT_005c77f0 = 90.0, DAT_005c77f4 = 0.01745329238474369f).
float ShipCameraClampTurnAngle(float Degrees);

