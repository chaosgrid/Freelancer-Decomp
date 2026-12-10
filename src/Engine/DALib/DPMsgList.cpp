// Thread-safe queue of network messages: a critical section around a list, plus an event that
// is signalled while the list holds messages.
//
// Class CDPMsgList is declared in Net.h; CDPClient, CDPServer and CDPClientProxy use it.
//
// Retail: DALib.dll, class CDPMsgList.

#include "DALib/Net.h"

// Retail: 0x065c41f0
CDPMsgList::CDPMsgList()
{
    InitializeCriticalSection(&m_Cs);
    m_EmptyEvent = CreateEventA(nullptr, TRUE, FALSE, nullptr);
}

// The copy constructor and operator= are the compiler's memberwise ones (implicit): they copy the
// list, then the CRITICAL_SECTION bitwise, then the event handle.

// Retail: 0x065c4240
CDPMsgList::~CDPMsgList()
{
    DeleteCriticalSection(&m_Cs);
    CloseHandle(m_EmptyEvent);
    m_Messages.clear();
}

// Retail: 0x065c4300
void CDPMsgList::Lock()
{
    EnterCriticalSection(&m_Cs);
}

// Retail: 0x065c4310
void CDPMsgList::Unlock()
{
    LeaveCriticalSection(&m_Cs);
}

// Retail: 0x065c45a0
void CDPMsgList::WaitForMsg(unsigned long timeoutMs)
{
    WaitForSingleObject(m_EmptyEvent, timeoutMs);
}

// Retail: 0x065c45c0
void CDPMsgList::SetEmptyEvent()
{
    SetEvent(m_EmptyEvent);
}

// Retail: 0x065c4320
void CDPMsgList::Add(CDPMessage* message)
{
    EnterCriticalSection(&m_Cs);
    if (m_Messages.empty())
        SetEvent(m_EmptyEvent);
    m_Messages.push_back(message);
    LeaveCriticalSection(&m_Cs);
}

// Retail: 0x065c4390
CDPMessage* CDPMsgList::GetNextMsg()
{
    CDPMessage* result = nullptr;
    EnterCriticalSection(&m_Cs);
    if (!m_Messages.empty())
    {
        result = m_Messages.front();
        m_Messages.pop_front();
        if (m_Messages.empty())
            ResetEvent(m_EmptyEvent);
    }
    LeaveCriticalSection(&m_Cs);
    return result;
}

// Retail: 0x065c43f0
CDPMessage* CDPMsgList::PeekNextMsg()
{
    CDPMessage* result = nullptr;
    EnterCriticalSection(&m_Cs);
    if (!m_Messages.empty())
        result = m_Messages.front();
    LeaveCriticalSection(&m_Cs);
    return result;
}

// Lock dest before this; extraction does not reset the source list event.
// Retail: 0x065c4420
void CDPMsgList::ExtractMsgs(unsigned long id, CDPMsgList& dest)
{
    EnterCriticalSection(&dest.m_Cs);
    EnterCriticalSection(&m_Cs);
    for (std::list<CDPMessage*>::iterator it = m_Messages.begin(); it != m_Messages.end();)
    {
        if ((*it)->SenderID == id)
        {
            if (dest.m_Messages.empty())
                SetEvent(dest.m_EmptyEvent);
            dest.m_Messages.push_back(*it);
            it = m_Messages.erase(it);
        }
        else
        {
            ++it;
        }
    }
    LeaveCriticalSection(&m_Cs);
    LeaveCriticalSection(&dest.m_Cs);
}

// Moves every message from other into this list, then clears other and resets its event. other
// is locked first, then this.
// retail: CopyList
// Retail: 0x065c44e0
void CDPMsgList::MoveList(CDPMsgList& other)
{
    EnterCriticalSection(&other.m_Cs);
    EnterCriticalSection(&m_Cs);
    for (std::list<CDPMessage*>::iterator it = other.m_Messages.begin(); it != other.m_Messages.end(); ++it)
    {
        CDPMessage* message = *it;
        if (m_Messages.empty())
            SetEvent(m_EmptyEvent);
        m_Messages.push_back(message);
    }
    other.m_Messages.clear();
    ResetEvent(other.m_EmptyEvent);
    LeaveCriticalSection(&m_Cs);
    LeaveCriticalSection(&other.m_Cs);
}
