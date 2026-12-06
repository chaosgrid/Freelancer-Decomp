// The list server's reader of received messages.
//
// Port-only: the original game has no list server program.

#include "XMLReader.h"

#include <string.h>

// Types and helpers local to this file.
namespace
{
    bool IsSpace(char character)
    {
        return character == ' ' || character == '\t' || character == '\r' || character == '\n';
    }

    bool IsLetter(char character)
    {
        return (character >= 'a' && character <= 'z') || (character >= 'A' && character <= 'Z');
    }

    bool IsNameCharacter(char character)
    {
        return IsLetter(character) || (character >= '0' && character <= '9') || character == '_';
    }

    char ToLower(char character)
    {
        return character >= 'A' && character <= 'Z' ? (char)(character - 'A' + 'a') : character;
    }

    // The reading position in the message.
    class Cursor
    {
    public:
        Cursor(const char* text, size_t length) : m_Text(text), m_Length(length), m_At(0) {}

        bool AtEnd() const { return m_At >= m_Length; }
        char Peek() const { return m_At < m_Length ? m_Text[m_At] : 0; }
        void SkipSpace()
        {
            while (m_At < m_Length && IsSpace(m_Text[m_At]))
                ++m_At;
        }

        // A name of at most maxLength characters starting with a letter.
        bool ReadName(size_t maxLength, std::string* name);
        // A double-quoted value; the cursor is on the opening quote.
        bool ReadValue(std::string* value, const char** error);

        size_t GetAt() const { return m_At; }
        void Advance() { ++m_At; }

    private:
        const char* m_Text;
        size_t m_Length;
        size_t m_At;
    };

    bool Cursor::ReadName(size_t maxLength, std::string* name)
    {
        if (!IsLetter(Peek()))
            return false;
        const size_t start = m_At;
        while (!AtEnd() && IsNameCharacter(Peek()))
            ++m_At;
        if (m_At - start > maxLength)
            return false;
        name->assign(m_Text + start, m_At - start);
        return true;
    }

    // A double-quoted value; the cursor is on the opening quote.
    bool Cursor::ReadValue(std::string* value, const char** error)
    {
        static const struct
        {
            const char* text;
            char character;
        } ENTITIES[] = {{"&quot;", '"'}, {"&amp;", '&'}, {"&lt;", '<'}, {"&gt;", '>'}};
        if (Peek() != '"')
        {
            *error = "value without quotes";
            return false;
        }
        ++m_At;
        value->clear();
        for (;;)
        {
            if (AtEnd())
            {
                *error = "value without its end";
                return false;
            }
            const char character = m_Text[m_At];
            if (character == '"')
            {
                ++m_At;
                return true;
            }
            if (character == '<')
            {
                *error = "'<' in a value";
                return false;
            }
            if (character != '&')
            {
                *value += character;
                ++m_At;
                continue;
            }
            bool known = false;
            for (const auto& entity : ENTITIES)
            {
                const size_t size = strlen(entity.text);
                if (m_Length - m_At < size || memcmp(m_Text + m_At, entity.text, size) != 0)
                    continue;

                *value += entity.character;
                m_At += size;
                known = true;
                break;
            }
            if (!known)
            {
                *error = "unknown entity";
                return false;
            }
        }
    }
} // namespace

bool NameEquals(const std::string& name, const char* other)
{
    const size_t length = strlen(other);
    if (name.size() != length)
        return false;
    for (size_t index = 0; index < length; ++index)
    {
        if (ToLower(name[index]) != ToLower(other[index]))
            return false;
    }
    return true;
}

int FindChild(const XMLMessage& document, int parent, const char* name)
{
    for (size_t index = 0; index < document.elements.size(); ++index)
    {
        if (document.elements[index].parent == parent && NameEquals(document.elements[index].name, name))
            return (int)index;
    }
    return -1;
}

const std::string* FindAttribute(const XMLMessage& document, int element, const char* name)
{
    if (element < 0 || (size_t)element >= document.elements.size())
        return nullptr;
    for (const XMLAttribute& attribute : document.elements[element].attributes)
    {
        if (NameEquals(attribute.name, name))
            return &attribute.value;
    }
    return nullptr;
}

bool ParseXML(const char* text, size_t length, XMLMessage* document, const char** error)
{
    document->elements.clear();
    Cursor cursor(text, length);
    int open[XML_MAX_DEPTH];    // the elements whose start tag has been read, innermost last
    int depth = 0;
    bool rootDone = false;
    *error = "";
    if (cursor.Peek() != '<')
    {
        *error = "no element at the start";
        return false;
    }
    while (!rootDone)
    {
        if (depth > 0)
            cursor.SkipSpace();
        if (cursor.AtEnd())
        {
            *error = "element without its end";
            return false;
        }
        if (cursor.Peek() != '<')
        {
            *error = "text inside an element";
            return false;
        }
        cursor.Advance();
        if (cursor.Peek() == '/')
        {
            // An end tag: the start tag's name, exactly.
            cursor.Advance();
            std::string name;
            if (depth == 0 || !cursor.ReadName(XML_MAX_ELEMENT_NAME, &name) || name != document->elements[open[depth - 1]].name)
            {
                *error = "end tag does not match";
                return false;
            }
            cursor.SkipSpace();
            if (cursor.Peek() != '>')
            {
                *error = "end tag without '>'";
                return false;
            }
            cursor.Advance();
            --depth;
            rootDone = depth == 0;
            continue;
        }
        if (depth == XML_MAX_DEPTH)
        {
            *error = "too deep";
            return false;
        }
        if (document->elements.size() == XML_MAX_ELEMENTS)
        {
            *error = "too many elements";
            return false;
        }
        XMLElement element;
        element.parent = depth > 0 ? open[depth - 1] : -1;
        if (!cursor.ReadName(XML_MAX_ELEMENT_NAME, &element.name))
        {
            *error = "bad element name";
            return false;
        }
        bool empty = false;
        for (;;)
        {
            const size_t before = cursor.GetAt();
            cursor.SkipSpace();
            const char character = cursor.Peek();
            if (character == '/')
            {
                cursor.Advance();
                if (cursor.Peek() != '>')
                {
                    *error = "'/' without '>'";
                    return false;
                }
                cursor.Advance();
                empty = true;
                break;
            }
            if (character == '>')
            {
                cursor.Advance();
                break;
            }
            // An attribute needs whitespace in front of it.
            XMLAttribute attribute;
            if (cursor.GetAt() == before || !cursor.ReadName(XML_MAX_ATTRIBUTE_NAME, &attribute.name))
            {
                *error = "bad attribute name";
                return false;
            }
            cursor.SkipSpace();
            if (cursor.Peek() != '=')
            {
                *error = "attribute without '='";
                return false;
            }
            cursor.Advance();
            cursor.SkipSpace();
            if (!cursor.ReadValue(&attribute.value, error))
                return false;
            if (element.attributes.size() == XML_MAX_ATTRIBUTES)
            {
                *error = "too many attributes";
                return false;
            }
            element.attributes.push_back(std::move(attribute));
        }
        document->elements.push_back(std::move(element));
        if (empty)
            rootDone = depth == 0;
        else
            open[depth++] = (int)(document->elements.size() - 1);
    }
    cursor.SkipSpace();
    if (!cursor.AtEnd())
    {
        *error = "text after the element";
        return false;
    }
    return true;
}
