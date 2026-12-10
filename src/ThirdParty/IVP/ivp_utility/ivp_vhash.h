// Declarations of IVP_VHash, the IVP SDK's open-addressing hash of element pointers, and
// IVP_VHash_Store.
//
// Retail: Common.dll (Ipion physics), IVP_VHash, IVP_VHash_Store.

#pragma once

#include <cstdlib>

// ============================================================================
// IVP_VHash: the IVP SDK's open-addressing hash of element pointers. The
// probe / insert / remove / rehash members are defined in ivp_vhash.cpp and
// compare elements through the derived class's Compare.
// ============================================================================

// One slot of IVP_VHash::Elems.
struct IVP_VHash_Slot
{
    unsigned HashIndex;
    void* Elem;
};

class IVP_VHash
{
public:
    // +0x04: capacity - 1, used as the index mask.
    int SizeMm;
    // +0x08: low 24 bits = element count, top byte = "the element array is not
    // owned" (the destructor then leaves it).
    unsigned NElemsAndFlags;
    // +0x0c: zeroed array of {hash index | 0x80000000, elem}.
    IVP_VHash_Slot* Elems;

    // Elems is a zeroed array of Size slots.
    explicit IVP_VHash(int Size)
        : SizeMm(Size - 1)
        , NElemsAndFlags(0)
        , Elems(static_cast<IVP_VHash_Slot*>(calloc(static_cast<size_t>(Size), sizeof(IVP_VHash_Slot))))
    {
    }

    // TRUE when the two elements are equal.
    virtual int Compare(void* Elem0, void* Elem1) = 0;

    // Frees Elems unless the top byte of NElemsAndFlags is set; Elems is
    // nulled only on the freeing path.
    virtual ~IVP_VHash()
    {
        if ((NElemsAndFlags & 0xff000000u) == 0 && Elems != nullptr)
        {
            free(Elems);
            Elems = nullptr;
        }
    }

    // The stored element equal to Elem, or null.
    void* FindElem(void* Elem, unsigned HashIndex);

    // Insert (grows to twice the size first at half load).
    void AddElem(void* Elem, unsigned HashIndex);

    // Removes and returns the stored element equal to Elem. The original
    // writes to address 0 when the element is absent; here it returns null.
    void* RemoveElem(void* Elem, unsigned HashIndex);

protected:
    // Regrow to exactly NewSize slots and re-insert every
    // stored element.
    void Rehash(int NewSize);
};
static_assert(sizeof(IVP_VHash) == 0x10, "IVP_VHash is 0x10 bytes");

// CRC-32 over the four bytes of Key, OR 0x80000000 -- the called copy of the
// loop the IVP_VHash_Store members inline. Caller: ivp_cluster_manager.cpp.
// Defined in ivp_vhash.cpp.
unsigned __fastcall IVP_VHash_HashPointer(unsigned Key);

// ============================================================================
// IVP_VHash_Store: the IVP SDK's key -> value store. Robin Hood
// open addressing over entries {hash | 0x80000000, key, value}; the key is
// hashed through the CRC-32 table g_IVP_Crc32Table. A zero value marks an
// empty slot. Members defined in ivp_vhash.cpp.
// Users: IVP_Controller_Phantom (ivp_phantom.h) and IVP_Core::ObjectHashMap
// (ivp_core.cpp).
// ============================================================================

// One slot of IVP_VHash_Store::ElemsStore.
struct IVP_VHash_Store_Slot
{
    unsigned hash;
    void* key;
    void* value;
};

class IVP_VHash_Store
{
public:
    int Size;          // +0x00 capacity (power of two)
    int SizeMm;        // +0x04 Size - 1, the index mask
    int NElems;        // +0x08 occupied entries
    IVP_VHash_Store_Slot* ElemsStore;  // +0x0c zeroed entry array
    // +0x10: zeroed by the constructor; the destructor and Rehash do not free
    // ElemsStore when it equals this field. Nothing else writes it.
    IVP_VHash_Store_Slot* PreallocatedElemsStore;

    explicit IVP_VHash_Store(int InSize);

    // Non-virtual; callers run it and then operator delete.
    ~IVP_VHash_Store();

    // Unconditional insert of (Key, Value).
    void AddElem(void* Key, void* Value);

    // The raw Robin Hood insert with a caller-supplied hash index (top bit
    // already set).
    void AddElem(void* Key, void* Value, unsigned HashIndex);

    // Removes Key and returns its value.
    void* RemoveElem(void* Key);

    // The raw backward-shift erase with a caller-supplied hash index; returns
    // the removed value.
    void* RemoveElem(void* Key, unsigned HashIndex);

    // The value stored for Key, or null.
    void* FindElem(void* Key);

    // The raw find with a caller-supplied hash index.
    void* FindElem(void* Key, unsigned HashIndex);

    // Overwrite the value of an existing Key; no insert when
    // Key is absent.
    void ChangeElem(void* Key, void* NewValue);

private:
    // Regrow to NewSize entries and re-insert every occupied one.
    void Rehash(int NewSize);
};
static_assert(sizeof(IVP_VHash_Store) == 0x14, "IVP_VHash_Store is 0x14 bytes (operator new(0x14), FUN_06344710)");
