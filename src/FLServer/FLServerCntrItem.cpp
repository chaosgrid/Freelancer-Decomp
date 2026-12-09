// Implementation of the document's rich-edit container item (declared in FLServerCntrItem.h).
//
// Retail: FLServer.exe, class CFLServerCntrItem.

#include "StdAfx.h"

#include "FLServerCntrItem.h"
#include "FLServerDoc.h"

// IMPLEMENT_SERIAL(CFLServerCntrItem, CRichEditCntrItem, 0): retail CRuntimeClass at
// .data:0042543c {"CFLServerCntrItem", 0x84, schema 0, CreateObject 00406610,
// _GetBaseClass 00406670}; GetRuntimeClass 00406680, AfxClassInit initializer 00406690,
// operator>> 004066a0.
IMPLEMENT_SERIAL(CFLServerCntrItem, CRichEditCntrItem, 0)

// .text:004066c0
CFLServerCntrItem::CFLServerCntrItem(REOBJECT* preo, CFLServerDoc* container)
	: CRichEditCntrItem(preo, container)
{
}

// Scalar deleting destructor; the body is CRichEditCntrItem's.
// Retail: 0x004066e0
CFLServerCntrItem::~CFLServerCntrItem()
{
}
