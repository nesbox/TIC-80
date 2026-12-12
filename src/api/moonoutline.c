#include "moonoutline.h"

#include <ctype.h>
#include <stdlib.h>
#include <string.h>

static inline bool isOutlineIdent(char c)
{
    return isalnum((u8)c) || c == '_';
}

// The parenthesis that opens the group closed at `close`, ignoring strings.
static const char* matchingOpen(const char* start, const char* close)
{
    const char* open = NULL;
    s32 depth = 0;

    for(const char* p = start; p <= close;)
    {
        if(*p == '"' || *p == '\'')
        {
            const char quote = *p++;

            while(p <= close && *p != quote)
            {
                if(*p == '\\' && p < close)
                    p++;
                p++;
            }

            if(p > close)
                return NULL;

            p++;
            continue;
        }

        if(*p == '(')
        {
            if(depth == 0)
                open = p;
            depth++;
        }
        else if(*p == ')')
        {
            depth--;

            if(depth == 0)
            {
                if(p == close)
                    return open;
                open = NULL;
            }
        }

        p++;
    }

    return NULL;
}

static void addItem(const char* start, const char* end, tic_outline_item** items, s32* size)
{
    *items = realloc(*items, (*size + 1) * sizeof **items);

    (*items)[*size].pos = start;
    (*items)[*size].size = (s32)(end - start);
    (*size)++;
}

const tic_outline_item* moon_outline(const char* code, s32* size)
{
    *size = 0;

    static tic_outline_item* items = NULL;

    if(items)
    {
        free(items);
        items = NULL;
    }

    for(const char* line = code; *line;)
    {
        const char* lineEnd = strchr(line, '\n');

        if(!lineEnd)
            lineEnd = line + strlen(line);

        const char* start = line;

        while(start < lineEnd && (*start == ' ' || *start == '\t'))
            start++;

        // A comment line is not a definition.
        if(!(start + 1 < lineEnd && start[0] == '-' && start[1] == '-'))
        {
            // The first arrow outside strings and comments.
            const char* arrow = NULL;

            for(const char* p = start; p < lineEnd;)
            {
                if(p + 1 < lineEnd && p[0] == '-' && p[1] == '-')
                    break;

                if(*p == '"' || *p == '\'')
                {
                    const char quote = *p++;

                    while(p < lineEnd && *p != quote)
                    {
                        if(*p == '\\' && p + 1 < lineEnd)
                            p++;
                        p++;
                    }

                    if(p < lineEnd)
                        p++;

                    continue;
                }

                if(p + 1 < lineEnd && (p[0] == '-' || p[0] == '=') && p[1] == '>')
                {
                    arrow = p;
                    break;
                }

                p++;
            }

            if(arrow)
            {
                const char* p = arrow;

                while(p > start && (p[-1] == ' ' || p[-1] == '\t'))
                    p--;

                if(p > start && p[-1] == ')')
                    p = matchingOpen(start, p - 1);

                if(p)
                {
                    while(p > start && (p[-1] == ' ' || p[-1] == '\t'))
                        p--;

                    if(p > start && (p[-1] == '=' || p[-1] == ':'))
                    {
                        const char op = p[-1];
                        const char before = p - 1 > start ? p[-2] : '\0';
                        const bool notValue = op == '='
                                                  ? before == '=' || before == '!' || before == '<' || before == '>'
                                                  : before == ':';

                        if(!notValue)
                        {
                            p--; // at the operator

                            while(p > start && (p[-1] == ' ' || p[-1] == '\t'))
                                p--;

                            const char* end = p;

                            while(p > start && isOutlineIdent(p[-1]))
                                p--;

                            if(p < end && !isdigit((u8)*p))
                                addItem(p, end, &items, size);
                        }
                    }
                }
            }
        }

        line = *lineEnd ? lineEnd + 1 : lineEnd;
    }

    return items;
}
