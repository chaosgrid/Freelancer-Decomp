// The exported client facades of freelancer.exe: the IClientImpl object `Client` and its two
// getters, plus the IClient special members.
//
// The IClient slot bodies live in Network/client_iclient.cpp and client_iclient_space.cpp (see
// freelancer_client.h); retail Server, rpclocal and remoteserver reach them through these
// exports.
//
// Retail: freelancer.exe, the exports of Client.

#include "Freelancer/IClientImpl.h"
// CMD5Hash: nothing in this file calls it. Retail FreeLancer.exe compiled md5hash.h with the
// class dllexport and so exports its own copy constructor (ord 13, 00564910), operator= (ord 24,
// 00564970), GetStatePtr (ord 47, 004d9980) and ??_7 (ord 34, .rdata:005e2668); including the
// header here emits them (MD5HASH_API = dllexport under FREELANCER_EXPORTS). Every other member
// resolves to DALib.lib's import thunks.
#include "DALib/MD5Hash.h"

// IClient special members — same trivial bodies Server/rpclocal define for their
// own link of this abstract base (exe does not import Server's copies).
IClient::IClient() {}
IClient::IClient(const IClient& other) { (void)other; }
IClient& IClient::operator=(const IClient& other)
{
    (void)other;
    return *this;
}

// Retail .data:Client (0x0067ea64), exported as the undecorated data name `Client`
// (ordinal 66) -- extern "C" for that reason, which is also why it cannot carry the G
// prefix. Retail remoteserver.dll imports it (IAT, name hint 0x41). The static initializer
// .text:005b0840 is IClientImpl's constructor (client_iclient.cpp).
IClientImpl g_Client;

// Retail 005b0860 (ordinal 68).
extern "C" __declspec(dllexport) IClient* GetClientInterface()
{
    return static_cast<IClient*>(&g_Client);
}

// Retail 005b0870 (ordinal 67): the IChatClient sub-object of Client (+4).
extern "C" __declspec(dllexport) IChatClient* GetChatClientInterface()
{
    return static_cast<IChatClient*>(&g_Client);
}
