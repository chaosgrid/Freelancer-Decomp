// Implementation of IVP_VHash and IVP_VHash_Store (ivp_vhash.h) and the CRC-32 table they share
// with IVP_Hash and the active-value hash.
//
// Retail: Common.dll (Ipion physics), IVP_VHash, IVP_VHash_Store.

#include "ivp_vhash.h"

#include "ivp_crc32.h"

#include <cstdlib>

// ============================================================================
// The CRC-32 table (retail DAT_063edcdc), filled by a dynamic initializer.
// No load-time reader exists.
// ============================================================================

// Helpers local to this file.
namespace
{
    unsigned IVP_InitCrc32Table(unsigned (&table)[256])
    {
        for (unsigned i = 0; i < 256; ++i)
        {
            unsigned c = i;
            for (int k = 0; k < 8; ++k)
            {
                c = (c & 1) ? (0xEDB88320u ^ (c >> 1)) : (c >> 1);
            }
            table[i] = c;
        }
        return 0;
    }
} // namespace

unsigned g_IVP_Crc32Table[256];

// Variables local to this file.
namespace
{
    unsigned g_IVP_Crc32TableInit = IVP_InitCrc32Table(g_IVP_Crc32Table);
} // namespace

// ============================================================================
// IVP_VHash: a Robin Hood value set. Unlike IVP_VHash_Store it stores one
// element pointer per slot, tagged with a caller-supplied hash.
//
// Slot (8 bytes): +0x0 HashIndex (caller's hash | 0x80000000; the OR is
// applied again at each compare, as in retail), +0x4 Elem (null = empty).
// The count dword (+0x08) keeps the element count in its low 24 bits and a
// "not owned" flag in its top byte.
//
// The Robin Hood carry/swap order and the backward-shift deletion's
// wraparound refDist follow retail exactly; do not simplify.
//
// RemoveElem writes through a null pointer when the element is absent (retail
// contract-violation crash, reproduced). FindElem returns null instead.
// ============================================================================

// Helpers local to this file.
namespace
{
    // Retail's "replace the low 24 bits, keep the flag byte" idiom
    // (`(new ^ old) & 0xffffff ^ old`), shared by all four count updates.
    unsigned ReplaceLow24PreserveTopByte(unsigned dwordWithFlags, unsigned newLow24)
    {
        return ((dwordWithFlags ^ newLow24) & 0xffffffu) ^ dwordWithFlags;
    }
} // namespace

// Grows to exactly NewSize buckets and re-inserts every entry
// through AddElem (which bumps the count), then restores the pre-rehash count
// and frees the old array unless the "not owned" flag is set.
// Retail: 0x06352320
void IVP_VHash::Rehash(int NewSize)
{
    int oldMask = SizeMm;
    IVP_VHash_Slot* oldBuckets = Elems;
    SizeMm = NewSize - 1;
    Elems = static_cast<IVP_VHash_Slot*>(calloc(static_cast<size_t>(NewSize), sizeof(IVP_VHash_Slot)));
    unsigned preRehashCount = NElemsAndFlags;

    if (oldMask >= 0)
    {
        int n = oldMask + 1;
        IVP_VHash_Slot* entry = oldBuckets;
        do
        {
            if (entry->Elem != nullptr)
            {
                AddElem(entry->Elem, entry->HashIndex);
            }
            ++entry;
            --n;
        } while (n != 0);
    }

    NElemsAndFlags = ReplaceLow24PreserveTopByte(NElemsAndFlags, preRehashCount & 0xffffffu);
    if (((NElemsAndFlags & 0xff000000u) == 0) && (oldBuckets != nullptr))
    {
        free(oldBuckets);
    }
    NElemsAndFlags &= 0xffffffu;
}

// Doubles the table (to 2*mask+2) at 50% load, then the Robin
// Hood insert: at each occupied slot the incoming entry displaces a resident
// that sits closer to its ideal bucket, and the resident is carried forward.
// HashIndex is already | 0x80000000.
// Retail: 0x063523d0
void IVP_VHash::AddElem(void* Elem, unsigned HashIndex)
{
    int mask = SizeMm;
    int doubledCount = static_cast<int>((NElemsAndFlags & 0xffffffu)) * 2;
    if (doubledCount != mask && mask <= doubledCount)
    {
        Rehash(mask * 2 + 2);
    }

    void* value = Elem;
    unsigned hash = HashIndex;

    unsigned mask2 = static_cast<unsigned>(SizeMm);
    unsigned idx = mask2 & hash;
    IVP_VHash_Slot* buckets = Elems;
    IVP_VHash_Slot* slot = &buckets[idx];
    NElemsAndFlags = ReplaceLow24PreserveTopByte(NElemsAndFlags, (NElemsAndFlags + 1) & 0xffffffu);

    void* residentValue = slot->Elem;
    unsigned curIdx = idx;
    while (residentValue != nullptr)
    {
        unsigned residentHash = slot->HashIndex;
        unsigned residentIdeal = residentHash & mask2;
        if (static_cast<int>(curIdx) < static_cast<int>(residentIdeal))
        {
            slot->Elem = value;
            slot->HashIndex = hash;
            curIdx = residentIdeal;
            value = residentValue;
            hash = residentHash;
        }
        mask2 = static_cast<unsigned>(SizeMm);
        idx = (idx + 1) & mask2;
        buckets = Elems;
        slot = &buckets[idx];
        residentValue = slot->Elem;
    }

    slot->Elem = value;
    slot->HashIndex = hash;
}

// Probe from HashIndex & mask, calling Compare(stored, Elem) on
// each tag match, then backward-shift deletion; null when Elem is absent.
// Retail: 0x06352480
void* IVP_VHash::RemoveElem(void* Elem, unsigned HashIndex)
{
    unsigned idx = HashIndex & static_cast<unsigned>(SizeMm);
    IVP_VHash_Slot* slot;
    for (;;)
    {
        IVP_VHash_Slot* buckets = Elems;
        slot = &buckets[idx];
        if (slot->Elem == nullptr)
        {
            // Retail writes to address 0 when the element is absent (063524a0); the port
            // returns null, as FindElem (FUN_06352580) does at an empty slot.
            return nullptr;
        }
        if (((slot->HashIndex | 0x80000000u) == HashIndex))
        {
            if (Compare(slot->Elem, Elem) == 1)
            {
                break;
            }
        }
        idx = (idx + 1) & static_cast<unsigned>(SizeMm);
    }

    void* removedValue = slot->Elem;
    IVP_VHash_Slot* buckets = Elems;
    unsigned mask = static_cast<unsigned>(SizeMm);
    NElemsAndFlags = ReplaceLow24PreserveTopByte(NElemsAndFlags, (NElemsAndFlags - 1) & 0xffffffu);

    unsigned refDist = mask;
    if (buckets[mask].Elem != nullptr)
    {
        refDist = buckets[mask].HashIndex & mask;
    }

    unsigned vacant = idx;
    unsigned scan = (idx + 1) & mask;
    while (buckets[scan].Elem != nullptr)
    {
        unsigned scanIdeal = mask & buckets[scan].HashIndex;
        bool doShift = false;
        if (static_cast<int>(vacant) < static_cast<int>(scan))
        {
            if (((static_cast<int>(refDist) <= static_cast<int>(scanIdeal)) &&
                 (scanIdeal != refDist || static_cast<int>(scan) < static_cast<int>(scanIdeal))) ||
                (static_cast<int>(scanIdeal) <= static_cast<int>(vacant)))
            {
                doShift = true;
            }
        }
        else
        {
            if (vacant != mask)
            {
                break;
            }
            if (static_cast<int>(refDist) <= static_cast<int>(scanIdeal))
            {
                doShift = true;
            }
        }

        if (doShift)
        {
            buckets[vacant] = buckets[scan];
            vacant = scan;
        }

        mask = static_cast<unsigned>(SizeMm);
        buckets = Elems;
        scan = (scan + 1) & mask;
    }

    buckets[vacant].Elem = nullptr;
    buckets[vacant].HashIndex = 0;
    return removedValue;
}

// The same probe as RemoveElem, returning null at an empty slot.
// Retail: 0x06352580
void* IVP_VHash::FindElem(void* Elem, unsigned HashIndex)
{
    unsigned idx = HashIndex & static_cast<unsigned>(SizeMm);
    IVP_VHash_Slot* buckets = Elems;
    IVP_VHash_Slot* slot = &buckets[idx];
    void* value = slot->Elem;

    for (;;)
    {
        if (value == nullptr)
        {
            return nullptr;
        }
        if ((slot->HashIndex | 0x80000000u) == HashIndex)
        {
            if (Compare(value, Elem) != 0)
            {
                break;
            }
        }
        idx = (idx + 1) & static_cast<unsigned>(SizeMm);
        buckets = Elems;
        slot = &buckets[idx];
        value = slot->Elem;
    }

    return slot->Elem;
}

// FUN_063522f0 (the non-deleting ~IVP_VHash) is IVP_VHash::~IVP_VHash in ivp_vhash.h; the
// derived FUN_0636cf90 (vtable 063a58f8) is FLedgeSoupPointHash::~FLedgeSoupPointHash in
// ivp_surface_builder_ledge_soup.cpp.

// The called copy of the CRC-32-over-4-bytes hash IVP_VHash_Store
// inlines, | 0x80000000. Caller: IVP_Cluster_Manager (ivp_cluster_manager.cpp),
// feeding IVP_VHash::FindElem.
// Retail: 0x0635d4d0
unsigned __fastcall IVP_VHash_HashPointer(unsigned Key)
{
    return IVP_Crc32HashKey(Key) | 0x80000000u;
}

// ============================================================================
// IVP_VHash_Store: a pointer -> pointer map (Robin Hood open addressing, keys
// hashed through the CRC-32 table above). Layout: see ivp_vhash.h.
//
// Find and grow test `value != null` for an occupied slot, insert and erase
// test `key != null`, as in retail; keys and values are never zero in use.
// ============================================================================

// FUN_063525f0. The array must be zeroed (FUN_06343f80 = calloc): an empty
// slot is value == 0.
IVP_VHash_Store::IVP_VHash_Store(int InSize)
{
    SizeMm = InSize - 1;
    Size = InSize;
    NElems = 0;
    PreallocatedElemsStore = nullptr;
    ElemsStore = static_cast<IVP_VHash_Store_Slot*>(calloc(static_cast<size_t>(InSize), sizeof(IVP_VHash_Store_Slot)));
}

// FUN_06352620 (also reached through thunk_FUN_06352620).
IVP_VHash_Store::~IVP_VHash_Store()
{
    if (ElemsStore != PreallocatedElemsStore && ElemsStore != nullptr)
    {
        free(ElemsStore);
        ElemsStore = nullptr;
    }
}

// Regrow and re-insert through the raw insert, then free the
// old array. Called from the raw insert at 50% load.
// Retail: 0x06352650
void IVP_VHash_Store::Rehash(int NewSize)
{
    IVP_VHash_Store_Slot* oldBuckets = ElemsStore;
    int oldCapacity = Size;
    Size = NewSize;
    SizeMm = NewSize - 1;
    ElemsStore = static_cast<IVP_VHash_Store_Slot*>(calloc(static_cast<size_t>(NewSize), sizeof(IVP_VHash_Store_Slot)));
    int savedCount = NElems;
    if (oldCapacity > 0)
    {
        for (int i = 0; i < oldCapacity; ++i)
        {
            if (oldBuckets[i].value != nullptr)
            {
                AddElem(oldBuckets[i].key, oldBuckets[i].value, oldBuckets[i].hash);
            }
        }
    }
    NElems = savedCount;
    if (oldBuckets != PreallocatedElemsStore && oldBuckets != nullptr)
    {
        free(oldBuckets);
    }
}

// Retail: 0x063526d0
void IVP_VHash_Store::AddElem(void* Key, void* Value)
{
    unsigned hash = IVP_Crc32HashKey((unsigned)Key) | 0x80000000;
    AddElem(Key, Value, hash);
}

// Raw Robin Hood insert (HashIndex has its top bit set). The
// carried entry starts as (Key, Value, HashIndex) and is swapped with each
// resident that sits closer to its ideal bucket.
// Retail: 0x06352720
void IVP_VHash_Store::AddElem(void* Key, void* Value, unsigned HashIndex)
{
    if (Size <= NElems * 2)
    {
        Rehash(Size * 2);
    }
    IVP_VHash_Store_Slot* buckets = ElemsStore;
    unsigned mask = static_cast<unsigned>(SizeMm);
    unsigned idx = mask & HashIndex;
    IVP_VHash_Store_Slot* slot = &buckets[idx];
    NElems = NElems + 1;
    void* residentKey = slot->key;
    unsigned carryIdeal = idx;
    void* carryValue = Value;
    while (residentKey != nullptr)
    {
        unsigned residentHash = slot->hash;
        unsigned residentIdeal = residentHash & mask;
        void* nextCarryValue = carryValue;
        if (static_cast<int>(carryIdeal) < static_cast<int>(residentIdeal))
        {
            nextCarryValue = slot->value;
            slot->key = Key;
            slot->value = carryValue;
            slot->hash = HashIndex;
            carryIdeal = residentIdeal;
            Key = residentKey;
            HashIndex = residentHash;
        }
        mask = static_cast<unsigned>(SizeMm);
        idx = (idx + 1) & mask;
        buckets = ElemsStore;
        slot = &buckets[idx];
        carryValue = nextCarryValue;
        residentKey = slot->key;
    }
    slot->key = Key;
    slot->value = carryValue;
    slot->hash = HashIndex;
}

// Returns the removed value (the raw erase's EAX).
// Retail: 0x063527e0
void* IVP_VHash_Store::RemoveElem(void* Key)
{
    unsigned hash = IVP_Crc32HashKey((unsigned)Key) | 0x80000000;
    return RemoveElem(Key, hash);
}

// Raw backward-shift erase; returns the removed value, or null when the key is
// absent.
// Retail: 0x06352830
void* IVP_VHash_Store::RemoveElem(void* Key, unsigned HashIndex)
{
    IVP_VHash_Store_Slot* buckets = ElemsStore;
    unsigned mask = static_cast<unsigned>(SizeMm);
    unsigned probe = HashIndex;
    unsigned foundIdx;
    int probes = 0;
    for (;;)
    {
        probe = mask & probe;
        if (((buckets[probe].hash | 0x80000000) == HashIndex) && (buckets[probe].key == Key))
        {
            foundIdx = probe;
            break;
        }
        // Retail's loop (06352842..06352861) has no exit besides a match and never ends for a
        // key that is not in the table. The port ends it after Size probes (one full cycle of
        // the table, as FindElem bounds its own probe) and returns null without changing the
        // table. The probe must not stop at a slot with a null key: Rehash (FUN_06352650)
        // re-inserts every slot with a non-null value, including removed slots (key 0, value
        // left over), and the Robin Hood insert can leave such a slot in front of a live key.
        if (++probes >= Size)
            return nullptr;
        probe = probe + 1;
    }
    void* removedValue = buckets[foundIdx].value;
    NElems = NElems - 1;

    unsigned vacant = foundIdx;
    unsigned refDist = mask;
    if (buckets[mask].key != nullptr)
    {
        refDist = buckets[mask].hash & mask;
    }
    unsigned scan = (vacant + 1) & mask;
    IVP_VHash_Store_Slot* scanSlot = &buckets[scan];
    while (scanSlot->key != nullptr)
    {
        unsigned scanIdeal = scanSlot->hash & mask;
        bool doShift = false;
        if (static_cast<int>(vacant) < static_cast<int>(scan))
        {
            if (((static_cast<int>(refDist) <= static_cast<int>(scanIdeal)) &&
                 (scanIdeal != refDist || static_cast<int>(scan) < static_cast<int>(scanIdeal))) ||
                (static_cast<int>(scanIdeal) <= static_cast<int>(vacant)))
            {
                doShift = true;
            }
        }
        else
        {
            if (vacant != mask)
            {
                break;
            }
            if (static_cast<int>(refDist) <= static_cast<int>(scanIdeal))
            {
                doShift = true;
            }
        }
        if (doShift)
        {
            buckets[vacant] = *scanSlot;
            vacant = scan;
        }
        mask = static_cast<unsigned>(SizeMm);
        buckets = ElemsStore;
        scan = (scan + 1) & mask;
        scanSlot = &buckets[scan];
    }
    buckets[vacant].key = nullptr;
    buckets[vacant].hash = 0;
    return removedValue;
}

// Retail: 0x06352930
void* IVP_VHash_Store::FindElem(void* Key)
{
    unsigned hash = IVP_Crc32HashKey((unsigned)Key) | 0x80000000;
    return FindElem(Key, hash);
}

// Raw find. The probe count is bounded by the capacity, as in
// retail.
// Retail: 0x06352980
void* IVP_VHash_Store::FindElem(void* Key, unsigned HashIndex)
{
    int probes = 0;
    if (Size > 0)
    {
        unsigned idx = HashIndex;
        do
        {
            idx = static_cast<unsigned>(SizeMm) & idx;
            IVP_VHash_Store_Slot* buckets = ElemsStore;
            IVP_VHash_Store_Slot* slot = &buckets[idx];
            probes = probes + 1;
            if (slot->value == nullptr)
            {
                return nullptr;
            }
            if (((slot->hash | 0x80000000) == HashIndex) && (slot->key == Key))
            {
                return slot->value;
            }
            idx = idx + 1;
        } while (probes < Size);
    }
    return nullptr;
}

// Update-only (no insert when the key is absent). Used by
// IVP_Controller_Phantom to bump a per-pair reference count.
// Retail: 0x063529e0
void IVP_VHash_Store::ChangeElem(void* Key, void* NewValue)
{
    unsigned crc = IVP_Crc32HashKey((unsigned)Key);
    if (Size <= 0)
        return;

    unsigned hash = crc | 0x80000000;
    unsigned idx = hash;
    int probes = 0;
    for (;;)
    {
        idx = static_cast<unsigned>(SizeMm) & idx;
        IVP_VHash_Store_Slot* buckets = ElemsStore;
        IVP_VHash_Store_Slot* slot = &buckets[idx];
        probes = probes + 1;
        if (slot->value == nullptr)
        {
            return;
        }
        if (((slot->hash | 0x80000000) == hash) && (slot->key == Key))
        {
            slot->value = NewValue;
            return;
        }
        idx = idx + 1;
        if (Size <= probes)
        {
            return;
        }
    }
}
