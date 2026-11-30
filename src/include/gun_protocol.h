// The list-server protocol of gundll.dll: message type codes, the element-name table, the
// attribute and property names of the messages on Freelancer's paths, the text coding of binary
// values, and the library's own HRESULTs.
//
// A message is one XML element sent as NUL-terminated UTF-8 in one DirectPlay 8 message; the
// element name selects the type (0x1001b110 over the table below). Type codes are 0xSDKK:
// S service (1 connection, 2 account, 3 news, 4 friends, 5 chat, 7 host and browse, 8 friends
// server, 0xa directory, 0xc matchmaking server), D 1 request, 2 response, 3 event.
//
// Retail: gundll.dll, name table 0x10050650, attribute names 0x10049ae4..0x1004a948, alphabet
// 0x10050140, message table resource (RT_MESSAGETABLE 1).

#pragma once

#include <windows.h>

// Type codes, every code of the name table 0x10050650 plus the two classes without an entry
// (ConnectFailedEv 0x1302, LogoutEv 0x2301).
enum EGunMessageType : unsigned long
{
    GunType_Connect = 0x1100,
    GunType_ConInfo = 0x1103,
    GunType_ConnectRes = 0x1200,
    GunType_ConInfoRes = 0x1203,
    GunType_ConnectEv = 0x1300,
    GunType_DisconnectEv = 0x1301,
    GunType_ConnectFailedEv = 0x1302,
    GunType_Login = 0x2100,
    GunType_LoginRes = 0x2200,
    GunType_Logout = 0x2101,
    GunType_LogoutRes = 0x2201,
    GunType_LogoutEv = 0x2301,
    GunType_CreateAccount = 0x2102,
    GunType_CreateAccountRes = 0x2202,
    GunType_ChangePassword = 0x2103,
    GunType_ChangePasswordRes = 0x2203,
    GunType_ChangePasswordFromHint = 0x2104,
    GunType_ChangePasswordFromHintRes = 0x2204,
    GunType_GetAccountStatus = 0x2105,
    GunType_GetAccountStatusRes = 0x2205,
    GunType_GetPasswordHint = 0x2106,
    GunType_GetPasswordHintRes = 0x2206,
    GunType_LoginDup = 0x2107,
    GunType_LoginDupRes = 0x2207,
    GunType_LoginDupEv = 0x2307,
    GunType_GetNews = 0x3100,
    GunType_GetNewsRes = 0x3200,
    GunType_NewsEv = 0x3301,
    GunType_GetFriendsList = 0x4100,
    GunType_GetFriendsListRes = 0x4200,
    GunType_FriendAdd = 0x4101,
    GunType_FriendAddRes = 0x4201,
    GunType_FriendDelete = 0x4102,
    GunType_FriendDeleteRes = 0x4202,
    GunType_GetIgnoredList = 0x4103,
    GunType_GetIgnoredListRes = 0x4203,
    GunType_IgnoredAdd = 0x4104,
    GunType_IgnoredAddRes = 0x4204,
    GunType_IgnoredDelete = 0x4105,
    GunType_IgnoredDeleteRes = 0x4205,
    GunType_GetIdFromName = 0x4106,
    GunType_GetIdFromNameRes = 0x4206,
    GunType_GetNameFromId = 0x4107,
    GunType_GetNameFromIdRes = 0x4207,
    GunType_Flags = 0x4108,
    GunType_FlagsRes = 0x4208,
    GunType_WhereIs = 0x4109,
    GunType_WhereIsRes = 0x4209,
    GunType_SetLoc = 0x410a,
    GunType_SetLocRes = 0x420a,
    GunType_AcceptAddFriend = 0x410b,
    GunType_AcceptAddFriendRes = 0x420b,
    GunType_FStart = 0x430c,
    GunType_FriendStat = 0x430d,
    GunType_FriendRequest = 0x430e,
    GunType_FriendAddComplete = 0x430f,
    GunType_FRListEv = 0x4601,
    GunType_FRStatusEv = 0x4602,
    GunType_FRAddReqEv = 0x4603,
    GunType_FRAddCompleteEv = 0x4604,
    GunType_GetListOfRooms = 0x5100,
    GunType_GetListOfRoomsRes = 0x5200,
    GunType_JoinRoom = 0x5101,
    GunType_JoinRoomRes = 0x5201,
    GunType_LeaveRoom = 0x5102,
    GunType_LeaveRoomRes = 0x5202,
    GunType_LeaveAllRooms = 0x5103,
    GunType_LeaveAllRoomsRes = 0x5203,
    GunType_GetUsersInRoom = 0x5104,
    GunType_GetUsersInRoomRes = 0x5204,
    GunType_SendToRoom = 0x5105,
    GunType_SendToRoomRes = 0x5205,
    GunType_SendToUser = 0x5106,
    GunType_SendToUserRes = 0x5206,
    GunType_GetSquelchList = 0x5107,
    GunType_GetSquelchListRes = 0x5207,
    GunType_SquelchAdd = 0x5108,
    GunType_SquelchAddRes = 0x5208,
    GunType_SquelchDelete = 0x5109,
    GunType_SquelchDeleteRes = 0x5209,
    GunType_CreateRoom = 0x510a,
    GunType_CreateRoomRes = 0x520a,
    GunType_RoomOwner = 0x510b,
    GunType_RoomOwnerRes = 0x520b,
    GunType_AssignOwnership = 0x510c,
    GunType_AssignOwnershipRes = 0x520c,
    GunType_SetRoomMode = 0x510d,
    GunType_SetRoomModeRes = 0x520d,
    GunType_SetRoomTopic = 0x510e,
    GunType_SetRoomTopicRes = 0x520e,
    GunType_InviteUser = 0x510f,
    GunType_InviteUserRes = 0x520f,
    GunType_KickOutUser = 0x5110,
    GunType_KickOutUserRes = 0x5210,
    GunType_CtCreate = 0x5150,
    GunType_CtCreateRes = 0x5250,
    GunType_CtJoin = 0x5151,
    GunType_CtJoinRes = 0x5251,
    GunType_CtLeave = 0x5152,
    GunType_CtLeaveRes = 0x5252,
    GunType_CtLeaveAll = 0x5153,
    GunType_CtLeaveAllRes = 0x5253,
    GunType_CtTell = 0x5154,
    GunType_CtTellR = 0x5254,
    GunType_CtUTell = 0x5155,
    GunType_CtUTellR = 0x5255,
    GunType_CtGetRoomInfo = 0x5156,
    GunType_CtGetRoomInfoRes = 0x5256,
    GunType_CtSetRoomOwner = 0x5157,
    GunType_CtSetRoomOwnerRes = 0x5257,
    GunType_CtSetRoomOption = 0x5158,
    GunType_CtSetRoomOptionRes = 0x5258,
    GunType_CtInviteUser = 0x5159,
    GunType_CtInviteUserRes = 0x5259,
    GunType_CtKickOutUser = 0x515a,
    GunType_CtKickOutUserRes = 0x525a,
    GunType_EnterEv = 0x5311,
    GunType_LeaveEv = 0x5312,
    GunType_RTellEv = 0x5313,
    GunType_UTellEv = 0x5314,
    GunType_KickedOutEv = 0x5315,
    GunType_ReceiveOwnershipEv = 0x5316,
    GunType_InviteEv = 0x5317,
    GunType_CtEnterEv = 0x5350,
    GunType_CtLeaveEv = 0x5351,
    GunType_CtTellEv = 0x5352,
    GunType_CtReceiveOwnershipEv = 0x5353,
    GunType_CtInvitedEv = 0x5354,
    GunType_CtKickedOutEv = 0x5355,
    GunType_HostData = 0x7100,
    GunType_ViewList = 0x7102,
    GunType_HdrRow = 0x7103,
    GunType_Page = 0x7104,
    GunType_RowPg = 0x7105,
    GunType_HostDataRes = 0x7200,
    GunType_ViewListRes = 0x7202,
    GunType_HdrRowRes = 0x7203,
    GunType_PageRes = 0x7204,
    GunType_RowPgRes = 0x7205,
    GunType_FRLogin = 0x8100,
    GunType_FRLogout = 0x8101,
    GunType_FRFriendAdd = 0x8102,
    GunType_FRFriendDel = 0x8103,
    GunType_FRIgnoreAdd = 0x8104,
    GunType_FRIgnoreDel = 0x8105,
    GunType_FRGetFriendsList = 0x8106,
    GunType_FRFlags = 0x8107,
    GunType_FRSetLoc = 0x8108,
    GunType_FRWhereIs = 0x8109,
    GunType_FRGetIgnoreList = 0x810a,
    GunType_FRAcceptAdd = 0x810b,
    GunType_FRAddWatcher = 0x810c,
    GunType_FRAddCheck = 0x810d,
    GunType_FRAdmin = 0x810e,
    GunType_FRSimpleRes = 0x8201,
    GunType_FRValRes = 0x8202,
    GunType_FRListRes = 0x8203,
    GunType_FRUserInfoRes = 0x8204,
    GunType_DsCr = 0xa100,
    GunType_DsGet = 0xa101,
    GunType_DsGetById = 0xa102,
    GunType_DsDel = 0xa103,
    GunType_DsRegisterServer = 0xa104,
    GunType_DsGetLoad = 0xa105,
    GunType_DsCrR = 0xa200,
    GunType_DsGetR = 0xa201,
    GunType_DsGetByIdR = 0xa202,
    GunType_DsDelR = 0xa203,
    GunType_DsRegisterServerR = 0xa204,
    GunType_DsGetLoadR = 0xa205,
    GunType_DsAddServerEv = 0xa300,
    GunType_MHostData = 0xc100,
    GunType_MHostClose = 0xc101,
    GunType_MGetViewList = 0xc102,
    GunType_MGetHeadRow = 0xc103,
    GunType_MPage = 0xc104,
    GunType_MRowPage = 0xc105,
    GunType_MPageWFrds = 0xc106,
    GunType_MHostDataRes = 0xc200,
    GunType_MHostCloseRes = 0xc201,
    GunType_MGetViewListRes = 0xc202,
    GunType_MGetHeadRowRes = 0xc203,
    GunType_MPageRes = 0xc204,
    GunType_MRowPageRes = 0xc205,
    GunType_MPageWFrdsRes = 0xc206,
};

// One entry of the element-name table 0x10050650.
struct FGunMessageName
{
    unsigned long Type;
    const char* Element;
};

// The table in the original's order: 0x1001b110 compares the root element's name with each
// entry in turn (case-insensitive) and takes the first match. "ConInfo" is listed twice
// (entries 1 and 3).
inline constexpr FGunMessageName GGunMessageNames[184] = {
    {GunType_Connect, "Connect"},
    {GunType_ConInfo, "ConInfo"},
    {GunType_ConnectRes, "ConnectRes"},
    {GunType_ConInfo, "ConInfo"},
    {GunType_ConInfoRes, "ConInfoRes"},
    {GunType_ConnectEv, "ConnectEv"},
    {GunType_DisconnectEv, "DisconnectEv"},
    {GunType_Login, "Login"},
    {GunType_LoginRes, "LoginRes"},
    {GunType_Logout, "Logout"},
    {GunType_LogoutRes, "LogoutRes"},
    {GunType_CreateAccount, "CreateAccount"},
    {GunType_CreateAccountRes, "CreateAccountRes"},
    {GunType_ChangePassword, "ChangePassword"},
    {GunType_ChangePasswordRes, "ChangePasswordRes"},
    {GunType_ChangePasswordFromHint, "ChangePasswordFromHint"},
    {GunType_ChangePasswordFromHintRes, "ChangePasswordFromHintRes"},
    {GunType_GetAccountStatus, "GetAccountStatus"},
    {GunType_GetAccountStatusRes, "GetAccountStatusRes"},
    {GunType_GetPasswordHint, "GetPasswordHint"},
    {GunType_GetPasswordHintRes, "GetPasswordHintRes"},
    {GunType_LoginDup, "LoginDup"},
    {GunType_LoginDupRes, "LoginDupRes"},
    {GunType_LoginDupEv, "LoginDupEv"},
    {GunType_GetNews, "GetNews"},
    {GunType_GetNewsRes, "GetNewsRes"},
    {GunType_NewsEv, "NewsEv"},
    {GunType_GetFriendsList, "GetFriendsList"},
    {GunType_GetFriendsListRes, "GetFriendsListRes"},
    {GunType_FriendAdd, "FriendAdd"},
    {GunType_FriendAddRes, "FriendAddRes"},
    {GunType_FriendDelete, "FriendDelete"},
    {GunType_FriendDeleteRes, "FriendDeleteRes"},
    {GunType_GetIgnoredList, "GetIgnoredList"},
    {GunType_GetIgnoredListRes, "GetIgnoredListRes"},
    {GunType_IgnoredAdd, "IgnoredAdd"},
    {GunType_IgnoredAddRes, "IgnoredAddRes"},
    {GunType_IgnoredDelete, "IgnoredDelete"},
    {GunType_IgnoredDeleteRes, "IgnoredDeleteRes"},
    {GunType_GetIdFromName, "GetIdFromName"},
    {GunType_GetIdFromNameRes, "GetIdFromNameRes"},
    {GunType_GetNameFromId, "GetNameFromId"},
    {GunType_GetNameFromIdRes, "GetNameFromIdRes"},
    {GunType_Flags, "Flags"},
    {GunType_FlagsRes, "FlagsRes"},
    {GunType_WhereIs, "WhereIs"},
    {GunType_WhereIsRes, "WhereIsRes"},
    {GunType_SetLoc, "SetLoc"},
    {GunType_SetLocRes, "SetLocRes"},
    {GunType_AcceptAddFriend, "AcceptAddFriend"},
    {GunType_AcceptAddFriendRes, "AcceptAddFriendRes"},
    {GunType_FStart, "FStart"},
    {GunType_FriendStat, "FriendStat"},
    {GunType_FriendRequest, "FriendRequest"},
    {GunType_FriendAddComplete, "FriendAddComplete"},
    {GunType_GetListOfRooms, "GetListOfRooms"},
    {GunType_GetListOfRoomsRes, "GetListOfRoomsRes"},
    {GunType_JoinRoom, "JoinRoom"},
    {GunType_JoinRoomRes, "JoinRoomRes"},
    {GunType_LeaveRoom, "LeaveRoom"},
    {GunType_LeaveRoomRes, "LeaveRoomRes"},
    {GunType_LeaveAllRooms, "LeaveAllRooms"},
    {GunType_LeaveAllRoomsRes, "LeaveAllRoomsRes"},
    {GunType_GetUsersInRoom, "GetUsersInRoom"},
    {GunType_GetUsersInRoomRes, "GetUsersInRoomRes"},
    {GunType_SendToRoom, "SendToRoom"},
    {GunType_SendToRoomRes, "SendToRoomRes"},
    {GunType_SendToUser, "SendToUser"},
    {GunType_SendToUserRes, "SendToUserRes"},
    {GunType_GetSquelchList, "GetSquelchList"},
    {GunType_GetSquelchListRes, "GetSquelchListRes"},
    {GunType_SquelchAdd, "SquelchAdd"},
    {GunType_SquelchAddRes, "SquelchAddRes"},
    {GunType_SquelchDelete, "SquelchDelete"},
    {GunType_SquelchDeleteRes, "SquelchDeleteRes"},
    {GunType_CreateRoom, "CreateRoom"},
    {GunType_CreateRoomRes, "CreateRoomRes"},
    {GunType_RoomOwner, "RoomOwner"},
    {GunType_RoomOwnerRes, "RoomOwnerRes"},
    {GunType_AssignOwnership, "AssignOwnership"},
    {GunType_AssignOwnershipRes, "AssignOwnershipRes"},
    {GunType_SetRoomMode, "SetRoomMode"},
    {GunType_SetRoomModeRes, "SetRoomModeRes"},
    {GunType_SetRoomTopic, "SetRoomTopic"},
    {GunType_SetRoomTopicRes, "SetRoomTopicRes"},
    {GunType_InviteUser, "InviteUser"},
    {GunType_InviteUserRes, "InviteUserRes"},
    {GunType_KickOutUser, "KickOutUser"},
    {GunType_KickOutUserRes, "KickOutUserRes"},
    {GunType_CtCreate, "CtCreate"},
    {GunType_CtCreateRes, "CtCreateRes"},
    {GunType_CtJoin, "CtJoin"},
    {GunType_CtJoinRes, "CtJoinRes"},
    {GunType_CtLeaveAll, "CtLeaveAll"},
    {GunType_CtLeaveAllRes, "CtLeaveAllRes"},
    {GunType_CtLeave, "CtLeave"},
    {GunType_CtLeaveRes, "CtLeaveRes"},
    {GunType_CtTell, "CtTell"},
    {GunType_CtTellR, "CtTellR"},
    {GunType_CtUTell, "CtUTell"},
    {GunType_CtUTellR, "CtUTellR"},
    {GunType_CtGetRoomInfo, "CtGetRoomInfo"},
    {GunType_CtGetRoomInfoRes, "CtGetRoomInfoRes"},
    {GunType_CtSetRoomOwner, "CtSetRoomOwner"},
    {GunType_CtSetRoomOwnerRes, "CtSetRoomOwnerRes"},
    {GunType_CtSetRoomOption, "CtSetRoomOption"},
    {GunType_CtSetRoomOptionRes, "CtSetRoomOptionRes"},
    {GunType_CtInviteUser, "CtInviteUser"},
    {GunType_CtInviteUserRes, "CtInviteUserRes"},
    {GunType_CtKickOutUser, "CtKickOutUser"},
    {GunType_CtKickOutUserRes, "CtKickOutUserRes"},
    {GunType_CtEnterEv, "CtEnterEv"},
    {GunType_CtLeaveEv, "CtLeaveEv"},
    {GunType_CtTellEv, "CtTellEv"},
    {GunType_CtReceiveOwnershipEv, "CtReceiveOwnershipEv"},
    {GunType_CtInvitedEv, "CtInvitedEv"},
    {GunType_CtKickedOutEv, "CtKickedOutEv"},
    {GunType_EnterEv, "EnterEv"},
    {GunType_LeaveEv, "LeaveEv"},
    {GunType_RTellEv, "RTellEv"},
    {GunType_UTellEv, "UTellEv"},
    {GunType_KickedOutEv, "KickedOutEv"},
    {GunType_ReceiveOwnershipEv, "ReceiveOwnershipEv"},
    {GunType_InviteEv, "InviteEv"},
    {GunType_HostData, "HostData"},
    {GunType_HostDataRes, "HostDataRes"},
    {GunType_ViewList, "ViewList"},
    {GunType_ViewListRes, "ViewListRes"},
    {GunType_HdrRow, "HdrRow"},
    {GunType_HdrRowRes, "HdrRowRes"},
    {GunType_Page, "Page"},
    {GunType_PageRes, "PageRes"},
    {GunType_RowPg, "RowPg"},
    {GunType_RowPgRes, "RowPgRes"},
    {GunType_MHostData, "MHostData"},
    {GunType_MHostClose, "MHostClose"},
    {GunType_MGetViewList, "MGetViewList"},
    {GunType_MGetHeadRow, "MGetHeadRow"},
    {GunType_MPage, "MPage"},
    {GunType_MRowPage, "MRowPage"},
    {GunType_MPageWFrds, "MPageWFrds"},
    {GunType_MHostCloseRes, "MHostCloseRes"},
    {GunType_MHostDataRes, "MHostDataRes"},
    {GunType_MGetViewListRes, "MGetViewListRes"},
    {GunType_MGetHeadRowRes, "MGetHeadRowRes"},
    {GunType_MPageRes, "MPageRes"},
    {GunType_MRowPageRes, "MRowPageRes"},
    {GunType_MPageWFrdsRes, "MPageWFrdsRes"},
    {GunType_FRLogin, "FRLogin"},
    {GunType_FRLogout, "FRLogout"},
    {GunType_FRFriendAdd, "FRFriendAdd"},
    {GunType_FRFriendDel, "FRFriendDel"},
    {GunType_FRIgnoreAdd, "FRIgnoreAdd"},
    {GunType_FRIgnoreDel, "FRIgnoreDel"},
    {GunType_FRFlags, "FRFlags"},
    {GunType_FRSetLoc, "FRSetLoc"},
    {GunType_FRWhereIs, "FRWhereIs"},
    {GunType_FRGetFriendsList, "FRGetFriendsList"},
    {GunType_FRGetIgnoreList, "FRGetIgnoreList"},
    {GunType_FRSimpleRes, "FRSimpleRes"},
    {GunType_FRValRes, "FRValRes"},
    {GunType_FRListRes, "FRListRes"},
    {GunType_FRUserInfoRes, "FRUserInfoRes"},
    {GunType_FRListEv, "FRListEv"},
    {GunType_FRStatusEv, "FRStatusEv"},
    {GunType_FRAddReqEv, "FRAddReqEv"},
    {GunType_FRAddCompleteEv, "FRAddCompleteEv"},
    {GunType_FRAcceptAdd, "FRAcceptAdd"},
    {GunType_FRAddWatcher, "FRAddWatcher"},
    {GunType_FRAddCheck, "FRAddCheck"},
    {GunType_FRAdmin, "FRAdmin"},
    {GunType_DsCr, "DsCr"},
    {GunType_DsCrR, "DsCrR"},
    {GunType_DsGet, "DsGet"},
    {GunType_DsGetR, "DsGetR"},
    {GunType_DsGetById, "DsGetById"},
    {GunType_DsGetByIdR, "DsGetByIdR"},
    {GunType_DsDel, "DsDel"},
    {GunType_DsDelR, "DsDelR"},
    {GunType_DsRegisterServer, "DsRegisterServer"},
    {GunType_DsRegisterServerR, "DsRegisterServerR"},
    {GunType_DsGetLoad, "DsGetLoad"},
    {GunType_DsGetLoadR, "DsGetLoadR"},
    {GunType_DsAddServerEv, "DsAddServerEv"},
};

// Attribute and child-element names of the messages on Freelancer's paths (protocol part 6.1).
// The parser compares names case-insensitively.
inline constexpr char GunAttr_Cx[] = "Cx";               // every request and response, "0x%x"
inline constexpr char GunAttr_HR[] = "HR";               // every response, "0x%x"
inline constexpr char GunAttr_ProtoVer[] = "ProtoVer";   // Connect; the library sends "3.3"
inline constexpr char GunAttr_Random[] = "Random";       // ConnectRes (number); ConInfo (child)
inline constexpr char GunAttr_RSAKey[] = "RSAKey";       // ConnectRes child: the server's key
inline constexpr char GunAttr_Locale[] = "Locale";       // ConInfo; also a host property
inline constexpr char GunAttr_AppGuid[] = "AppGuid";     // ConInfo, "{...}"
inline constexpr char GunAttr_CdKey[] = "CdKey";         // ConInfo child: the encrypted key name
inline constexpr char GunAttr_Val[] = "Val";             // the attribute of a binary child
inline constexpr char GunAttr_Time[] = "Time";           // ConInfoRes
inline constexpr char GunAttr_HostData[] = "HostData";   // HostData child holding the lists
inline constexpr char GunAttr_New[] = "New";
inline constexpr char GunAttr_Mod[] = "Mod";
inline constexpr char GunAttr_Del[] = "Del";
inline constexpr char GunAttr_Item[] = "Item";
inline constexpr char GunAttr_ItemId[] = "ItemId";       // New / Mod items
inline constexpr char GunAttr_Num[] = "Num";             // Del items; Page
inline constexpr char GunAttr_Vid[] = "Vid";             // Page, PageRes
inline constexpr char GunAttr_PageNo[] = "PageNo";       // Page
inline constexpr char GunAttr_Str[] = "Str";             // Page
inline constexpr char GunAttr_Cnt[] = "Cnt";             // PageRes, written, not read
inline constexpr char GunAttr_VIdx[] = "VIdx";           // PageRes
inline constexpr char GunAttr_VTotal[] = "VTotal";       // PageRes
inline constexpr char GunAttr_Row[] = "Row";             // PageRes child, one per row
inline constexpr char GunAttr_RowColumn[] = "A";         // the name the writer gives every column

// Host properties (item 0 is the session, items 1..n players).
inline constexpr char GunProp_GName[] = "GName";         // the session name (CreateSession)
inline constexpr char GunProp_GameV[] = "GameV";         // IGunConnection::Initialize argument 2
inline constexpr char GunProp_Locale[] = "Locale";       // IGunConnection::Initialize argument 3
inline constexpr char GunProp_NumP[] = "NumP";           // number of players, added when sent
inline constexpr char GunProp_User[] = "User";           // a player's name (AddPlayer)

// The 64-character alphabet of binary values (0x10050140; encoder 0x10002790, decoder
// 0x10002660): the bytes as one little-endian number, six bits per character from the least
// significant end, no padding.
inline constexpr char GGunTextAlphabet[] = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789!.";

// The library's HRESULTs (facility 0x112), with the texts of its message table resource.
#define GUN_RESULT(Value) static_cast<HRESULT>(Value)
// General.
inline constexpr HRESULT GUN_E_VERSION = GUN_RESULT(0xC1120001);              // The requested component version in not available.
inline constexpr HRESULT GUN_E_BUFFERTOOSMALL = GUN_RESULT(0xC1120002);       // The provided buffer is too small to complete the operation.
inline constexpr HRESULT GUN_E_INTERNAL = GUN_RESULT(0xC1120003);             // An internal error occurred.
inline constexpr HRESULT GUN_E_BADSTATUS = GUN_RESULT(0xC1120004);            // The ZoneTech object status is not in an expected state.
inline constexpr HRESULT GUN_E_STRINGTOOLONG = GUN_RESULT(0xC1120005);        // The string exceeds the maximum supported string length for this operation.
inline constexpr HRESULT GUN_E_PENDING = GUN_RESULT(0xC1120006);              // The operation is pending.
inline constexpr HRESULT GUN_E_ATTRIBUTENOTFOUND = GUN_RESULT(0xC1120007);    // The Attribute was not found.
inline constexpr HRESULT GUN_E_NOTINITIALIZED = GUN_RESULT(0xC1120008);       // The Init method for this object must be called before this operation.
inline constexpr HRESULT GUN_E_ALREADYINITIALIZED = GUN_RESULT(0xC1120009);   // The Init method cannot be called more than once on this object.
inline constexpr HRESULT GUN_E_WRONGTHREAD = GUN_RESULT(0xC112000A);          // Call to object was made on the wrong thread.
inline constexpr HRESULT GUN_E_TEXT = GUN_RESULT(0xC112000B);                 // %1
inline constexpr HRESULT GUN_E_UNCONVERTIBLE = GUN_RESULT(0xC112000C);        // An unconvertible character was found while converting strings.
inline constexpr HRESULT GUN_E_READONLY = GUN_RESULT(0xC112000D);             // An illegal operation was attempted on a readonly object.
inline constexpr HRESULT GUN_E_MISSINGOBJECT = GUN_RESULT(0xC112000E);        // An operation failed due a missing object.
inline constexpr HRESULT GUN_E_INVALIDOPERATION = GUN_RESULT(0xC112000F);     // The attempted operation is invalid for this object.
inline constexpr HRESULT GUN_E_TIMEOUT = GUN_RESULT(0xC1120010);              // The attempted operation did not complete in the allotted time.
inline constexpr HRESULT GUN_E_NOTLOGGEDON = GUN_RESULT(0xC1120011);          // The attempted operation requires the user to be logged on.
inline constexpr HRESULT GUN_E_INVALIDUSER = GUN_RESULT(0xC1120012);          // The attempted operation failed because the user specified was invalid
inline constexpr HRESULT GUN_E_INVALIDARGUMENT = GUN_RESULT(0xC1120013);      // The attempted operation failed because the argument specified was invalid
inline constexpr HRESULT GUN_E_EXISTS = GUN_RESULT(0xC1120014);               // The item specified already exists.
inline constexpr HRESULT GUN_E_ALREADYCLOSED = GUN_RESULT(0xC1120015);        // Attempted to close an object that was already closed previously.
inline constexpr HRESULT GUN_E_ALREADYLOGGEDIN = GUN_RESULT(0xC1120016);      // User is already logged in.
inline constexpr HRESULT GUN_E_ATTRIBUTENOTSET = GUN_RESULT(0xC1120017);      // A required attribute was not set.
inline constexpr HRESULT GUN_E_DENIED = GUN_RESULT(0xC1120018);               // Request was denied.
inline constexpr HRESULT GUN_E_LIMIT = GUN_RESULT(0xC1120019);                // A Limit on the requested resource was reached.
// Socket and connection.
inline constexpr HRESULT GUN_E_WINSOCKINIT = GUN_RESULT(0xC1120400);          // Failed to initialize the Windows Sockets library.
inline constexpr HRESULT GUN_E_CONNECTFAILED = GUN_RESULT(0xC1120401);        // Failed to connect to the specified server.
inline constexpr HRESULT GUN_E_CONNECTIONCLOSED = GUN_RESULT(0xC1120402);     // The connection was closed by one of the communicating parties.
inline constexpr HRESULT GUN_E_SENDFAILED = GUN_RESULT(0xC1120403);           // Failed to send data to the connected server.
inline constexpr HRESULT GUN_E_ADAPTERQUERY = GUN_RESULT(0xC1120404);         // Failed to query information about the TCP/IP adapter.
inline constexpr HRESULT GUN_E_NOTCONNECTED = GUN_RESULT(0xC1120405);         // The connection is not established.
inline constexpr HRESULT GUN_E_WINSOCK = GUN_RESULT(0xC1120406);              // A unexpected winsock error occurred.  Use WSAGetLastError to retreive the specific error code.
inline constexpr HRESULT GUN_E_RECEIVEFAILED = GUN_RESULT(0xC1120407);        // Failed to receive data from the connected server.
inline constexpr HRESULT GUN_E_TOOMANYPENDING = GUN_RESULT(0xC1120408);       // The Maximum number of pending operations has been exceeded.
inline constexpr HRESULT GUN_E_CLOSEDBYNETWORK = GUN_RESULT(0xC1120409);      // The connection was closed by the network.
inline constexpr HRESULT GUN_E_DROPPED_0A = GUN_RESULT(0xC112040A);           // Temporary fine grain error code for debugging why we are dropping connections.
inline constexpr HRESULT GUN_E_DROPPED_0B = GUN_RESULT(0xC112040B);           // (same text)
inline constexpr HRESULT GUN_E_DROPPED_0C = GUN_RESULT(0xC112040C);           // (same text); 0x10008c90 by terminate reason
inline constexpr HRESULT GUN_E_DROPPED_0D = GUN_RESULT(0xC112040D);           // (same text)
inline constexpr HRESULT GUN_E_DROPPED_0E = GUN_RESULT(0xC112040E);           // (same text)
inline constexpr HRESULT GUN_E_DROPPED_0F = GUN_RESULT(0xC112040F);           // (same text)
// ZoneAuth.
inline constexpr HRESULT GUN_E_AUTH_BADSTATUS = GUN_RESULT(0xC1120800);       // The ZoneAuth Session status is not in an expected state.
inline constexpr HRESULT GUN_E_AUTH_INCOMPLETE = GUN_RESULT(0xC1120801);      // The ZoneAuth Session has not yet completed authentication.
inline constexpr HRESULT GUN_E_AUTH_TIMEOUT = GUN_RESULT(0xC1120802);         // The ZoneAuth Session was failed because the connection was timed out by the client.
inline constexpr HRESULT GUN_E_AUTH_BADPACKET = GUN_RESULT(0xC1120803);       // The ZoneAuth Session received an invalid packet from the server.
inline constexpr HRESULT GUN_E_AUTH_CANCELLED = GUN_RESULT(0xC1120804);       // The ZoneAuth Session was cancelled by the user.
inline constexpr HRESULT GUN_E_AUTH_FAILED = GUN_RESULT(0xC1120805);          // The ZoneAuth Session's credentials failed authentication.
inline constexpr HRESULT GUN_E_AUTH_BADTICKET = GUN_RESULT(0xC1120806);       // The ZoneAuth Ticket provided was invalid.
inline constexpr HRESULT GUN_E_AUTH_NOCACHE = GUN_RESULT(0xC1120807);         // There are no cache credentials to provide re-authentication against.
inline constexpr HRESULT GUN_E_AUTH_NOLOGIN = GUN_RESULT(0xC1120808);         // There is not previously stored login information.
// ZoneTech / ZoneMatch.
inline constexpr HRESULT GUN_E_NOKEY = GUN_RESULT(0xC1120C00);                // The specified key does not exist.
inline constexpr HRESULT GUN_E_NOPLAYER = GUN_RESULT(0xC1120C01);             // The specified player ID does not exist.
inline constexpr HRESULT GUN_E_PLAYEREXISTS = GUN_RESULT(0xC1120C02);         // The specified player ID already exists.
inline constexpr HRESULT GUN_E_READONLYATTRIBUTE = GUN_RESULT(0xC1120C03);    // Cannot assign to a read only attribute.
inline constexpr HRESULT GUN_E_PROTOCOL = GUN_RESULT(0xC1120C04);             // An error in the ZoneTech network protocol was encountered.
inline constexpr HRESULT GUN_E_PROTOCOLVERSION = GUN_RESULT(0xC1120C05);      // Incompatible Protocol version mismatch.
inline constexpr HRESULT GUN_E_NOMATCHSERVER = GUN_RESULT(0xC1120C06);        // The ZoneMatch Server for the specified Game GUID is not found.
inline constexpr HRESULT GUN_E_RUNNING = GUN_RESULT(0xC1120C07);              // Object is already running.
inline constexpr HRESULT GUN_E_CLOSED = GUN_RESULT(0xC1120C08);               // Object is closed.
inline constexpr HRESULT GUN_E_NOCOLUMN = GUN_RESULT(0xC1120C09);             // Supplied column does not exist.
inline constexpr HRESULT GUN_E_DISCONNECTED = GUN_RESULT(0xC1120C0A);         // Client is disconnected from the server.
inline constexpr HRESULT GUN_E_NOTREADY = GUN_RESULT(0xC1120C0B);             // The Object is not ready to perform the request operation at this time.
inline constexpr HRESULT GUN_E_CANNOTDELETE = GUN_RESULT(0xC1120C0C);         // Cannot delete this attribute.
// Account.
inline constexpr HRESULT GUN_E_USERNAMEINUSE = GUN_RESULT(0xC1121000);        // Specified username is already in use.
inline constexpr HRESULT GUN_E_USERNAMELENGTH = GUN_RESULT(0xC1121001);       // The length of the user name is invalid.
inline constexpr HRESULT GUN_E_USERNAMEOBSCENE = GUN_RESULT(0xC1121002);      // The username was determined to contain obscenity.
inline constexpr HRESULT GUN_E_BADPASSWORD = GUN_RESULT(0xC1121003);          // The password specified is invalid
inline constexpr HRESULT GUN_E_BADUSERID = GUN_RESULT(0xC1121004);            // The userid specified is invalid.
inline constexpr HRESULT GUN_E_ACCOUNTLOCKED = GUN_RESULT(0xC1121005);        // The account indicated is locked.
inline constexpr HRESULT GUN_E_BADMACHINEADDRESS = GUN_RESULT(0xC1121006);    // The machine address specified is invalid.
inline constexpr HRESULT GUN_E_BADCREDENTIALS = GUN_RESULT(0xC1121007);       // The username and/or password specified is not valid.
inline constexpr HRESULT GUN_E_CHANGEDTOORECENTLY = GUN_RESULT(0xC1121008);   // Account changed too recently.
inline constexpr HRESULT GUN_E_ALREADYONLIST = GUN_RESULT(0xC1121009);        // An attempt was made to add a user to a list they are already on.
// Friends.
inline constexpr HRESULT GUN_E_LISTADDFAILED = GUN_RESULT(0xC1121400);        // Attempt to add item to list failed unexpectedly.
inline constexpr HRESULT GUN_E_NOTINLIST = GUN_RESULT(0xC1121401);            // Item not in list.
inline constexpr HRESULT GUN_E_NOTREQUESTED = GUN_RESULT(0xC1121402);         // The attempted operation was not requested by the target.
inline constexpr HRESULT GUN_E_DONOTDISTURB = GUN_RESULT(0xC1121403);         // The target user has their do not disturb state flag set.
inline constexpr HRESULT GUN_E_ALREADYPENDING = GUN_RESULT(0xC1121404);       // The operation is already pending and cannot be submitted again until it completes.
// Chat.
inline constexpr HRESULT GUN_E_NOROOM = GUN_RESULT(0xC1121800);               // The room specified doesn't exist.
inline constexpr HRESULT GUN_E_ALREADYINROOM = GUN_RESULT(0xC1121801);        // User is already in a chat room.
inline constexpr HRESULT GUN_E_NOTINVITED = GUN_RESULT(0xC1121802);           // User was not invited to join private chat room.
inline constexpr HRESULT GUN_E_ROOMFULL = GUN_RESULT(0xC1121803);             // User was not allowed to join chat room because limit of users in room has been reached.
// XML parser.
inline constexpr HRESULT GUN_E_XML_SYNTAX = GUN_RESULT(0xC1121C00);           // An XML syntax error has be encountered.
inline constexpr HRESULT GUN_E_XML_TOOMANYATTRIBUTES = GUN_RESULT(0xC1121C01);// An XML tag has too many attribute fields.
inline constexpr HRESULT GUN_E_XML_TAGMISMATCH = GUN_RESULT(0xC1121C02);      // The XML Start and End Tags do Not Match.
inline constexpr HRESULT GUN_E_XML_BADINDEX = GUN_RESULT(0xC1121C03);         // The index provided does not address a valid item.
inline constexpr HRESULT GUN_E_XML_NOTFOUND = GUN_RESULT(0xC1121C04);         // The requested named item was not found.
inline constexpr HRESULT GUN_E_XML_NESTING = GUN_RESULT(0xC1121C05);          // The nesting of tags exceeded the buffer space of the parser.
inline constexpr HRESULT GUN_E_XML_AMPERSAND = GUN_RESULT(0xC1121C06);        // An incorrect Ampersand encoding was found in an XML string.
#undef GUN_RESULT
