// IAction, the action interface, and ActionDB, the list of actions running on an object.
//
// IAction has its own operator new and delete. ActionDB adds, updates each frame, removes and
// finds actions by name. The action classes (LaneAction, CLaunchAction, CJumpInAction) are declared
// in LaneAction.h and LaunchAction.h.
//
// Retail: Common.dll.

#include "Common/Equip.h"
#include "Common/ActionDB.h"  // IAction, ActionDB

#include <cstdlib>
#include <cstring>
#include <new>

// ============================================================================
// IAction
// ============================================================================

IAction::IAction()
{
    // FUN_06287720
    m_Next = nullptr;
}

IAction::IAction(IAction const& other)
{
    // FUN_06287730
    m_Next = other.m_Next;
}

IAction::~IAction()
{
    // FUN_0629ff20
}

IAction& IAction::operator=(IAction const& other)
{
    // FUN_06287760. No self test.
    m_Next = other.m_Next;
    return *this;
}

void* IAction::operator new(size_t size)
{
    // FUN_062fd560, ICF-folded with FmtStr::Val::operator new
    return malloc(size);
}

void IAction::operator delete(void* ptr)
{
    // FUN_062fd570, ICF-folded with FmtStr::Val::operator delete
    free(ptr);
}

char const* IAction::GetID() const
{
    // FUN_0629ff10. Returns .rdata:063997b0 "".
    return "";
}

// ============================================================================
// ActionDB
// ============================================================================

ActionDB::ActionDB()
    : m_Head(nullptr)
    , m_Tail(nullptr)
{
    // FUN_062877e0
}

ActionDB::~ActionDB()
{
    // FUN_062a00c0
    Free();
}

ActionDB& ActionDB::operator=(ActionDB const& other)
{
    // FUN_06280ee0, ICF-folded with the other 2-dword struct assignments (DamageObjInfo,
    // BaseWatcher, CFLIDMaker, ...). Retail quirk kept: a shallow copy that aliases both
    // ActionDBs onto one list, with no free() of the old actions (double-free hazard).
    m_Head = other.m_Head;
    m_Tail = other.m_Tail;
    return *this;
}

void ActionDB::Add(IAction* action)
{
    // FUN_0629ff30. No null test; Action->Next (+4) is left as is (the ctor and remove() zero it).
    if (m_Tail != nullptr)
    {
        m_Tail->m_Next = action;
        m_Tail = action;
    }
    else
    {
        m_Head = action;
        m_Tail = action;
    }
}

void ActionDB::Update(float dt)
{
    // FUN_0629ff50. update() is vtable slot 1. Retail inlines remove()'s body when it returns
    // false. Next is read before update(Dt).
    IAction* current = m_Head;
    while (current != nullptr)
    {
        IAction* next = current->m_Next;
        bool keep = current->Update(dt);
        if (!keep)
        {
            Remove(current);
        }
        current = next;
    }
}

bool ActionDB::Remove(IAction* action)
{
    // FUN_0629ffd0. Retail deletes a non-null Action whether or not it was in the list.
    // remove(nullptr) scans to the end and returns true without deleting anything.
    IAction* prev = nullptr;
    IAction* curr = m_Head;
    while (curr != nullptr)
    {
        if (curr == action)
        {
            IAction* const next = curr->m_Next;
            if (prev != nullptr)
            {
                prev->m_Next = next;
            }
            else
            {
                m_Head = next;
            }
            if (curr == m_Tail)
            {
                m_Tail = prev;
            }
            action->m_Next = nullptr;
            break;
        }
        prev = curr;
        curr = curr->m_Next;
    }
    bool const result = (curr == action);
    if (action != nullptr)
    {
        delete action;
    }
    return result;
}

IAction* ActionDB::Find(char const* name) const
{
    // FUN_062a0030. No null test on either string.
    for (IAction* curr = m_Head; curr != nullptr; curr = curr->m_Next)
    {
        char const* actionID = curr->GetID();
        if (strcmp(name, actionID) == 0)
        {
            return curr;
        }
    }
    return nullptr;
}

int ActionDB::GetActionCount() const
{
    // FUN_062a00a0
    int count = 0;
    for (IAction* curr = m_Head; curr != nullptr; curr = curr->m_Next)
    {
        ++count;
    }
    return count;
}

void ActionDB::Free()
{
    // FUN_062a00c0
    IAction* curr = m_Head;
    while (curr != nullptr)
    {
        IAction* next = curr->m_Next;
        delete curr;
        curr = next;
    }
    m_Head = nullptr;
    m_Tail = nullptr;
}
