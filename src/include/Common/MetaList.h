// MetaNode, MetaList and OwnerList: retail's intrusive doubly linked list templates.
//
// Common.dll exports the GoodDesc instantiations; Common.dll, Server.dll and freelancer.exe each
// export OwnerList<pub::SpaceObj::CargoDesc>. Layout of every instantiation: vptr +0x00, Head
// +0x04, Tail +0x08, m_UseHeap +0x0C, FreeList +0x10; sizeof 0x14. A node is {Next, Prev, Data}.
// The member bodies below were traced from MetaList<GoodDesc> in Common.dll.
//
// Retail: Common.dll, templates MetaList and OwnerList (0627c5c0..0627ca17).

#pragma once

#include "Exports.h"

// ============================================================================
// MetaNode<T> / MetaList<T> / OwnerList<T> -- retail's intrusive doubly linked
// list templates (Common.dll exports the GoodDesc instantiations; Common.dll,
// Server.dll and freelancer.exe each export OwnerList<pub::SpaceObj::CargoDesc>).
//
// Layout (all instantiations): vptr +0x00, Head +0x04, Tail +0x08, m_UseHeap
// (a byte) +0x0C, FreeList +0x10; sizeof 0x14. A node is {Next +0x00, Prev
// +0x04, Data +0x08}, allocated with operator new(0xc). With m_UseHeap set, freed
// nodes are pushed on FreeList and reused by AllocNode; otherwise they are
// deleted.
//
// Member bodies below are traced from the MetaList<GoodDesc> instantiation in
// Common.dll (.text:0627c5c0-0627ca17, plus the ICF-folded getters at
// .text:062a66a0 / 062d1ad0 and the empty assignment at .text:062ed730).
// ============================================================================

template <typename T>
class MetaNode
{
public:
    MetaNode* Next; // +0x00
    MetaNode* Prev; // +0x04
    T* Data;        // +0x08
};

template <typename T>
class CMetaList  // retail: MetaList
{
public:
    // .text:0627c670: Head, Tail, FreeList = 0; m_UseHeap = the argument. The
    // default argument is what makes MSVC emit the exported default constructor
    // closure ??_F (.text:0627bde0, the same stores with 0).
    CMetaList(bool inUseHeap = false)
        : m_Head(nullptr), m_Tail(nullptr), m_UseHeap(inUseHeap), m_FreeList(nullptr)
    {
    }

    // .text:0627c930: the free() walk, then the FreeHeap() walk, inlined.
    virtual ~CMetaList()
    {
        Free();
        FreeHeap();
    }

    // .text:0627c6e0
    void Prepend(T* item)
    {
        MetaNode<T>* node = AllocNode();
        node->Next = m_Head;
        node->Prev = nullptr;
        node->Data = item;
        if (m_Head != nullptr)
        {
            m_Head->Prev = node;
            m_Head = node;
            return;
        }
        m_Tail = node;
        m_Head = node;
    }

    // .text:0627c720: splice Other's chain after Tail, then empty Other (its
    // FreeList is left alone).
    void Append(CMetaList& other)
    {
        MetaNode<T>* otherHead = other.m_Head;
        if (otherHead == nullptr)
            return;
        if (m_Tail != nullptr)
        {
            m_Tail->Next = otherHead;
            other.m_Head->Prev = m_Tail;
        }
        else
        {
            m_Head = otherHead;
        }
        m_Tail = other.m_Tail;
        other.m_Tail = nullptr;
        other.m_Head = nullptr;
    }

    // .text:0627c760
    void Append(T* item)
    {
        MetaNode<T>* node = AllocNode();
        node->Prev = m_Tail;
        node->Next = nullptr;
        node->Data = item;
        if (m_Tail != nullptr)
        {
            m_Tail->Next = node;
            m_Tail = node;
            return;
        }
        m_Head = node;
        m_Tail = node;
    }

    // .text:0627c7a0: After == 0 prepends, After == Tail appends (both inlined
    // there), anything else links the new node between After and After->Next.
    void InsertAfter(MetaNode<T>* after, T* item)
    {
        if (after == nullptr)
        {
            Prepend(item);
            return;
        }
        if (m_Tail == after)
        {
            Append(item);
            return;
        }
        MetaNode<T>* node = AllocNode();
        node->Data = item;
        node->Prev = after;
        node->Next = after->Next;
        after->Next = node;
        node->Next->Prev = node;
    }

    // .text:0627c840: unlink, FreeNode (inlined), and leave Node pointing at the
    // removed node's old Prev. A null Node is a no-op.
    void Remove(MetaNode<T>*& node)
    {
        if (node == nullptr)
            return;
        if (m_Head == node)
        {
            m_Head = node->Next;
            if (m_Head == nullptr)
                m_Tail = nullptr;
            else
                m_Head->Prev = nullptr;
        }
        else if (m_Tail == node)
        {
            m_Tail = m_Tail->Prev;
            if (m_Tail == nullptr)
                m_Head = nullptr;
            else
                m_Tail->Next = nullptr;
        }
        else
        {
            node->Prev->Next = node->Next;
            node->Next->Prev = node->Prev;
        }
        MetaNode<T>* oldPrev = node->Prev;
        FreeNode(node);
        node = oldPrev;
    }

    // .text:0627c8d0: a null Node starts at Head (forward) or Tail (backward);
    // otherwise it steps to Next or Prev. True while Node is non-null.
    bool Traverse(MetaNode<T>*& node, bool forward) const
    {
        if (node == nullptr)
            node = forward ? m_Head : m_Tail;
        else
            node = forward ? node->Next : node->Prev;
        return node != nullptr;
    }

    // .text:0627c990: every node goes to FreeList (m_UseHeap) or is deleted; the
    // data pointers are not touched. Then Tail = Head = 0.
    void Free()
    {
        MetaNode<T>* current = m_Head;
        while (current != nullptr)
        {
            MetaNode<T>* node = current;
            current = current->Next;
            if (m_UseHeap)
            {
                node->Next = m_FreeList;
                m_FreeList = node;
            }
            else
            {
                delete node;
            }
        }
        m_Tail = nullptr;
        m_Head = nullptr;
    }

    // .text:0627c9d0: delete every node on FreeList, then FreeList = 0.
    void FreeHeap()
    {
        MetaNode<T>* current = m_FreeList;
        while (current != nullptr)
        {
            MetaNode<T>* node = current;
            current = current->Next;
            delete node;
        }
        m_FreeList = nullptr;
    }

    // .text:0627ca00
    unsigned int Count() const
    {
        unsigned int result = 0;
        for (MetaNode<T>* node = m_Head; node != nullptr; node = node->Next)
            ++result;
        return result;
    }

    // .text:062d1ad0 (`MOV EAX,[ECX+4]; RET`, ICF-shared).
    MetaNode<T>* GetHead() const { return m_Head; }

    // .text:062a66a0 (`MOV EAX,[ECX+8]; RET`, ICF-shared).
    MetaNode<T>* GetTail() const { return m_Tail; }

protected:
    // .text:0627c5c0: only the vptr is stored; nothing is copied or initialised.
    CMetaList(CMetaList const& other)
    {
        (void)other;
    }

    // .text:062ed730: empty (`RET 4`, ICF-shared); returns void.
    void operator=(CMetaList const& other)
    {
        (void)other;
    }

    // .text:0627c690: pop FreeList when m_UseHeap and it is not empty, otherwise
    // operator new(0xc) (the node is not initialised).
    MetaNode<T>* AllocNode()
    {
        if (m_UseHeap && m_FreeList != nullptr)
        {
            MetaNode<T>* node = m_FreeList;
            m_FreeList = node->Next;
            return node;
        }
        return new MetaNode<T>;
    }

    // .text:0627c6b0: with m_UseHeap a non-null node is pushed on FreeList,
    // otherwise it is deleted.
    void FreeNode(MetaNode<T>* node)
    {
        if (m_UseHeap)
        {
            if (node != nullptr)
            {
                node->Next = m_FreeList;
                m_FreeList = node;
            }
            return;
        }
        delete node;
    }

    MetaNode<T>* m_Head;     // +0x04
    MetaNode<T>* m_Tail;     // +0x08
    bool m_UseHeap;         // +0x0C byte
    MetaNode<T>* m_FreeList; // +0x10
};

// How OwnerList<T>::free releases one element. Retail's free() is `delete Data`
// on an element type with a trivial destructor, so only an operator delete call
// survives: the class one where T declares it (OwnerList<GoodDesc>, .text:0627be93
// -> ??3GoodDesc, JMP free), the global one otherwise. The generic form calls the
// global operator delete directly because OwnerList<pub::SpaceObj::CargoDesc> is
// instantiated with CargoDesc incomplete; an element type with its own operator
// delete specialises this next to its definition.
template <typename T>
inline void OwnerListDeleteData(T* data)
{
    ::operator delete(data);
}

// ============================================================================
// OwnerList<T> -- a MetaList<T> that owns its elements.
//
// Server's RTTI for ??_7OwnerList<CargoDesc> (.rdata:06d64f24, COL
// .rdata:06d6be3c) lists ".?AV?$MetaList@UCargoDesc@SpaceObj@pub@@@@" as the
// base, and ~OwnerList re-stamps MetaList's vftable half way through.
//
// Bodies are identical in Common.dll (GoodDesc: .text:0627be00 ctor, 0627be20
// copy ctor, 0627be50 dtor, 062ed500 operator=, 0627ca20 free; CargoDesc:
// 062ed4d0, 062ed4f0, 062eed20, 062ed500, 062eecb0), Server.dll (CargoDesc:
// 06ce3040, 06ce3060, 06ce5810, 06ce10d0, 06ce57a0) and freelancer.exe
// (CargoDesc: 004c9770, 004c9790, 004ced60, 0041c1a0, 004cecf0).
// Retail size 0x14.
// ============================================================================
template <typename T>
class COwnerList : public CMetaList<T>  // retail: OwnerList
{
public:
    // MetaList<T>(false) inlined, then the OwnerList vptr.
    COwnerList()
        : CMetaList<T>(false)
    {
    }

    // Only the vptr: MetaList<T>'s protected copy constructor is empty.
    COwnerList(COwnerList const& other)
        : CMetaList<T>(other)
    {
    }

    // free() inlined, then MetaList<T>'s destructor (the base runs it).
    virtual ~COwnerList()
    {
        Free();
    }

    // `MOV EAX,this; RET 0x4`: MetaList<T>::operator= is empty.
    COwnerList& operator=(COwnerList const& other)
    {
        CMetaList<T>::operator=(other);
        return *this;
    }

    // Phase 1: release each node's Data (OwnerListDeleteData) and null the slot. Phase 2: every node to FreeList (m_UseHeap) or deleted.
    // Then Tail = Head = 0; FreeList is kept.
    void Free()
    {
        MetaNode<T>* current = nullptr;
        for (;;)
        {
            if (current == nullptr)
                current = this->m_Head;
            else
                current = current->Next;
            if (current == nullptr)
                break;
            OwnerListDeleteData<T>(current->Data);
            current->Data = nullptr;
        }

        current = this->m_Head;
        while (current != nullptr)
        {
            MetaNode<T>* node = current;
            current = current->Next;
            if (this->m_UseHeap)
            {
                node->Next = this->m_FreeList;
                this->m_FreeList = node;
            }
            else
            {
                delete node;
            }
        }

        this->m_Tail = nullptr;
        this->m_Head = nullptr;
    }
};
