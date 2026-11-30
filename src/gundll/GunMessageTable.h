// One row per message class of gundll.dll: type code, element name, direction, header kind,
// the size the factory allocates, the class's vtable in the original, and the fields its Parse
// reads. The factory (GunMessageFactory.cpp) builds the classes on Freelancer's paths from their
// own code and every other type that the original's factory knows as a generic message from this
// table; a later work package can generate the remaining classes from the same rows.
//
// Fields: "<name>:<kind>[!]@<offset>" separated by spaces, in the order Parse reads them; "!"
// marks a field whose absence fails Parse (others are optional). Kinds: int (decimal), hex, str
// (text in the document), guid; "<Child>:blob" / "<Child>:guid" a child element <Child Val=""/>;
// "<Child>:hostdata" the host data object; "<Child>:row" one row; "<Child>:list.<Kind>@a,c" a list
// of every child named Child (array at a, count at c; Kind Str, Num, Room, UserItemId,
// UserModeLocation, ViewDesc or Row). The header fields Cx and HR are given by the header kind.
//
// Retail: gundll.dll, factory 0x10008f80 (sizes, verified case by case against its allocations),
// classes 0x1000c980..0x1002ddff (messages.txt section 3).

#pragma once

enum EGunMessageDirection : unsigned char
{
    GunDir_Request,    // client to server
    GunDir_Response,   // server to client
    GunDir_Event,      // server to client, unrequested
    GunDir_Local,      // built by the library itself
};

// The base class a message derives from, which decides its header attributes.
enum EGunMessageBase : unsigned char
{
    GunBase_None,      // 0x1001c9a0 / 0x1001c9e0: no header attribute
    GunBase_Cx,        // 0x1001c6e0 / 0x1001c720: Cx at +0x1c
    GunBase_CxHr,      // 0x1001c820 / 0x1001c870: Cx at +0x1c, HR at +0x20
};

struct FGunMessageClass
{
    unsigned long Type;
    const char* Element;
    EGunMessageDirection Direction;
    EGunMessageBase Base;
    unsigned char Size;          // bytes the factory allocates; 0: not built from received text
    unsigned long VTable;        // the class's vtable in the original
    const char* Fields;
};

inline constexpr FGunMessageClass GGunMessageClasses[179] = {
    {0x1100, "Connect", GunDir_Request, GunBase_Cx, 0x24, 0x10049638, "ProtoVer:str@20"},
    {0x1103, "ConInfo", GunDir_Request, GunBase_Cx, 0x30, 0x10049650, "Locale:int@20 <CdKey>:blob!@24 AppGuid:str@28 <Random>:blob!@2c"},
    {0x1200, "ConnectRes", GunDir_Response, GunBase_CxHr, 0x2c, 0x10049644, "Random:int@24 <RSAKey>:blob!@28"},
    {0x1203, "ConInfoRes", GunDir_Response, GunBase_CxHr, 0x28, 0x1004965c, "Time:int@24"},
    {0x1300, "ConnectEv", GunDir_Local, GunBase_None, 0x00, 0x10049668, "Time:int@1c"},
    {0x1301, "DisconnectEv", GunDir_Local, GunBase_None, 0x00, 0x10049674, ""},
    {0x1302, "ConnectFailedEv", GunDir_Local, GunBase_None, 0x00, 0x10049680, ""},
    {0x2100, "Login", GunDir_Request, GunBase_Cx, 0x28, 0x10049698, "User:str@20 <Password>:blob!@24"},
    {0x2101, "Logout", GunDir_Request, GunBase_Cx, 0x20, 0x100496a4, ""},
    {0x2102, "CreateAccount", GunDir_Request, GunBase_Cx, 0x30, 0x100496b0, "User:str@20 <Password>:blob!@24 Hint:str@28 <Answer>:blob!@2c"},
    {0x2103, "ChangePassword", GunDir_Request, GunBase_Cx, 0x28, 0x100496bc, "<OldPassword>:blob!@20 <NewPassword>:blob!@24"},
    {0x2104, "ChangePasswordFromHint", GunDir_Request, GunBase_Cx, 0x2c, 0x100496c8, "User:str@20 <Answer>:blob!@24 <NewPassword>:blob!@28"},
    {0x2105, "GetAccountStatus", GunDir_Request, GunBase_Cx, 0x24, 0x100496d4, "User:str@20"},
    {0x2106, "GetPasswordHint", GunDir_Request, GunBase_Cx, 0x24, 0x100496e0, "User:str@20"},
    {0x2107, "LoginDup", GunDir_Request, GunBase_Cx, 0x28, 0x1004ad38, "User:str!@20 ConSId:int!@24"},
    {0x2200, "LoginRes", GunDir_Response, GunBase_CxHr, 0x28, 0x100496ec, "Status:int@24"},
    {0x2201, "LogoutRes", GunDir_Response, GunBase_CxHr, 0x24, 0x100496f8, ""},
    {0x2202, "CreateAccountRes", GunDir_Response, GunBase_CxHr, 0x24, 0x10049704, ""},
    {0x2203, "ChangePasswordRes", GunDir_Response, GunBase_CxHr, 0x24, 0x10049710, ""},
    {0x2204, "ChangePasswordFromHintRes", GunDir_Response, GunBase_CxHr, 0x24, 0x1004971c, ""},
    {0x2205, "GetAccountStatusRes", GunDir_Response, GunBase_CxHr, 0x28, 0x10049728, "Status:int@24"},
    {0x2206, "GetPasswordHintRes", GunDir_Response, GunBase_CxHr, 0x28, 0x10049734, "Hint:str@24"},
    {0x2207, "LoginDupRes", GunDir_Response, GunBase_CxHr, 0x24, 0x1004ad44, ""},
    {0x2301, "LogoutEv", GunDir_Event, GunBase_None, 0x00, 0x1004974c, "Reason:int@1c"},
    {0x2307, "LoginDupEv", GunDir_Event, GunBase_None, 0x1c, 0x10049740, ""},
    {0x3200, "GetNewsRes", GunDir_Local, GunBase_CxHr, 0x00, 0x1004968c, "News:str@24"},
    {0x4100, "GetFriendsList", GunDir_Request, GunBase_Cx, 0x20, 0x10049758, ""},
    {0x4101, "FriendAdd", GunDir_Request, GunBase_Cx, 0x24, 0x10049764, "User:str@20"},
    {0x4102, "FriendDelete", GunDir_Request, GunBase_Cx, 0x24, 0x10049770, "User:str@20"},
    {0x4103, "GetIgnoredList", GunDir_Request, GunBase_Cx, 0x20, 0x1004977c, ""},
    {0x4104, "IgnoredAdd", GunDir_Request, GunBase_Cx, 0x24, 0x10049788, "User:str@20"},
    {0x4105, "IgnoredDelete", GunDir_Request, GunBase_Cx, 0x24, 0x10049794, "User:str@20"},
    {0x4108, "Flags", GunDir_Request, GunBase_Cx, 0x2c, 0x100497a0, "Op:int@20 Word:int@24 Flags:int@28"},
    {0x4109, "WhereIs", GunDir_Request, GunBase_Cx, 0x24, 0x100497ac, "User:str@20"},
    {0x410a, "SetLoc", GunDir_Request, GunBase_Cx, 0x28, 0x100497b8, "Flags:int@20 Location:str@24"},
    {0x410b, "AcceptAddFriend", GunDir_Request, GunBase_Cx, 0x28, 0x100497c4, "Reply:int@20 User:str@24"},
    {0x4200, "GetFriendsListRes", GunDir_Response, GunBase_CxHr, 0x2c, 0x100497d0, "<FriendStatus>:list.UserModeLocation@28,24"},
    {0x4201, "FriendAddRes", GunDir_Response, GunBase_CxHr, 0x24, 0x100497dc, ""},
    {0x4202, "FriendDeleteRes", GunDir_Response, GunBase_CxHr, 0x24, 0x100497e8, ""},
    {0x4203, "GetIgnoredListRes", GunDir_Response, GunBase_CxHr, 0x2c, 0x100497f4, "<Jerk>:list.Str@28,24"},
    {0x4204, "IgnoredAddRes", GunDir_Response, GunBase_CxHr, 0x24, 0x10049800, ""},
    {0x4205, "IgnoredDeleteRes", GunDir_Response, GunBase_CxHr, 0x24, 0x1004980c, ""},
    {0x4208, "FlagsRes", GunDir_Response, GunBase_CxHr, 0x2c, 0x10049818, "WhichFlag:int@24 Flags:int@28"},
    {0x4209, "WhereIsRes", GunDir_Response, GunBase_CxHr, 0x30, 0x10049824, "User:str@24 Mode:int@28 Location:str@2c"},
    {0x420a, "SetLocRes", GunDir_Response, GunBase_CxHr, 0x24, 0x10049830, ""},
    {0x420b, "AcceptAddFriendRes", GunDir_Response, GunBase_CxHr, 0x24, 0x1004983c, ""},
    {0x430c, "FStart", GunDir_Event, GunBase_None, 0x24, 0x10049848, "<FriendStatus>:list.UserModeLocation@20,1c"},
    {0x430d, "FriendStat", GunDir_Event, GunBase_None, 0x24, 0x10049854, "User:str@1c Mode:int@20"},
    {0x430e, "FriendRequest", GunDir_Event, GunBase_None, 0x20, 0x10049860, "User:str@1c"},
    {0x430f, "FriendAddComplete", GunDir_Event, GunBase_None, 0x24, 0x1004986c, "Status:int@1c User:str@20"},
    {0x4601, "FRListEv", GunDir_Event, GunBase_None, 0x2c, 0x1004abb8, "Uid:int!@1c SubCount:int!@20 <List>:list.Str@28,24"},
    {0x4602, "FRStatusEv", GunDir_Event, GunBase_None, 0x30, 0x1004abc4, "Uid:int!@1c Name:str!@20 Status:int!@24 <Targs>:list.Num@2c,28"},
    {0x4603, "FRAddReqEv", GunDir_Event, GunBase_None, 0x28, 0x1004abd0, "Uid:int!@1c Name:str!@20 Targ:int!@24"},
    {0x4604, "FRAddCompleteEv", GunDir_Event, GunBase_None, 0x2c, 0x1004abdc, "Uid:int!@1c Status:int!@20 Targ:int!@24 TargNm:str!@28"},
    {0x5100, "GetListOfRooms", GunDir_Request, GunBase_Cx, 0x20, 0x10049878, ""},
    {0x5101, "JoinRoom", GunDir_Request, GunBase_Cx, 0x28, 0x10049884, "Room:str@20 Password:str@24"},
    {0x5102, "LeaveRoom", GunDir_Request, GunBase_Cx, 0x24, 0x10049890, "RoomId:int@20"},
    {0x5103, "LeaveAllRooms", GunDir_Request, GunBase_Cx, 0x20, 0x1004989c, ""},
    {0x5104, "GetUsersInRoom", GunDir_Request, GunBase_Cx, 0x24, 0x100498a8, "RoomId:int@20"},
    {0x5105, "SendToRoom", GunDir_Request, GunBase_Cx, 0x28, 0x100498b4, "RoomId:int@20 Text:str@24"},
    {0x5106, "SendToUser", GunDir_Request, GunBase_Cx, 0x28, 0x100498c0, "User:str@20 Text:str@24"},
    {0x5107, "GetSquelchList", GunDir_Request, GunBase_Cx, 0x20, 0x100498cc, ""},
    {0x5108, "SquelchAdd", GunDir_Request, GunBase_Cx, 0x24, 0x100498d8, "User:str@20"},
    {0x5109, "SquelchDelete", GunDir_Request, GunBase_Cx, 0x24, 0x100498e4, "User:str@20"},
    {0x510a, "CreateRoom", GunDir_Request, GunBase_Cx, 0x34, 0x100498f0, "Room:str@20 Topic:str@24 Mode:int@28 Limit:int@2c Password:str@30"},
    {0x510b, "RoomOwner", GunDir_Request, GunBase_Cx, 0x24, 0x100498fc, "RoomId:int@20"},
    {0x510c, "AssignOwnership", GunDir_Request, GunBase_Cx, 0x28, 0x10049908, "RoomId:int@20 User:str@24"},
    {0x510d, "SetRoomMode", GunDir_Request, GunBase_Cx, 0x2c, 0x10049920, "RoomId:int@20 Mode:int@24 Password:str@28"},
    {0x510e, "SetRoomTopic", GunDir_Request, GunBase_Cx, 0x28, 0x10049914, "RoomId:int@20 Text:str@24"},
    {0x510f, "InviteUser", GunDir_Request, GunBase_Cx, 0x2c, 0x1004992c, "RoomId:int@20 User:str@24 Text:str@28"},
    {0x5110, "KickOutUser", GunDir_Request, GunBase_Cx, 0x2c, 0x10049938, "RoomId:int@20 User:str@24 Text:str@28"},
    {0x5150, "CtCreate", GunDir_Request, GunBase_Cx, 0x38, 0x1004abe8, "Room:str!@20 Topic:str!@24 Mode:int!@28 Limit:int!@2c Password:str!@30 User:str!@34"},
    {0x5151, "CtJoin", GunDir_Request, GunBase_Cx, 0x2c, 0x1004abf4, "Room:str!@20 Password:str!@24 User:str!@28"},
    {0x5152, "CtLeave", GunDir_Request, GunBase_Cx, 0x28, 0x1004ac0c, "RoomId:int!@20 User:str!@24"},
    {0x5153, "CtLeaveAll", GunDir_Request, GunBase_Cx, 0x24, 0x1004ac00, "User:str!@20"},
    {0x5154, "CtTell", GunDir_Request, GunBase_Cx, 0x2c, 0x1004ac18, "RoomId:int!@20 Text:str!@24 User:str!@28"},
    {0x5155, "CtUTell", GunDir_Request, GunBase_Cx, 0x2c, 0x1004ac24, "Text:str!@20 User:str!@24 CallerName:str!@28"},
    {0x5156, "CtGetRoomInfo", GunDir_Request, GunBase_Cx, 0x24, 0x1004ac30, "RoomId:int!@20"},
    {0x5157, "CtSetRoomOwner", GunDir_Request, GunBase_Cx, 0x2c, 0x1004ac3c, "RoomId:int!@20 User:str!@24 CallerName:str!@28"},
    {0x5158, "CtSetRoomOption", GunDir_Request, GunBase_Cx, 0x34, 0x1004ac48, "RoomId:int!@20 Option:int!@24 Val:int!@28 TextValue:str!@2c CallerName:str!@30"},
    {0x5159, "CtInviteUser", GunDir_Request, GunBase_Cx, 0x30, 0x1004ac54, "RoomId:int!@20 User:str!@24 Invitation:str!@28 CallerName:str!@2c"},
    {0x515a, "CtKickOutUser", GunDir_Request, GunBase_Cx, 0x30, 0x1004ac60, "RoomId:int!@20 User:str!@24 Reason:str!@28 CallerName:str!@2c"},
    {0x5200, "GetListOfRoomsRes", GunDir_Response, GunBase_CxHr, 0x34, 0x10049944, "Idx:int@24 Total:int@28 <Room>:list.Room@30,2c"},
    {0x5201, "JoinRoomRes", GunDir_Response, GunBase_CxHr, 0x28, 0x10049950, "RoomId:int@24"},
    {0x5202, "LeaveRoomRes", GunDir_Response, GunBase_CxHr, 0x24, 0x1004995c, ""},
    {0x5203, "LeaveAllRoomsRes", GunDir_Response, GunBase_CxHr, 0x24, 0x10049968, ""},
    {0x5204, "GetUsersInRoomRes", GunDir_Response, GunBase_CxHr, 0x2c, 0x10049974, "<User>:list.Str@28,24"},
    {0x5205, "SendToRoomRes", GunDir_Response, GunBase_CxHr, 0x24, 0x10049980, ""},
    {0x5206, "SendToUserRes", GunDir_Response, GunBase_CxHr, 0x24, 0x1004998c, ""},
    {0x5207, "GetSquelchListRes", GunDir_Response, GunBase_CxHr, 0x2c, 0x10049998, "<Jerk>:list.Str@28,24"},
    {0x5208, "SquelchAddRes", GunDir_Response, GunBase_CxHr, 0x24, 0x100499a4, ""},
    {0x5209, "SquelchDeleteRes", GunDir_Response, GunBase_CxHr, 0x24, 0x100499b0, ""},
    {0x520a, "CreateRoomRes", GunDir_Response, GunBase_CxHr, 0x28, 0x100499bc, "RoomId:int@24"},
    {0x520b, "RoomOwnerRes", GunDir_Response, GunBase_CxHr, 0x2c, 0x100499c8, "RoomId:int@24 User:str@28"},
    {0x520c, "AssignOwnershipRes", GunDir_Response, GunBase_CxHr, 0x24, 0x100499d4, ""},
    {0x520d, "SetRoomModeRes", GunDir_Response, GunBase_CxHr, 0x24, 0x100499ec, ""},
    {0x520e, "SetRoomTopicRes", GunDir_Response, GunBase_CxHr, 0x24, 0x100499e0, ""},
    {0x520f, "InviteUserRes", GunDir_Response, GunBase_CxHr, 0x24, 0x100499f8, ""},
    {0x5210, "KickOutUserRes", GunDir_Response, GunBase_CxHr, 0x24, 0x10049a04, ""},
    {0x5250, "CtCreateRes", GunDir_Response, GunBase_CxHr, 0x24, 0x1004ac6c, ""},
    {0x5251, "CtJoinRes", GunDir_Response, GunBase_CxHr, 0x28, 0x1004ac78, "RoomId:int!@24"},
    {0x5252, "CtLeaveRes", GunDir_Response, GunBase_CxHr, 0x24, 0x1004ac90, ""},
    {0x5253, "CtLeaveAllRes", GunDir_Response, GunBase_CxHr, 0x24, 0x1004ac84, ""},
    {0x5254, "CtTellR", GunDir_Response, GunBase_CxHr, 0x24, 0x1004ac9c, ""},
    {0x5255, "CtUTellR", GunDir_Response, GunBase_CxHr, 0x24, 0x1004aca8, ""},
    {0x5256, "CtGetRoomInfoRes", GunDir_Response, GunBase_CxHr, 0x3c, 0x1004acb4, "Name:str!@24 Topic:str!@28 Owner:str!@2c Mode:int!@30 UserCount:int!@34 Limit:int!@38"},
    {0x5257, "CtSetRoomOwnerRes", GunDir_Response, GunBase_CxHr, 0x24, 0x1004acc0, ""},
    {0x5258, "CtSetRoomOptionRes", GunDir_Response, GunBase_CxHr, 0x24, 0x1004accc, ""},
    {0x5259, "CtInviteUserRes", GunDir_Response, GunBase_CxHr, 0x24, 0x1004acd8, ""},
    {0x525a, "CtKickOutUserRes", GunDir_Response, GunBase_CxHr, 0x24, 0x1004ace4, ""},
    {0x5311, "EnterEv", GunDir_Event, GunBase_None, 0x24, 0x10049a10, "RoomId:int@1c User:str@20"},
    {0x5312, "LeaveEv", GunDir_Event, GunBase_None, 0x24, 0x10049a1c, "RoomId:int@1c User:str@20"},
    {0x5313, "RTellEv", GunDir_Event, GunBase_None, 0x28, 0x10049a28, "RoomId:int@1c User:str@20 Text:str@24"},
    {0x5314, "UTellEv", GunDir_Event, GunBase_None, 0x24, 0x10049a34, "User:str@1c Text:str@20"},
    {0x5315, "KickedOutEv", GunDir_Event, GunBase_None, 0x24, 0x10049a40, "RoomId:int@1c Reason:str@20"},
    {0x5316, "ReceiveOwnershipEv", GunDir_Event, GunBase_None, 0x20, 0x10049a4c, "RoomId:int@1c"},
    {0x5317, "InviteEv", GunDir_Event, GunBase_None, 0x28, 0x10049a58, "User:str@1c Room:str@20 Invitation:str@24"},
    {0x5350, "CtEnterEv", GunDir_Event, GunBase_None, 0x2c, 0x1004acf0, "<Targs>:list.Str@20,1c User:str!@24 RoomId:int!@28"},
    {0x5351, "CtLeaveEv", GunDir_Event, GunBase_None, 0x2c, 0x1004acfc, "<Targs>:list.Str@20,1c User:str!@24 RoomId:int!@28"},
    {0x5352, "CtTellEv", GunDir_Event, GunBase_None, 0x30, 0x1004ad08, "<Targs>:list.Str@20,1c User:str!@24 Text:str!@28 RoomId:int!@2c"},
    {0x5353, "CtReceiveOwnershipEv", GunDir_Event, GunBase_None, 0x24, 0x1004ad14, "User:str!@1c RoomId:int!@20"},
    {0x5354, "CtInvitedEv", GunDir_Event, GunBase_None, 0x2c, 0x1004ad20, "User:str!@1c Room:str!@20 Invitation:str!@24 CallerName:str!@28"},
    {0x5355, "CtKickedOutEv", GunDir_Event, GunBase_None, 0x28, 0x1004ad2c, "User:str!@1c RoomId:int!@20 Reason:str!@24"},
    {0x7100, "HostData", GunDir_Request, GunBase_Cx, 0x24, 0x10049a64, "<HostData>:hostdata!@20"},
    {0x7102, "ViewList", GunDir_Request, GunBase_Cx, 0x20, 0x10049a7c, ""},
    {0x7103, "HdrRow", GunDir_Request, GunBase_Cx, 0x24, 0x10049a88, "Vid:int@20"},
    {0x7104, "Page", GunDir_Request, GunBase_Cx, 0x30, 0x10049a94, "Vid:int@20 PageNo:int@24 Num:int@28 Str:str@2c"},
    {0x7105, "RowPg", GunDir_Request, GunBase_Cx, 0x30, 0x10049aa0, "Vid:int@20 Rid:int@24 Num:int@28 Str:str@2c"},
    {0x7200, "HostDataRes", GunDir_Response, GunBase_CxHr, 0x24, 0x10049a70, ""},
    {0x7202, "ViewListRes", GunDir_Response, GunBase_CxHr, 0x2c, 0x10049aac, "<ViewDesc>:list.UserItemId@28,24"},
    {0x7203, "HdrRowRes", GunDir_Response, GunBase_CxHr, 0x28, 0x10049ab8, "<Hdrs>:row@24"},
    {0x7204, "PageRes", GunDir_Response, GunBase_CxHr, 0x38, 0x10049ac4, "<Row>:list.Row@28,24 Vid:int@2c VIdx:int@30 VTotal:int@34"},
    {0x7205, "RowPgRes", GunDir_Response, GunBase_CxHr, 0x38, 0x10049ad0, "<Row>:list.Row@28,24 Vid:int@2c VIdx:int@30 VTotal:int@34"},
    {0x8100, "FRLogin", GunDir_Request, GunBase_Cx, 0x2c, 0x1004aad4, "Uid:int!@20 Name:str!@24 Status:int!@28"},
    {0x8101, "FRLogout", GunDir_Request, GunBase_Cx, 0x28, 0x1004aae0, "Uid:int!@20 Status:int!@24"},
    {0x8102, "FRFriendAdd", GunDir_Request, GunBase_Cx, 0x2c, 0x1004aaec, "Uid:int!@20 Targ:int!@24 Name:str!@28"},
    {0x8103, "FRFriendDel", GunDir_Request, GunBase_Cx, 0x2c, 0x1004aaf8, "Uid:int!@20 Targ:int!@24 Name:str!@28"},
    {0x8104, "FRIgnoreAdd", GunDir_Request, GunBase_Cx, 0x2c, 0x1004ab1c, "Uid:int!@20 Targ:int!@24 Name:str!@28"},
    {0x8105, "FRIgnoreDel", GunDir_Request, GunBase_Cx, 0x2c, 0x1004ab28, "Uid:int!@20 Targ:int!@24 Name:str!@28"},
    {0x8106, "FRGetFriendsList", GunDir_Request, GunBase_Cx, 0x24, 0x1004ab4c, "Uid:int!@20"},
    {0x8107, "FRFlags", GunDir_Request, GunBase_Cx, 0x30, 0x1004ab04, "Uid:int!@20 Op:int!@24 Word:int!@28 Flags:int!@2c"},
    {0x8108, "FRSetLoc", GunDir_Request, GunBase_Cx, 0x2c, 0x1004ab10, "Uid:int!@20 Location:str!@24 Flags:int!@28"},
    {0x8109, "FRWhereIs", GunDir_Request, GunBase_Cx, 0x24, 0x1004ab34, "Targ:int!@20"},
    {0x810a, "FRGetIgnoreList", GunDir_Request, GunBase_Cx, 0x24, 0x1004ab58, "Uid:int!@20"},
    {0x810b, "FRAcceptAdd", GunDir_Request, GunBase_Cx, 0x30, 0x1004ab40, "Uid:int!@20 Status:int!@24 Targ:int!@28 TargNm:str!@2c"},
    {0x810c, "FRAddWatcher", GunDir_Request, GunBase_Cx, 0x30, 0x1004ab64, "Uid:int!@20 Watcher:int!@24 Name:str!@28 SBId:int!@2c"},
    {0x810d, "FRAddCheck", GunDir_Request, GunBase_Cx, 0x2c, 0x1004ab70, "Uid:int!@20 Requestor:int!@24 ReqName:str!@28"},
    {0x810e, "FRAdmin", GunDir_Request, GunBase_Cx, 0x2c, 0x1004ab7c, "Op:int!@20 Data:int!@24 Data2:int!@28"},
    {0x8201, "FRSimpleRes", GunDir_Response, GunBase_CxHr, 0x24, 0x1004ab88, ""},
    {0x8202, "FRValRes", GunDir_Response, GunBase_CxHr, 0x28, 0x1004abac, "Val:int!@24"},
    {0x8203, "FRListRes", GunDir_Response, GunBase_CxHr, 0x30, 0x1004aba0, "SubCount:int!@24 <List>:list.Str@2c,28"},
    {0x8204, "FRUserInfoRes", GunDir_Response, GunBase_CxHr, 0x30, 0x1004ab94, "Name:str!@24 Flags:int!@28 Location:str!@2c"},
    {0xa100, "DsCr", GunDir_Request, GunBase_Cx, 0x2c, 0x1004aa38, "Name:str!@20 ConSId:int!@24 ConLId:int!@28"},
    {0xa101, "DsGet", GunDir_Request, GunBase_Cx, 0x24, 0x1004aa44, "Name:str!@20"},
    {0xa102, "DsGetById", GunDir_Request, GunBase_Cx, 0x24, 0x1004aa50, "UniqueId:int!@20"},
    {0xa103, "DsDel", GunDir_Request, GunBase_Cx, 0x24, 0x1004aa5c, "Name:str!@20"},
    {0xa104, "DsRegisterServer", GunDir_Request, GunBase_Cx, 0x30, 0x1004aa68, "Namespace:str!@20 Address:str!@24 Port:int!@28 <Guid>:guid!@2c"},
    {0xa105, "DsGetLoad", GunDir_Request, GunBase_Cx, 0x20, 0x1004aa74, ""},
    {0xa200, "DsCrR", GunDir_Response, GunBase_CxHr, 0x38, 0x1004aa80, "Name:str!@24 NewEt:int!@28 SId:int!@2c LId:int!@30 UniqueId:int!@34"},
    {0xa201, "DsGetR", GunDir_Response, GunBase_CxHr, 0x30, 0x1004aa8c, "SId:int!@24 LId:int!@28 UniqueId:int!@2c"},
    {0xa202, "DsGetByIdR", GunDir_Response, GunBase_CxHr, 0x30, 0x1004aa98, "SId:int!@24 LId:int!@28 UniqueId:int!@2c"},
    {0xa203, "DsDelR", GunDir_Response, GunBase_CxHr, 0x24, 0x1004aaa4, ""},
    {0xa204, "DsRegisterServerR", GunDir_Response, GunBase_CxHr, 0x24, 0x1004aab0, ""},
    {0xa205, "DsGetLoadR", GunDir_Response, GunBase_CxHr, 0x28, 0x1004aabc, "Load:int!@24"},
    {0xa300, "DsAddServerEv", GunDir_Event, GunBase_None, 0x30, 0x1004aac8, "Category:int!@1c Address:str!@20 Port:int!@24 <Guid>:guid!@28 SId:int!@2c"},
    {0xc100, "MHostData", GunDir_Request, GunBase_Cx, 0x2c, 0x1004a990, "IpAddr:str!@20 <HostData>:hostdata!@24 ChanId:int!@28"},
    {0xc101, "MHostClose", GunDir_Request, GunBase_Cx, 0x24, 0x1004a99c, "ChanId:int!@20"},
    {0xc102, "MGetViewList", GunDir_Request, GunBase_Cx, 0x20, 0x1004a9a8, ""},
    {0xc103, "MGetHeadRow", GunDir_Request, GunBase_Cx, 0x24, 0x1004a9b4, "Vid:int!@20"},
    {0xc104, "MPage", GunDir_Request, GunBase_Cx, 0x34, 0x1004a9c0, "Locale:int!@20 Vid:int!@24 PageNo:int!@28 Num:int!@2c Str:str!@30"},
    {0xc105, "MRowPage", GunDir_Request, GunBase_Cx, 0x34, 0x1004a9cc, "Locale:int!@20 Vid:int!@24 Rid:int!@28 Num:int!@2c Str:str!@30"},
    {0xc106, "MPageWFrds", GunDir_Request, GunBase_Cx, 0x3c, 0x1004a9d8, "Locale:int!@20 Vid:int!@24 <Friend>:list.Str@2c,28 PageNo:int!@30 Num:int!@34 Str:str!@38"},
    {0xc200, "MHostDataRes", GunDir_Response, GunBase_CxHr, 0x24, 0x1004a9e4, ""},
    {0xc201, "MHostCloseRes", GunDir_Response, GunBase_CxHr, 0x24, 0x1004a9f0, ""},
    {0xc202, "MGetViewListRes", GunDir_Response, GunBase_CxHr, 0x2c, 0x1004a9fc, "<ViewDesc>:list.ViewDesc@28,24"},
    {0xc203, "MGetHeadRowRes", GunDir_Response, GunBase_CxHr, 0x28, 0x1004aa08, "<Hdrs>:row@24"},
    {0xc204, "MPageRes", GunDir_Response, GunBase_CxHr, 0x38, 0x1004aa14, "<Row>:list.Row@28,24 Vid:int!@2c VIdx:int!@30 VTotal:int!@34"},
    {0xc205, "MRowPageRes", GunDir_Response, GunBase_CxHr, 0x38, 0x1004aa20, "<Row>:list.Row@28,24 Vid:int!@2c VIdx:int!@30 VTotal:int!@34"},
    {0xc206, "MPageWFrdsRes", GunDir_Response, GunBase_CxHr, 0x38, 0x1004aa2c, "<Row>:list.Row@28,24 Vid:int!@2c VIdx:int!@30 VTotal:int!@34"},
};

// The row of Type, null when the original has no class for it.
inline const FGunMessageClass* GunFindMessageClass(unsigned long Type)
{
    for (const FGunMessageClass& Class : GGunMessageClasses)
    {
        if (Class.Type == Type)
            return &Class;
    }
    return nullptr;
}
