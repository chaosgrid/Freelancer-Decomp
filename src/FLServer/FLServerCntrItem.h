// The rich-edit container item of the server's document (CFLServerDoc).
//
// Retail: FLServer.exe, class CFLServerCntrItem.

#pragma once

class CFLServerDoc;
class CFLServerView;

class CFLServerCntrItem : public CRichEditCntrItem
{
	DECLARE_SERIAL(CFLServerCntrItem)

public:
	CFLServerCntrItem(REOBJECT* preo = NULL, CFLServerDoc* container = NULL);

	virtual ~CFLServerCntrItem();
};
