// The field-context holder through which IWMAuthorizer::GetSharedData works, and the lock
// its functions take. Included by MovieCrypto.h.
//
// Retail: movie.dll, the DRM crypto library linked into it.

#pragma once

#include <windows.h>

struct MovieFieldContext;  // MovieCrypto.h

// Field-arithmetic helpers for the COM object at vtable PTR_FUN_06ada770.
// FUN_06ac1e50 (PlayMovie, approach 0) installs an IServiceProvider at
// g_ServiceProvider. QueryService (FUN_06ac1b60) builds that object, and its
// vtable slot +0x14 (FUN_06ac2549) works through an MovieFieldHolder: the constructor,
// HresultIfNonZeroLocked, RecoverFieldLimbsLocked, MapFieldLimbsLocked and ReleaseFieldContext
// (FUN_06ac2ae0 / 28e0 / 3060 / 2e40 / 2b30).
// The rest of this file is that cluster calling itself.

// DAT_06ae0960, the CRITICAL_SECTION these helpers take. DAT_06ae0978 is the
// one-shot init flag. DAT_06ae097c is the status dword FUN_06ac3d40 writes.
extern CRITICAL_SECTION g_MovieGraphLock;
extern int g_MovieGraphLockInit;
extern int g_MovieGraphCode;

// The four-byte object FUN_06ac2549 keeps on its stack at [EBP-4]: a pointer to the field
// context. Its functions are thiscall with ECX = the object. The owner calls
// ReleaseFieldContext itself at each exit; there is no destructor.
struct MovieFieldHolder
{
    // FUN_06ac2ae0. Lazy-inits the lock, then AllocateFieldContext under it.
    MovieFieldHolder();

    // FUN_06ac2b30. Under the lock, frees the context when it is nonzero. The pointer is not
    // cleared.
    void  ReleaseFieldContext();

    // FUN_06ac28e0. EnterCriticalSection, HresultIfNonZero, Leave.
    long  HresultIfNonZeroLocked();

    // FUN_06ac2e40. RET 0xC. MapFieldLimbs under the lock.
    long  MapFieldLimbsLocked(unsigned int* inLimbs, unsigned int* seed, unsigned int* outLimbs);

    // FUN_06ac3060. RET 0xC. RecoverFieldLimbs under the lock.
    long  RecoverFieldLimbsLocked(unsigned int* baseLimbs, unsigned int* groups, unsigned int* outWords);

private:
    // FUN_06ac2910. Allocates 0x439C and fills it, or stores 0.
    void  AllocateFieldContext();

    // FUN_06ac28c0. 0 -> 0x80004005, nonzero -> 0.
    long  HresultIfNonZero();

    // FUN_06ac2b90. RET 0xC. Four groups of five limbs into OutLimbs.
    long  MapFieldLimbs(unsigned int* inLimbs, unsigned int* seed, unsigned int* outLimbs);

    // FUN_06ac2e80. RET 0xC. Inverse of the map; HRESULT from the low-half store.
    long  RecoverFieldLimbs(unsigned int* baseLimbs, unsigned int* groups, unsigned int* outWords);

    MovieFieldContext* m_Context; // +0x00 operator new(0x439C), or 0
};

static_assert(sizeof(MovieFieldHolder) == 4, "FUN_06ac2549 reserves one dword at [EBP-4]");
