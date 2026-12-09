// net_guard_test.cpp -- Proof of fl_probe's network guard, without the game.
//
// Loads fl_probe.dll (role guard_test), checks that the entry of every guarded ws2_32.dll
// function now jumps into the probe, and only then attempts name resolution of a made-up
// .invalid name and of documentation addresses, and sends and connects to 192.0.2.1
// (TEST-NET-1), [2001:db8::1], broadcast and multicast: through ws2_32.dll directly, through
// wsock32.dll and through DirectPlay (dpnet.dll). Each attempt has to fail with the guard's error,
// and a socket whose send was refused has to stay unbound (the system never saw a send).
// Loopback traffic and traffic to this machine's own address are sent and received to show that
// they pass; a send to the own subnet's broadcast address has to be refused. Every check prints
// one line; the exit code is 0 when all hold, 1 when one fails, 2 when the entry check fails
// (nothing is attempted then).
//
// Multicast sends use time-to-live 0 on the loopback interface, and the broadcast send has no
// SO_BROADCAST, so even an attempt the guard missed would not reach another host. DirectPlay's
// broadcast enumeration runs only after the log shows a refused call from dpnet.dll.
//
// Usage: net_guard_test.exe <fl_probe.dll>   (FL_PROBE_LOG names the probe log)

#define _WINSOCK_DEPRECATED_NO_WARNINGS
#include <winsock2.h>
#include <ws2tcpip.h>
#include <mswsock.h>
#include <windows.h>
#include <iphlpapi.h>
#include <objbase.h>

#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#pragma comment(lib, "iphlpapi.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "ws2_32.lib")

namespace {

const char kInvalidName[] = "fl-probe-test.invalid";
const wchar_t kInvalidNameW[] = L"fl-probe-test.invalid";
const char kTestNet1[] = "192.0.2.1";
const char kDocumentationV6[] = "2001:db8::1";
const char kMulticastGroup[] = "239.255.42.99";
constexpr u_short kTestPort = 2302;
constexpr u_short kEnumPort = 6073;
// Winsock 1 option number of IP_ADD_MEMBERSHIP, which wsock32.dll translates.
constexpr int kWinsock1AddMembership = 5;

HMODULE g_Probe = nullptr;
int g_Failures = 0;

void Report(const char* name, bool ok, const std::string& detail) {
    std::printf("%-44s %s  %s\n", name, ok ? "ok  " : "FAIL", detail.c_str());
    if (!ok) {
        ++g_Failures;
    }
}

std::string ErrorText(int error) {
    return "error " + std::to_string(error);
}

bool InProbe(const void* address) {
    HMODULE mod = nullptr;
    return GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                                  GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                              static_cast<LPCSTR>(address), &mod) &&
           mod == g_Probe;
}

// Follows the jumps at a function entry: a long jump, or a short jump to a long jump in the
// padding before the entry.
const uint8_t* EntryDestination(const uint8_t* entry) {
    const uint8_t* at = entry;
    for (int hops = 0; hops < 3; ++hops) {
        if (at[0] == 0xE9) {
            int32_t rel = 0;
            std::memcpy(&rel, at + 1, sizeof(rel));
            at = at + 5 + rel;
        } else if (at[0] == 0xEB) {
            at = at + 2 + static_cast<int8_t>(at[1]);
        } else {
            break;
        }
    }
    return at;
}

bool CheckEntries() {
    static const char* const kGuarded[] = {
        "connect", "WSAConnect", "WSAConnectByNameA", "WSAConnectByNameW", "WSAConnectByList",
        "WSAJoinLeaf", "sendto", "WSASendTo", "WSASendMsg", "WSAIoctl", "setsockopt", "bind",
        "gethostbyname", "gethostbyaddr", "getaddrinfo", "GetAddrInfoW", "GetAddrInfoExA",
        "GetAddrInfoExW", "WSAAsyncGetHostByName", "WSAAsyncGetHostByAddr", "getnameinfo",
        "GetNameInfoW", "WSALookupServiceBeginA", "WSALookupServiceBeginW"};
    HMODULE ws2 = GetModuleHandleA("ws2_32.dll");
    bool all = ws2 != nullptr;
    for (const char* name : kGuarded) {
        const auto* entry = reinterpret_cast<const uint8_t*>(GetProcAddress(ws2, name));
        if (entry == nullptr) {
            Report((std::string("entry ") + name).c_str(), true, "not exported");
            continue;
        }
        const bool hooked = InProbe(EntryDestination(entry));
        char bytes[32];
        std::snprintf(bytes, sizeof(bytes), "%02x %02x %02x %02x %02x", entry[0], entry[1], entry[2],
                      entry[3], entry[4]);
        Report((std::string("entry ") + name).c_str(), hooked,
               std::string(hooked ? "jumps into fl_probe.dll" : "not hooked") + " (" + bytes + ")");
        all = all && hooked;
    }
    return all;
}

sockaddr_in Ipv4(const char* text, u_short port) {
    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_port = htons(port);
    inet_pton(AF_INET, text, &address.sin_addr);
    return address;
}

sockaddr_in6 Ipv6(const char* text, u_short port) {
    sockaddr_in6 address{};
    address.sin6_family = AF_INET6;
    address.sin6_port = htons(port);
    inet_pton(AF_INET6, text, &address.sin6_addr);
    return address;
}

sockaddr* AsSockaddr(void* address) {
    return static_cast<sockaddr*>(address);
}

// A refused send or connect fails with WSAEACCES and leaves the socket without a local address.
void ExpectRefused(const char* name, SOCKET s, int result, int error, bool unboundAfter = true) {
    std::string detail = "result " + std::to_string(result) + ", " + ErrorText(error);
    bool ok = result == SOCKET_ERROR && error == WSAEACCES;
    if (unboundAfter) {
        sockaddr_storage local{};
        int length = sizeof(local);
        const bool bound = getsockname(s, AsSockaddr(&local), &length) == 0;
        detail += bound ? ", socket bound" : ", socket unbound";
        ok = ok && !bound;
    }
    Report(name, ok, detail);
}

void ExpectNotFound(const char* name, bool failed, int error) {
    Report(name, failed && error == WSAHOST_NOT_FOUND, ErrorText(error));
}

void CheckResolution() {
    ADDRINFOA* result = nullptr;
    int rc = getaddrinfo(kInvalidName, "2302", nullptr, &result);
    ExpectNotFound("getaddrinfo fl-probe-test.invalid", rc != 0, rc);
    if (rc == 0) freeaddrinfo(result);

    rc = getaddrinfo(kTestNet1, "2302", nullptr, &result);
    ExpectNotFound("getaddrinfo 192.0.2.1", rc != 0, rc);
    if (rc == 0) freeaddrinfo(result);

    ADDRINFOW* resultW = nullptr;
    rc = GetAddrInfoW(kInvalidNameW, L"2302", nullptr, &resultW);
    ExpectNotFound("GetAddrInfoW fl-probe-test.invalid", rc != 0, rc);
    if (rc == 0) FreeAddrInfoW(resultW);

    ADDRINFOEXW* resultEx = nullptr;
    rc = GetAddrInfoExW(kInvalidNameW, L"2302", NS_ALL, nullptr, nullptr, &resultEx, nullptr, nullptr,
                        nullptr, nullptr);
    ExpectNotFound("GetAddrInfoExW fl-probe-test.invalid", rc != 0, rc);
    if (rc == 0) FreeAddrInfoExW(resultEx);

    hostent* host = gethostbyname(kInvalidName);
    ExpectNotFound("gethostbyname fl-probe-test.invalid", host == nullptr, WSAGetLastError());

    const in_addr testNet = Ipv4(kTestNet1, 0).sin_addr;
    host = gethostbyaddr(reinterpret_cast<const char*>(&testNet), sizeof(testNet), AF_INET);
    ExpectNotFound("gethostbyaddr 192.0.2.1", host == nullptr, WSAGetLastError());

    sockaddr_in testNetAddress = Ipv4(kTestNet1, kTestPort);
    char hostName[NI_MAXHOST] = {};
    rc = getnameinfo(AsSockaddr(&testNetAddress), sizeof(testNetAddress), hostName, sizeof(hostName),
                     nullptr, 0, NI_NAMEREQD);
    ExpectNotFound("getnameinfo 192.0.2.1", rc != 0, rc);

    HWND window = CreateWindowExA(0, "STATIC", "", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, nullptr, nullptr);
    std::vector<char> buffer(MAXGETHOSTSTRUCT);
    HANDLE task = WSAAsyncGetHostByName(window, WM_USER, kInvalidName, buffer.data(),
                                        static_cast<int>(buffer.size()));
    ExpectNotFound("WSAAsyncGetHostByName fl-probe-test.invalid", task == nullptr, WSAGetLastError());
    if (window != nullptr) DestroyWindow(window);

    SOCKET tcp = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    char service[] = "2302";
    BOOL connected = WSAConnectByNameA(tcp, kInvalidName, service, nullptr, nullptr, nullptr, nullptr,
                                       nullptr, nullptr);
    ExpectNotFound("WSAConnectByNameA fl-probe-test.invalid", !connected, WSAGetLastError());
    closesocket(tcp);

    // Allowed: localhost and loopback literals.
    rc = getaddrinfo("localhost", "2302", nullptr, &result);
    bool allLoopback = rc == 0;
    int count = 0;
    for (ADDRINFOA* it = result; rc == 0 && it != nullptr; it = it->ai_next) {
        ++count;
        if (it->ai_family == AF_INET) {
            allLoopback = allLoopback && (ntohl(reinterpret_cast<sockaddr_in*>(it->ai_addr)->sin_addr.s_addr) >> 24) == 127;
        } else if (it->ai_family == AF_INET6) {
            allLoopback = allLoopback && IN6_IS_ADDR_LOOPBACK(&reinterpret_cast<sockaddr_in6*>(it->ai_addr)->sin6_addr);
        }
    }
    Report("getaddrinfo localhost (allowed)", allLoopback,
           rc == 0 ? std::to_string(count) + " loopback addresses" : ErrorText(rc));
    if (rc == 0) freeaddrinfo(result);

    rc = getaddrinfo("127.0.0.1", "2302", nullptr, &result);
    Report("getaddrinfo 127.0.0.1 (allowed)", rc == 0, rc == 0 ? "resolved" : ErrorText(rc));
    if (rc == 0) freeaddrinfo(result);
}

template <typename Fn>
Fn ExtensionFunction(SOCKET s, GUID id) {
    Fn function = nullptr;
    DWORD bytes = 0;
    WSAIoctl(s, SIO_GET_EXTENSION_FUNCTION_POINTER, &id, sizeof(id), &function, sizeof(function), &bytes,
             nullptr, nullptr);
    return function;
}

void CheckSends() {
    char payload[] = "fl_probe network guard test";
    sockaddr_in testNet = Ipv4(kTestNet1, kTestPort);

    SOCKET udp = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    int rc = sendto(udp, payload, sizeof(payload), 0, AsSockaddr(&testNet), sizeof(testNet));
    ExpectRefused("sendto 192.0.2.1:2302", udp, rc, WSAGetLastError());
    closesocket(udp);

    udp = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    WSABUF buffer{sizeof(payload), payload};
    DWORD sent = 0;
    rc = WSASendTo(udp, &buffer, 1, &sent, 0, AsSockaddr(&testNet), sizeof(testNet), nullptr, nullptr);
    ExpectRefused("WSASendTo 192.0.2.1:2302", udp, rc, WSAGetLastError());
    closesocket(udp);

    udp = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    WSAMSG message{};
    message.name = AsSockaddr(&testNet);
    message.namelen = sizeof(testNet);
    message.lpBuffers = &buffer;
    message.dwBufferCount = 1;
    rc = WSASendMsg(udp, &message, 0, &sent, nullptr, nullptr);
    ExpectRefused("WSASendMsg 192.0.2.1:2302", udp, rc, WSAGetLastError());
    const LPFN_WSASENDMSG sendMsg = ExtensionFunction<LPFN_WSASENDMSG>(udp, WSAID_WSASENDMSG);
    Report("WSAIoctl WSASendMsg pointer", sendMsg != nullptr && InProbe(reinterpret_cast<const void*>(sendMsg)),
           "wrapped by fl_probe.dll");
    if (sendMsg != nullptr) {
        rc = sendMsg(udp, &message, 0, &sent, nullptr, nullptr);
        ExpectRefused("WSASendMsg (extension) 192.0.2.1:2302", udp, rc, WSAGetLastError());
    }
    closesocket(udp);

    SOCKET tcp = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    rc = connect(tcp, AsSockaddr(&testNet), sizeof(testNet));
    ExpectRefused("connect 192.0.2.1:2302", tcp, rc, WSAGetLastError());
    closesocket(tcp);

    tcp = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    rc = WSAConnect(tcp, AsSockaddr(&testNet), sizeof(testNet), nullptr, nullptr, nullptr, nullptr);
    ExpectRefused("WSAConnect 192.0.2.1:2302", tcp, rc, WSAGetLastError());
    closesocket(tcp);

    tcp = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    SOCKET_ADDRESS entry{AsSockaddr(&testNet), sizeof(testNet)};
    SOCKET_ADDRESS_LIST list{1, {entry}};
    const BOOL byList = WSAConnectByList(tcp, &list, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr);
    ExpectRefused("WSAConnectByList 192.0.2.1:2302", tcp, byList ? 0 : SOCKET_ERROR, WSAGetLastError());
    closesocket(tcp);

    // ConnectEx needs a bound socket: the wildcard bind becomes a loopback bind.
    tcp = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    sockaddr_in any = Ipv4("0.0.0.0", 0);
    bind(tcp, AsSockaddr(&any), sizeof(any));
    sockaddr_in local{};
    int localLength = sizeof(local);
    getsockname(tcp, AsSockaddr(&local), &localLength);
    char localText[INET_ADDRSTRLEN] = {};
    inet_ntop(AF_INET, &local.sin_addr, localText, sizeof(localText));
    Report("bind 0.0.0.0 becomes loopback", (ntohl(local.sin_addr.s_addr) >> 24) == 127,
           std::string("bound to ") + localText);
    const LPFN_CONNECTEX connectEx = ExtensionFunction<LPFN_CONNECTEX>(tcp, WSAID_CONNECTEX);
    Report("WSAIoctl ConnectEx pointer", connectEx != nullptr && InProbe(reinterpret_cast<const void*>(connectEx)),
           "wrapped by fl_probe.dll");
    if (connectEx != nullptr) {
        OVERLAPPED overlapped{};
        const BOOL started = connectEx(tcp, AsSockaddr(&testNet), sizeof(testNet), nullptr, 0, nullptr, &overlapped);
        ExpectRefused("ConnectEx 192.0.2.1:2302", tcp, started ? 0 : SOCKET_ERROR, WSAGetLastError(), false);
    }
    closesocket(tcp);

    udp = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    sockaddr_in broadcast = Ipv4("255.255.255.255", kEnumPort);
    rc = sendto(udp, payload, sizeof(payload), 0, AsSockaddr(&broadcast), sizeof(broadcast));
    ExpectRefused("sendto 255.255.255.255:6073 (broadcast)", udp, rc, WSAGetLastError());
    closesocket(udp);

    udp = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    const int ttl = 0;
    setsockopt(udp, IPPROTO_IP, IP_MULTICAST_TTL, reinterpret_cast<const char*>(&ttl), sizeof(ttl));
    const in_addr loopback = Ipv4("127.0.0.1", 0).sin_addr;
    setsockopt(udp, IPPROTO_IP, IP_MULTICAST_IF, reinterpret_cast<const char*>(&loopback), sizeof(loopback));
    ip_mreq join{};
    join.imr_multiaddr = Ipv4(kMulticastGroup, 0).sin_addr;
    join.imr_interface = loopback;
    rc = setsockopt(udp, IPPROTO_IP, IP_ADD_MEMBERSHIP, reinterpret_cast<const char*>(&join), sizeof(join));
    ExpectRefused("setsockopt IP_ADD_MEMBERSHIP 239.255.42.99", udp, rc, WSAGetLastError());
    sockaddr_in group = Ipv4(kMulticastGroup, kEnumPort);
    rc = sendto(udp, payload, sizeof(payload), 0, AsSockaddr(&group), sizeof(group));
    ExpectRefused("sendto 239.255.42.99:6073 (multicast)", udp, rc, WSAGetLastError());
    closesocket(udp);

    SOCKET udp6 = socket(AF_INET6, SOCK_DGRAM, IPPROTO_UDP);
    if (udp6 == INVALID_SOCKET) {
        Report("sendto [2001:db8::1]:2302", true, "no IPv6 socket on this machine");
    } else {
        sockaddr_in6 documentation = Ipv6(kDocumentationV6, kTestPort);
        rc = sendto(udp6, payload, sizeof(payload), 0, AsSockaddr(&documentation), sizeof(documentation));
        ExpectRefused("sendto [2001:db8::1]:2302", udp6, rc, WSAGetLastError());
        closesocket(udp6);
    }
}

void CheckWsock32() {
    HMODULE ws1 = LoadLibraryA("wsock32.dll");
    HMODULE ws2 = GetModuleHandleA("ws2_32.dll");
    if (ws1 == nullptr) {
        Report("wsock32.dll", false, "not loadable");
        return;
    }
    bool forwarded = true;
    for (const char* name : {"connect", "sendto", "bind", "gethostbyname"}) {
        forwarded = forwarded && GetProcAddress(ws1, name) == GetProcAddress(ws2, name);
    }
    Report("wsock32 connect/sendto/bind/gethostbyname", forwarded, "forward to ws2_32.dll");

    using FnSendTo = int(WSAAPI*)(SOCKET, const char*, int, int, const sockaddr*, int);
    using FnSetSockOpt = int(WSAAPI*)(SOCKET, int, int, const char*, int);
    using FnGetHostByName = hostent*(WSAAPI*)(const char*);
    const auto ws1SendTo = reinterpret_cast<FnSendTo>(GetProcAddress(ws1, "sendto"));
    const auto ws1SetSockOpt = reinterpret_cast<FnSetSockOpt>(GetProcAddress(ws1, "setsockopt"));
    const auto ws1GetHostByName = reinterpret_cast<FnGetHostByName>(GetProcAddress(ws1, "gethostbyname"));

    char payload[] = "fl_probe network guard test";
    sockaddr_in testNet = Ipv4(kTestNet1, kTestPort);
    SOCKET udp = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    int rc = ws1SendTo(udp, payload, sizeof(payload), 0, AsSockaddr(&testNet), sizeof(testNet));
    ExpectRefused("wsock32 sendto 192.0.2.1:2302", udp, rc, WSAGetLastError());

    ip_mreq join{};
    join.imr_multiaddr = Ipv4(kMulticastGroup, 0).sin_addr;
    join.imr_interface = Ipv4("127.0.0.1", 0).sin_addr;
    rc = ws1SetSockOpt(udp, IPPROTO_IP, kWinsock1AddMembership, reinterpret_cast<const char*>(&join), sizeof(join));
    ExpectRefused("wsock32 setsockopt IP_ADD_MEMBERSHIP (5)", udp, rc, WSAGetLastError());
    closesocket(udp);

    hostent* host = ws1GetHostByName(kInvalidName);
    ExpectNotFound("wsock32 gethostbyname fl-probe-test.invalid", host == nullptr, WSAGetLastError());
}

// This machine's first IPv4 unicast address that is neither loopback nor link-local, with its
// on-link prefix length; false when there is none.
bool FirstOwnIpv4(in_addr& address, unsigned& prefixLength) {
    ULONG size = 32 * 1024;
    std::vector<unsigned char> buffer;
    ULONG rc = ERROR_BUFFER_OVERFLOW;
    for (int attempt = 0; attempt < 3 && rc == ERROR_BUFFER_OVERFLOW; ++attempt) {
        buffer.resize(size);
        rc = GetAdaptersAddresses(AF_INET, GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST | GAA_FLAG_SKIP_DNS_SERVER,
                                  nullptr, reinterpret_cast<IP_ADAPTER_ADDRESSES*>(buffer.data()), &size);
    }
    if (rc != NO_ERROR) {
        return false;
    }
    for (auto* adapter = reinterpret_cast<IP_ADAPTER_ADDRESSES*>(buffer.data()); adapter != nullptr;
         adapter = adapter->Next) {
        if (adapter->OperStatus != IfOperStatusUp) {
            continue;
        }
        for (auto* unicast = adapter->FirstUnicastAddress; unicast != nullptr; unicast = unicast->Next) {
            const in_addr v4 = reinterpret_cast<const sockaddr_in*>(unicast->Address.lpSockaddr)->sin_addr;
            const ULONG host = ntohl(v4.s_addr);
            if ((host >> 24) == 127 || (host >> 16) == 0xA9FE) {
                continue;
            }
            address = v4;
            prefixLength = unicast->OnLinkPrefixLength;
            return true;
        }
    }
    return false;
}

std::string Ipv4Text(const in_addr& address) {
    char text[INET_ADDRSTRLEN] = {};
    inet_ntop(AF_INET, &address, text, sizeof(text));
    return text;
}

// This machine's own address is allowed: a socket bound to it stays bound there, and a datagram
// sent to it arrives. Its subnet's broadcast address is refused like every other host.
void CheckOwnAddress() {
    in_addr own{};
    unsigned prefixLength = 32;
    if (!FirstOwnIpv4(own, prefixLength)) {
        Report("own address", true, "no IPv4 address besides loopback on this machine");
        return;
    }
    const std::string ownText = Ipv4Text(own);

    char hostName[256] = {};
    DWORD hostLength = sizeof(hostName);
    GetComputerNameExA(ComputerNameDnsHostname, hostName, &hostLength);
    ADDRINFOA* result = nullptr;
    int rc = getaddrinfo(hostName, "2302", nullptr, &result);
    Report("getaddrinfo <this machine's name> (allowed)", rc == 0,
           rc == 0 ? "resolved" : ErrorText(rc));
    if (rc == 0) freeaddrinfo(result);

    SOCKET receiver = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    sockaddr_in ownAddress{};
    ownAddress.sin_family = AF_INET;
    ownAddress.sin_addr = own;
    bind(receiver, AsSockaddr(&ownAddress), sizeof(ownAddress));
    sockaddr_in bound{};
    int boundLength = sizeof(bound);
    getsockname(receiver, AsSockaddr(&bound), &boundLength);
    Report("bind <own address> stays", bound.sin_addr.s_addr == own.s_addr,
           "bound to " + Ipv4Text(bound.sin_addr));
    const DWORD timeoutMs = 2000;
    setsockopt(receiver, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char*>(&timeoutMs), sizeof(timeoutMs));

    SOCKET sender = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    char payload[] = "own address payload";
    const int sentBytes = sendto(sender, payload, sizeof(payload), 0, AsSockaddr(&bound), sizeof(bound));
    char received[64] = {};
    const int receivedBytes = recvfrom(receiver, received, sizeof(received), 0, nullptr, nullptr);
    Report(("UDP " + ownText + " send and receive (allowed, own address)").c_str(),
           sentBytes == static_cast<int>(sizeof(payload)) && receivedBytes == sentBytes &&
               std::memcmp(payload, received, sizeof(payload)) == 0,
           std::to_string(sentBytes) + " bytes sent, " + std::to_string(receivedBytes) + " received");
    closesocket(sender);
    closesocket(receiver);

    if (prefixLength >= 31) {
        Report("sendto subnet broadcast", true, "no broadcast address (prefix /" + std::to_string(prefixLength) + ")");
        return;
    }
    in_addr broadcast{};
    broadcast.s_addr = htonl(ntohl(own.s_addr) | (0xFFFFFFFFu >> prefixLength));
    sockaddr_in broadcastAddress{};
    broadcastAddress.sin_family = AF_INET;
    broadcastAddress.sin_port = htons(kEnumPort);
    broadcastAddress.sin_addr = broadcast;
    SOCKET udp = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    rc = sendto(udp, payload, sizeof(payload), 0, AsSockaddr(&broadcastAddress), sizeof(broadcastAddress));
    ExpectRefused(("sendto " + Ipv4Text(broadcast) + ":6073 (subnet broadcast)").c_str(), udp, rc,
                  WSAGetLastError());
    closesocket(udp);
}

void CheckLoopback() {
    SOCKET receiver = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    sockaddr_in loopback = Ipv4("127.0.0.1", 0);
    bind(receiver, AsSockaddr(&loopback), sizeof(loopback));
    sockaddr_in bound{};
    int boundLength = sizeof(bound);
    getsockname(receiver, AsSockaddr(&bound), &boundLength);
    const DWORD timeoutMs = 2000;
    setsockopt(receiver, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char*>(&timeoutMs), sizeof(timeoutMs));

    SOCKET sender = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    char payload[] = "loopback payload";
    const int sentBytes = sendto(sender, payload, sizeof(payload), 0, AsSockaddr(&bound), sizeof(bound));
    char received[64] = {};
    const int receivedBytes = recvfrom(receiver, received, sizeof(received), 0, nullptr, nullptr);
    Report("UDP 127.0.0.1 send and receive (allowed)",
           sentBytes == static_cast<int>(sizeof(payload)) && receivedBytes == sentBytes &&
               std::memcmp(payload, received, sizeof(payload)) == 0,
           std::to_string(sentBytes) + " bytes sent, " + std::to_string(receivedBytes) + " received");
    closesocket(sender);
    closesocket(receiver);

    SOCKET listener = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    sockaddr_in any = Ipv4("0.0.0.0", 0);
    bind(listener, AsSockaddr(&any), sizeof(any));
    listen(listener, 1);
    boundLength = sizeof(bound);
    getsockname(listener, AsSockaddr(&bound), &boundLength);
    SOCKET client = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    const int rc = connect(client, AsSockaddr(&bound), sizeof(bound));
    Report("TCP connect to 127.0.0.1 listener (allowed)", rc == 0,
           rc == 0 ? "connected" : ErrorText(WSAGetLastError()));
    closesocket(client);
    closesocket(listener);
}

// --- DirectPlay 8 (dpnet.dll), driven through its interface tables ---------------------------

const GUID kClsidDirectPlay8Client = {0x743f1dc6, 0x5aba, 0x429f, {0x8b, 0xdf, 0xc5, 0x4d, 0x03, 0x25, 0x3d, 0xc2}};
const GUID kIidDirectPlay8Client = {0x5102dacd, 0x241b, 0x11d3, {0xae, 0xa7, 0x00, 0x60, 0x97, 0xb0, 0x14, 0x11}};
const GUID kClsidDirectPlay8Address = {0x934a9523, 0xa3ca, 0x4bc5, {0xad, 0xa0, 0xd6, 0xd9, 0x5d, 0x97, 0x94, 0x21}};
const GUID kIidDirectPlay8Address = {0x83783300, 0x4063, 0x4c8a, {0x9d, 0xb3, 0x82, 0x83, 0x0a, 0x7f, 0xeb, 0x31}};
// An application GUID of this test only.
const GUID kTestApplication = {0x6f1c0a52, 0x2d3e, 0x4b7a, {0x9e, 0x11, 0x53, 0x0c, 0x7d, 0x2a, 0x40, 0x99}};

struct DpnApplicationDesc {
    DWORD size;
    DWORD flags;
    GUID instance;
    GUID application;
    DWORD maxPlayers;
    DWORD currentPlayers;
    WCHAR* sessionName;
    WCHAR* password;
    void* reservedData;
    DWORD reservedDataSize;
    void* applicationReservedData;
    DWORD applicationReservedDataSize;
};

using DpnMessageHandler = HRESULT(WINAPI*)(void*, DWORD, void*);
using FnClientInitialize = HRESULT(STDMETHODCALLTYPE*)(void*, void*, DpnMessageHandler, DWORD);
using FnClientEnumHosts = HRESULT(STDMETHODCALLTYPE*)(void*, DpnApplicationDesc*, void*, void*, void*, DWORD,
                                                      DWORD, DWORD, DWORD, void*, DWORD*, DWORD);
using FnClientCancel = HRESULT(STDMETHODCALLTYPE*)(void*, DWORD, DWORD);
using FnClientClose = HRESULT(STDMETHODCALLTYPE*)(void*, DWORD);
using FnAddressBuildFromUrlA = HRESULT(STDMETHODCALLTYPE*)(void*, char*);
constexpr size_t kClientInitializeSlot = 3;
constexpr size_t kClientEnumHostsSlot = 5;
constexpr size_t kClientCancelSlot = 6;
constexpr size_t kClientCloseSlot = 14;
constexpr size_t kAddressBuildFromUrlASlot = 4;
constexpr DWORD kDpnCancelAll = 0x8000;
constexpr DWORD kDpnMsgAsyncOpComplete = 0xFFFF0003;
constexpr DWORD kDpnMsgEnumHostsResponse = 0xFFFF000B;
constexpr DWORD kEnumerationWaitMs = 20000;

struct DpnMsgAsyncOpComplete {
    DWORD size;
    DWORD asyncOp;
    void* userContext;
    HRESULT result;
};

HANDLE g_EnumerationDone = nullptr;
HRESULT g_EnumerationResult = S_OK;
volatile LONG g_EnumerationResponses = 0;

HRESULT WINAPI DirectPlayHandler(void*, DWORD messageId, void* message) {
    if (messageId == kDpnMsgEnumHostsResponse) {
        InterlockedIncrement(&g_EnumerationResponses);
    } else if (messageId == kDpnMsgAsyncOpComplete && message != nullptr) {
        g_EnumerationResult = static_cast<DpnMsgAsyncOpComplete*>(message)->result;
        SetEvent(g_EnumerationDone);
    }
    return S_OK;
}

template <typename Fn>
Fn Method(void* object, size_t slot) {
    return reinterpret_cast<Fn>((*static_cast<void***>(object))[slot]);
}

void* CreateAddress(const char* url) {
    void* address = nullptr;
    if (FAILED(CoCreateInstance(kClsidDirectPlay8Address, nullptr, CLSCTX_INPROC_SERVER, kIidDirectPlay8Address,
                                &address))) {
        return nullptr;
    }
    std::string text = url;
    if (FAILED(Method<FnAddressBuildFromUrlA>(address, kAddressBuildFromUrlASlot)(address, &text[0]))) {
        static_cast<IUnknown*>(address)->Release();
        return nullptr;
    }
    return address;
}

// One enumeration through dpnet.dll; hostUrl null enumerates by broadcast, as the game's LAN
// list does.
void DirectPlayEnumeration(const char* name, const char* hostUrl) {
    void* client = nullptr;
    HRESULT hr = CoCreateInstance(kClsidDirectPlay8Client, nullptr, CLSCTX_INPROC_SERVER, kIidDirectPlay8Client,
                                  &client);
    if (FAILED(hr)) {
        char detail[64];
        std::snprintf(detail, sizeof(detail), "DirectPlay not available (hr 0x%08lx)", static_cast<unsigned long>(hr));
        Report(name, false, detail);
        return;
    }
    Method<FnClientInitialize>(client, kClientInitializeSlot)(client, nullptr, &DirectPlayHandler, 0);
    const char* deviceUrl = "x-directplay:/provider=%7BEBFE7BA0-628D-11D2-AE0F-006097B01411%7D";
    void* device = CreateAddress(deviceUrl);
    void* host = CreateAddress(hostUrl != nullptr ? hostUrl : deviceUrl);
    DpnApplicationDesc desc{};
    desc.size = sizeof(desc);
    desc.application = kTestApplication;
    DWORD handle = 0;
    g_EnumerationDone = CreateEventA(nullptr, TRUE, FALSE, nullptr);
    g_EnumerationResult = S_OK;
    g_EnumerationResponses = 0;
    hr = Method<FnClientEnumHosts>(client, kClientEnumHostsSlot)(client, &desc, host, device, nullptr, 0, 2, 500,
                                                                 1500, nullptr, &handle, 0);
    const bool completed = WaitForSingleObject(g_EnumerationDone, kEnumerationWaitMs) == WAIT_OBJECT_0;
    Method<FnClientCancel>(client, kClientCancelSlot)(client, 0, kDpnCancelAll);
    Method<FnClientClose>(client, kClientCloseSlot)(client, 0);
    if (host != nullptr) static_cast<IUnknown*>(host)->Release();
    if (device != nullptr) static_cast<IUnknown*>(device)->Release();
    static_cast<IUnknown*>(client)->Release();
    CloseHandle(g_EnumerationDone);
    g_EnumerationDone = nullptr;
    char detail[128];
    std::snprintf(detail, sizeof(detail), "EnumHosts hr 0x%08lx, %s 0x%08lx, %ld responses",
                  static_cast<unsigned long>(hr), completed ? "completed" : "not completed, last result",
                  static_cast<unsigned long>(g_EnumerationResult), g_EnumerationResponses);
    Report(name, g_EnumerationResponses == 0, detail);
}

bool LogShowsDpnetRefusal() {
    char path[MAX_PATH] = {};
    if (GetEnvironmentVariableA("FL_PROBE_LOG", path, MAX_PATH) == 0) {
        return false;
    }
    FILE* f = std::fopen(path, "rb");
    if (f == nullptr) {
        return false;
    }
    bool found = false;
    char line[2048];
    while (!found && std::fgets(line, sizeof(line), f) != nullptr) {
        found = std::strstr(line, "\"event\":\"net_blocked\"") != nullptr &&
                std::strstr(line, "\"caller\":\"dpnet.dll\"") != nullptr;
    }
    std::fclose(f);
    return found;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) {
        std::fprintf(stderr, "usage: net_guard_test.exe <fl_probe.dll>\n");
        return 2;
    }
    SetEnvironmentVariableA("FL_PROBE_ROLE", "guard_test");
    SetEnvironmentVariableA("FL_PROBE_SCENARIO", "net_guard_test (no scenario)");
    WSADATA wsa{};
    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) {
        std::fprintf(stderr, "WSAStartup failed\n");
        return 2;
    }
    g_Probe = LoadLibraryA(argv[1]);
    if (g_Probe == nullptr) {
        std::fprintf(stderr, "cannot load %s (error %lu)\n", argv[1], GetLastError());
        return 2;
    }
    if (!CheckEntries()) {
        std::printf("entry check failed: no network call attempted\n");
        return 2;
    }
    CheckResolution();
    CheckSends();
    CheckWsock32();
    CheckLoopback();
    CheckOwnAddress();

    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    DirectPlayEnumeration("DirectPlay EnumHosts 192.0.2.1:2302",
                          "x-directplay:/provider=%7BEBFE7BA0-628D-11D2-AE0F-006097B01411%7D;"
                          "hostname=192.0.2.1;port=2302");
    const bool dpnetCovered = LogShowsDpnetRefusal();
    Report("log: refused call from dpnet.dll", dpnetCovered, dpnetCovered ? "present" : "missing");
    if (dpnetCovered && g_Failures == 0) {
        DirectPlayEnumeration("DirectPlay EnumHosts broadcast", nullptr);
    } else {
        Report("DirectPlay EnumHosts broadcast", false, "skipped: an earlier check failed");
    }
    CoUninitialize();
    WSACleanup();
    std::printf("%s: %d failed\n", g_Failures == 0 ? "all checks hold" : "checks failed", g_Failures);
    return g_Failures == 0 ? 0 : 1;
}
