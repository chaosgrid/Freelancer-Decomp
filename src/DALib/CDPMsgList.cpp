// Thread-safe queue of network messages: a critical section around a list, plus an event that
// is signalled while the list holds messages.
//
// Class CDPMsgList is declared in dalib_net.h; CDPClient, CDPServer and CDPClientProxy use it.
//
// Retail: DALib.dll, class CDPMsgList.

#include "dalib_net.h"

// Retail DALib.dll.c CDPMsgList::CDPMsgList(void) @ 0x41f0.
CDPMsgList::CDPMsgList()
{
    InitializeCriticalSection(&m_Cs);
    m_EmptyEvent = CreateEventA(nullptr, TRUE, FALSE, nullptr);
}

// Copy ctor @ 0x2c70 / operator= @ 0x2d20 are the compiler's memberwise members (implicit): they
// copy the list, then the CRITICAL_SECTION bitwise, then the event handle.

// Retail DALib.dll.c CDPMsgList::~CDPMsgList(void) @ 0x4240.
CDPMsgList::~CDPMsgList()
{
    DeleteCriticalSection(&m_Cs);
    CloseHandle(m_EmptyEvent);
    m_Messages.clear();
}

// Retail .text:065c4300 (m_Cs at +0x10).
void CDPMsgList::Lock()
{
    EnterCriticalSection(&m_Cs);
}

// Retail .text:065c4310.
void CDPMsgList::Unlock()
{
    LeaveCriticalSection(&m_Cs);
}

// Retail .text:065c45a0 (m_EmptyEvent at +0x28).
void CDPMsgList::WaitForMsg(unsigned long timeoutMs)
{
    WaitForSingleObject(m_EmptyEvent, timeoutMs);
}

// Retail .text:065c45c0.
void CDPMsgList::SetEmptyEvent()
{
    SetEvent(m_EmptyEvent);
}

// Retail DALib.dll.c CDPMsgList::Add(CDPMessage*) @ 0x4320.
void CDPMsgList::Add(CDPMessage* message)
{
    EnterCriticalSection(&m_Cs);
    if (m_Messages.empty())
        SetEvent(m_EmptyEvent);
    m_Messages.push_back(message);
    LeaveCriticalSection(&m_Cs);
}

// Retail DALib.dll.c CDPMsgList::GetNextMsg(void) @ 0x4390.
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

// Retail DALib.dll.c CDPMsgList::PeekNextMsg(void) @ 0x43f0.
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
void CDPMsgList::ExtractMsgs(unsigned long id, CDPMsgList& dest)
{
    EnterCriticalSection(&dest.m_Cs);
    EnterCriticalSection(&m_Cs);
    for (std::list<CDPMessage*>::iterator it = m_Messages.begin(); it != m_Messages.end();)
    {
        if ((*it)->m_SenderID == id)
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

// Retail DALib.dll.c CDPMsgList::CopyList(CDPMsgList&) @ 0x44e0: despite the name, this moves
// every message from other into this list (not a copy), then clears other and resets its event.
// Retail locks other first then this.
void CDPMsgList::CopyList(CDPMsgList& other)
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
