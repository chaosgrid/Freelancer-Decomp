// Loading of the DLLs the server hosts: the client interface DLL (GetClientInterface and
// GetChatClientInterface), and the controller DLLs (Content.dll) with the controller list, the
// heartbeat walk and message dispatch behind pub::Controller and pub::DLL_LoadLibrary.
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
#include <cstdlib>     // rand, wcstombs
#include "Server/IServerImpl.h"   // IServerImpl, Server
#include "Common/INIReader.h"
#include "Server/Controller.h"
#include "Content/Content.h"   // IDLL, CreateInstance / DestroyInstance (controller DLL entry points)
#include <cstddef>

// Variables local to this file.
namespace
{
    IClient* g_LoadedClientInterface = nullptr;          // .data:06d8f620

    IChatClient* g_LoadedChatClientInterface = nullptr;  // .data:06d8f624

    // Retail keeps TWO pairs of client-interface pointers:
    //   .data:06d8f618  HMODULE of the client DLL (FUN_06d43340 / FUN_06d43390)
    //   .data:06d8f620  IClient*     as loaded
    //   .data:06d8f624  IChatClient* as loaded
    //   .data:06d8fb14  IClient*     live, used by every caller; zeroed by Shutdown
    //   .data:06d8fb18  IChatClient* live, used by every caller; never zeroed
    // Startup copies the loaded pair into the live pair through FUN_06d433d0 /
    // FUN_06d433c0; FreeClientDll clears only the loaded pair.
    HMODULE g_ClientDll = nullptr;
} // namespace

    // Retail IServerImpl is twelve bytes and holds no player storage: IServer vptr at +0,
    // IChatServer vptr at +4, one dword (Field_0x8, IServerImpl.h) at +8 (ctor
    // .text:06cef560; copy ctor 06cef580 and operator= 06cef5b0 copy that dword; `Server`,
    // ordinal 524, .data:06d8facc). The player table is the exported global `Players`.

// FUN_06d43340. Retail keeps the module even when LoadLibraryA fails, and on success calls
// BOTH GetProcAddress results with no null test. Startup ignores the return value.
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

// FUN_06d43390. Only the LOADED pair is cleared; Shutdown zeroes the live IClient, the
// live IChatClient is never zeroed in retail. Shutdown pushes an argument the body never
// reads, so the port takes none.
void Server_FreeClientDll() {
    if (!g_ClientDll)
        return;
    FreeLibrary(g_ClientDll);
    g_ClientDll = nullptr;
    g_LoadedClientInterface = nullptr;
    g_LoadedChatClientInterface = nullptr;
}

// FUN_06d433c0; sole caller Startup.
IChatClient* Server_GetLoadedChatClientInterface() {
    return g_LoadedChatClientInterface;
}

// FUN_06d433d0; sole caller Startup.
IClient* Server_GetLoadedClientInterface() {
    return g_LoadedClientInterface;
}

// .data:06d8f650 / 06d8f654 -- a TString<0x104> {length, chars}: the `path` value of the
// [Initial SP/MP DLLs] section, seeded empty by the static initializer 0x06d43410.
// pub::DLL_LoadLibrary (below) reads it as the directory for every relative
// controller DLL name, so it keeps its value for the rest of the session.
unsigned int g_DllPathLength = 0;

char g_DllPath[0x104] = {0};

// Controller / timer / physics infrastructure.

// Controller node, 0x20 bytes.
struct ControllerNode {
    ControllerNode* Prev;        // +0x00
    ControllerNode* Next;        // +0x04
    IDLL* InterfacePtr;           // +0x08  CreateInstance result (Content.dll's IDLL)
    HMODULE ModuleHandle;         // +0x0C
    float HeartbeatPeriod;        // +0x10  seconds between Heartbeat messages; < 0 = none
    float HeartbeatAccum;         // +0x14  time accumulated towards the next one
    unsigned int Flid;            // +0x18  unique controller ID
    unsigned int Priority;        // +0x1C  sort order
};

// Helpers local to this file.
namespace
{
    ControllerNode g_ControllerListSentinel = { &g_ControllerListSentinel, &g_ControllerListSentinel, nullptr, nullptr, 0, 0, 0, 0 };

    ControllerNode g_DeferredListSentinel = { &g_DeferredListSentinel, &g_DeferredListSentinel, nullptr, nullptr, 0, 0, 0, 0 };

    // FUN_06d43600: the ACTIVE list (DAT_06d8f644), then the DEFERRED-create list
    // (DAT_06d8f638), so a controller created during a broadcast is already addressable.
    // Retail returns &node+8 (the record); the port returns the node.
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

    unsigned int g_DeferredCount = 0;         // DAT_06d8f63c

    unsigned int g_ControllerCount = 0;       // DAT_06d8f648

    void ListRemove(ControllerNode* node) {
        node->Prev->Next = node->Next;
        node->Next->Prev = node->Prev;
        node->Prev = node;
        node->Next = node;
    }

    // Deferred-create drain, shared by the heartbeat walk and by the broadcast arm of
    // Server_ControllerDispatch (retail inlines it in both places).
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

    // Retail DAT_06d8f628/62c/630: a std::list of POINTERS to active-list nodes (0xc-byte
    // list nodes, ctor 0x06d43560 / dtor 0x06d435a0). pub::Controller::Destroy only queues
    // here; the heartbeat walk (FUN_06d43680) does the real teardown next tick.
    std::list<ControllerNode*> g_DestroyPending;

    unsigned int g_ReentrancyGuard = 0;       // DAT_06d8f764
} // namespace

typedef decltype(&DestroyInstance) ControllerDestroyInstanceFn;

// pub::Controller::_SendMessage's dispatch core -- retail 0x06d44080. FUN_06d43650
// (Server_SendMessage) only forwards with Flid 0. A zero (masked) Flid broadcasts to every
// controller under the re-entrancy guard (DAT_06d8f764), draining the deferred-create
// queue when it drops back to zero; otherwise the target is looked up (-2 when missing).
// The interface is Content.dll's IDLL (Content.h); slot 0, IDLL::HandleMessage, is the
// only entry point Server.dll calls on it. Teardown goes through DestroyInstance, never
// slot 1 (the destructor).

// Helpers local to this file.
namespace
{
    void Server_ControllerDrainDeferred();
} // namespace

// FUN_06d43680 (cdecl): the controller heartbeat walk, called every ElapseTime and once by
// the cleanup. First the queued Destroys are torn down (GetModuleFileNameA's result
// unused), then, under the re-entrancy guard, every node with a period >= 0 accumulates dt
// and gets 0x20 Heartbeat with the whole periods elapsed.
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

// FUN_06d43820 -- is this Flid a live or pending controller. Sole caller:
// pub::SpaceObj::Create, passing &ShipInfo, whose first dword is therefore the Flid.
extern "C" bool __cdecl Server_ControllerExists(const unsigned int& flid) {
    return Server_ControllerFind(flid) != nullptr;
}

// Controller DLL entry points CreateInstance(Flid, Name, Parms) and
// DestroyInstance(Interface), both cdecl. Retail resolves them with GetProcAddress; the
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

// pub::Controller::Create -- retail 0x06d43ce0 (ordinal 85), cdecl. A failed
// DLL_LoadLibrary FDUMPs and carries on. During a broadcast the record goes to the
// DEFERRED list, else into the ACTIVE list before the first node with priority >= this one
// (signed). GetModuleFileNameA's result is unused. Neither GetProcAddress result is tested
// before the call; a null instance is destroyed, unloaded and unlinked, returning 0.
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

// FUN_06d43840 (cdecl). Startup passes the INI path. The priority word is looked up in
// the 5-row table at .data:06d8d080 (char[16] name, int value). No match leaves the
// priority holding whatever it held before: the previous row's priority, or
// uninitialised stack for the first row; the port starts it at 0 (HIGHEST).
void Server_LoadInitialDlls(const char* iniPath) {
    struct PriorityRow { const char* Name; unsigned int Value; };
    static const PriorityRow priorityTable[5] = {
        { "HIGHEST", 0 }, { "ABOVE_NORMAL", 1 }, { "NORMAL", 2 },
        { "BELOW_NORMAL", 3 }, { "LOWEST", 4 },
    };
    // FUN_06d03cf0: copy min(strlen, Size-1) chars, terminate, return the length. Its
    // null arm is inlined by every caller here.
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

// Neither arm tests the record's interface pointer before calling it.
extern "C" int __cdecl Server_ControllerDispatch(unsigned int flid, pub::Controller::Message msgID,
                                                 const void* msgData) {
    RefreshLoadingProgress();
    if ((flid & 0x3fffffff) == 0) {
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

// pub::Controller::Destroy -- retail 0x06d43f70 (ordinal 103), cdecl. Queues every ACTIVE
// node with that Flid and broadcasts 0x0c. Nothing is unlinked or unloaded here -- that
// happens at the top of the next heartbeat walk (FUN_06d43680), so a broadcast in progress
// never sees a freed node. The deferred-create list is not searched.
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

// FUN_06d43c00, called by Shutdown: sort the active list by Flid (FUN_06d441c0, unsigned,
// stable), Destroy every controller from the LAST node back, then one heartbeat walk with
// 0.0 tears down everything Destroy just queued. The deferred-create list is left alone.
void Server_ControllerCleanup() {
    // FUN_06d441c0: stable ascending sort by Flid. A stable insertion into a fresh
    // chain gives the same order as the retail merge sort.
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

// pub::DLL_LoadLibrary -- retail 0x06d43c40 (ordinal 93). A relative path is resolved
// against the [Initial * DLLs] `path` (g_DllPath, DAT_06d8f654).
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

// pub::Controller::SetHeartbeatInterval's body -- retail 0x06d44030: node+0x10 = Interval
// (the period, also the gate: the heartbeat walk FUN_06d43680 runs it when >= 0.0), node+0x14
// = rand() / 32768 * Interval, so freshly configured controllers do not all fire on the
// same frame; -2 when not found.
extern "C" int __cdecl Server_ControllerSetHeartbeat(unsigned int flid, float interval) {
    ControllerNode* node = Server_ControllerFind(flid);
    if (node == nullptr) return -2;
    node->HeartbeatPeriod = interval;
    node->HeartbeatAccum = (float)rand() * (1.0f / 32768.0f) * interval;
    return 0;
}

namespace pub {
namespace Controller {

// pub::Controller::SetHeartbeatInterval -- retail 0x06d44030. Sets the controller node's
// interval (+0x10) and a random phase (+0x14) = rand() * 2^-15 * Interval; -2 when the
// node is not found. No controller message is sent.
SERVER_API int __cdecl SetHeartbeatInterval(const unsigned int& flid, float interval) {
    return Server_ControllerSetHeartbeat(flid, interval);
}

// pub::Controller::_SendMessage -- retail 0x06d44080. Flid 0 is the broadcast arm, the one
// FUN_06d43650 (every bare "send message N" in Server.dll) uses.
SERVER_API int __cdecl _SendMessage(const unsigned int& flid, Message msgID, const void* msgData) {
    return Server_ControllerDispatch(flid, msgID, msgData);
}

} // namespace Controller
} // namespace pub
