// Definitions of the two shared text scratch buffers and their capacity. See nn_text_scratch.h.
//
// Retail: freelancer.exe, globals in .bss and .data.

#include "NeuroNet/Controls/nn_text_scratch.h"

wchar_t G_NnTextScratchA[0x1000];  // DAT_0066dc60
wchar_t G_NnTextScratchB[0x1000];  // DAT_0066fc60
int G_NnTextScratchCapacity = 0x1000;  // DAT_006119f8
