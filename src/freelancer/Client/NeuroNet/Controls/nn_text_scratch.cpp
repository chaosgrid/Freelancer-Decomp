// Definitions of the two shared text scratch buffers and their capacity. See nn_text_scratch.h.
//
// Retail: freelancer.exe, globals in .bss and .data.

#include "NeuroNet/Controls/nn_text_scratch.h"

wchar_t g_NNTextScratchA[0x1000];  // DAT_0066dc60
wchar_t g_NNTextScratchB[0x1000];  // DAT_0066fc60
int g_NNTextScratchCapacity = 0x1000;  // DAT_006119f8
