// The binary RDL streams: BinaryRDLReader turns a stream of records into a
// RenderDisplayList, BinaryRDLWriter writes one back. The record format is documented on
// BinaryRDLReader in Common/RenderDisplayList.h.
//
// Retail: Common.dll, Common\RichDisplayList.cpp.

#include "TextInternal.h"

#include <cstring>
#include <cwchar>

// Types and helpers local to this file.
namespace
{
    // Every binary RDL record starts with this 8-byte header; Length payload bytes follow.
    struct RdlRecordHeader
    {
        int type;               // +0x00  1 TRA, 2 text, 4 position, 5 paragraph, 6 style
        unsigned int length;    // +0x04  payload bytes after the header
    };
    static_assert(sizeof(RdlRecordHeader) == 8, "FRdlRecordHeader must be 8 bytes");

    // RdlRecordHeader::Type of the record kinds the reader and the writer handle.
    enum RdlRecordType
    {
        RDL_RECORD_TRA = 1,
        RDL_RECORD_TEXT = 2,
        RDL_RECORD_POSITION = 4,
        RDL_RECORD_PARAGRAPH = 5,
        RDL_RECORD_STYLE = 6,
    };

    // The fixed-size records. Type 2 (text) is a header plus Length bytes of NUL-terminated
    // UTF-16; type 5 (paragraph) is a bare header.
#pragma pack(push, 1)
    struct RdlTraRecord        // type 1, Length 8
    {
        RdlRecordHeader header;
        unsigned long attrs;    // +0x08  TRANode +0x04
        unsigned int mask;      // +0x0c  TRANode +0x0c
    };
    struct RdlPositionRecord   // type 4, Length 9
    {
        RdlRecordHeader header;
        unsigned char flags;    // +0x08  bit 0 relH (+0x04), bit 1 relV (+0x05)
        float posV;             // +0x09  PositionNode +0x08
        float posH;             // +0x0d  PositionNode +0x0c
    };
    struct RdlStyleRecord      // type 6, Length 2
    {
        RdlRecordHeader header;
        unsigned short styleID; // +0x08  StyleNode +0x04
    };
#pragma pack(pop)
    static_assert(sizeof(RdlTraRecord) == 0x10, "TRA record is 0x10 bytes");
    static_assert(sizeof(RdlPositionRecord) == 0x11, "position record is 0x11 bytes");
    static_assert(sizeof(RdlStyleRecord) == 0xa, "style record is 0xa bytes");
} // namespace

// 0x06325ee0 / 0x06325ef0: store the vtable, nothing else.
CBinaryRDLReader::CBinaryRDLReader() {}
CBinaryRDLReader::CBinaryRDLReader(const CBinaryRDLReader&) {}

// 0x0632a560. Type 0, 3 and anything above 6 clear Ok; parsing continues. A record with Length 0
// is skipped whatever its type. Retail never writes TRANode +0x08 or StyleNode +0x06 here (the
// port's constructors zero them; neither is read).
bool CBinaryRDLReader::ReadBuffer(RenderDisplayList& rdl, const char* buffer, unsigned int size)
{
    bool ok = true;
    if (size == 0)
    {
        return ok;
    }

    const unsigned char* cur = reinterpret_cast<const unsigned char*>(buffer);
    do
    {
        // Retail (0632a848..0632a860) steps by Length + 8 and takes that from Size without a
        // test, reads the fixed records' fields whatever Length says and the text to its
        // terminator; the port returns false at a record that does not fit in the bytes left,
        // a fixed record shorter than its fields, or a text record without a terminator.
        if (size < sizeof(RdlRecordHeader))
            return false;
        const RdlRecordHeader* const header = reinterpret_cast<const RdlRecordHeader*>(cur);
        const unsigned int length = header->length;
        if (length > size - sizeof(RdlRecordHeader))
            return false;
        if (length != 0)
        {
            const unsigned char* payload = cur + 8;
            switch (header->type)
            {
            case RDL_RECORD_TRA:
            {
                if (length < sizeof(RdlTraRecord) - sizeof(RdlRecordHeader))
                    return false;
                const RdlTraRecord* const tra = reinterpret_cast<const RdlTraRecord*>(cur);
                TextRenderAttributes attrs;
                attrs.packed = tra->attrs;
                CTRANode node;
                node.SetAttributes(attrs, tra->mask);
                RdlxAppendNode(rdl, node);
                break;
            }
            case RDL_RECORD_TEXT:
            {
                if (wmemchr(reinterpret_cast<const wchar_t*>(payload), L'\0', length / 2) == nullptr)
                    return false;
                CTextNode node;
                node.SetText(reinterpret_cast<const wchar_t*>(payload), -1);
                RdlxAppendNode(rdl, node);
                break;
            }
            case RDL_RECORD_POSITION:
            {
                if (length < sizeof(RdlPositionRecord) - sizeof(RdlRecordHeader))
                    return false;
                const RdlPositionRecord* const pos = reinterpret_cast<const RdlPositionRecord*>(cur);
                CPositionNode node;
                node.m_RelH = (pos->flags & 1) != 0;
                node.m_RelV = ((pos->flags >> 1) & 1) != 0;
                node.m_PosV = pos->posV; // a float load / store, not a raw copy
                node.m_PosH = pos->posH;
                RdlxAppendNode(rdl, node);
                break;
            }
            case RDL_RECORD_PARAGRAPH:
            {
                CParagraphNode node;
                RdlxAppendNode(rdl, node);
                break;
            }
            case RDL_RECORD_STYLE:
            {
                if (length < sizeof(RdlStyleRecord) - sizeof(RdlRecordHeader))
                    return false;
                CStyleNode node(reinterpret_cast<const RdlStyleRecord*>(cur)->styleID);
                RdlxAppendNode(rdl, node);
                break;
            }
            default:
                ok = false;
                break;
            }
        }
        cur += length + 8;
        size -= length + 8;
    } while (size != 0);

    return ok;
}

// 0x0632c0c0: always false in retail.
bool CBinaryRDLReader::ReadFile(RenderDisplayList&, const char*)
{
    return false;
}

// RVA 0xca8a0. Concatenates the text of every type 2 record into Dest, truncating to MaxSize
// wide characters and always NUL-terminating. Retail quirk: everything except 1..5 -- INCLUDING
// 6, the StyleNode record the writer emits -- clears the success flag (the jump table covers only
// 1..5), so a styled message extracts its full text and still returns false. The third
// parameter is never touched.
bool CBinaryRDLReader::ExtractTextFromBuffer(wchar_t* dest, unsigned int maxSize,
                                               unsigned int& /*OutSize*/,
                                               const char* buffer, unsigned int size)
{
    wchar_t* outBuf = dest;
    const unsigned char* cur = reinterpret_cast<const unsigned char*>(buffer);
    unsigned int written = 0;
    bool ok = true;

    // Retail's early-out checks the INPUT buffer size (Size), not the output
    // capacity (MaxSize) -- an empty input just yields an empty output string.
    if (size == 0)
    {
        outBuf[0] = 0;
        return true;
    }

    while (size != 0 && written < maxSize)
    {
        // Retail (0632a916) steps by Length + 8 and takes that from Size without a test (a
        // Length of 0xfffffff8 never moves) and runs wcslen on a text record with no bound;
        // the port ends the walk (false, the text so far kept) at a record that does not fit
        // in the bytes left or a text record without a terminator.
        if (size < sizeof(RdlRecordHeader))
        {
            ok = false;
            break;
        }
        const RdlRecordHeader* const header = reinterpret_cast<const RdlRecordHeader*>(cur);
        int type = header->type;
        unsigned int length = header->length;
        if (length > size - sizeof(RdlRecordHeader))
        {
            ok = false;
            break;
        }
        if (length != 0)
        {
            if (type == RDL_RECORD_TEXT)
            {
                const wchar_t* src = reinterpret_cast<const wchar_t*>((cur + 8));
                if (wmemchr(src, L'\0', length / 2) == nullptr)
                {
                    ok = false;
                    break;
                }
                size_t srcLen = wcslen(src);
                unsigned int count = (unsigned int)(srcLen + 1);
                if (maxSize - written < count)
                {
                    count = maxSize - written;
                }
                wcsncpy(outBuf + written, src, count);
                written = written + count - 1;
            }
            else if (type != RDL_RECORD_TRA && type != 3 && type != RDL_RECORD_POSITION && type != RDL_RECORD_PARAGRAPH)
            {
                ok = false;
            }
        }
        cur += length + 8;
        size -= (length + 8);
    }

    outBuf[written] = 0;
    return ok;
}

// 0x06325f00 / 0x06325f10: store the vtable, nothing else.
CBinaryRDLWriter::CBinaryRDLWriter() {}
CBinaryRDLWriter::CBinaryRDLWriter(const CBinaryRDLWriter&) {}

// 0x0632a970. Per node, all SEVEN type queries are made before any test, in this order: TRANode,
// PositionNode, TextNode, RDLRefNode, ParagraphNode, StyleNode, TextPtrNode; the first match in
// test order wins, and NullNode/JustifyNode/ClipNode/ImageNode/AttribStackNode are skipped without
// a record. An RDLRefNode recurses through the virtual write_buffer. On overflow OutSize holds the
// bytes of the records already written. All size arithmetic is 32-bit unsigned.
bool CBinaryRDLWriter::WriteBuffer(const RenderDisplayList& rdl, char* dest, unsigned int maxSize,
                                   unsigned int& outSize)
{
    RdlListNode* cur = rdl.m_NodeList->next;
    unsigned int written = 0;
    if (cur == rdl.m_NodeList)
    {
        outSize = written;
        return true;
    }

    do
    {
        CRDLNode* node = cur->node;
        char* rec = dest + written;
        RdlRecordHeader* const header = reinterpret_cast<RdlRecordHeader*>(rec);

        CTRANode* asTra = node->operator CTRANode*();
        CPositionNode* asPos = node->operator CPositionNode*();
        CTextNode* asText = node->operator CTextNode*();
        CRDLRefNode* asRef = node->operator CRDLRefNode*();
        CParagraphNode* asPara = node->operator CParagraphNode*();
        CStyleNode* asStyle = node->operator CStyleNode*();
        CTextPtrNode* asTextPtr = node->operator CTextPtrNode*();

        if (asTra != nullptr)
        {
            if (written + sizeof(RdlTraRecord) > maxSize)
            {
                outSize = written;
                return false;
            }
            RdlTraRecord* const tra = reinterpret_cast<RdlTraRecord*>(rec);
            tra->header.type = RDL_RECORD_TRA;
            tra->header.length = 8;
            tra->attrs = asTra->m_Attrs.packed;
            tra->mask = asTra->m_Mask;
            written += sizeof(RdlTraRecord);
        }
        else if (asPos != nullptr)
        {
            if (written + sizeof(RdlPositionRecord) > maxSize)
            {
                outSize = written;
                return false;
            }
            RdlPositionRecord* const pos = reinterpret_cast<RdlPositionRecord*>(rec);
            pos->header.type = RDL_RECORD_POSITION;
            pos->header.length = 9;
            pos->flags = (asPos->m_RelV ? 2 : 0) | (asPos->m_RelH ? 1 : 0);
            pos->posV = asPos->m_PosV;
            pos->posH = asPos->m_PosH;
            written += sizeof(RdlPositionRecord);
        }
        else if (asTextPtr != nullptr)
        {
            const unsigned int recLen = asTextPtr->m_TextLen * 2 + 2;
            if (recLen + written + 8 > maxSize)
            {
                outSize = written;
                return false;
            }
            header->length = recLen;
            header->type = RDL_RECORD_TEXT;
            memcpy(rec + 8, asTextPtr->m_TextPtr, recLen - 2);
            *(wchar_t*)(rec + 8 + recLen - 2) = 0;
            written += recLen + 8;
        }
        else if (asText != nullptr)
        {
            const unsigned int recLen = (unsigned int)asText->m_Text.size() * 2 + 2;
            if (recLen + written + 8 > maxSize)
            {
                outSize = written;
                return false;
            }
            header->type = RDL_RECORD_TEXT;
            header->length = recLen;
            // The string's terminator is copied too (RecLen includes it).
            const wchar_t* src = asText->m_Text.c_str();
            memcpy(rec + 8, src, recLen);
            written += recLen + 8;
        }
        else if (asPara != nullptr)
        {
            if (written + 8 > maxSize)
            {
                outSize = written;
                return false;
            }
            header->type = RDL_RECORD_PARAGRAPH;
            header->length = 0;
            written += 8;
        }
        else if (asStyle != nullptr)
        {
            if (written + sizeof(RdlStyleRecord) > maxSize)
            {
                outSize = written;
                return false;
            }
            RdlStyleRecord* const styleRec = reinterpret_cast<RdlStyleRecord*>(rec);
            styleRec->header.length = 2;
            styleRec->header.type = RDL_RECORD_STYLE;
            styleRec->styleID = asStyle->GetStyleID();
            written += sizeof(RdlStyleRecord);
        }
        else if (asRef != nullptr)
        {
            unsigned int subSize = 0;
            if (!WriteBuffer(asRef->m_List, rec, maxSize - written, subSize))
            {
                outSize = subSize + written;
                return false;
            }
            written += subSize;
        }

        cur = cur->next;
    } while (cur != rdl.m_NodeList);

    outSize = written;
    return true;
}

// 0x0632c0c0: always false in retail.
bool CBinaryRDLWriter::WriteFile(const RenderDisplayList&, const char*)
{
    return false;
}
