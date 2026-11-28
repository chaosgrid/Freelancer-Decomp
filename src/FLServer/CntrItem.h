// The rich-edit container item of the server's document (CFLServerDoc).
//
// Retail: FLServer.exe, class CFLServerCntrItem.

#pragma once

class CFLServerDoc;
class CFLServerView;

// Retail: vtable .rdata:0041c620, CRuntimeClass .data:0042543c.
class CFLServerCntrItem : public CRichEditCntrItem
{
	DECLARE_SERIAL(CFLServerCntrItem)

public:
	CFLServerCntrItem(REOBJECT* Preo = NULL, CFLServerDoc* Container = NULL);

	CFLServerDoc* GetDocument()
	{
		return (CFLServerDoc*)CRichEditCntrItem::GetDocument();
	}
	CFLServerView* GetActiveView()
	{
		return (CFLServerView*)CRichEditCntrItem::GetActiveView();
	}

	virtual ~CFLServerCntrItem();
};
