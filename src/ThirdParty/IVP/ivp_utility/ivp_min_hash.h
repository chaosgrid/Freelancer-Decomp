// Declaration of IVP_U_Min_Hash: Ipion's priority set, in which elements are keyed by pointer and
// ordered by a float value, with ties broken by insertion order.
//
// IVP_Ray_Solver_Min_Hash uses one to collect ray hits, and PhySys walks them nearest first.
//
// Retail: Common.dll (Ipion physics), IVP_U_Min_Hash.

#pragma once

#include <cstdint>

#pragma pack(push, 4)

// Allocated by add, deleted by remove and the destructor.
struct IVP_U_Min_Hash_Elem
{
    IVP_U_Min_Hash_Elem* next; // bucket chain
    float                value; // sort key
    int32_t              seq;   // insertion counter, ties: lower first
    void*                elem;  // the hashed pointer
};

class IVP_U_Min_Hash
{
public:
    // Bucket count, a power of two.
    uint32_t              size;
    // The tournament tree (2 * size entries); [1] is the overall minimum,
    // [size + pos] is the minimum of bucket pos.
    IVP_U_Min_Hash_Elem** stadium;
    // stadium + size, an alias of the leaf row.
    IVP_U_Min_Hash_Elem** leaves;
    // Singly linked chains of IVP_U_Min_Hash_Elem.
    IVP_U_Min_Hash_Elem** buckets;
    // Number of elements.
    int32_t               counter;

    explicit IVP_U_Min_Hash(uint32_t Size);
    ~IVP_U_Min_Hash();

    IVP_U_Min_Hash(const IVP_U_Min_Hash&) = delete;
    IVP_U_Min_Hash& operator=(const IVP_U_Min_Hash&) = delete;

    void add(void* Elem, float Value);
    void remove(void* Elem);
    // Removes stadium[1]'s element when there is one.
    void remove_min();

    // stadium[1]'s element, or null.
    void* find_min_elem() const
    {
        IVP_U_Min_Hash_Elem* const Min = stadium[1];
        return Min != nullptr ? Min->elem : nullptr;
    }

private:
    void add_sort(IVP_U_Min_Hash_Elem* Elem, int32_t Pos);
    void remove_sort(IVP_U_Min_Hash_Elem* Removed, int32_t Pos);
};

#pragma pack(pop)
