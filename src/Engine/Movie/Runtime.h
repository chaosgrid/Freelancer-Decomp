// Declarations of the entry points of movie.dll's own statically linked C runtime that the rest
// of the module calls: operator new and delete, the runtime abort and the exception throw.
//
// Retail: movie.dll, the statically linked C runtime.

#pragma once

// Movie.dll operator new: __nh_malloc(size, 1). Null on failure, does not throw.
void* __cdecl MovieOperatorNew(unsigned int size);

// movie.dll operator delete: forwards to the runtime's free.
void __cdecl MovieOperatorDelete(void* block);

// Throws the "string too long" C++ exception; does not return.
void __cdecl MovieThrowStringTooLong();

// __amsg_exit(0x19). The CApproach2Base methods after the destructor call it.
void __cdecl MovieAbortRuntime();
