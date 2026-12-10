// Loading of the DLLs the server hosts: the client interface DLL (GetClientInterface and
// GetChatClientInterface), and the controller DLLs (Content.dll) with the controller list, the
// heartbeat walk and message dispatch behind pub::Controller and pub::DLLLoadLibrary.
//
// Retail: Server.dll, Server\dlls.cpp.

#include "Server/Pub.h"
#include "Common/FLIDMaker.h"
#include "Common/Archetype.h"
#include "Common/Reputation.h"
#include "Common/IObjDB.h"
#include "Common/Object.h"
#include "Server/Exports.h"
#include "Server/SpaceObjInfo.h"
#include "Common/PhySys.h"
#include "Common/CmnMisc.h"
#include "RPC/IClient.h"
#include "Common/AsteroidSystem.h"
#include "ServerInternal.h"
#include <windows.h>
#include <cmath>
#include <cstring>
#include <list>
#include <cstdlib>
#include "Server/IServerImpl.h"
#include "Common/INIReader.h"
#include "Server/Controller.h"
#include "Content/Content.h"   // IDLL, CreateInstance / DestroyInstance (controller DLL entry points)
#include <cstddef>

// Variables local to this file.
namespace
{
    IClient* g_LoadedClientInterface = nullptr;

    IChatClient* g_LoadedChatClientInterface = nullptr;

    // There are TWO pairs of client-interface pointers: the pair as loaded from the
    // client DLL (here), and the live pair every caller uses. Startup copies the loaded
    // pair into the live pair; Server_FreeClientDll clears only the loaded pair. Shutdown
    // zeroes the live IClient and never the live IChatClient.
    HMODULE g_ClientDll = nullptr;
} // namespace

    // IServerImpl holds no player storage: besides its two interfaces it has one dword
    // (Field_0x8, IServerImpl.h), which the copy constructor and operator= copy. The player
    // table is the exported global g_Players.

// The module handle is stored even when LoadLibraryA fails, and on success BOTH
// GetProcAddress results are called with no null test. Startup ignores the return value.
// Retail: 0x06d43340
IClient* Server_LoadClientDll(const char* modulePath) {
    g_ClientDll = LoadLibraryA(modulePath);
    if (!g_ClientDll)
        return g_LoadedClientInterface;
    typedef IClient* (__cdecl *GetClientInterfaceFn)();
    typedef IChatClient* (__cdecl *GetChatClientInterfaceFn)();
    GetClientInterfaceFn pfn = (GetClientInterfaceFn)GetProcAddress(g_ClientDll, "GetClientInterface");
    g_LoadedClientInterface = pfn();
    GetChatClientInterfaceFn pfn2 = (GetChatClientInterfaceFn)GetProcAddress(g_ClientDll, "GetChatClientInterface");
    g_LoadedChatClientInterface = pfn2();
    return g_LoadedClientInterface;
}

// Only the LOADED pair is cleared; Shutdown zeroes the live IClient, and the
// live IChatClient is never zeroed. In the original Shutdown pushes an argument the body
// never reads; here the function takes none.
// Retail: 0x06d43390
void Server_FreeClientDll() {
    if (!g_ClientDll)
        return;
    FreeLibrary(g_ClientDll);
    g_ClientDll = nullptr;
    g_LoadedClientInterface = nullptr;
    g_LoadedChatClientInterface = nullptr;
}

// Sole caller Startup.
// Retail: 0x06d433c0
IChatClient* Server_GetLoadedChatClientInterface() {
    return g_LoadedChatClientInterface;
}

// Sole caller Startup.
// Retail: 0x06d433d0
IClient* Server_GetLoadedClientInterface() {
    return g_LoadedClientInterface;
}

// A length and up to 0x104 chars: the `path` value of the [Initial SP/MP DLLs] section,
// empty until it is read. pub::DLLLoadLibrary (below) reads it as the directory for every relative
// controller DLL name, so it keeps its value for the rest of the session.
unsigned int g_DllPathLength = 0;

char g_DllPath[0x104] = {0};

// Controller / timer / physics infrastructure.

// One loaded controller instance, linked into the active or the deferred-create list.
struct ControllerNode {
    ControllerNode* Prev;
    ControllerNode* Next;
    IDLL* InterfacePtr;           // CreateInstance result (Content.dll's IDLL)
    HMODULE ModuleHandle;
    float HeartbeatPeriod;        // seconds between Heartbeat messages; < 0 = none
    float HeartbeatAccum;         // time accumulated towards the next one
    unsigned int Flid;            // unique controller ID
    unsigned int Priority;        // sort order
};

// Helpers local to this file.
namespace
{
    ControllerNode g_ControllerListSentinel = { &g_ControllerListSentinel, &g_ControllerListSentinel, nullptr, nullptr, 0, 0, 0, 0 };

    ControllerNode g_DeferredListSentinel = { &g_DeferredListSentinel, &g_DeferredListSentinel, nullptr, nullptr, 0, 0, 0, 0 };

    // Searches the ACTIVE list, then the DEFERRED-create list, so a controller created
    // during a broadcast is already addressable. The original returns the record inside
    // the node; here the node itself.
    // Retail: 0x06d43600
    ControllerNode* Server_ControllerFind(unsigned int flid) {
        ControllerNode* node = g_ControllerListSentinel.Next;
        while (node != &g_ControllerListSentinel) {
            if (node->Flid == flid) return node;
            node = node->Next;
        }
        node = g_DeferredListSentinel.Next;
        while (node != &g_DeferredListSentinel) {
            if (node->Flid == flid) return node;
            node = node->Next;
        }
        return nullptr;
    }

    unsigned int g_DeferredCount = 0;

    unsigned int g_ControllerCount = 0;

    void ListRemove(ControllerNode* node) {
        node->Prev->Next = node->Next;
        node->Next->Prev = node->Prev;
        node->Prev = node;
        node->Next = node;
    }

    // Deferred-create drain, shared by the heartbeat walk and by the broadcast arm of
    // Server_ControllerDispatch (the original inlines it in both places).
    void Server_ControllerDrainDeferred() {
        ControllerNode* cur = g_DeferredListSentinel.Next;
        while (cur != &g_DeferredListSentinel) {
            ControllerNode* next = cur->Next;
            ListRemove(cur);
            g_DeferredCount--;
            ControllerNode* insertCur = g_ControllerListSentinel.Next;
            while (insertCur != &g_ControllerListSentinel) {
                if (cur->Priority <= insertCur->Priority) break;
                insertCur = insertCur->Next;
            }
            cur->Next = insertCur;
            cur->Prev = insertCur->Prev;
            insertCur->Prev->Next = cur;
            insertCur->Prev = cur;
            g_ControllerCount++;
            cur = next;
        }
    }

    // POINTERS to active-list nodes. pub::Controller::Destroy only queues here; the
    // heartbeat walk (Server_TimerTick) does the real teardown next tick.
    std::list<ControllerNode*> g_DestroyPending;

    unsigned int g_ReentrancyGuard = 0;
} // namespace

typedef decltype(&DestroyInstance) ControllerDestroyInstanceFn;

// Helpers local to this file.
namespace
{
    void Server_ControllerDrainDeferred();
} // namespace

// The controller heartbeat walk, called every ElapseTime and once by
// the cleanup. First the queued Destroys are torn down (GetModuleFileNameA's result
// unused), then, under the re-entrancy guard, every node with a period >= 0 accumulates dt
// and gets a HEARTBEAT message with the whole periods elapsed.
// Retail: 0x06d43680
void Server_TimerTick(float dt) {
    for (std::list<ControllerNode*>::iterator it = g_DestroyPending.begin();
         it != g_DestroyPending.end(); ++it) {
        ControllerNode* node = *it;
        ControllerDestroyInstanceFn DestroyInstance =
            (ControllerDestroyInstanceFn)GetProcAddress(node->ModuleHandle, "DestroyInstance");
        DestroyInstance(node->InterfacePtr);
        char moduleName[0x104];
        GetModuleFileNameA(node->ModuleHandle, moduleName, 0x104);
        FreeLibrary(node->ModuleHandle);
        ListRemove(node);
        free(node);
        g_ControllerCount--;
    }
    g_DestroyPending.clear();

    g_ReentrancyGuard++;
    ControllerNode* cur = g_ControllerListSentinel.Next;
    while (cur != &g_ControllerListSentinel) {
        if (cur->HeartbeatPeriod >= 0.0f) {
            // x87: the compare and the divide use the unrounded sum; only the store is
            // rounded.
            const double sum = (double)dt + (double)cur->HeartbeatAccum;
            cur->HeartbeatAccum = (float)sum;
            const double period = (double)cur->HeartbeatPeriod;
            if (sum >= period) {
                float wrapTime = (float)(floor(sum / period) * period);
                cur->InterfacePtr->HandleMessage(pub::Controller::Message::HEARTBEAT, &wrapTime);
                cur->HeartbeatAccum = cur->HeartbeatAccum - wrapTime;
            }
        }
        cur = cur->Next;
    }
    g_ReentrancyGuard--;
    if (g_ReentrancyGuard == 0)
        Server_ControllerDrainDeferred();
}

// Whether this flid is a live or pending controller. Sole caller: pub::SpaceObj::Create,
// which passes its ship info, whose first member is the flid.
// Retail: 0x06d43820
extern "C" bool __cdecl Server_ControllerExists(const unsigned int& flid) {
    return Server_ControllerFind(flid) != nullptr;
}

// Controller DLL entry points CreateInstance(Flid, Name, Parms) and
// DestroyInstance(Interface). They are resolved with GetProcAddress; the
// only controller DLL ever named is Content.dll, so the pointer types come from Content.h.
typedef decltype(&CreateInstance) ControllerCreateInstanceFn;

// Helpers local to this file.
namespace
{
    // Linked list helpers
    void ListInsertBefore(ControllerNode* sentinel, ControllerNode* node) {
        node->Next = sentinel;
        node->Prev = sentinel->Prev;
        sentinel->Prev->Next = node;
        sentinel->Prev = node;
    }
} // namespace

// The body of pub::Controller::Create. A failed DLLLoadLibrary FDUMPs and carries on.
// During a broadcast the record goes to the DEFERRED list, else into the ACTIVE list before
// the first node with priority >= this one (signed). GetModuleFileNameA's result is unused.
// Neither GetProcAddress result is tested before the call; a null instance is destroyed,
// unloaded and unlinked, returning 0.
// Retail: 0x06d43ce0
unsigned int Server_ControllerCreate(const char* dllPath, const char* instanceName,
                                             void* parms, unsigned int priority) {
    unsigned int flid = FLIDMaker::GetInstance()->AllocateObjectID();
    if (flid == 0) return 0;

    HMODULE mod = pub::DLLLoadLibrary(dllPath);
    if (mod == nullptr) {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: failed create DLL instance '%s' (make sure file exists)\n",
              "E:\\FL\\Scratch\\Source\\Server\\dlls.cpp", 0xa7, dllPath);
    }

    ControllerNode* node = static_cast<ControllerNode*>(malloc(sizeof(ControllerNode)));
    node->InterfacePtr = nullptr;
    node->ModuleHandle = mod;
    node->HeartbeatAccum = 0.0f;
    node->HeartbeatPeriod = -1.0f;
    node->Flid = flid;
    node->Priority = priority;

    const bool deferred = (g_ReentrancyGuard != 0);
    if (deferred) {
        ListInsertBefore(&g_DeferredListSentinel, node);
        g_DeferredCount++;
    } else {
        ControllerNode* cur = g_ControllerListSentinel.Next;
        while (cur != &g_ControllerListSentinel) {
            if ((int)cur->Priority >= (int)priority) break;
            cur = cur->Next;
        }
        ListInsertBefore(cur, node);
        g_ControllerCount++;
    }

    RefreshLoadingProgress();
    char moduleName[0x104];
    GetModuleFileNameA(node->ModuleHandle, moduleName, 0x104);
    ControllerCreateInstanceFn CreateInstance =
        (ControllerCreateInstanceFn)GetProcAddress(node->ModuleHandle, "CreateInstance");
    node->InterfacePtr = CreateInstance(flid, instanceName, parms);
    if (node->InterfacePtr != nullptr) return flid;

    ControllerDestroyInstanceFn DestroyInstance =
        (ControllerDestroyInstanceFn)GetProcAddress(node->ModuleHandle, "DestroyInstance");
    DestroyInstance(node->InterfacePtr);
    GetModuleFileNameA(node->ModuleHandle, moduleName, 0x104);
    FreeLibrary(node->ModuleHandle);
    ListRemove(node);
    if (deferred) g_DeferredCount--;
    else g_ControllerCount--;
    free(node);
    return 0;
}

// Startup passes the INI path. The priority word is looked up in the 5-row name/value
// table. No match leaves the priority holding whatever it held before: the previous row's
// priority, or for the first row an uninitialised local in the original; here it starts
// at 0 (HIGHEST).
// Retail: 0x06d43840
void Server_LoadInitialDlls(const char* iniPath) {
    struct PriorityRow { const char* Name; unsigned int Value; };
    static const PriorityRow priorityTable[5] = {
        { "HIGHEST", 0 }, { "ABOVE_NORMAL", 1 }, { "NORMAL", 2 },
        { "BELOW_NORMAL", 3 }, { "LOWEST", 4 },
    };
    // Copies min(strlen, size-1) chars, terminates, returns the length. Every caller here
    // tests for a null source itself.
    struct Bounded {
        static unsigned int Copy(char* dst, unsigned int size, const char* src) {
            unsigned int len = (unsigned int)strlen(src);
            if (!(len < size)) len = size - 1;
            memcpy(dst, src, len);
            dst[len] = '\0';
            return len;
        }
    };

    INIReader reader;
    unsigned int priority = 0;
    if (!reader.Open(iniPath, false) || !reader.ReadHeader())
        return;
    do {
        RefreshLoadingProgress();
        if (((reader.IsHeader("Initial SP DLLs") && SinglePlayer()) ||
             (reader.IsHeader("Initial MP DLLs") && !SinglePlayer())) &&
            reader.ReadValue()) {
            do {
                if (reader.IsValue("path")) {
                    const char* pathValue = reader.GetValueString();
                    if (pathValue == nullptr) {
                        g_DllPathLength = 0;
                        g_DllPath[0] = '\0';
                    } else {
                        g_DllPathLength = Bounded::Copy(g_DllPath, sizeof(g_DllPath), pathValue);
                    }
                } else if (reader.IsValue("DLL")) {
                    char dllName[0x104];
                    char interfaceName[0x104];
                    char priorityName[0x20];
                    const char* value = reader.GetValueString(0);
                    dllName[0] = '\0';
                    if (value != nullptr) Bounded::Copy(dllName, sizeof(dllName), value);
                    value = reader.GetValueString(1);
                    interfaceName[0] = '\0';
                    if (value != nullptr) Bounded::Copy(interfaceName, sizeof(interfaceName), value);
                    value = reader.GetValueString(2);
                    priorityName[0] = '\0';
                    if (value != nullptr) Bounded::Copy(priorityName, sizeof(priorityName), value);
                    for (unsigned int row = 0; row < 5; ++row) {
                        if (_stricmp(priorityTable[row].Name, priorityName) == 0) {
                            priority = priorityTable[row].Value;
                            break;
                        }
                    }
                    Server_ControllerCreate(dllName, interfaceName, nullptr, priority);
                }
            } while (reader.ReadValue());
        }
    } while (reader.ReadHeader());
}

// The dispatch core behind pub::Controller::_SendMessage. The original's internal "send
// message N" helper forwards here with flid 0; in this code its callers call this directly.
// A zero (masked) flid broadcasts to every controller under the re-entrancy guard, draining
// the deferred-create queue when it drops back to zero; otherwise the target is looked up
// (-2 when missing). Neither arm tests the record's interface pointer before calling it.
// IDLL::HandleMessage is the only entry point Server.dll calls on Content.dll's IDLL;
// teardown goes through DestroyInstance, never the destructor.
// Retail: 0x06d44080
extern "C" int __cdecl Server_ControllerDispatch(unsigned int flid, pub::Controller::Message msgID,
                                                 const void* msgData) {
    RefreshLoadingProgress();
    if ((flid & FLIDMaker::ID_VALUE_MASK) == 0) {
        g_ReentrancyGuard++;
        ControllerNode* cur = g_ControllerListSentinel.Next;
        while (cur != &g_ControllerListSentinel) {
            cur->InterfacePtr->HandleMessage(msgID, msgData);
            cur = cur->Next;
        }
        g_ReentrancyGuard--;
        if (g_ReentrancyGuard == 0)
            Server_ControllerDrainDeferred();
        return 0;
    }
    ControllerNode* node = Server_ControllerFind(flid);
    if (node == nullptr) return -2;
    node->InterfacePtr->HandleMessage(msgID, msgData);
    return 0;
}

// The body of pub::Controller::Destroy. Queues every ACTIVE node with that flid and
// broadcasts CONTROLLER_DESTROYED. Nothing is unlinked or unloaded here -- that happens at
// the top of the next heartbeat walk (Server_TimerTick), so a broadcast in progress never
// sees a freed node. The deferred-create list is not searched.
// Retail: 0x06d43f70
void Server_ControllerDestroy(unsigned int flid) {
    for (std::list<ControllerNode*>::iterator it = g_DestroyPending.begin();
         it != g_DestroyPending.end(); ++it) {
        if ((*it)->Flid == flid) return;
    }
    ControllerNode* cur = g_ControllerListSentinel.Next;
    while (cur != &g_ControllerListSentinel) {
        if (cur->Flid == flid) {
            g_DestroyPending.push_back(cur);
            unsigned int destroyedFlid = cur->Flid;
            Server_ControllerDispatch(0, pub::Controller::Message::CONTROLLER_DESTROYED, &destroyedFlid);
        }
        cur = cur->Next;
    }
}

// Called by Shutdown: sorts the active list by flid (unsigned, stable), destroys every
// controller from the LAST node back, then one heartbeat walk with 0.0 tears down
// everything Destroy just queued. The deferred-create list is left alone.
// Retail: 0x06d43c00
void Server_ControllerCleanup() {
    // Stable ascending sort by flid. A stable insertion into a fresh chain gives the
    // same order as the original's merge sort.
    if (g_ControllerListSentinel.Next != &g_ControllerListSentinel) {
        ControllerNode* pending = g_ControllerListSentinel.Next;
        g_ControllerListSentinel.Prev->Next = nullptr;
        g_ControllerListSentinel.Next = &g_ControllerListSentinel;
        g_ControllerListSentinel.Prev = &g_ControllerListSentinel;
        while (pending != nullptr) {
            ControllerNode* nextPending = pending->Next;
            ControllerNode* before = g_ControllerListSentinel.Prev;
            while (before != &g_ControllerListSentinel && pending->Flid < before->Flid)
                before = before->Prev;
            ListInsertBefore(before->Next, pending);
            pending = nextPending;
        }
    }

    ControllerNode* cur = &g_ControllerListSentinel;
    if (cur != cur->Next) {
        do {
            Server_ControllerDestroy(cur->Prev->Flid);
            cur = cur->Prev;
        } while (cur != g_ControllerListSentinel.Next);
    }
    Server_TimerTick(0.0f);
}

namespace pub {

// A relative path is resolved against the [Initial * DLLs] `path` (g_DllPath).
// Retail: 0x06d43c40
SERVER_API HINSTANCE __cdecl DLLLoadLibrary(const char* dllPath) {
    char fullPath[0x104];
    if (dllPath[0] == '\\' || dllPath[1] == ':') {
        strcpy(fullPath, dllPath);
    } else {
        char joined[0x104];
        _makepath(joined, nullptr, g_DllPath, dllPath, nullptr);
        _fullpath(fullPath, joined, 0x104);
    }
    HMODULE module = LoadLibraryA(fullPath);
    if (module == nullptr) {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: failed to load mission DLL '%s'\n",
              "E:\\FL\\Scratch\\Source\\Server\\dlls.cpp", 0x1de, fullPath);
    }
    return module;
}

// ===========================================================================
// pub::Controller exports
// ===========================================================================

namespace Controller {

SERVER_API unsigned int __cdecl Create(const char* dllPath, const char* instanceName,
                            const CCreateParms* createParms, Priority priority) {
    return Server_ControllerCreate(dllPath, instanceName, (void*)createParms, (unsigned int)priority);
}

SERVER_API void __cdecl Destroy(unsigned int flid) {
    Server_ControllerDestroy(flid);
}

} // namespace Controller
} // namespace pub

// The body of pub::Controller::SetHeartbeatInterval: HeartbeatPeriod = interval (also the
// gate: the heartbeat walk runs the node when it is >= 0.0), HeartbeatAccum =
// rand() / 32768 * interval, so freshly configured controllers do not all fire on the
// same frame; -2 when not found.
// Retail: 0x06d44030
extern "C" int __cdecl Server_ControllerSetHeartbeat(unsigned int flid, float interval) {
    ControllerNode* node = Server_ControllerFind(flid);
    if (node == nullptr) return -2;
    node->HeartbeatPeriod = interval;
    node->HeartbeatAccum = (float)rand() * (1.0f / 32768.0f) * interval;
    return 0;
}

namespace pub {
namespace Controller {

// Sets the controller node's interval and a random phase rand() * 2^-15 * interval; -2
// when the node is not found. No controller message is sent.
SERVER_API int __cdecl SetHeartbeatInterval(const unsigned int& flid, float interval) {
    return Server_ControllerSetHeartbeat(flid, interval);
}

// Flid 0 is the broadcast arm, the one every bare "send message N" in Server.dll uses.
SERVER_API int __cdecl _SendMessage(const unsigned int& flid, Message msgID, const void* msgData) {
    return Server_ControllerDispatch(flid, msgID, msgData);
}

} // namespace Controller
} // namespace pub
