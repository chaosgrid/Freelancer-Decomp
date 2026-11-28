// Declarations of modular reduction and sliding-window exponentiation for the movie.dll crypto
// library.
//
// Retail: movie.dll, the reduction and exponentiation code.

#pragma once

// 0x06ac45a0. RET 0x18. Modular reduction of a long integer.
long __stdcall ReduceLimbsModulo(unsigned int* Source, unsigned int Count, unsigned int Mode, unsigned int* Dest, unsigned int* Modulus, void* Scratch);

// 0x06ac5610. RET 0x1C. Signed sliding-window exponentiation.
long __stdcall ExponentiateSlidingWindow(void* Base, int Window, int Span, void* Exponent, int ExponentCount, void* Dest, void* FieldHolder);
