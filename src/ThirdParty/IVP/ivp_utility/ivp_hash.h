// Declaration of IVP_Hash: the IVP SDK's chained hash with a fixed key length.
//
// The bodies are in ivp_hash.cpp.
//
// Retail: Common.dll (Ipion physics), IVP_Hash.

#pragma once

// ============================================================================
// IVP_Hash: the IVP SDK's chained hash with a fixed key length. Callers
// allocate it with operator new or keep it on the stack.
// ============================================================================

#include <cstdint>

struct IVP_Hash_Elem;

class IVP_Hash
{
public:
    IVP_Hash(int32_t Size, int32_t KeySize, unsigned NotFoundValue);

    ~IVP_Hash();

    IVP_Hash(const IVP_Hash&) = delete;
    IVP_Hash& operator=(const IVP_Hash&) = delete;

    // The value stored under Key, or the not-found value.
    unsigned Find(const void* Key);

    // Inserts Key -> Value (no duplicate check).
    void Add(const void* Key, unsigned Value);

private:
    int32_t KeyLength;      // bytes hashed/compared per key (signed loop tests)
    int32_t BucketCount;    // divisor for `hash % BucketCount` (unsigned division)
    unsigned DefaultValue;  // returned by Find on a miss
    IVP_Hash_Elem** Buckets; // chain heads
};

// Defined in ivp_hash.cpp: three-way compare of two
// null-checked strings (-1 / 0 / 1), a null first string sorting after a
// non-null one. Caller: IVP_U_Active_Value_Hash::Compare (ivp_active_value.cpp).
int IVP_CompareStringsNullsLast(const char* First, const char* Second);
