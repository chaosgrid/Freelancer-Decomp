;// The message table of gundll.dll: the texts of the library's results (facility 0x112), which
;// FormatMessage finds in the module. Compiled with mc -A (ANSI texts, as the original's): the
;// table is byte for byte the original's resource 11 / 1 / 1033. The symbolic names are those of
;// src/include/GunDll/Protocol.h; the header mc writes is not used.
;//
;// Retail: gundll.dll, RT_MESSAGETABLE 1, language 0x409 (.rsrc 0x100773a0, 5280 bytes).

MessageIdTypedef=HRESULT
SeverityNames=(Error=0x3:STATUS_SEVERITY_ERROR)
FacilityNames=(Gun=0x112:FACILITY_GUN)
LanguageNames=(English=0x409:MSG00409)

;// General.
MessageId=0x0001 Severity=Error Facility=Gun SymbolicName=GUN_E_VERSION
Language=English
The requested component version in not available.
.
MessageId=0x0002 Severity=Error Facility=Gun SymbolicName=GUN_E_BUFFERTOOSMALL
Language=English
The provided buffer is too small to complete the operation.
.
MessageId=0x0003 Severity=Error Facility=Gun SymbolicName=GUN_E_INTERNAL
Language=English
An internal error occurred.
.
MessageId=0x0004 Severity=Error Facility=Gun SymbolicName=GUN_E_BADSTATUS
Language=English
The ZoneTech object status is not in an expected state.
.
MessageId=0x0005 Severity=Error Facility=Gun SymbolicName=GUN_E_STRINGTOOLONG
Language=English
The string exceeds the maximum supported string length for this operation.
.
MessageId=0x0006 Severity=Error Facility=Gun SymbolicName=GUN_E_PENDING
Language=English
The operation is pending.
.
MessageId=0x0007 Severity=Error Facility=Gun SymbolicName=GUN_E_ATTRIBUTENOTFOUND
Language=English
The Attribute was not found.
.
MessageId=0x0008 Severity=Error Facility=Gun SymbolicName=GUN_E_NOTINITIALIZED
Language=English
The Init method for this object must be called before this operation.
.
MessageId=0x0009 Severity=Error Facility=Gun SymbolicName=GUN_E_ALREADYINITIALIZED
Language=English
The Init method cannot be called more than once on this object.
.
MessageId=0x000a Severity=Error Facility=Gun SymbolicName=GUN_E_WRONGTHREAD
Language=English
Call to object was made on the wrong thread.
.
MessageId=0x000b Severity=Error Facility=Gun SymbolicName=GUN_E_TEXT
Language=English
%1
.
MessageId=0x000c Severity=Error Facility=Gun SymbolicName=GUN_E_UNCONVERTIBLE
Language=English
An unconvertible character was found while converting strings.
.
MessageId=0x000d Severity=Error Facility=Gun SymbolicName=GUN_E_READONLY
Language=English
An illegal operation was attempted on a readonly object.
.
MessageId=0x000e Severity=Error Facility=Gun SymbolicName=GUN_E_MISSINGOBJECT
Language=English
An operation failed due a missing object.
.
MessageId=0x000f Severity=Error Facility=Gun SymbolicName=GUN_E_INVALIDOPERATION
Language=English
The attempted operation is invalid for this object.
.
MessageId=0x0010 Severity=Error Facility=Gun SymbolicName=GUN_E_TIMEOUT
Language=English
The attempted operation did not complete in the allotted time.
.
MessageId=0x0011 Severity=Error Facility=Gun SymbolicName=GUN_E_NOTLOGGEDON
Language=English
The attempted operation requires the user to be logged on.
.
MessageId=0x0012 Severity=Error Facility=Gun SymbolicName=GUN_E_INVALIDUSER
Language=English
The attempted operation failed because the user specified was invalid
.
MessageId=0x0013 Severity=Error Facility=Gun SymbolicName=GUN_E_INVALIDARGUMENT
Language=English
The attempted operation failed because the argument specified was invalid
.
MessageId=0x0014 Severity=Error Facility=Gun SymbolicName=GUN_E_EXISTS
Language=English
The item specified already exists.
.
MessageId=0x0015 Severity=Error Facility=Gun SymbolicName=GUN_E_ALREADYCLOSED
Language=English
Attempted to close an object that was already closed previously.
.
MessageId=0x0016 Severity=Error Facility=Gun SymbolicName=GUN_E_ALREADYLOGGEDIN
Language=English
User is already logged in.
.
MessageId=0x0017 Severity=Error Facility=Gun SymbolicName=GUN_E_ATTRIBUTENOTSET
Language=English
A required attribute was not set.
.
MessageId=0x0018 Severity=Error Facility=Gun SymbolicName=GUN_E_DENIED
Language=English
Request was denied.
.
MessageId=0x0019 Severity=Error Facility=Gun SymbolicName=GUN_E_LIMIT
Language=English
A Limit on the requested resource was reached.
.

;// Network.
MessageId=0x0400 Severity=Error Facility=Gun SymbolicName=GUN_E_WINSOCKINIT
Language=English
Failed to initialize the Windows Sockets library.
.
MessageId=0x0401 Severity=Error Facility=Gun SymbolicName=GUN_E_CONNECTFAILED
Language=English
Failed to connect to the specified server.
.
MessageId=0x0402 Severity=Error Facility=Gun SymbolicName=GUN_E_CONNECTIONCLOSED
Language=English
The connection was closed by one of the communicating parties.
.
MessageId=0x0403 Severity=Error Facility=Gun SymbolicName=GUN_E_SENDFAILED
Language=English
Failed to send data to the connected server.
.
MessageId=0x0404 Severity=Error Facility=Gun SymbolicName=GUN_E_ADAPTERQUERY
Language=English
Failed to query information about the TCP/IP adapter.
.
MessageId=0x0405 Severity=Error Facility=Gun SymbolicName=GUN_E_NOTCONNECTED
Language=English
The connection is not established.
.
MessageId=0x0406 Severity=Error Facility=Gun SymbolicName=GUN_E_WINSOCK
Language=English
A unexpected winsock error occurred.  Use WSAGetLastError to retreive the specific error code.
.
MessageId=0x0407 Severity=Error Facility=Gun SymbolicName=GUN_E_RECEIVEFAILED
Language=English
Failed to receive data from the connected server.
.
MessageId=0x0408 Severity=Error Facility=Gun SymbolicName=GUN_E_TOOMANYPENDING
Language=English
The Maximum number of pending operations has been exceeded.
.
MessageId=0x0409 Severity=Error Facility=Gun SymbolicName=GUN_E_CLOSEDBYNETWORK
Language=English
The connection was closed by the network.
.
MessageId=0x040a Severity=Error Facility=Gun SymbolicName=GUN_E_DROPPED_0A
Language=English
Temporary fine grain error code for debugging why we are dropping connections.
.
MessageId=0x040b Severity=Error Facility=Gun SymbolicName=GUN_E_DROPPED_0B
Language=English
Temporary fine grain error code for debugging why we are dropping connections.
.
MessageId=0x040c Severity=Error Facility=Gun SymbolicName=GUN_E_DROPPED_0C
Language=English
Temporary fine grain error code for debugging why we are dropping connections.
.
MessageId=0x040d Severity=Error Facility=Gun SymbolicName=GUN_E_DROPPED_0D
Language=English
Temporary fine grain error code for debugging why we are dropping connections.
.
MessageId=0x040e Severity=Error Facility=Gun SymbolicName=GUN_E_DROPPED_0E
Language=English
Temporary fine grain error code for debugging why we are dropping connections.
.
MessageId=0x040f Severity=Error Facility=Gun SymbolicName=GUN_E_DROPPED_0F
Language=English
Temporary fine grain error code for debugging why we are dropping connections.
.

;// Authentication.
MessageId=0x0800 Severity=Error Facility=Gun SymbolicName=GUN_E_AUTH_BADSTATUS
Language=English
The ZoneAuth Session status is not in an expected state.
.
MessageId=0x0801 Severity=Error Facility=Gun SymbolicName=GUN_E_AUTH_INCOMPLETE
Language=English
The ZoneAuth Session has not yet completed authentication.
.
MessageId=0x0802 Severity=Error Facility=Gun SymbolicName=GUN_E_AUTH_TIMEOUT
Language=English
The ZoneAuth Session was failed because the connection was timed out by the client.
.
MessageId=0x0803 Severity=Error Facility=Gun SymbolicName=GUN_E_AUTH_BADPACKET
Language=English
The ZoneAuth Session received an invalid packet from the server.
.
MessageId=0x0804 Severity=Error Facility=Gun SymbolicName=GUN_E_AUTH_CANCELLED
Language=English
The ZoneAuth Session was cancelled by the user.
.
MessageId=0x0805 Severity=Error Facility=Gun SymbolicName=GUN_E_AUTH_FAILED
Language=English
The ZoneAuth Session's credentials failed authentication.
.
MessageId=0x0806 Severity=Error Facility=Gun SymbolicName=GUN_E_AUTH_BADTICKET
Language=English
The ZoneAuth Ticket provided was invalid.
.
MessageId=0x0807 Severity=Error Facility=Gun SymbolicName=GUN_E_AUTH_NOCACHE
Language=English
There are no cache credentials to provide re-authentication against.
.
MessageId=0x0808 Severity=Error Facility=Gun SymbolicName=GUN_E_AUTH_NOLOGIN
Language=English
There is not previously stored login information.
.

;// Host and browser.
MessageId=0x0c00 Severity=Error Facility=Gun SymbolicName=GUN_E_NOKEY
Language=English
The specified key does not exist.
.
MessageId=0x0c01 Severity=Error Facility=Gun SymbolicName=GUN_E_NOPLAYER
Language=English
The specified player ID does not exist.
.
MessageId=0x0c02 Severity=Error Facility=Gun SymbolicName=GUN_E_PLAYEREXISTS
Language=English
The specified player ID already exists.
.
MessageId=0x0c03 Severity=Error Facility=Gun SymbolicName=GUN_E_READONLYATTRIBUTE
Language=English
Cannot assign to a read only attribute.
.
MessageId=0x0c04 Severity=Error Facility=Gun SymbolicName=GUN_E_PROTOCOL
Language=English
An error in the ZoneTech network protocol was encountered.
.
MessageId=0x0c05 Severity=Error Facility=Gun SymbolicName=GUN_E_PROTOCOLVERSION
Language=English
Incompatible Protocol version mismatch.
.
MessageId=0x0c06 Severity=Error Facility=Gun SymbolicName=GUN_E_NOMATCHSERVER
Language=English
The ZoneMatch Server for the specified Game GUID is not found.
.
MessageId=0x0c07 Severity=Error Facility=Gun SymbolicName=GUN_E_RUNNING
Language=English
Object is already running.
.
MessageId=0x0c08 Severity=Error Facility=Gun SymbolicName=GUN_E_CLOSED
Language=English
Object is closed.
.
MessageId=0x0c09 Severity=Error Facility=Gun SymbolicName=GUN_E_NOCOLUMN
Language=English
Supplied column does not exist.
.
MessageId=0x0c0a Severity=Error Facility=Gun SymbolicName=GUN_E_DISCONNECTED
Language=English
Client is disconnected from the server.
.
MessageId=0x0c0b Severity=Error Facility=Gun SymbolicName=GUN_E_NOTREADY
Language=English
The Object is not ready to perform the request operation at this time.
.
MessageId=0x0c0c Severity=Error Facility=Gun SymbolicName=GUN_E_CANNOTDELETE
Language=English
Cannot delete this attribute.
.

;// Account.
MessageId=0x1000 Severity=Error Facility=Gun SymbolicName=GUN_E_USERNAMEINUSE
Language=English
Specified username is already in use.
.
MessageId=0x1001 Severity=Error Facility=Gun SymbolicName=GUN_E_USERNAMELENGTH
Language=English
The length of the user name is invalid.
.
MessageId=0x1002 Severity=Error Facility=Gun SymbolicName=GUN_E_USERNAMEOBSCENE
Language=English
The username was determined to contain obscenity.
.
MessageId=0x1003 Severity=Error Facility=Gun SymbolicName=GUN_E_BADPASSWORD
Language=English
The password specified is invalid
.
MessageId=0x1004 Severity=Error Facility=Gun SymbolicName=GUN_E_BADUSERID
Language=English
The userid specified is invalid.
.
MessageId=0x1005 Severity=Error Facility=Gun SymbolicName=GUN_E_ACCOUNTLOCKED
Language=English
The account indicated is locked.
.
MessageId=0x1006 Severity=Error Facility=Gun SymbolicName=GUN_E_BADMACHINEADDRESS
Language=English
The machine address specified is invalid.
.
MessageId=0x1007 Severity=Error Facility=Gun SymbolicName=GUN_E_BADCREDENTIALS
Language=English
The username and/or password specified is not valid.
.
MessageId=0x1008 Severity=Error Facility=Gun SymbolicName=GUN_E_CHANGEDTOORECENTLY
Language=English
Account changed too recently.
.
MessageId=0x1009 Severity=Error Facility=Gun SymbolicName=GUN_E_ALREADYONLIST
Language=English
An attempt was made to add a user to a list they are already on.
.

;// Friends. The original's first two texts end with a blank before the line break. The two
;// lines below do not have it, so the built table differs from the original's in these two texts.
MessageId=0x1400 Severity=Error Facility=Gun SymbolicName=GUN_E_LISTADDFAILED
Language=English
Attempt to add item to list failed unexpectedly.
.
MessageId=0x1401 Severity=Error Facility=Gun SymbolicName=GUN_E_NOTINLIST
Language=English
Item not in list.
.
MessageId=0x1402 Severity=Error Facility=Gun SymbolicName=GUN_E_NOTREQUESTED
Language=English
The attempted operation was not requested by the target.
.
MessageId=0x1403 Severity=Error Facility=Gun SymbolicName=GUN_E_DONOTDISTURB
Language=English
The target user has their do not disturb state flag set.
.
MessageId=0x1404 Severity=Error Facility=Gun SymbolicName=GUN_E_ALREADYPENDING
Language=English
The operation is already pending and cannot be submitted again until it completes.
.

;// Chat.
MessageId=0x1800 Severity=Error Facility=Gun SymbolicName=GUN_E_NOROOM
Language=English
The room specified doesn't exist.
.
MessageId=0x1801 Severity=Error Facility=Gun SymbolicName=GUN_E_ALREADYINROOM
Language=English
User is already in a chat room.
.
MessageId=0x1802 Severity=Error Facility=Gun SymbolicName=GUN_E_NOTINVITED
Language=English
User was not invited to join private chat room.
.
MessageId=0x1803 Severity=Error Facility=Gun SymbolicName=GUN_E_ROOMFULL
Language=English
User was not allowed to join chat room because limit of users in room has been reached.
.

;// XML parser.
MessageId=0x1c00 Severity=Error Facility=Gun SymbolicName=GUN_E_XML_SYNTAX
Language=English
An XML syntax error has be encountered.
.
MessageId=0x1c01 Severity=Error Facility=Gun SymbolicName=GUN_E_XML_TOOMANYATTRIBUTES
Language=English
An XML tag has too many attribute fields.
.
MessageId=0x1c02 Severity=Error Facility=Gun SymbolicName=GUN_E_XML_TAGMISMATCH
Language=English
The XML Start and End Tags do Not Match.
.
MessageId=0x1c03 Severity=Error Facility=Gun SymbolicName=GUN_E_XML_BADINDEX
Language=English
The index provided does not address a valid item.
.
MessageId=0x1c04 Severity=Error Facility=Gun SymbolicName=GUN_E_XML_NOTFOUND
Language=English
The requested named item was not found.
.
MessageId=0x1c05 Severity=Error Facility=Gun SymbolicName=GUN_E_XML_NESTING
Language=English
The nesting of tags exceeded the buffer space of the parser.
.
MessageId=0x1c06 Severity=Error Facility=Gun SymbolicName=GUN_E_XML_AMPERSAND
Language=English
An incorrect Ampersand encoding was found in an XML string.
.
