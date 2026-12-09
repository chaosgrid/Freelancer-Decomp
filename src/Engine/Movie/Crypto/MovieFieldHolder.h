// The field-context holder through which IWMAuthorizer::GetSharedData works, and the lock
// its functions take. Included by the crypto sources and by Authorizer.cpp.
//
// Retail: movie.dll, the DRM crypto library linked into it.

#pragma once

#include <windows.h>

struct MovieFieldContext;  // Crypto.h

// CAuthorizer::GetSharedData (IWMAuthorizer::GetSharedData) works through a MovieFieldHolder:
// the constructor, HresultIfNonZeroLocked, RecoverFieldLimbsLocked, MapFieldLimbsLocked and
// ReleaseFieldContext. The rest of the crypto library is that cluster calling itself.

// g_MovieGraphLock is the CRITICAL_SECTION these helpers take and g_MovieGraphLockInit its
// one-shot init flag. g_MovieGraphCode is the status code the crypto functions set on failure.
extern CRITICAL_SECTION g_MovieGraphLock;
extern int g_MovieGraphLockInit;
extern int g_MovieGraphCode;

// A pointer to the field context, kept on the stack of CAuthorizer::GetSharedData. The owner
// calls ReleaseFieldContext itself at each exit; there is no destructor.
struct MovieFieldHolder
{
    // Lazy-inits the lock, then AllocateFieldContext under it.
    MovieFieldHolder();

    // Under the lock, frees the context when it is nonzero. The pointer is not
    // cleared.
    void  ReleaseFieldContext();

    // EnterCriticalSection, HresultIfNonZero, Leave.
    long  HresultIfNonZeroLocked();

    // MapFieldLimbs under the lock.
    long  MapFieldLimbsLocked(unsigned int* inLimbs, unsigned int* seed, unsigned int* outLimbs);

    // RecoverFieldLimbs under the lock.
    long  RecoverFieldLimbsLocked(unsigned int* baseLimbs, unsigned int* groups, unsigned int* outWords);

private:
    // Allocates a MovieFieldContext and fills it, or stores 0.
    void  AllocateFieldContext();

    // E_FAIL when there is no context, else 0.
    long  HresultIfNonZero();

    // Four groups of five limbs into outLimbs.
    long  MapFieldLimbs(unsigned int* inLimbs, unsigned int* seed, unsigned int* outLimbs);

    // Inverse of the map; HRESULT from the low-half store.
    long  RecoverFieldLimbs(unsigned int* baseLimbs, unsigned int* groups, unsigned int* outWords);

    MovieFieldContext* m_Context; // a new MovieFieldContext, or 0
};
