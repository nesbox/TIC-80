/* The Lua binding's outline, parsed without the Lua runtime:
 * target lua-outline-test in cmake/tests.cmake.
 */
#include "api/luaoutline.h"

#include <assert.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

// The expected names, in order, for one source.
static void check(const char* code, s32 expected, ...)
{
    s32 size = -1;
    const tic_outline_item* items = lua_outline(code, &size);

    if(size != expected)
    {
        fprintf(stderr, "expected %d items, got %d, for:\n%s\n", expected, size, code);
        assert(false);
    }

    va_list args;
    va_start(args, expected);

    for(s32 i = 0; i < size; i++)
    {
        const char* name = va_arg(args, const char*);

        if(items[i].size != (s32)strlen(name) ||
           memcmp(items[i].pos, name, items[i].size) != 0)
        {
            fprintf(stderr, "item %d: expected '%s', got '%.*s', for:\n%s\n",
                    i, name, items[i].size, items[i].pos, code);
            assert(false);
        }
    }

    va_end(args);
}

static void testForms(void)
{
    // The compact form the binding has always caught.
    check("function foo() end\n", 1, "foo");

    // Whitespace between the keyword, the name and the parameters.
    check("function foo () end\n", 1, "foo");
    check("function\tfoo() end\n", 1, "foo");
    check("function\nfoo() end\n", 1, "foo");
    check("function foo\n() end\n", 1, "foo");

    // Dotted and method names.
    check("function draws.start() end\n", 1, "draws.start");
    check("function obj:method() end\n", 1, "obj:method");

    // Assigned functions, local or not, and dotted fields.
    check("foo = function() end\n", 1, "foo");
    check("local foo = function(a) return a end\n", 1, "foo");
    check("obj.method = function () end\n", 1, "obj.method");
    check("obj.method = function\n() end\n", 1, "obj.method");

    // A table field holding a function.
    check("local handlers = {\n  start = function() end,\n}\n", 1, "start");
    check("local handlers = { start = function() end, stop = function() end }\n",
          2, "start", "stop");

    // An array field before a keyed field is not a multi-assignment.
    check("local handlers = { foo, bar = function() end }\n", 1, "bar");

    // `self` is an ordinary identifier, not a keyword.
    check("self = function() end\n", 1, "self");
    check("self.run = function() end\n", 1, "self.run");
    check("local handlers = { self = function() end }\n", 1, "self");

    // Bracketed string keys are part of the path or the field name.
    check("obj[\"method\"] = function() end\n", 1, "obj[\"method\"]");
    check("obj['method'] = function() end\n", 1, "obj['method']");
    check("local handlers = { [\"start\"] = function() end }\n", 1, "[\"start\"]");
    check("obj[\"group\"].method = function() end\n", 1, "obj[\"group\"].method");
    check("obj[\"group\"][\"method\"] = function() end\n", 1, "obj[\"group\"][\"method\"]");

    // A local function statement is still the keyword form.
    check("local function foo() end\n", 1, "foo");

    // Long-bracket string keys work like quoted keys.
    check("obj[ [[key]] ] = function() end\n", 1, "obj[ [[key]] ]");
    check("local handlers = { [ [[start]] ] = function() end }\n", 1, "[ [[start]] ]");

    // Indexed lvalues are named by their full path.
    check("t[1] = function() end\n", 1, "t[1]");

    // A comment between the tokens still leaves a declaration.
    check("function --[[c]] foo () end\n", 1, "foo");
    check("foo = --[[c]] function() end\n", 1, "foo");

    // Anonymous functions have no name to list.
    check("call(function() end)\n", 0);
    check("local f = function() return function() end end\n", 1, "f");

    // The keyword inside a longer identifier is not a function.
    check("myfunction foo()\n", 0);
    check("function_thing = 1\n", 0);

    puts("forms ok");
}

static void testCommentsAndStrings(void)
{
    // Line and block comments are not definitions.
    check("-- function fake() end\n", 0);
    check("-- foo = function() end\n", 0);
    check("--[[ function fake() end ]]\n", 0);
    check("--[=[ function fake() end ]=]\n", 0);
    check("--[==[ foo = function() end ]==]\n", 0);
    check("-- function fake() end\nfunction real() end\n", 1, "real");
    check("local x = 1 -- foo = function() end\n", 0);

    // Quoted and long strings are not definitions.
    check("s = \"function fake() end\"\n", 0);
    check("s = 'function fake() end'\n", 0);
    check("s = \"x = 'function fake() end'\"\n", 0);
    check("s = \"a \\\" function fake() end\"\n", 0);
    check("s = [[function fake() end]]\n", 0);
    check("s = [=[ x = function() end ]=]\n", 0);
    check("s = [==[ function fake() end ]==]\nfunction real() end\n", 1, "real");

    puts("comments and strings ok");
}

static void testMultiAssignments(void)
{
    // Multi-assignments are skipped instead of labeling the wrong lvalue.
    check("local a, b = function() end, 123\n", 0);
    check("local a, b = 123, function() end\n", 0);
    check("a, b = function() end, function() end\n", 0);
    check("local a, b = function() end\n", 0);
    check("t[1], b = function() end, 123\n", 0);
    check("(a), b = function() end, 123\n", 0);
    check("(t)[1], b = function() end, 123\n", 0);

    // Single assignments still list their target.
    check("local a = function() end\n", 1, "a");

    // Multi-assignments inside function bodies nested in tables are skipped.
    check("local handlers = { run = function() local a, b = function() end end }\n",
          1, "run");
    check("local handlers = {\n"
          "  run = function()\n"
          "    local x = 1\n"
          "    a, b = function() end, 123\n"
          "  end\n"
          "}\n",
          1, "run");

    // Newline-separated table fields stay separate from multi-assignments.
    check("local handlers = {\n"
          "  foo,\n"
          "  bar = function() end\n"
          "}\n",
          1, "bar");

    puts("multi assignments ok");
}

static void testOrder(void)
{
    static const char Code[] =
        "function a() end\n"
        "local b = function() end\n"
        "c.d = function() end\n";

    check(Code, 3, "a", "b", "c.d");
    puts("order ok");
}

int main(void)
{
    testForms();
    testCommentsAndStrings();
    testMultiAssignments();
    testOrder();

    return 0;
}
