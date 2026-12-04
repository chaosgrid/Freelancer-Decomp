// Private to CliAsteroid.cpp, AsteroidBand.cpp and AsteroidBillboardBatch.cpp: the helpers
// more than one of them uses. Defined in CliAsteroid.cpp.
//
// Retail: freelancer.exe, Client\Space\CliAsteroid.cpp.

#pragma once

// The tint clamp FUN_0054d970 / FUN_0054fee0 inline six times (1.0f at DAT_005c75dc): only
// "less" keeps V; greater, equal and NaN store 1.0. There is no lower bound.
float ClampTintUpper(float v);

// (int)V: truncation toward zero (cvttss2si).
int FloatToIntTrunc(float v);

// MSVCRT _ftol (FUN_005b7ec0): truncation toward zero; the callers keep the low dword.
int AsteroidFtol(double x);
