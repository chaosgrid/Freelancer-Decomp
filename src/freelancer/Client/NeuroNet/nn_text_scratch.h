// Two shared wide-character scratch buffers (0x1000 wchar_t each) and their capacity: a text
// builder fills one with an IDS string, formats or concatenates into it and hands it to a control
// or tooltip record in the same call; nothing keeps a pointer into them across calls.
//
// Users: NN_Inventory's SetProperty 0x4f, the dealer's stat text, the HUD status and target
// panels, NN_MainButton and the rollover.
//
// Retail: freelancer.exe, globals in .bss and .data.

#pragma once

// Many text builders fill one of them with an IDS string (FUN_004347e0 with the capacity
// DAT_006119f8): NN_Inventory's SetProperty 0x4f (0x00479fec), the dealer's stat text
// FUN_00484090, NN_MainButton (0x0045af16) and the rollover (0x004ba08b).
//
//   DAT_0066dc60  .bss  0x1000 wchar_t (ends at 0x0066fc60)
//   DAT_0066fc60  .bss  0x1000 wchar_t (ends at 0x00671c60)
//   DAT_006119f8  .data int = 0x1000, the count every caller passes for either buffer

extern wchar_t G_NnTextScratchA[0x1000]; // DAT_0066dc60
extern wchar_t G_NnTextScratchB[0x1000]; // DAT_0066fc60
extern int G_NnTextScratchCapacity;      // DAT_006119f8
