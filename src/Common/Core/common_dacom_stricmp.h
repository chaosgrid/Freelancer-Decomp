// Freelancer Decomp: a reimplementation of the Freelancer (2003) game client and engine,
// faithful to the behaviour of the original game.
// This file was reconstructed by reverse engineering the binaries of Freelancer 1.1,
// developed by Digital Anvil.
// Author: Giperion.

#pragma once

// DACOM.DLL!stricmp (Common IAT PTR 0639902c), the case-insensitive compare retail Common.dll
// imports from DACOM. It is called through common_dacom_stricmp.cpp, the one file that declares
// the import, so that no other file sees it next to the CRT's own declaration of the name.
int CallDacomStricmp(const char* Left, const char* Right);
