/* The MoonScript binding's outline, parsed without the MoonScript runtime:
 * target moon-outline-test in cmake/tests.cmake.
 */
#include "api/moonoutline.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

// One name, or none for a line that is not a definition.
static void check(const char* code, const char* name)
{
    s32 size = 0;
    const tic_outline_item* items = moon_outline(code, &size);

    if(name)
    {
        assert(size == 1);
        assert(items[0].size == (s32)strlen(name));
        assert(memcmp(items[0].pos, name, items[0].size) == 0);
    }
    else
        assert(size == 0);
}

static void testForms(void)
{
    // The compact form the binding has always caught.
    check("fn=-> 1\n", "fn");

    // Spaces around the arrow, parameters and the fat arrow.
    check("fn = -> 1\n", "fn");
    check("fn = (a, b) -> a + b\n", "fn");
    check("fn = (a) => a\n", "fn");

    // A dotted assignment lists the last name; a table key or class method
    // lists its own.
    check("obj.fn = -> 1\n", "fn");
    check("class Foo\n  foo: -> 1\n", "foo");
    check("  bar: (x) => x\n", "bar");

    // A prefixed assignment names the function too.
    check("export fn = -> 1\n", "fn");

    // A default holding a parenthesis is a string, not the parameter list.
    check("fn = (a = \"(\") -> a\n", "fn");
    check("fn = (a = \")\") -> a\n", "fn");

    // The parameter list follows the operator itself: a callee is a call.
    check("fn =(a) -> a\n", "fn");
    check("x = f(a) -> 1\n", NULL);

    // Comments and strings are not definitions.
    check("-- fn = ->\n", NULL);
    check("-- fn=-> 1\n", NULL);
    check("s = \"x = ->\"\n", NULL);
    check("s = \"fn=->\"\n", NULL);

    puts("forms ok");
}

static void testOrder(void)
{
    static const char* const Names[] = {"a", "b", "c"};
    static const char Code[] = "a = ->\nb = (x) ->\nc: ->\n";

    s32 size = 0;
    const tic_outline_item* items = moon_outline(Code, &size);

    assert(size == COUNT_OF(Names));

    for(s32 i = 0; i < size; i++)
    {
        assert(items[i].size == (s32)strlen(Names[i]));
        assert(memcmp(items[i].pos, Names[i], items[i].size) == 0);
    }

    puts("order ok");
}

int main(void)
{
    testForms();
    testOrder();

    return 0;
}
