// Two shared wide-character scratch buffers (0x1000 wchar_t each) and their capacity: a text
// builder fills one with an IDS string, formats or concatenates into it and hands it to a control
// or tooltip record in the same call; nothing keeps a pointer into them across calls.
//
// Users: NN_Inventory's SetProperty 0x4f, the dealer's stat text, the HUD status and target
// panels, NN_MainButton and the rollover.
//
// Retail: freelancer.exe.

#pragma once

// g_NNTextScratchCapacity (0x1000) is the count every caller passes for either buffer.

extern wchar_t g_NNTextScratchA[0x1000];
extern wchar_t g_NNTextScratchB[0x1000];
extern int g_NNTextScratchCapacity;
