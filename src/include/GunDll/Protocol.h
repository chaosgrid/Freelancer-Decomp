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
enum GunMessageType : unsigned long
{
    GUN_TYPE_CONNECT = 0x1100,
    GUN_TYPE_CON_INFO = 0x1103,
    GUN_TYPE_CONNECT_RES = 0x1200,
    GUN_TYPE_CON_INFO_RES = 0x1203,
    GUN_TYPE_CONNECT_EV = 0x1300,
    GUN_TYPE_DISCONNECT_EV = 0x1301,
    GUN_TYPE_CONNECT_FAILED_EV = 0x1302,
    GUN_TYPE_LOGIN = 0x2100,
    GUN_TYPE_LOGIN_RES = 0x2200,
    GUN_TYPE_LOGOUT = 0x2101,
    GUN_TYPE_LOGOUT_RES = 0x2201,
    GUN_TYPE_LOGOUT_EV = 0x2301,
    GUN_TYPE_CREATE_ACCOUNT = 0x2102,
    GUN_TYPE_CREATE_ACCOUNT_RES = 0x2202,
    GUN_TYPE_CHANGE_PASSWORD = 0x2103,
    GUN_TYPE_CHANGE_PASSWORD_RES = 0x2203,
    GUN_TYPE_CHANGE_PASSWORD_FROM_HINT = 0x2104,
    GUN_TYPE_CHANGE_PASSWORD_FROM_HINT_RES = 0x2204,
    GUN_TYPE_GET_ACCOUNT_STATUS = 0x2105,
    GUN_TYPE_GET_ACCOUNT_STATUS_RES = 0x2205,
    GUN_TYPE_GET_PASSWORD_HINT = 0x2106,
    GUN_TYPE_GET_PASSWORD_HINT_RES = 0x2206,
    GUN_TYPE_LOGIN_DUP = 0x2107,
    GUN_TYPE_LOGIN_DUP_RES = 0x2207,
    GUN_TYPE_LOGIN_DUP_EV = 0x2307,
    GUN_TYPE_GET_NEWS = 0x3100,
    GUN_TYPE_GET_NEWS_RES = 0x3200,
    GUN_TYPE_NEWS_EV = 0x3301,
    GUN_TYPE_GET_FRIENDS_LIST = 0x4100,
    GUN_TYPE_GET_FRIENDS_LIST_RES = 0x4200,
    GUN_TYPE_FRIEND_ADD = 0x4101,
    GUN_TYPE_FRIEND_ADD_RES = 0x4201,
    GUN_TYPE_FRIEND_DELETE = 0x4102,
    GUN_TYPE_FRIEND_DELETE_RES = 0x4202,
    GUN_TYPE_GET_IGNORED_LIST = 0x4103,
    GUN_TYPE_GET_IGNORED_LIST_RES = 0x4203,
    GUN_TYPE_IGNORED_ADD = 0x4104,
    GUN_TYPE_IGNORED_ADD_RES = 0x4204,
    GUN_TYPE_IGNORED_DELETE = 0x4105,
    GUN_TYPE_IGNORED_DELETE_RES = 0x4205,
    GUN_TYPE_GET_ID_FROM_NAME = 0x4106,
    GUN_TYPE_GET_ID_FROM_NAME_RES = 0x4206,
    GUN_TYPE_GET_NAME_FROM_ID = 0x4107,
    GUN_TYPE_GET_NAME_FROM_ID_RES = 0x4207,
    GUN_TYPE_FLAGS = 0x4108,
    GUN_TYPE_FLAGS_RES = 0x4208,
    GUN_TYPE_WHERE_IS = 0x4109,
    GUN_TYPE_WHERE_IS_RES = 0x4209,
    GUN_TYPE_SET_LOC = 0x410a,
    GUN_TYPE_SET_LOC_RES = 0x420a,
    GUN_TYPE_ACCEPT_ADD_FRIEND = 0x410b,
    GUN_TYPE_ACCEPT_ADD_FRIEND_RES = 0x420b,
    GUN_TYPE_F_START = 0x430c,
    GUN_TYPE_FRIEND_STAT = 0x430d,
    GUN_TYPE_FRIEND_REQUEST = 0x430e,
    GUN_TYPE_FRIEND_ADD_COMPLETE = 0x430f,
    GUN_TYPE_FR_LIST_EV = 0x4601,
    GUN_TYPE_FR_STATUS_EV = 0x4602,
    GUN_TYPE_FR_ADD_REQ_EV = 0x4603,
    GUN_TYPE_FR_ADD_COMPLETE_EV = 0x4604,
    GUN_TYPE_GET_LIST_OF_ROOMS = 0x5100,
    GUN_TYPE_GET_LIST_OF_ROOMS_RES = 0x5200,
    GUN_TYPE_JOIN_ROOM = 0x5101,
    GUN_TYPE_JOIN_ROOM_RES = 0x5201,
    GUN_TYPE_LEAVE_ROOM = 0x5102,
    GUN_TYPE_LEAVE_ROOM_RES = 0x5202,
    GUN_TYPE_LEAVE_ALL_ROOMS = 0x5103,
    GUN_TYPE_LEAVE_ALL_ROOMS_RES = 0x5203,
    GUN_TYPE_GET_USERS_IN_ROOM = 0x5104,
    GUN_TYPE_GET_USERS_IN_ROOM_RES = 0x5204,
    GUN_TYPE_SEND_TO_ROOM = 0x5105,
    GUN_TYPE_SEND_TO_ROOM_RES = 0x5205,
    GUN_TYPE_SEND_TO_USER = 0x5106,
    GUN_TYPE_SEND_TO_USER_RES = 0x5206,
    GUN_TYPE_GET_SQUELCH_LIST = 0x5107,
    GUN_TYPE_GET_SQUELCH_LIST_RES = 0x5207,
    GUN_TYPE_SQUELCH_ADD = 0x5108,
    GUN_TYPE_SQUELCH_ADD_RES = 0x5208,
    GUN_TYPE_SQUELCH_DELETE = 0x5109,
    GUN_TYPE_SQUELCH_DELETE_RES = 0x5209,
    GUN_TYPE_CREATE_ROOM = 0x510a,
    GUN_TYPE_CREATE_ROOM_RES = 0x520a,
    GUN_TYPE_ROOM_OWNER = 0x510b,
    GUN_TYPE_ROOM_OWNER_RES = 0x520b,
    GUN_TYPE_ASSIGN_OWNERSHIP = 0x510c,
    GUN_TYPE_ASSIGN_OWNERSHIP_RES = 0x520c,
    GUN_TYPE_SET_ROOM_MODE = 0x510d,
    GUN_TYPE_SET_ROOM_MODE_RES = 0x520d,
    GUN_TYPE_SET_ROOM_TOPIC = 0x510e,
    GUN_TYPE_SET_ROOM_TOPIC_RES = 0x520e,
    GUN_TYPE_INVITE_USER = 0x510f,
    GUN_TYPE_INVITE_USER_RES = 0x520f,
    GUN_TYPE_KICK_OUT_USER = 0x5110,
    GUN_TYPE_KICK_OUT_USER_RES = 0x5210,
    GUN_TYPE_CT_CREATE = 0x5150,
    GUN_TYPE_CT_CREATE_RES = 0x5250,
    GUN_TYPE_CT_JOIN = 0x5151,
    GUN_TYPE_CT_JOIN_RES = 0x5251,
    GUN_TYPE_CT_LEAVE = 0x5152,
    GUN_TYPE_CT_LEAVE_RES = 0x5252,
    GUN_TYPE_CT_LEAVE_ALL = 0x5153,
    GUN_TYPE_CT_LEAVE_ALL_RES = 0x5253,
    GUN_TYPE_CT_TELL = 0x5154,
    GUN_TYPE_CT_TELL_R = 0x5254,
    GUN_TYPE_CT_U_TELL = 0x5155,
    GUN_TYPE_CT_U_TELL_R = 0x5255,
    GUN_TYPE_CT_GET_ROOM_INFO = 0x5156,
    GUN_TYPE_CT_GET_ROOM_INFO_RES = 0x5256,
    GUN_TYPE_CT_SET_ROOM_OWNER = 0x5157,
    GUN_TYPE_CT_SET_ROOM_OWNER_RES = 0x5257,
    GUN_TYPE_CT_SET_ROOM_OPTION = 0x5158,
    GUN_TYPE_CT_SET_ROOM_OPTION_RES = 0x5258,
    GUN_TYPE_CT_INVITE_USER = 0x5159,
    GUN_TYPE_CT_INVITE_USER_RES = 0x5259,
    GUN_TYPE_CT_KICK_OUT_USER = 0x515a,
    GUN_TYPE_CT_KICK_OUT_USER_RES = 0x525a,
    GUN_TYPE_ENTER_EV = 0x5311,
    GUN_TYPE_LEAVE_EV = 0x5312,
    GUN_TYPE_R_TELL_EV = 0x5313,
    GUN_TYPE_U_TELL_EV = 0x5314,
    GUN_TYPE_KICKED_OUT_EV = 0x5315,
    GUN_TYPE_RECEIVE_OWNERSHIP_EV = 0x5316,
    GUN_TYPE_INVITE_EV = 0x5317,
    GUN_TYPE_CT_ENTER_EV = 0x5350,
    GUN_TYPE_CT_LEAVE_EV = 0x5351,
    GUN_TYPE_CT_TELL_EV = 0x5352,
    GUN_TYPE_CT_RECEIVE_OWNERSHIP_EV = 0x5353,
    GUN_TYPE_CT_INVITED_EV = 0x5354,
    GUN_TYPE_CT_KICKED_OUT_EV = 0x5355,
    GUN_TYPE_HOST_DATA = 0x7100,
    GUN_TYPE_VIEW_LIST = 0x7102,
    GUN_TYPE_HDR_ROW = 0x7103,
    GUN_TYPE_PAGE = 0x7104,
    GUN_TYPE_ROW_PG = 0x7105,
    GUN_TYPE_HOST_DATA_RES = 0x7200,
    GUN_TYPE_VIEW_LIST_RES = 0x7202,
    GUN_TYPE_HDR_ROW_RES = 0x7203,
    GUN_TYPE_PAGE_RES = 0x7204,
    GUN_TYPE_ROW_PG_RES = 0x7205,
    GUN_TYPE_FR_LOGIN = 0x8100,
    GUN_TYPE_FR_LOGOUT = 0x8101,
    GUN_TYPE_FR_FRIEND_ADD = 0x8102,
    GUN_TYPE_FR_FRIEND_DEL = 0x8103,
    GUN_TYPE_FR_IGNORE_ADD = 0x8104,
    GUN_TYPE_FR_IGNORE_DEL = 0x8105,
    GUN_TYPE_FR_GET_FRIENDS_LIST = 0x8106,
    GUN_TYPE_FR_FLAGS = 0x8107,
    GUN_TYPE_FR_SET_LOC = 0x8108,
    GUN_TYPE_FR_WHERE_IS = 0x8109,
    GUN_TYPE_FR_GET_IGNORE_LIST = 0x810a,
    GUN_TYPE_FR_ACCEPT_ADD = 0x810b,
    GUN_TYPE_FR_ADD_WATCHER = 0x810c,
    GUN_TYPE_FR_ADD_CHECK = 0x810d,
    GUN_TYPE_FR_ADMIN = 0x810e,
    GUN_TYPE_FR_SIMPLE_RES = 0x8201,
    GUN_TYPE_FR_VAL_RES = 0x8202,
    GUN_TYPE_FR_LIST_RES = 0x8203,
    GUN_TYPE_FR_USER_INFO_RES = 0x8204,
    GUN_TYPE_DS_CR = 0xa100,
    GUN_TYPE_DS_GET = 0xa101,
    GUN_TYPE_DS_GET_BY_ID = 0xa102,
    GUN_TYPE_DS_DEL = 0xa103,
    GUN_TYPE_DS_REGISTER_SERVER = 0xa104,
    GUN_TYPE_DS_GET_LOAD = 0xa105,
    GUN_TYPE_DS_CR_R = 0xa200,
    GUN_TYPE_DS_GET_R = 0xa201,
    GUN_TYPE_DS_GET_BY_ID_R = 0xa202,
    GUN_TYPE_DS_DEL_R = 0xa203,
    GUN_TYPE_DS_REGISTER_SERVER_R = 0xa204,
    GUN_TYPE_DS_GET_LOAD_R = 0xa205,
    GUN_TYPE_DS_ADD_SERVER_EV = 0xa300,
    GUN_TYPE_M_HOST_DATA = 0xc100,
    GUN_TYPE_M_HOST_CLOSE = 0xc101,
    GUN_TYPE_M_GET_VIEW_LIST = 0xc102,
    GUN_TYPE_M_GET_HEAD_ROW = 0xc103,
    GUN_TYPE_M_PAGE = 0xc104,
    GUN_TYPE_M_ROW_PAGE = 0xc105,
    GUN_TYPE_M_PAGE_W_FRDS = 0xc106,
    GUN_TYPE_M_HOST_DATA_RES = 0xc200,
    GUN_TYPE_M_HOST_CLOSE_RES = 0xc201,
    GUN_TYPE_M_GET_VIEW_LIST_RES = 0xc202,
    GUN_TYPE_M_GET_HEAD_ROW_RES = 0xc203,
    GUN_TYPE_M_PAGE_RES = 0xc204,
    GUN_TYPE_M_ROW_PAGE_RES = 0xc205,
    GUN_TYPE_M_PAGE_W_FRDS_RES = 0xc206,
};

// One entry of the element-name table 0x10050650.
struct GunMessageName
{
    unsigned long type;
    const char* element;
};

// The table in the original's order: 0x1001b110 compares the root element's name with each
// entry in turn (case-insensitive) and takes the first match. "ConInfo" is listed twice
// (entries 1 and 3).
inline constexpr GunMessageName g_GunMessageNames[184] = {
    {GUN_TYPE_CONNECT, "Connect"},
    {GUN_TYPE_CON_INFO, "ConInfo"},
    {GUN_TYPE_CONNECT_RES, "ConnectRes"},
    {GUN_TYPE_CON_INFO, "ConInfo"},
    {GUN_TYPE_CON_INFO_RES, "ConInfoRes"},
    {GUN_TYPE_CONNECT_EV, "ConnectEv"},
    {GUN_TYPE_DISCONNECT_EV, "DisconnectEv"},
    {GUN_TYPE_LOGIN, "Login"},
    {GUN_TYPE_LOGIN_RES, "LoginRes"},
    {GUN_TYPE_LOGOUT, "Logout"},
    {GUN_TYPE_LOGOUT_RES, "LogoutRes"},
    {GUN_TYPE_CREATE_ACCOUNT, "CreateAccount"},
    {GUN_TYPE_CREATE_ACCOUNT_RES, "CreateAccountRes"},
    {GUN_TYPE_CHANGE_PASSWORD, "ChangePassword"},
    {GUN_TYPE_CHANGE_PASSWORD_RES, "ChangePasswordRes"},
    {GUN_TYPE_CHANGE_PASSWORD_FROM_HINT, "ChangePasswordFromHint"},
    {GUN_TYPE_CHANGE_PASSWORD_FROM_HINT_RES, "ChangePasswordFromHintRes"},
    {GUN_TYPE_GET_ACCOUNT_STATUS, "GetAccountStatus"},
    {GUN_TYPE_GET_ACCOUNT_STATUS_RES, "GetAccountStatusRes"},
    {GUN_TYPE_GET_PASSWORD_HINT, "GetPasswordHint"},
    {GUN_TYPE_GET_PASSWORD_HINT_RES, "GetPasswordHintRes"},
    {GUN_TYPE_LOGIN_DUP, "LoginDup"},
    {GUN_TYPE_LOGIN_DUP_RES, "LoginDupRes"},
    {GUN_TYPE_LOGIN_DUP_EV, "LoginDupEv"},
    {GUN_TYPE_GET_NEWS, "GetNews"},
    {GUN_TYPE_GET_NEWS_RES, "GetNewsRes"},
    {GUN_TYPE_NEWS_EV, "NewsEv"},
    {GUN_TYPE_GET_FRIENDS_LIST, "GetFriendsList"},
    {GUN_TYPE_GET_FRIENDS_LIST_RES, "GetFriendsListRes"},
    {GUN_TYPE_FRIEND_ADD, "FriendAdd"},
    {GUN_TYPE_FRIEND_ADD_RES, "FriendAddRes"},
    {GUN_TYPE_FRIEND_DELETE, "FriendDelete"},
    {GUN_TYPE_FRIEND_DELETE_RES, "FriendDeleteRes"},
    {GUN_TYPE_GET_IGNORED_LIST, "GetIgnoredList"},
    {GUN_TYPE_GET_IGNORED_LIST_RES, "GetIgnoredListRes"},
    {GUN_TYPE_IGNORED_ADD, "IgnoredAdd"},
    {GUN_TYPE_IGNORED_ADD_RES, "IgnoredAddRes"},
    {GUN_TYPE_IGNORED_DELETE, "IgnoredDelete"},
    {GUN_TYPE_IGNORED_DELETE_RES, "IgnoredDeleteRes"},
    {GUN_TYPE_GET_ID_FROM_NAME, "GetIdFromName"},
    {GUN_TYPE_GET_ID_FROM_NAME_RES, "GetIdFromNameRes"},
    {GUN_TYPE_GET_NAME_FROM_ID, "GetNameFromId"},
    {GUN_TYPE_GET_NAME_FROM_ID_RES, "GetNameFromIdRes"},
    {GUN_TYPE_FLAGS, "Flags"},
    {GUN_TYPE_FLAGS_RES, "FlagsRes"},
    {GUN_TYPE_WHERE_IS, "WhereIs"},
    {GUN_TYPE_WHERE_IS_RES, "WhereIsRes"},
    {GUN_TYPE_SET_LOC, "SetLoc"},
    {GUN_TYPE_SET_LOC_RES, "SetLocRes"},
    {GUN_TYPE_ACCEPT_ADD_FRIEND, "AcceptAddFriend"},
    {GUN_TYPE_ACCEPT_ADD_FRIEND_RES, "AcceptAddFriendRes"},
    {GUN_TYPE_F_START, "FStart"},
    {GUN_TYPE_FRIEND_STAT, "FriendStat"},
    {GUN_TYPE_FRIEND_REQUEST, "FriendRequest"},
    {GUN_TYPE_FRIEND_ADD_COMPLETE, "FriendAddComplete"},
    {GUN_TYPE_GET_LIST_OF_ROOMS, "GetListOfRooms"},
    {GUN_TYPE_GET_LIST_OF_ROOMS_RES, "GetListOfRoomsRes"},
    {GUN_TYPE_JOIN_ROOM, "JoinRoom"},
    {GUN_TYPE_JOIN_ROOM_RES, "JoinRoomRes"},
    {GUN_TYPE_LEAVE_ROOM, "LeaveRoom"},
    {GUN_TYPE_LEAVE_ROOM_RES, "LeaveRoomRes"},
    {GUN_TYPE_LEAVE_ALL_ROOMS, "LeaveAllRooms"},
    {GUN_TYPE_LEAVE_ALL_ROOMS_RES, "LeaveAllRoomsRes"},
    {GUN_TYPE_GET_USERS_IN_ROOM, "GetUsersInRoom"},
    {GUN_TYPE_GET_USERS_IN_ROOM_RES, "GetUsersInRoomRes"},
    {GUN_TYPE_SEND_TO_ROOM, "SendToRoom"},
    {GUN_TYPE_SEND_TO_ROOM_RES, "SendToRoomRes"},
    {GUN_TYPE_SEND_TO_USER, "SendToUser"},
    {GUN_TYPE_SEND_TO_USER_RES, "SendToUserRes"},
    {GUN_TYPE_GET_SQUELCH_LIST, "GetSquelchList"},
    {GUN_TYPE_GET_SQUELCH_LIST_RES, "GetSquelchListRes"},
    {GUN_TYPE_SQUELCH_ADD, "SquelchAdd"},
    {GUN_TYPE_SQUELCH_ADD_RES, "SquelchAddRes"},
    {GUN_TYPE_SQUELCH_DELETE, "SquelchDelete"},
    {GUN_TYPE_SQUELCH_DELETE_RES, "SquelchDeleteRes"},
    {GUN_TYPE_CREATE_ROOM, "CreateRoom"},
    {GUN_TYPE_CREATE_ROOM_RES, "CreateRoomRes"},
    {GUN_TYPE_ROOM_OWNER, "RoomOwner"},
    {GUN_TYPE_ROOM_OWNER_RES, "RoomOwnerRes"},
    {GUN_TYPE_ASSIGN_OWNERSHIP, "AssignOwnership"},
    {GUN_TYPE_ASSIGN_OWNERSHIP_RES, "AssignOwnershipRes"},
    {GUN_TYPE_SET_ROOM_MODE, "SetRoomMode"},
    {GUN_TYPE_SET_ROOM_MODE_RES, "SetRoomModeRes"},
    {GUN_TYPE_SET_ROOM_TOPIC, "SetRoomTopic"},
    {GUN_TYPE_SET_ROOM_TOPIC_RES, "SetRoomTopicRes"},
    {GUN_TYPE_INVITE_USER, "InviteUser"},
    {GUN_TYPE_INVITE_USER_RES, "InviteUserRes"},
    {GUN_TYPE_KICK_OUT_USER, "KickOutUser"},
    {GUN_TYPE_KICK_OUT_USER_RES, "KickOutUserRes"},
    {GUN_TYPE_CT_CREATE, "CtCreate"},
    {GUN_TYPE_CT_CREATE_RES, "CtCreateRes"},
    {GUN_TYPE_CT_JOIN, "CtJoin"},
    {GUN_TYPE_CT_JOIN_RES, "CtJoinRes"},
    {GUN_TYPE_CT_LEAVE_ALL, "CtLeaveAll"},
    {GUN_TYPE_CT_LEAVE_ALL_RES, "CtLeaveAllRes"},
    {GUN_TYPE_CT_LEAVE, "CtLeave"},
    {GUN_TYPE_CT_LEAVE_RES, "CtLeaveRes"},
    {GUN_TYPE_CT_TELL, "CtTell"},
    {GUN_TYPE_CT_TELL_R, "CtTellR"},
    {GUN_TYPE_CT_U_TELL, "CtUTell"},
    {GUN_TYPE_CT_U_TELL_R, "CtUTellR"},
    {GUN_TYPE_CT_GET_ROOM_INFO, "CtGetRoomInfo"},
    {GUN_TYPE_CT_GET_ROOM_INFO_RES, "CtGetRoomInfoRes"},
    {GUN_TYPE_CT_SET_ROOM_OWNER, "CtSetRoomOwner"},
    {GUN_TYPE_CT_SET_ROOM_OWNER_RES, "CtSetRoomOwnerRes"},
    {GUN_TYPE_CT_SET_ROOM_OPTION, "CtSetRoomOption"},
    {GUN_TYPE_CT_SET_ROOM_OPTION_RES, "CtSetRoomOptionRes"},
    {GUN_TYPE_CT_INVITE_USER, "CtInviteUser"},
    {GUN_TYPE_CT_INVITE_USER_RES, "CtInviteUserRes"},
    {GUN_TYPE_CT_KICK_OUT_USER, "CtKickOutUser"},
    {GUN_TYPE_CT_KICK_OUT_USER_RES, "CtKickOutUserRes"},
    {GUN_TYPE_CT_ENTER_EV, "CtEnterEv"},
    {GUN_TYPE_CT_LEAVE_EV, "CtLeaveEv"},
    {GUN_TYPE_CT_TELL_EV, "CtTellEv"},
    {GUN_TYPE_CT_RECEIVE_OWNERSHIP_EV, "CtReceiveOwnershipEv"},
    {GUN_TYPE_CT_INVITED_EV, "CtInvitedEv"},
    {GUN_TYPE_CT_KICKED_OUT_EV, "CtKickedOutEv"},
    {GUN_TYPE_ENTER_EV, "EnterEv"},
    {GUN_TYPE_LEAVE_EV, "LeaveEv"},
    {GUN_TYPE_R_TELL_EV, "RTellEv"},
    {GUN_TYPE_U_TELL_EV, "UTellEv"},
    {GUN_TYPE_KICKED_OUT_EV, "KickedOutEv"},
    {GUN_TYPE_RECEIVE_OWNERSHIP_EV, "ReceiveOwnershipEv"},
    {GUN_TYPE_INVITE_EV, "InviteEv"},
    {GUN_TYPE_HOST_DATA, "HostData"},
    {GUN_TYPE_HOST_DATA_RES, "HostDataRes"},
    {GUN_TYPE_VIEW_LIST, "ViewList"},
    {GUN_TYPE_VIEW_LIST_RES, "ViewListRes"},
    {GUN_TYPE_HDR_ROW, "HdrRow"},
    {GUN_TYPE_HDR_ROW_RES, "HdrRowRes"},
    {GUN_TYPE_PAGE, "Page"},
    {GUN_TYPE_PAGE_RES, "PageRes"},
    {GUN_TYPE_ROW_PG, "RowPg"},
    {GUN_TYPE_ROW_PG_RES, "RowPgRes"},
    {GUN_TYPE_M_HOST_DATA, "MHostData"},
    {GUN_TYPE_M_HOST_CLOSE, "MHostClose"},
    {GUN_TYPE_M_GET_VIEW_LIST, "MGetViewList"},
    {GUN_TYPE_M_GET_HEAD_ROW, "MGetHeadRow"},
    {GUN_TYPE_M_PAGE, "MPage"},
    {GUN_TYPE_M_ROW_PAGE, "MRowPage"},
    {GUN_TYPE_M_PAGE_W_FRDS, "MPageWFrds"},
    {GUN_TYPE_M_HOST_CLOSE_RES, "MHostCloseRes"},
    {GUN_TYPE_M_HOST_DATA_RES, "MHostDataRes"},
    {GUN_TYPE_M_GET_VIEW_LIST_RES, "MGetViewListRes"},
    {GUN_TYPE_M_GET_HEAD_ROW_RES, "MGetHeadRowRes"},
    {GUN_TYPE_M_PAGE_RES, "MPageRes"},
    {GUN_TYPE_M_ROW_PAGE_RES, "MRowPageRes"},
    {GUN_TYPE_M_PAGE_W_FRDS_RES, "MPageWFrdsRes"},
    {GUN_TYPE_FR_LOGIN, "FRLogin"},
    {GUN_TYPE_FR_LOGOUT, "FRLogout"},
    {GUN_TYPE_FR_FRIEND_ADD, "FRFriendAdd"},
    {GUN_TYPE_FR_FRIEND_DEL, "FRFriendDel"},
    {GUN_TYPE_FR_IGNORE_ADD, "FRIgnoreAdd"},
    {GUN_TYPE_FR_IGNORE_DEL, "FRIgnoreDel"},
    {GUN_TYPE_FR_FLAGS, "FRFlags"},
    {GUN_TYPE_FR_SET_LOC, "FRSetLoc"},
    {GUN_TYPE_FR_WHERE_IS, "FRWhereIs"},
    {GUN_TYPE_FR_GET_FRIENDS_LIST, "FRGetFriendsList"},
    {GUN_TYPE_FR_GET_IGNORE_LIST, "FRGetIgnoreList"},
    {GUN_TYPE_FR_SIMPLE_RES, "FRSimpleRes"},
    {GUN_TYPE_FR_VAL_RES, "FRValRes"},
    {GUN_TYPE_FR_LIST_RES, "FRListRes"},
    {GUN_TYPE_FR_USER_INFO_RES, "FRUserInfoRes"},
    {GUN_TYPE_FR_LIST_EV, "FRListEv"},
    {GUN_TYPE_FR_STATUS_EV, "FRStatusEv"},
    {GUN_TYPE_FR_ADD_REQ_EV, "FRAddReqEv"},
    {GUN_TYPE_FR_ADD_COMPLETE_EV, "FRAddCompleteEv"},
    {GUN_TYPE_FR_ACCEPT_ADD, "FRAcceptAdd"},
    {GUN_TYPE_FR_ADD_WATCHER, "FRAddWatcher"},
    {GUN_TYPE_FR_ADD_CHECK, "FRAddCheck"},
    {GUN_TYPE_FR_ADMIN, "FRAdmin"},
    {GUN_TYPE_DS_CR, "DsCr"},
    {GUN_TYPE_DS_CR_R, "DsCrR"},
    {GUN_TYPE_DS_GET, "DsGet"},
    {GUN_TYPE_DS_GET_R, "DsGetR"},
    {GUN_TYPE_DS_GET_BY_ID, "DsGetById"},
    {GUN_TYPE_DS_GET_BY_ID_R, "DsGetByIdR"},
    {GUN_TYPE_DS_DEL, "DsDel"},
    {GUN_TYPE_DS_DEL_R, "DsDelR"},
    {GUN_TYPE_DS_REGISTER_SERVER, "DsRegisterServer"},
    {GUN_TYPE_DS_REGISTER_SERVER_R, "DsRegisterServerR"},
    {GUN_TYPE_DS_GET_LOAD, "DsGetLoad"},
    {GUN_TYPE_DS_GET_LOAD_R, "DsGetLoadR"},
    {GUN_TYPE_DS_ADD_SERVER_EV, "DsAddServerEv"},
};

// Attribute and child-element names of the messages on Freelancer's paths (protocol part 6.1).
// The parser compares names case-insensitively.
inline constexpr char g_GunAttr_Cx[] = "Cx";               // every request and response, "0x%x"
inline constexpr char g_GunAttr_HR[] = "HR";               // every response, "0x%x"
inline constexpr char g_GunAttr_ProtoVer[] = "ProtoVer";   // Connect; the library sends "3.3"
inline constexpr char g_GunAttr_Random[] = "Random";       // ConnectRes (number); ConInfo (child)
inline constexpr char g_GunAttr_RSAKey[] = "RSAKey";       // ConnectRes child: the server's key
inline constexpr char g_GunAttr_Locale[] = "Locale";       // ConInfo; also a host property
inline constexpr char g_GunAttr_AppGUID[] = "AppGuid";     // ConInfo, "{...}"
inline constexpr char g_GunAttr_CDKey[] = "CdKey";         // ConInfo child: the encrypted key name
inline constexpr char g_GunAttr_Val[] = "Val";             // the attribute of a binary child
inline constexpr char g_GunAttr_Time[] = "Time";           // ConInfoRes
inline constexpr char g_GunAttr_HostData[] = "HostData";   // HostData child holding the lists
inline constexpr char g_GunAttr_New[] = "New";
inline constexpr char g_GunAttr_Mod[] = "Mod";
inline constexpr char g_GunAttr_Del[] = "Del";
inline constexpr char g_GunAttr_Item[] = "Item";
inline constexpr char g_GunAttr_ItemID[] = "ItemId";       // New / Mod items
inline constexpr char g_GunAttr_Num[] = "Num";             // Del items; Page
inline constexpr char g_GunAttr_Vid[] = "Vid";             // Page, PageRes
inline constexpr char g_GunAttr_PageNo[] = "PageNo";       // Page
inline constexpr char g_GunAttr_Str[] = "Str";             // Page
inline constexpr char g_GunAttr_Cnt[] = "Cnt";             // PageRes, written, not read
inline constexpr char g_GunAttr_VIdx[] = "VIdx";           // PageRes
inline constexpr char g_GunAttr_VTotal[] = "VTotal";       // PageRes
inline constexpr char g_GunAttr_Row[] = "Row";             // PageRes child, one per row
inline constexpr char g_GunAttr_RowColumn[] = "A";         // the name the writer gives every column

// Host properties (item 0 is the session, items 1..n players).
inline constexpr char g_GunProp_GName[] = "GName";         // the session name (CreateSession)
inline constexpr char g_GunProp_GameV[] = "GameV";         // IGunConnection::Initialize argument 2
inline constexpr char g_GunProp_Locale[] = "Locale";       // IGunConnection::Initialize argument 3
inline constexpr char g_GunProp_NumP[] = "NumP";           // number of players, added when sent
inline constexpr char g_GunProp_User[] = "User";           // a player's name (AddPlayer)

// The 64-character alphabet of binary values (0x10050140; encoder 0x10002790, decoder
// 0x10002660): the bytes as one little-endian number, six bits per character from the least
// significant end, no padding.
inline constexpr char g_GunTextAlphabet[] = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789!.";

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
