#include "luaoutline.h"

#include <ctype.h>
#include <stdlib.h>
#include <string.h>

static const char* const LuaKeywords[] =
    {
        "and", "break", "do", "else", "elseif",
        "end", "false", "for", "function", "goto", "if",
        "in", "local", "nil", "not", "or", "repeat",
        "return", "then", "true", "until", "while"};

static inline bool isIdentStart(char c)
{
    return isalpha((u8)c) || c == '_';
}

static inline bool isIdentChar(char c)
{
    return isalnum((u8)c) || c == '_';
}

static inline bool isSpace(char c)
{
    return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\v' || c == '\f';
}

static bool isWord(const char* text, s32 size, const char* word)
{
    return (s32)strlen(word) == size && memcmp(word, text, size) == 0;
}

static bool isKeyword(const char* text, s32 size)
{
    for(s32 i = 0; i < (s32)COUNT_OF(LuaKeywords); i++)
        if(isWord(text, size, LuaKeywords[i]))
            return true;

    return false;
}

// Keywords that can be followed by the start of an assignment.
static bool isStatementKeyword(const char* text, s32 size)
{
    static const char* const Keywords[] = {"local", "then", "else"};

    for(s32 i = 0; i < (s32)COUNT_OF(Keywords); i++)
        if(isWord(text, size, Keywords[i]))
            return true;

    return false;
}

// The opening of a long bracket [=*[, if `p` is one.
static const char* longBracketOpen(const char* p, s32* level)
{
    if(*p != '[')
        return NULL;

    const char* eq = p + 1;

    while(*eq == '=')
        eq++;

    if(*eq != '[')
        return NULL;

    *level = (s32)(eq - p - 1);
    return eq + 1;
}

// The position after the long bracket opening at `p`, or NULL when `p` is not one.
static const char* skipLongBracket(const char* p)
{
    s32 level = 0;
    const char* body = longBracketOpen(p, &level);

    if(!body)
        return NULL;

    for(const char* q = body; *q; q++)
    {
        if(*q == ']')
        {
            s32 eq = 0;

            while(q[1 + eq] == '=')
                eq++;

            if(eq == level && q[1 + eq] == ']')
                return q + eq + 2;
        }
    }

    return body + strlen(body);
}

static const char* skipString(const char* p)
{
    const char quote = *p++;

    while(*p && *p != quote)
    {
        if(*p == '\\' && p[1])
            p++;

        p++;
    }

    return *p ? p + 1 : p;
}

// Whitespace and comments between tokens.
static const char* skipTrivia(const char* p)
{
    for(;;)
    {
        while(isSpace(*p))
            p++;

        if(p[0] == '-' && p[1] == '-')
        {
            const char* block = skipLongBracket(p + 2);

            if(block)
                p = block;
            else
            {
                p += 2;

                while(*p && *p != '\n')
                    p++;
            }

            continue;
        }

        break;
    }

    return p;
}

// The position after the matching delimiter, ignoring strings and comments.
static const char* balancedClose(const char* p, char open, char close)
{
    s32 depth = 0;

    for(const char* q = p; *q;)
    {
        if(*q == '"' || *q == '\'')
        {
            q = skipString(q);
            continue;
        }

        if(q[0] == '-' && q[1] == '-')
        {
            q = skipTrivia(q);
            continue;
        }

        if(*q == '[')
        {
            const char* after = skipLongBracket(q);

            if(after)
            {
                q = after;
                continue;
            }
        }

        if(*q == open)
            depth++;
        else if(*q == close && --depth == 0)
            return q + 1;

        q++;
    }

    return NULL;
}

// A dotted or bracketed path starting at an identifier or parenthesized name.
static const char* parsePath(const char* start, const char** end)
{
    const char* q = start;

    if(*start == '(')
        q = balancedClose(start, '(', ')');
    else if(isIdentStart(*start))
    {
        q = start + 1;
        while(isIdentChar(*q))
            q++;
    }

    if(!q)
    {
        *end = start;
        return start;
    }

    for(;;)
    {
        const char* sep = skipTrivia(q);

        if(*sep == '.')
        {
            const char* next = skipTrivia(sep + 1);

            if(isIdentStart(*next))
            {
                q = next + 1;
                while(isIdentChar(*q))
                    q++;

                continue;
            }
        }
        else if(*sep == '[')
        {
            const char* after = balancedClose(sep, '[', ']');

            if(after)
            {
                q = after;
                continue;
            }
        }

        break;
    }

    *end = q;
    return q;
}

// A comma-separated lvalue list followed by `=`; returns the `=` or NULL.
static const char* multiAssignEqual(const char* start)
{
    bool comma = false;
    const char* p = start;

    for(;;)
    {
        if(!isIdentStart(*p) && *p != '(')
            return NULL;

        const char* end = NULL;
        parsePath(p, &end);

        if(end == p)
            return NULL;

        p = skipTrivia(end);

        if(*p == ',')
        {
            comma = true;
            p = skipTrivia(p + 1);
            continue;
        }

        return comma && *p == '=' && p[1] != '=' ? p : NULL;
    }
}

static bool isFunctionExpr(const char* p)
{
    static const char Function[] = "function";

    return strncmp(p, Function, sizeof Function - 1) == 0 &&
           !isIdentChar(p[sizeof Function - 1]) &&
           *skipTrivia(p + sizeof Function - 1) == '(';
}

static void addItem(const char* start, const char* end, tic_outline_item** items, s32* size)
{
    *items = realloc(*items, (*size + 1) * sizeof **items);

    (*items)[*size].pos = start;
    (*items)[*size].size = (s32)(end - start);
    (*size)++;
}

const tic_outline_item* lua_outline(const char* code, s32* size)
{
    enum
    {
        StackSize = 256
    };

    *size = 0;

    static tic_outline_item* items = NULL;

    if(items)
    {
        free(items);
        items = NULL;
    }

    bool tables[StackSize];
    s32 depth = 0;
    bool statementStart = true;

    for(const char* p = code; *p;)
    {
        const bool inTable = depth > 0 && tables[depth - 1];

        if(isSpace(*p))
        {
            if((*p == '\n' || *p == '\r') && !inTable)
                statementStart = true;

            p++;
            continue;
        }

        if(p[0] == '-' && p[1] == '-')
        {
            const char* after = skipTrivia(p);

            if(!inTable)
                for(const char* c = p; c < after; c++)
                    if(*c == '\n' || *c == '\r')
                    {
                        statementStart = true;
                        break;
                    }

            p = after;
            continue;
        }

        if(*p == '"' || *p == '\'')
        {
            p = skipString(p);
            statementStart = false;
            continue;
        }

        if(*p == '[')
        {
            const char* after = skipLongBracket(p);

            if(after)
            {
                p = after;
                statementStart = false;
                continue;
            }

            const char* keyEnd = balancedClose(p, '[', ']');

            if(keyEnd)
            {
                const char* eq = skipTrivia(keyEnd);

                if(*eq == '=' && eq[1] != '=')
                {
                    const char* rhs = skipTrivia(eq + 1);

                    if(isFunctionExpr(rhs))
                        addItem(p, keyEnd, &items, size);
                }

                p = keyEnd;
                statementStart = false;
                continue;
            }
        }

        // Multi-assignments are skipped rather than paired with one lvalue.
        if(statementStart && (isIdentStart(*p) || *p == '('))
        {
            const char* eq = multiAssignEqual(p);

            if(eq)
            {
                p = eq;
                statementStart = false;
                continue;
            }
        }

        if(!isIdentStart(*p))
        {
            if(*p == '{')
            {
                if(depth < StackSize)
                    tables[depth++] = true;
            }
            else if(*p == '}' && depth > 0 && tables[depth - 1])
                depth--;

            statementStart = *p == ';' && (depth == 0 || !tables[depth - 1]);
            p++;
            continue;
        }

        const char* token = p++;
        while(isIdentChar(*p))
            p++;

        const s32 tokenSize = (s32)(p - token);

        if(tokenSize == (s32)sizeof("function") - 1 && memcmp(token, "function", tokenSize) == 0)
        {
            if(depth < StackSize)
                tables[depth++] = false;

            const char* nameStart = skipTrivia(p);

            if(isIdentStart(*nameStart))
            {
                const char* nameEnd = nameStart + 1;
                while(isIdentChar(*nameEnd))
                    nameEnd++;

                const char* q = nameEnd;

                for(;;)
                {
                    const char* sep = skipTrivia(q);

                    if(*sep == '.' || *sep == ':')
                    {
                        const char* next = skipTrivia(sep + 1);

                        if(isIdentStart(*next))
                        {
                            const char* end = next + 1;
                            while(isIdentChar(*end))
                                end++;

                            q = end;
                            nameEnd = end;
                            continue;
                        }
                    }

                    break;
                }

                if(*skipTrivia(q) == '(')
                    addItem(nameStart, nameEnd, &items, size);

                p = q;
            }

            statementStart = false;
            continue;
        }

        if(isKeyword(token, tokenSize))
        {
            if(isWord(token, tokenSize, "if") || isWord(token, tokenSize, "do") ||
               isWord(token, tokenSize, "repeat"))
            {
                if(depth < StackSize)
                    tables[depth++] = false;

                statementStart = !isWord(token, tokenSize, "if");
            }
            else if(isWord(token, tokenSize, "end") || isWord(token, tokenSize, "until"))
            {
                if(depth > 0 && !tables[depth - 1])
                    depth--;

                statementStart = isWord(token, tokenSize, "end") &&
                                 (depth == 0 || !tables[depth - 1]);
            }
            else
                statementStart = isStatementKeyword(token, tokenSize) &&
                                 (depth == 0 || !tables[depth - 1]);

            continue;
        }

        statementStart = false;

        // `name = function`, `a.b = function` and `t["k"] = function` define a function too.
        const char* pathEnd = NULL;
        parsePath(token, &pathEnd);

        const char* sep = skipTrivia(pathEnd);

        if(*sep == '=' && sep[1] != '=')
        {
            const char* rhs = skipTrivia(sep + 1);

            if(isFunctionExpr(rhs))
                addItem(token, pathEnd, &items, size);
        }

        p = pathEnd;
    }

    return items;
}
