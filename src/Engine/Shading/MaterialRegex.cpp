// Compiler and search for the regular expression programs declared in MaterialRegex.h.
//
// Retail: Shading.dll, the regular expression code.

#include "MaterialRegex.h"

#include <cctype>
#include <cstring>
#include <new>

// Types and helpers local to this file.
namespace
{
    constexpr int NULL_NODE = -1;
    constexpr int DUMMY_NODE = -2;

    // Links are unsigned, big-endian, and BACK reverses direction.
    // Retail: 0x06ed0ab0
    int NextRegexNode(const unsigned char* program, int node)
    {
        if (node == DUMMY_NODE)
            return NULL_NODE;
        const unsigned int offset = (program[node + 1] << 8) | program[node + 2];
        if (offset == 0)
            return NULL_NODE;
        return program[node] == REGEX_BACK ? node - (int)offset
                                  : node + (int)offset;
    }

    bool IsRegexQuantifier(char character)
    {
        return character == '*' || character == '+' || character == '?';
    }

    struct RegexCompiler
    {
        RegexCompiler(const char* parse, unsigned char* program)
            : m_Parse(parse), m_Program(program)
        {
        }

        int GetSize() const { return m_Size; }

    private:
        const char* m_Parse;
        unsigned char* m_Program;
        int m_Cursor = 0;
        int m_Size = 0;
        int m_GroupNumber = 1;

    public:
        // The first pass only counts and builds no links.
        // Retail: 0x06ed0400
        int EmitNode(unsigned char opcode)
        {
            if (m_Program == nullptr)
            {
                m_Size += 3;
                return DUMMY_NODE;
            }
            const int node = m_Cursor;
            m_Program[m_Cursor++] = opcode;
            m_Program[m_Cursor++] = 0;
            m_Program[m_Cursor++] = 0;
            return node;
        }

        // Retail: 0x06ed0440
        void EmitByte(unsigned char character)
        {
            if (m_Program == nullptr)
                ++m_Size;
            else
                m_Program[m_Cursor++] = character;
        }

        // Insert the three-byte prefix before an existing atom.
        // Retail: 0x06ed0460
        void InsertNode(unsigned char opcode, int node)
        {
            if (m_Program == nullptr)
            {
                m_Size += 3;
                return;
            }
            for (int index = m_Cursor; index > node; --index)
                m_Program[index + 2] = m_Program[index - 1];
            m_Cursor += 3;
            m_Program[node] = opcode;
            m_Program[node + 1] = 0;
            m_Program[node + 2] = 0;
        }

        // Patch the final link, with the BACK sign convention.
        // Retail: 0x06ed04b0
        void PatchTail(int node, int target)
        {
            if (node == DUMMY_NODE)
                return;
            int next = NextRegexNode(m_Program, node);
            while (next != NULL_NODE)
            {
                node = next;
                next = NextRegexNode(m_Program, node);
            }
            const int offset = m_Program[node] == REGEX_BACK ? node - target : target - node;
            m_Program[node + 1] = (unsigned char)(offset >> 8);
            m_Program[node + 2] = (unsigned char)offset;
        }

        // Only branch nodes have an operand tail to patch.
        // Retail: 0x06ed0510
        void PatchOperandTail(int node, int target)
        {
            if (node != NULL_NODE && node != DUMMY_NODE && m_Program[node] == REGEX_BRANCH)
                PatchTail(node + 3, target);
        }

        // Parentheses, newline/pipe alternatives and closing nodes.
        // Retail: 0x06ecfc30
        int CompileExpression(bool parenthesized, unsigned int& flags)
        {
            flags = REGEX_HAS_WIDTH;
            int group = 0;
            int result = NULL_NODE;
            if (parenthesized)
            {
                if (m_GroupNumber >= 10)
                    return NULL_NODE;
                group = m_GroupNumber++;
                result = EmitNode((unsigned char)(REGEX_OPEN + group));
            }
            unsigned int branchFlags;
            int branch = CompileBranch(branchFlags);
            if (branch == NULL_NODE)
                return NULL_NODE;
            if (result != NULL_NODE)
                PatchTail(result, branch);
            else
                result = branch;
            for (;;)
            {
                if ((branchFlags & REGEX_HAS_WIDTH) == 0)
                    flags &= ~(unsigned int)REGEX_HAS_WIDTH;
                flags |= branchFlags & REGEX_STARTS_PROGRAM;
                if (*m_Parse != '|' && *m_Parse != '\n')
                    break;
                ++m_Parse;
                branch = CompileBranch(branchFlags);
                if (branch == NULL_NODE)
                    return NULL_NODE;
                PatchTail(result, branch);
            }
            const int end = EmitNode((unsigned char)(parenthesized ? REGEX_CLOSE + group : REGEX_END));
            PatchTail(result, end);
            for (int node = result; node != NULL_NODE; node = NextRegexNode(m_Program, node))
                PatchOperandTail(node, end);
            if (parenthesized)
            {
                const char closing = *m_Parse++;
                if (closing != ')')
                    return NULL_NODE;
            }
            else if (*m_Parse != '\0')
                return NULL_NODE;
            return result;
        }

        // Concatenation; an empty branch owns a NOTHING operand.
        // Retail: 0x06ecfd50
        int CompileBranch(unsigned int& flags)
        {
            flags = 0;
            const int result = EmitNode(REGEX_BRANCH);
            int previous = NULL_NODE;
            while (*m_Parse != '\0' && *m_Parse != ')' && *m_Parse != '\n' && *m_Parse != '|')
            {
                unsigned int pieceFlags;
                const int piece = CompilePiece(pieceFlags);
                if (piece == NULL_NODE)
                    return NULL_NODE;
                flags |= pieceFlags & REGEX_HAS_WIDTH;
                if (previous == NULL_NODE)
                    flags |= pieceFlags & REGEX_STARTS_PROGRAM;
                else
                    PatchTail(previous, piece);
                previous = piece;
            }
            if (previous == NULL_NODE)
                EmitNode(REGEX_NOTHING);
            return result;
        }

        // Simple repetitions use STAR/PLUS; composite ones branch back.
        // Retail: 0x06ecfdf0
        int CompilePiece(unsigned int& flags)
        {
            unsigned int atomFlags;
            const int result = CompileAtom(atomFlags);
            if (result == NULL_NODE)
                return NULL_NODE;
            const char quantifier = *m_Parse;
            if (!IsRegexQuantifier(quantifier))
            {
                flags = atomFlags;
                return result;
            }
            if ((atomFlags & REGEX_HAS_WIDTH) == 0 && quantifier != '?')
                return NULL_NODE;
            flags = quantifier == '+' ? REGEX_HAS_WIDTH : REGEX_STARTS_PROGRAM;
            if (quantifier == '*')
            {
                if ((atomFlags & REGEX_SIMPLE) != 0)
                    InsertNode(REGEX_STAR, result);
                else
                {
                    InsertNode(REGEX_BRANCH, result);
                    const int back = EmitNode(REGEX_BACK);
                    PatchOperandTail(result, back);
                    PatchOperandTail(result, result);
                    const int branch = EmitNode(REGEX_BRANCH);
                    PatchTail(result, branch);
                    const int nothing = EmitNode(REGEX_NOTHING);
                    PatchTail(result, nothing);
                }
            }
            else if (quantifier == '+')
            {
                if ((atomFlags & REGEX_SIMPLE) != 0)
                    InsertNode(REGEX_PLUS, result);
                else
                {
                    const int branch = EmitNode(REGEX_BRANCH);
                    PatchTail(result, branch);
                    const int back = EmitNode(REGEX_BACK);
                    PatchTail(back, result);
                    const int alternate = EmitNode(REGEX_BRANCH);
                    PatchTail(branch, alternate);
                    const int nothing = EmitNode(REGEX_NOTHING);
                    PatchTail(result, nothing);
                }
            }
            else
            {
                InsertNode(REGEX_BRANCH, result);
                const int branch = EmitNode(REGEX_BRANCH);
                PatchTail(result, branch);
                const int nothing = EmitNode(REGEX_NOTHING);
                PatchTail(result, nothing);
                PatchOperandTail(result, nothing);
            }
            ++m_Parse;
            return IsRegexQuantifier(*m_Parse) ? NULL_NODE : result;
        }

        // This is the retail dialect, including its class-only escapes.
        // Retail: 0x06ecff60
        int CompileAtom(unsigned int& flags)
        {
            flags = 0;
            const char character = *m_Parse++;
            switch (character)
            {
            case '^': return EmitNode(REGEX_BOL);
            case '$': return EmitNode(REGEX_EOL);
            case '.': flags = REGEX_HAS_WIDTH | REGEX_SIMPLE; return EmitNode(REGEX_ANY);
            case '(':
            {
                unsigned int groupFlags;
                const int group = CompileExpression(true, groupFlags);
                if (group != NULL_NODE)
                    flags |= groupFlags & (REGEX_HAS_WIDTH | REGEX_STARTS_PROGRAM);
                return group;
            }
            case '[':
            {
                const bool negated = *m_Parse == '^';
                const int result = EmitNode(negated ? REGEX_ANY_BUT : REGEX_ANY_OF);
                if (negated)
                    ++m_Parse;
                if (*m_Parse == ']' || *m_Parse == '-')
                    EmitByte((unsigned char)*m_Parse++);
                while (*m_Parse != '\0' && *m_Parse != ']')
                {
                    const char classCharacter = *m_Parse++;
                    if (classCharacter == '-')
                    {
                        if (*m_Parse == ']' || *m_Parse == '\0')
                            EmitByte('-');
                        else
                        {
                            unsigned int first = (unsigned char)m_Parse[-2] + 1u;
                            const unsigned int last = (unsigned char)*m_Parse;
                            if (first > last + 1)
                                return NULL_NODE;
                            for (; first <= last; ++first)
                                EmitByte((unsigned char)first);
                            ++m_Parse;
                        }
                    }
                    else if (classCharacter == '\\')
                    {
                        const char escape = *m_Parse++;
                        switch (escape)
                        {
                        case '-': EmitByte('-'); break;
                        case '\\': EmitByte('\\'); break;
                        case 'n': EmitByte('\n'); break;
                        case 'r': EmitByte('\r'); break;
                        case 't': EmitByte('\t'); break;
                        case 's':
                            EmitByte(' '); EmitByte('\t'); EmitByte('\n'); EmitByte('\r');
                            break;
                        case 'd':
                            for (unsigned char digit = '0'; digit <= '9'; ++digit)
                                EmitByte(digit);
                            break;
                        default: break; // Retail consumes unknown escapes without emitting.
                        }
                    }
                    else
                        EmitByte((unsigned char)classCharacter);
                }
                EmitByte(0);
                if (*m_Parse != ']')
                    return NULL_NODE;
                ++m_Parse;
                flags = REGEX_HAS_WIDTH | REGEX_SIMPLE;
                return result;
            }
            case '\0': case '\n': case ')': case '*': case '+': case '?': case '|':
                return NULL_NODE;
            case '\\':
                if (*m_Parse == '\0')
                {
                    ++m_Parse;
                    return NULL_NODE;
                }
                if (*m_Parse == '<')
                {
                    ++m_Parse;
                    return EmitNode(REGEX_WORD_START);
                }
                if (*m_Parse == '>')
                {
                    ++m_Parse;
                    return EmitNode(REGEX_WORD_END);
                }
                ++m_Parse;
                break;
            default: break;
            }
            --m_Parse;
            const int result = EmitNode(REGEX_EXACTLY);
            const char* previous = nullptr;
            for (;;)
            {
                const char* savedPrevious = previous;
                const unsigned char literal = (unsigned char)*m_Parse++;
                const char next = *m_Parse;
                if (next == '\\')
                {
                    EmitByte(literal);
                    if (m_Parse[1] == '\0' || m_Parse[1] == '<' || m_Parse[1] == '>')
                        break;
                    previous = m_Parse++;
                }
                else if (IsRegexQuantifier(next))
                {
                    if (savedPrevious != nullptr)
                        m_Parse = savedPrevious;
                    else
                        EmitByte(literal);
                    previous = savedPrevious;
                    break;
                }
                else if (next == '\0' || next == '\n' || next == '$' || next == '(' ||
                         next == ')' || next == '.' || next == '[' || next == '^' || next == '|')
                {
                    EmitByte(literal);
                    previous = savedPrevious;
                    break;
                }
                else
                {
                    EmitByte(literal);
                    previous = m_Parse;
                }
            }
            EmitByte(0);
            flags = previous == nullptr ? (REGEX_HAS_WIDTH | REGEX_SIMPLE) : REGEX_HAS_WIDTH;
            return result;
        }
    };

    struct RegexExecutor
    {
        RegexExecutor(const unsigned char* program, const char* input, const char* begin)
            : m_Program(program), m_Input(input), m_Begin(begin)
        {
        }

    private:
        const unsigned char* m_Program;
        const char* m_Input;
        const char* m_Begin;
        const char* m_Starts[10] = {};
        const char* m_Ends[10] = {};

    public:
        // Maximal consumption of simple repeat operands.
        // Retail: 0x06ed09c0
        int Repeat(int node)
        {
            const char* scan = m_Input;
            const char* operand = (const char*)(m_Program + node + 3);
            switch (m_Program[node])
            {
            case REGEX_ANY: scan += std::strlen(scan); break;
            case REGEX_ANY_OF:
                while (*scan != '\0' && std::strchr(operand, *scan) != nullptr)
                    ++scan;
                break;
            case REGEX_ANY_BUT:
                while (*scan != '\0' && std::strchr(operand, *scan) == nullptr)
                    ++scan;
                break;
            case REGEX_EXACTLY:
                while (*scan == *operand)
                    ++scan;
                break;
            default: break;
            }
            const int count = (int)(scan - m_Input);
            m_Input = scan;
            return count;
        }

        // Ordered recursive backtracking with deferred capture writes.
        // Retail: 0x06ed06a0
        bool Match(int node)
        {
            while (node != NULL_NODE)
            {
                int next = NextRegexNode(m_Program, node);
                const char* saved = m_Input;
                const unsigned char opcode = m_Program[node];
                const char* operand = (const char*)(m_Program + node + 3);
                switch (opcode)
                {
                case REGEX_END: return true;
                case REGEX_BOL: if (m_Input != m_Begin) return false; break;
                case REGEX_EOL: if (*m_Input != '\0') return false; break;
                case REGEX_ANY: if (*m_Input == '\0') return false; ++m_Input; break;
                case REGEX_ANY_OF:
                    if (*m_Input == '\0' || std::strchr(operand, *m_Input) == nullptr)
                        return false;
                    ++m_Input; break;
                case REGEX_ANY_BUT:
                    if (*m_Input == '\0' || std::strchr(operand, *m_Input) != nullptr)
                        return false;
                    ++m_Input; break;
                case REGEX_BRANCH:
                    if (m_Program[next] != REGEX_BRANCH)
                        next = node + 3;
                    else
                    {
                        do
                        {
                            saved = m_Input;
                            if (Match(node + 3))
                                return true;
                            m_Input = saved;
                            node = NextRegexNode(m_Program, node);
                        } while (node != NULL_NODE && m_Program[node] == REGEX_BRANCH);
                        return false;
                    }
                    break;
                case REGEX_BACK: case REGEX_NOTHING: break;
                case REGEX_EXACTLY:
                {
                    if (*operand != *m_Input)
                        return false;
                    const size_t length = std::strlen(operand);
                    if (length > 1 && std::strncmp(operand, m_Input, length) != 0)
                        return false;
                    m_Input += length;
                    break;
                }
                case REGEX_STAR: case REGEX_PLUS:
                {
                    const char nextCharacter = m_Program[next] == REGEX_EXACTLY
                        ? (char)m_Program[next + 3] : '\0';
                    int count = Repeat(node + 3);
                    const int minimum = opcode == REGEX_STAR ? 0 : 1;
                    for (; count >= minimum; --count)
                    {
                        if ((nextCharacter == '\0' || *m_Input == nextCharacter) && Match(next))
                            return true;
                        m_Input = saved + count - 1;
                    }
                    return false;
                }
                case REGEX_WORD_START:
                    if (std::isalnum(*m_Input) == 0 && *m_Input != '_')
                        return false;
                    if (m_Input > m_Begin && (std::isalnum(m_Input[-1]) != 0 || m_Input[-1] == '_'))
                        return false;
                    break;
                case REGEX_WORD_END:
                    if (std::isalnum(*m_Input) != 0 || *m_Input == '_')
                        return false;
                    break;
                default:
                    if (opcode >= REGEX_OPEN + 1 && opcode <= REGEX_OPEN + 9)
                    {
                        if (!Match(next))
                            return false;
                        if (m_Starts[opcode - REGEX_OPEN] == nullptr)
                            m_Starts[opcode - REGEX_OPEN] = saved;
                        return true;
                    }
                    if (opcode < REGEX_CLOSE + 1 || opcode > REGEX_CLOSE + 9)
                        return false;

                    if (!Match(next))
                        return false;
                    if (m_Ends[opcode - REGEX_CLOSE] == nullptr)
                        m_Ends[opcode - REGEX_CLOSE] = saved;
                    return true;
                }
                node = next;
            }
            return false;
        }

        // Every attempted start clears all ten capture pairs.
        // Retail: 0x06ed0630
        bool Try(const char* start)
        {
            m_Input = start;
            for (int index = 0; index < 10; ++index)
            {
                m_Starts[index] = nullptr;
                m_Ends[index] = nullptr;
            }
            if (!Match(1))
                return false;
            m_Starts[0] = start;
            m_Ends[0] = m_Input;
            return true;
        }
    };
} // namespace

// Count pass, bounded allocation, emit pass, then search hints.
// Retail: 0x06ecfae0
std::unique_ptr<MaterialRegex> MaterialRegex::Compile(const char* pattern)
{
    if (pattern == nullptr)
        return nullptr;
    RegexCompiler count = { pattern, nullptr };
    count.EmitByte(REGEX_MAGIC);
    unsigned int flags;
    if (count.CompileExpression(false, flags) == NULL_NODE || count.GetSize() >= 0x7fff)
        return nullptr;
    std::unique_ptr<MaterialRegex> result(new (std::nothrow) MaterialRegex);
    if (result == nullptr)
        return nullptr;
    try
    {
        result->m_Program.resize(count.GetSize());
    }
    catch (const std::bad_alloc&)
    {
        return nullptr;
    }
    RegexCompiler emit = { pattern, result->m_Program.data() };
    emit.EmitByte(REGEX_MAGIC);
    if (emit.CompileExpression(false, flags) == NULL_NODE)
        return nullptr;
    const unsigned char* program = result->m_Program.data();
    if (program[NextRegexNode(program, 1)] == REGEX_END)
    {
        int node = 4;
        if (program[node] == REGEX_EXACTLY)
            result->m_StartCharacter = program[node + 3];
        else if (program[node] == REGEX_BOL)
            result->m_Anchored = true;
        if ((flags & REGEX_STARTS_PROGRAM) != 0)
        {
            while (node != NULL_NODE)
            {
                if (program[node] == REGEX_EXACTLY)
                {
                    const int length = (int)std::strlen((const char*)(program + node + 3));
                    if (length >= result->m_MustLength)
                    {
                        result->m_MustOffset = node + 3;
                        result->m_MustLength = length;
                    }
                }
                node = NextRegexNode(program, node);
            }
        }
    }
    return result;
}

// Mandatory-substring precheck, anchored/start-character/general search.
// Retail: 0x06ed0540
bool MaterialRegex::Search(const MaterialRegex* expression, const char* text)
{
    if (expression == nullptr || text == nullptr || expression->m_Program[0] != REGEX_MAGIC)
        return false;
    if (expression->m_MustOffset != -1)
    {
        const char* must = (const char*)(expression->m_Program.data() + expression->m_MustOffset);
        const char* found = std::strchr(text, *must);
        while (found != nullptr && std::strncmp(found, must, expression->m_MustLength) != 0)
            found = std::strchr(found + 1, *must);
        if (found == nullptr)
            return false;
    }
    RegexExecutor executor = { expression->m_Program.data(), text, text };
    if (expression->m_Anchored)
        return executor.Try(text);
    if (expression->m_StartCharacter != 0)
    {
        const char* found = std::strchr(text, expression->m_StartCharacter);
        while (found != nullptr)
        {
            if (executor.Try(found))
                return true;
            found = std::strchr(found + 1, expression->m_StartCharacter);
        }
        return false;
    }
    do
    {
        if (executor.Try(text))
            return true;
    } while (*text++ != '\0');
    return false;
}
