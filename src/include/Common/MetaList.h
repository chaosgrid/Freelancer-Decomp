// MetaNode, CMetaList and COwnerList: the intrusive doubly linked list templates.
//
// Common.dll exports the GoodDesc instantiations; Common.dll, Server.dll and freelancer.exe each
// export COwnerList<pub::SpaceObj::CargoDesc>. A node is {Next, Prev, Data}.
//
// Retail: Common.dll, templates MetaList and OwnerList.

#pragma once

#include "Exports.h"

// ============================================================================
// MetaNode<T> / CMetaList<T> -- an intrusive doubly linked list. With m_UseHeap set, freed
// nodes are pushed on m_FreeList and reused by AllocNode; otherwise they are deleted.
// ============================================================================

template <typename T>
class MetaNode
{
public:
    MetaNode* Next;
    MetaNode* Prev;
    T* Data;
};

template <typename T>
class CMetaList  // retail: MetaList
{
public:
    // m_Head, m_Tail, m_FreeList = 0; m_UseHeap = the argument. The default argument makes
    // the compiler emit the exported default constructor closure the original has.
    CMetaList(bool inUseHeap = false)
        : m_Head(nullptr), m_Tail(nullptr), m_UseHeap(inUseHeap), m_FreeList(nullptr)
    {
    }

    // Free, then FreeHeap.
    virtual ~CMetaList()
    {
        Free();
        FreeHeap();
    }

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

    // Splices other's chain after m_Tail, then empties other (its m_FreeList is left alone).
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

    // A null after prepends, after == m_Tail appends, anything else links the new node
    // between after and after->Next.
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

    // Unlinks the node, releases it with FreeNode, and leaves node pointing at the removed
    // node's old Prev. A null node is a no-op.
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

    // A null node starts at m_Head (forward) or m_Tail (backward); otherwise it steps to Next
    // or Prev. True while node is non-null.
    bool Traverse(MetaNode<T>*& node, bool forward) const
    {
        if (node == nullptr)
            node = forward ? m_Head : m_Tail;
        else
            node = forward ? node->Next : node->Prev;
        return node != nullptr;
    }

    // Every node goes to m_FreeList (m_UseHeap) or is deleted; the data pointers are not
    // touched. Then m_Tail = m_Head = 0.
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

    // Deletes every node on m_FreeList, then m_FreeList = 0.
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

    unsigned int Count() const
    {
        unsigned int result = 0;
        for (MetaNode<T>* node = m_Head; node != nullptr; node = node->Next)
            ++result;
        return result;
    }

    MetaNode<T>* GetHead() const { return m_Head; }

    MetaNode<T>* GetTail() const { return m_Tail; }

protected:
    // Nothing is copied or initialised.
    CMetaList(CMetaList const& other)
    {
        (void)other;
    }

    // Empty; returns void, as in the original.
    void operator=(CMetaList const& other)
    {
        (void)other;
    }

    // Pops m_FreeList when m_UseHeap is set and the list is not empty, otherwise allocates a
    // new node (not initialised).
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

    // With m_UseHeap a non-null node is pushed on m_FreeList, otherwise it is deleted.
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

    MetaNode<T>* m_Head;
    MetaNode<T>* m_Tail;
    bool m_UseHeap;
    MetaNode<T>* m_FreeList;
};

// How COwnerList<T>::Free releases one element. The original deletes Data, an element type
// with a trivial destructor, so only an operator delete call is left: the class one where T
// declares it (COwnerList<GoodDesc>), the global one otherwise. The generic form calls the
// global operator delete directly because COwnerList<pub::SpaceObj::CargoDesc> is
// instantiated with CargoDesc incomplete; an element type with its own operator delete
// specialises this next to its definition.
template <typename T>
inline void OwnerListDeleteData(T* data)
{
    ::operator delete(data);
}

// ============================================================================
// COwnerList<T> -- a CMetaList<T> that owns its elements. The bodies are the same in
// Common.dll, Server.dll and freelancer.exe.
// ============================================================================
template <typename T>
class COwnerList : public CMetaList<T>  // retail: OwnerList
{
public:
    COwnerList()
        : CMetaList<T>(false)
    {
    }

    // Copies nothing: CMetaList<T>'s protected copy constructor is empty.
    COwnerList(COwnerList const& other)
        : CMetaList<T>(other)
    {
    }

    // Free, then CMetaList<T>'s destructor (the base runs it).
    virtual ~COwnerList()
    {
        Free();
    }

    // Copies nothing: CMetaList<T>::operator= is empty.
    COwnerList& operator=(COwnerList const& other)
    {
        CMetaList<T>::operator=(other);
        return *this;
    }

    // Phase 1: releases each node's Data (OwnerListDeleteData) and nulls the slot. Phase 2:
    // every node goes to m_FreeList (m_UseHeap) or is deleted. Then m_Tail = m_Head = 0;
    // m_FreeList is kept.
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
