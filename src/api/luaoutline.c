#include "luaoutline.h"

#include <ctype.h>
#include <stdlib.h>
#include <string.h>

static const char* const LuaKeywords[] =
    {
        "and", "break", "do", "else", "elseif",
        "end", "false", "for", "function", "goto", "if",
        "in", "local", "nil", "not", "or", "repeat",
        "return", "then", "true", "until", "while",
        "self"};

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

static bool isKeyword(const char* text, s32 size)
{
    for(s32 i = 0; i < (s32)COUNT_OF(LuaKeywords); i++)
    {
        const char* keyword = LuaKeywords[i];

        if((s32)strlen(keyword) == size && memcmp(keyword, text, size) == 0)
            return true;
    }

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

static void addItem(const char* start, const char* end, tic_outline_item** items, s32* size)
{
    *items = realloc(*items, (*size + 1) * sizeof **items);

    (*items)[*size].pos = start;
    (*items)[*size].size = (s32)(end - start);
    (*size)++;
}

const tic_outline_item* lua_outline(const char* code, s32* size)
{
    *size = 0;

    static tic_outline_item* items = NULL;

    if(items)
    {
        free(items);
        items = NULL;
    }

    for(const char* p = code; *p;)
    {
        if(isSpace(*p))
        {
            p++;
            continue;
        }

        if(p[0] == '-' && p[1] == '-')
        {
            p = skipTrivia(p);
            continue;
        }

        if(*p == '"' || *p == '\'')
        {
            p = skipString(p);
            continue;
        }

        if(*p == '[')
        {
            const char* after = skipLongBracket(p);

            if(after)
            {
                p = after;
                continue;
            }
        }

        if(!isIdentStart(*p))
        {
            p++;
            continue;
        }

        const char* token = p++;
        while(isIdentChar(*p))
            p++;

        const s32 tokenSize = (s32)(p - token);

        if(tokenSize == (s32)sizeof("function") - 1 && memcmp(token, "function", tokenSize) == 0)
        {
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

            continue;
        }

        if(isKeyword(token, tokenSize))
            continue;

        // `name = function` and `a.b = function` define a function too.
        const char* pathEnd = p;
        const char* q = p;

        for(;;)
        {
            const char* sep = skipTrivia(q);

            if(*sep == '.')
            {
                const char* next = skipTrivia(sep + 1);

                if(isIdentStart(*next))
                {
                    const char* end = next + 1;
                    while(isIdentChar(*end))
                        end++;

                    q = end;
                    pathEnd = end;
                    continue;
                }
            }

            break;
        }

        const char* eq = skipTrivia(q);

        if(*eq == '=' && eq[1] != '=')
        {
            const char* rhs = skipTrivia(eq + 1);

            if(strncmp(rhs, "function", sizeof("function") - 1) == 0 &&
               !isIdentChar(rhs[sizeof("function") - 1]))
            {
                if(*skipTrivia(rhs + sizeof("function") - 1) == '(')
                    addItem(token, pathEnd, &items, size);
            }
        }

        p = pathEnd;
    }

    return items;
}
