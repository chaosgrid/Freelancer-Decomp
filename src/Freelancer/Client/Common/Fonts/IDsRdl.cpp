// Builds a RenderDisplayList from an IDS resource or a plain UTF-16 run: the resource lookup,
// the XML attempt and the split on CR, LF and VT into text and paragraph nodes.
//
// The two entry points and what they do are described in IDsRdl.h.
//
// Retail: freelancer.exe, the IDS text-to-RDL helpers.

#include "IDsRdl.h"
#include "IDsStrings.h"

#include <stdlib.h>

// Constants local to this file.
namespace
{
    // A list cell: {next, prev, CRDLNode*}, circular through a sentinel whose [0] is the head
    // and [1] the tail (as Common's RenderDisplayList builds it).
    const unsigned CELL_BYTES = 3 * sizeof(void*);

    // The single space substituted for an EMPTY run before a LF or a VT -- but never before a
    // CR.
    const wchar_t g_EmptyLineText[] = L" ";
} // namespace

void RdlAppendNode(RenderDisplayList& rdl, CRDLNode* node)
{
    // The original clones TWICE at each site (the list clones the caller's clone into the cell
    // and deletes the intermediate); the surviving object is the same, so the caller's clone
    // is stored directly.
    //
    // Insert before the sentinel; a null tail gives the self-link. No test of the list or the
    // node. Cells are malloc'd like every cell Common's RenderDisplayList makes and frees.
    void** const sentinel = reinterpret_cast<void**>(rdl.GetNodeList());
    void** const tail = static_cast<void**>(sentinel[1]);
    void** const cell = static_cast<void**>(malloc(CELL_BYTES));
    cell[0] = sentinel;
    cell[1] = tail != nullptr ? tail : cell;
    sentinel[1] = cell;
    static_cast<void**>(cell[1])[0] = cell;
    cell[2] = node;
    rdl.IncrementCount();
}

void RdlAppendClone(RenderDisplayList& rdl, CRDLNode const& node)
{
    CRDLNode* const temp = node.Clone();
    RdlAppendNode(rdl, temp->Clone());
    delete temp;
}

void RdlAppendCopy(RenderDisplayList& dst, RenderDisplayList const& source)
{
    if (source.GetCount() == 0)
        return;
    RdlListNode* const sentinel = source.GetNodeList();
    for (RdlListNode* cell = sentinel->Next; cell != sentinel; cell = cell->Next)
    {
        RdlAppendNode(dst, cell->Node->Clone());
    }
}

// Retail: 0x0046bb50
void RdlClear(RenderDisplayList& rdl)
{
    // The sentinel stays; nothing else is tested.
    void** const sentinel = reinterpret_cast<void**>(rdl.GetNodeList());
    void** cur = static_cast<void**>(sentinel[0]);
    while (cur != sentinel)
    {
        void** const cell = cur;
        cur = static_cast<void**>(cur[0]);
        static_cast<void**>(cell[1])[0] = cell[0];
        static_cast<void**>(cell[0])[1] = cell[1];
        CRDLNode* const node = static_cast<CRDLNode*>(cell[2]);
        if (node != nullptr)
        {
            delete node;
            cell[2] = nullptr;
        }
        free(cell);
        rdl.DecrementCount();
    }
}

// Retail: 0x0057eb40
bool RdlRemoveLastParagraph(RenderDisplayList& rdl)
{
    // Scans from the tail (operator CParagraphNode*), stops after the head. The original
    // returns no defined value and every call site ignores it; here it reports found / not
    // found.
    void** const sentinel = reinterpret_cast<void**>(rdl.GetNodeList());
    void** cur = static_cast<void**>(sentinel[1]);

    while (cur != sentinel)
    {
        CRDLNode* const node = static_cast<CRDLNode*>(cur[2]);
        if (node->operator CParagraphNode*() != nullptr)
        {
            void** const next = static_cast<void**>(cur[0]);
            void** const prev = static_cast<void**>(cur[1]);
            prev[0] = next;
            next[1] = prev;

            delete node;
            free(cur);
            rdl.DecrementCount();
            return true;
        }

        if (cur == static_cast<void**>(sentinel[0]))
            break;
        cur = static_cast<void**>(cur[1]);
    }

    return false;
}

// Helpers local to this file.
namespace
{
    void EmitRun(RenderDisplayList& rdl, const wchar_t* start, const wchar_t* end,
                 bool useTextPtr)
    {
        const int len = (int)(end - start);
        if (len <= 0)
            return;

        // The node is built on the stack and a CLONE of it appended.
        if (useTextPtr)
        {
            CTextPtrNode node(start, len);
            RdlAppendNode(rdl, node.Clone());
        }
        else
        {
            CTextNode node(start, len);
            RdlAppendNode(rdl, node.Clone());
        }
    }

    void EmitEmptyLine(RenderDisplayList& rdl)
    {
        // Always a CTextNode, never a CTextPtrNode, whatever the flag.
        CTextNode node(g_EmptyLineText, -1);
        RdlAppendNode(rdl, node.Clone());
    }

    void EmitParagraph(RenderDisplayList& rdl)
    {
        CParagraphNode node;
        RdlAppendNode(rdl, node.Clone());
    }
} // namespace

// Retail: 0x0057e2c0
void AppendTextMaybeXMLRdl(const wchar_t* text, unsigned int count, RenderDisplayList& rdl,
                           bool useTextPtr)
{
    // No test of either argument; a failed XML read falls into AppendTextAsRdl.
    CXMLReader reader;
    if (reader.ReadBuffer(rdl, reinterpret_cast<const char*>(text), count * 2))
        return;
    AppendTextAsRdl(text, count, rdl, useTextPtr);
}

// Retail: 0x0057db50
void AppendTextAsRdl(const wchar_t* text, unsigned int count, RenderDisplayList& rdl,
                     bool useTextPtr)
{
    // A zero length does nothing at all, not even an empty paragraph. Text itself
    // is not tested.
    if (count == 0)
        return;

    const wchar_t* runStart = text;
    const wchar_t* cursor = text;
    unsigned int index = 0;

    while (index < count)
    {
        const wchar_t ch = *cursor;

        if (ch == L'\r')
        {
            // A CR with nothing pending emits NO filler -- unlike LF and VT.
            EmitRun(rdl, runStart, cursor, useTextPtr);
            EmitParagraph(rdl);

            ++cursor;
            ++index;
            if (index < count && *cursor == L'\n')
            {
                ++cursor;
                ++index;
            }
            runStart = cursor;
            continue;
        }

        if (ch == L'\n' || ch == L'\v')
        {
            // An empty run becomes a single space, so a blank line still occupies a line.
            if (runStart == cursor)
                EmitEmptyLine(rdl);
            else
                EmitRun(rdl, runStart, cursor, useTextPtr);

            EmitParagraph(rdl);

            ++cursor;
            ++index;

            // After a LF a following CR is swallowed too. A VT does not.
            if (ch == L'\n' && index < count && *cursor == L'\r')
            {
                ++cursor;
                ++index;
            }
            runStart = cursor;
            continue;
        }

        ++cursor;
        ++index;
    }

    EmitRun(rdl, runStart, cursor, useTextPtr);
}

// Helpers local to this file.
namespace
{
    // LoadIDsIntoRdl's two resource lookups. The custom RDL type is 23.
    const int RDL_RESOURCE_TYPE = 23;
    const int STRING_TABLE_RESOURCE_TYPE = 6;

    const wchar_t* LockRdlResource(HMODULE module, unsigned int lowID, unsigned int& outCount)
    {
        HRSRC const info = FindResourceExA(module, MAKEINTRESOURCEA(RDL_RESOURCE_TYPE),
                                           MAKEINTRESOURCEA(lowID), 0);
        if (info == nullptr)
            return nullptr;

        const DWORD bytes = SizeofResource(module, info);
        HGLOBAL const data = LoadResource(module, info);
        if (data == nullptr)
            return nullptr;
        const wchar_t* cursor = static_cast<const wchar_t*>(LockResource(data));
        if (cursor == nullptr)
            return nullptr;

        // The count is in characters, and a leading BOM is not part of the text.
        outCount = bytes / 2;
        if (outCount != 0 && *reinterpret_cast<const unsigned short*>(cursor) == 0xfeff)
        {
            outCount -= 1;
            cursor += 1;
        }
        return cursor;
    }

    const wchar_t* LockStringTableEntry(HMODULE module, unsigned int lowID,
                                        unsigned int& outCount)
    {
        // The same block/entry arithmetic GetIDsStringW uses.
        const unsigned int blockIndex = (lowID >> 4) + 1;
        const unsigned int entryIndex = lowID & 0xf;

        HRSRC const info = FindResourceExA(module, MAKEINTRESOURCEA(STRING_TABLE_RESOURCE_TYPE),
                                           MAKEINTRESOURCEA(blockIndex), 0);
        if (info == nullptr)
            return nullptr;
        HGLOBAL const data = LoadResource(module, info);
        if (data == nullptr)
            return nullptr;
        const unsigned short* cursor = static_cast<const unsigned short*>(LockResource(data));
        if (cursor == nullptr)
            return nullptr;

        for (unsigned int skip = entryIndex; skip != 0; --skip)
            cursor = cursor + cursor[0] + 1;

        outCount = cursor[0];
        return reinterpret_cast<const wchar_t*>(cursor + 1);
    }
} // namespace

// Retail: 0x0057da40
bool LoadIDsIntoRdl(unsigned int ids, RenderDisplayList& rdl)
{
    HMODULE const module = GetIDsResourceModule(ids);
    if (module == nullptr)
        return false;

    const unsigned int lowID = ids & 0xffff;

    unsigned int count = 0;
    const wchar_t* text = LockRdlResource(module, lowID, count);
    if (text == nullptr)
        text = LockStringTableEntry(module, lowID, count);
    if (text == nullptr)
        return false;

    // Ordinary IDS strings are not XML and take the AppendTextAsRdl split path; RDLX / HTML
    // infocard resources succeed on the XML branch.
    CXMLReader reader;
    if (!reader.ReadBuffer(rdl, reinterpret_cast<const char*>(text), count * 2))
        AppendTextAsRdl(text, count, rdl, true);
    return true;
}

bool LoadIDsTextIntoRdl(unsigned int ids, RenderDisplayList& rdl, const wchar_t* debugText)
{
    // The same five steps the original spells out at about 143 sites.
    if (LoadIDsIntoRdl(ids, rdl))
    {
        // Strip the resource's trailing break so the text does not push what follows it onto
        // the next line.
        RdlRemoveLastParagraph(rdl);
        return true;
    }

    // No resource: a centred English stub instead.
    CJustifyNode justify((TextJustify)1);
    RdlAppendNode(rdl, justify.Clone());

    if (debugText != nullptr)
    {
        CTextNode text(debugText, -1);
        RdlAppendNode(rdl, text.Clone());
    }
    return false;
}

void LoadIDs(RenderDisplayList& rdl, unsigned ids)
{
    RdlClear(rdl);
    LoadIDsIntoRdl(ids, rdl);
}

void LoadIDsCut(RenderDisplayList& rdl, unsigned ids)
{
    RdlClear(rdl);
    if (LoadIDsIntoRdl(ids, rdl))
        RdlRemoveLastParagraph(rdl);
}

void LoadStyledIDs(RenderDisplayList& rdl, unsigned short style, unsigned ids)
{
    RdlClear(rdl);
    {
        CStyleNode const node(style);
        RdlAppendClone(rdl, node);
    }
    if (LoadIDsIntoRdl(ids, rdl))
        RdlRemoveLastParagraph(rdl);
}

// Retail: 0x00571220
TextRenderAttributes PackTextAttributes(unsigned char a, unsigned char b, unsigned char c,
                                        unsigned char d, unsigned long rgb)
{
    unsigned char const flags = (unsigned char)(
        (a & 1u) | ((b & 1u) << 1) | ((c & 1u) << 2) | ((d << 3) & 0xf8u));
    TextRenderAttributes attrs;
    attrs.Packed = (unsigned long)flags | ((rgb & 0xffffff) << 8);
    return attrs;
}
