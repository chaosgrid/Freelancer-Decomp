// Declarations of the windowed multiplication of the movie.dll crypto library: Karatsuba
// products over windows of limbs, single-limb exponentiation, and the window evaluation.
//
// Bodies are in MovieWindow.cpp. The retail address is on each definition and the calling
// conventions match RET n.
//
// Retail: movie.dll, the windowed multiply code.

#pragma once

// 0x06ac9a30. RET 0x10. One limb. Returns squares plus multiplies.
int __stdcall Movie_ExponentiateLimb(unsigned int* Base, unsigned int Exponent, unsigned int* Dest, unsigned int* Context);

// 0x06aca450. RET 0x8. Forwards the buffer to 0x06acca95 with two null pointers.
void __stdcall Movie_FillByteBuffer(unsigned char* Buffer, unsigned int ByteCount);

// 0x06aca890. RET 0x18. The loop at 0x06aca8dd is the body, not a separate entry.
void __stdcall Movie_MultiplyWindows(unsigned int* Left, unsigned int* LeftTail, unsigned int* Right, unsigned int* RightTail, unsigned int* Product, unsigned int* Dispatch);

// 0x06aca920. RET 0x18. Karatsuba recombination of Groups blocks of three products.
void __stdcall Movie_FoldPartialProducts(unsigned int* Products, unsigned int Half, unsigned int Groups, unsigned int SlotWords, unsigned char* SignLeft, unsigned char* SignRight);

// 0x06acae10. RET 0x1C. The loop at 0x06acaeb5 is the body, not a separate entry.
void __stdcall Movie_MultiplyWindowCross(unsigned int* Left, unsigned char* LeftMark, unsigned int* Right, unsigned char* RightMark, unsigned int* Middle, unsigned int* Product, unsigned int* Dispatch);

// 0x06acb0a0. RET 0x14. Karatsuba split of Blocks operands below Top; one sign byte per block.
void __stdcall Movie_SubtractHalves(unsigned int* Top, unsigned int Half, unsigned int Blocks, unsigned int Stride, unsigned char* Signs);

// 0x06acb290. RET 0x14. Copies Count limbs, zero-fills to Dispatch[0], then subtracts halves.
void __stdcall Movie_EvaluateWindow(unsigned int* Source, unsigned int Count, unsigned int* Dest, unsigned char* DestTail, unsigned int* Dispatch);
