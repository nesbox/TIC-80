/* The code editor's text model links without the studio: this file builds
 * code_text.c with the history module alone, and no editor or host in sight.
 *
 * Target code-text-test (and code-text-test-pro for the PRO cap) in
 * cmake/tests.cmake; `ctest -R code-text` runs both.
 */
#include "studio/editors/code/text.h"
#include "script.h"

#include <assert.h>
#include <ctype.h>
#include <stdio.h>
#include <string.h>

static char Buffer[TIC_CODE_SIZE];
static Text Text_;
static TextOptions Options;

static bool isAlnum(char c)
{
    return isalnum((u8)c) || c == '_';
}

static const char* Keywords[] = {"if", "then", "end"};

static const tic_script Script =
    {
        .name = "test",
        .singleComment = "--",
        .blockCommentStart = "--[[",
        .blockCommentEnd = "]]",
        .stdStringStartEnd = "\"",
        .keywords = Keywords,
        .keywordsCount = COUNT_OF(Keywords),
        .lang_isalnum = isAlnum,
};

static void setup(const char* initial)
{
    text_free(&Text_);
    memset(Buffer, 0, sizeof Buffer);
    strncpy(Buffer, initial, MAX_CODE);

    Options.script = &Script;
    Options.tabSize = 4;

    text_init(&Text_, Buffer, Options, NULL, NULL);
}

static void testCap(void)
{
    setup("");

    memset(Buffer, 'a', MAX_CODE);
    Buffer[MAX_CODE] = '\0';
    Text_.cursor.position = Buffer + MAX_CODE;

    inputSymbol(&Text_, 'x');

    assert(strlen(Buffer) == (size_t)MAX_CODE);
    assert(Buffer[MAX_CODE] == '\0');
    assert(Buffer[MAX_CODE - 1] == 'a');

    // The last free byte is the limit, and taking it fills the buffer.
    memset(Buffer, 'a', MAX_CODE - 1);
    Buffer[MAX_CODE - 1] = '\0';
    Text_.cursor.position = Buffer + MAX_CODE - 1;

    inputSymbol(&Text_, 'x');

    assert(strlen(Buffer) == (size_t)MAX_CODE);
    assert(Buffer[MAX_CODE - 1] == 'x');
    assert(Buffer[MAX_CODE] == '\0');

    // The primitive refuses an insertion past the cap too.
    insertCode(&Text_, Buffer + MAX_CODE, "yz");

    assert(strlen(Buffer) == (size_t)MAX_CODE);
    assert(Buffer[MAX_CODE] == '\0');

    puts("cap ok");
}

static void testState(void)
{
    setup("abc");

    // The caret's byte is the one the snapshot marks.
    assert(getState(&Text_, Buffer)->cursor == 1);
    assert(getState(&Text_, Buffer + 1)->cursor == 0);

    Text_.cursor.position = Buffer + 1;
    insertCode(&Text_, Buffer + 1, "X");

    assert(strcmp(Buffer, "aXbc") == 0);

    // The inserted byte gets a fresh state; the bytes after it keep theirs.
    assert(getState(&Text_, Buffer + 1)->sym == '\0');
    assert(getState(&Text_, Buffer + 2)->sym == 'b');
    assert(getState(&Text_, Buffer + 3)->sym == 'c');

    // Deleting moves the state back with the bytes.
    deleteCode(&Text_, Buffer + 1, Buffer + 2);

    assert(strcmp(Buffer, "abc") == 0);
    assert(getState(&Text_, Buffer + 1)->sym == 'b');
    assert(getState(&Text_, Buffer + 2)->sym == 'c');

    puts("state ok");
}

static void testUndoRedo(void)
{
    setup("abc\ndef\n");

    Text_.cursor.position = Buffer + 8;
    inputSymbol(&Text_, 'X');

    assert(strcmp(Buffer, "abc\ndef\nX") == 0);

    char* edited = Buffer + 8;

    text_undo(&Text_);

    // The text is back, and the caret sits on the first byte the edit changed.
    assert(strcmp(Buffer, "abc\ndef\n") == 0);
    assert(Text_.cursor.position == edited);

    text_redo(&Text_);

    assert(strcmp(Buffer, "abc\ndef\nX") == 0);
    assert(Text_.cursor.position == edited + 1);

    puts("undo/redo ok");
}

static void testNavigation(void)
{
    setup("one two\nthree\n");

    assert(getLineByPos(&Text_, Buffer + 5) == Buffer);
    assert(getLineByPos(&Text_, Buffer + 10) == Buffer + 8);
    assert(getPrevLineByPos(&Text_, Buffer + 8) == Buffer);
    assert(getNextLineByPos(&Text_, Buffer) == Buffer + 8);
    assert(getLineSize(Buffer) == 7);
    assert(getLineSize(Buffer + 8) == 5);

    Text_.cursor.position = Buffer + 11;
    leftWord(&Text_);
    assert(Text_.cursor.position == Buffer + 8);

    Text_.cursor.position = Buffer + 8;
    rightWord(&Text_);
    assert(Text_.cursor.position == Buffer + 13);

    // Balanced expressions and quotes.
    setup("(a (b) c)");
    assert(leftSexp(&Text_, Buffer + 4) == Buffer + 3);
    assert(rightSexp(&Text_, Buffer + 4) == Buffer + 5);
    assert(findMatchedDelim(&Text_, Buffer + 3) == Buffer + 5);
    assert(findMatchedDelim(&Text_, Buffer + 5) == Buffer + 3);

    setup("say \"hi\" now");
    assert(leftQuote(&Text_, Buffer + 6) == Buffer + 4);
    assert(rightQuote(&Text_, Buffer + 5) == Buffer + 7);

    puts("navigation ok");
}

static const tic_script AltScript =
    {
        .name = "alt",
        .singleComment = ";",
        .stdStringStartEnd = "'",
        .lang_isalnum = isAlnum,
};

static const tic_script NoCommentScript =
    {
        .name = "none",
        .stdStringStartEnd = "\"",
        .lang_isalnum = isAlnum,
};

static void testSyntaxOtherLanguage(void)
{
    setup("-- note\n; note\n");
    Text_.options.script = &AltScript;
    parseSyntaxColor(&Text_);

    // In this language "--" is not a comment and ";" is.
    assert(getState(&Text_, Buffer + 1)->syntax != SyntaxType_COMMENT);
    assert(getState(&Text_, Buffer + 10)->syntax == SyntaxType_COMMENT);

    puts("syntax other ok");
}

static void testBookmarkLine(void)
{
    s32 size = 0;
    const char* note = NULL;

    setup("-- @@@ physics\n");
    parseSyntaxColor(&Text_);
    note = text_bookmark_note(&Text_, Buffer, &size);
    assert(note == Buffer + 7);
    assert(size == 7);

    // Spaces after the tag and trailing spaces around the note.
    setup("-- @@@   boss fight    \n");
    parseSyntaxColor(&Text_);
    note = text_bookmark_note(&Text_, Buffer, &size);
    assert(note == Buffer + 9);
    assert(size == 10);

    setup("-- @@@\n");
    parseSyntaxColor(&Text_);
    note = text_bookmark_note(&Text_, Buffer, &size);
    assert(note == Buffer + 6);
    assert(size == 0);

    // The language's own single-line comment.
    setup("; @@@ note\n");
    Text_.options.script = &AltScript;
    parseSyntaxColor(&Text_);
    note = text_bookmark_note(&Text_, Buffer, &size);
    assert(note == Buffer + 6);
    assert(size == 4);

    // An indented marker is an ordinary comment.
    setup("  -- @@@ physics\n");
    parseSyntaxColor(&Text_);
    assert(text_bookmark_note(&Text_, Buffer, NULL) == NULL);

    // The tag is not the comment's first token.
    setup("-- print(\"@@@\")\n");
    parseSyntaxColor(&Text_);
    assert(text_bookmark_note(&Text_, Buffer, NULL) == NULL);

    // A longer run is not the tag.
    setup("-- @@@@\n");
    parseSyntaxColor(&Text_);
    assert(text_bookmark_note(&Text_, Buffer, NULL) == NULL);

    // A tag outside a comment.
    setup("print(\"@@@\")\n");
    parseSyntaxColor(&Text_);
    assert(text_bookmark_note(&Text_, Buffer, NULL) == NULL);

    // No script, or a language without a single-line comment.
    setup("-- @@@ note\n");
    parseSyntaxColor(&Text_);
    Text_.options.script = NULL;
    assert(text_bookmark_note(&Text_, Buffer, NULL) == NULL);
    Text_.options.script = &NoCommentScript;
    assert(text_bookmark_note(&Text_, Buffer, NULL) == NULL);

    puts("bookmark line ok");
}

static void testBookmarkToggle(void)
{
    // Insert above an indented line, at the line's first byte.
    setup("    player.speed = 4\n");
    Text_.cursor.position = Buffer + 6;

    toggleBookmark(&Text_, Buffer + 4);

    assert(strcmp(Buffer, "-- @@@ bookmark\n    player.speed = 4\n") == 0);
    assert(Text_.cursor.position == Buffer + 15);
    assert(Text_.cursor.selection == NULL);

    text_undo(&Text_);
    assert(strcmp(Buffer, "    player.speed = 4\n") == 0);

    // Remove a marker line in the middle, and take it back with one undo.
    setup("aa\n-- @@@ physics\nbb\n");
    parseSyntaxColor(&Text_);

    toggleBookmark(&Text_, Buffer + 3);

    assert(strcmp(Buffer, "aa\nbb\n") == 0);

    text_undo(&Text_);
    assert(strcmp(Buffer, "aa\n-- @@@ physics\nbb\n") == 0);

    // The last line with a final newline.
    setup("aa\n-- @@@ note\n");
    parseSyntaxColor(&Text_);

    toggleBookmark(&Text_, Buffer + 3);
    assert(strcmp(Buffer, "aa\n") == 0);

    // The last line without a final newline: no blank line is left.
    setup("aa\n-- @@@ note");
    parseSyntaxColor(&Text_);

    toggleBookmark(&Text_, Buffer + 3);
    assert(strcmp(Buffer, "aa") == 0);

    // The line end before the last marker line is a CRLF pair.
    setup("aa\r\n-- @@@ note");
    parseSyntaxColor(&Text_);

    toggleBookmark(&Text_, Buffer + 4);
    assert(strcmp(Buffer, "aa") == 0);

    // The only line.
    setup("-- @@@");
    parseSyntaxColor(&Text_);

    toggleBookmark(&Text_, Buffer);
    assert(strcmp(Buffer, "") == 0);

    // An indented line is not a marker: a new marker goes above it.
    setup("  -- @@@ note\n");
    parseSyntaxColor(&Text_);

    toggleBookmark(&Text_, Buffer);
    assert(strcmp(Buffer, "-- @@@ bookmark\n  -- @@@ note\n") == 0);

    // The cap leaves the text alone.
    setup("");
    memset(Buffer, 'a', MAX_CODE);
    Buffer[MAX_CODE] = '\0';

    toggleBookmark(&Text_, Buffer);
    assert(strlen(Buffer) == (size_t)MAX_CODE);

    // A language without a single-line comment does nothing.
    setup("aa\n");
    Text_.options.script = &NoCommentScript;

    toggleBookmark(&Text_, Buffer);
    assert(strcmp(Buffer, "aa\n") == 0);

    puts("bookmark toggle ok");
}

static void testSyntax(void)
{
    setup("-- note\nx = 1\n\"s\"\nif\n");

    parseSyntaxColor(&Text_);

    assert(getState(&Text_, Buffer + 1)->syntax == SyntaxType_COMMENT);
    assert(getState(&Text_, Buffer + 8)->syntax == SyntaxType_FG);
    assert(getState(&Text_, Buffer + 15)->syntax == SyntaxType_STRING);
    assert(getState(&Text_, Buffer + 19)->syntax == SyntaxType_KEYWORD);

    puts("syntax ok");
}

static void testTab(void)
{
    setup("x\n");
    Text_.cursor.position = Buffer;

    assert(text_do_tab(&Text_, false, false));
    assert(strcmp(Buffer, "\tx\n") == 0);

    Options.spacesForTab = true;
    setup("x\n");
    Text_.cursor.position = Buffer;

    assert(text_do_tab(&Text_, false, false));
    assert(strcmp(Buffer, "    x\n") == 0);

    // Untab removes exactly the spaces it added.
    setup("    x\n");
    Text_.cursor.position = Buffer;

    assert(text_do_tab(&Text_, true, false));
    assert(strcmp(Buffer, "x\n") == 0);

    // The stops count glyphs: │ is one column and three bytes.
    setup("\xE2\x94\x82\n");
    Text_.cursor.position = Buffer + 3;

    assert(text_do_tab(&Text_, false, false));
    assert(strcmp(Buffer, "\xE2\x94\x82   \n") == 0);

    // A tab before the caret counts its cells: the next stop after a leading
    // tab is four spaces away, not three characters.
    setup("\tx\n");
    Text_.cursor.position = Buffer + 1;

    assert(text_do_tab(&Text_, false, false));
    assert(strcmp(Buffer, "\t    x\n") == 0);

    Options.spacesForTab = false;

    puts("tab ok");
}

// Vertical movement keeps the visual column: a tab is several cells, so the
// caret lands on the same cell of the next line, not the same byte count.
static void testTabColumns(void)
{
    setup("a\tb\tcdef\nx\n0123456789\n");

    // After 'c' the caret is the fifth character but the ninth cell.
    Text_.cursor.position = Buffer + 5;
    updateColumn(&Text_);
    assert(Text_.cursor.column == 9);

    // The short line clamps to its end; the goal column is kept for the next.
    downLine(&Text_);
    assert(Text_.cursor.position == Buffer + 10);

    downLine(&Text_);
    assert(Text_.cursor.position == Buffer + 20);

    upLine(&Text_);
    assert(Text_.cursor.position == Buffer + 10);

    upLine(&Text_);
    assert(Text_.cursor.position == Buffer + 5);

    // A tab-indented target line: the cell lands after the tab, not by count.
    setup("abcd\n\tef\n");
    Text_.cursor.position = Buffer + 4;
    updateColumn(&Text_);
    assert(Text_.cursor.column == 4);

    downLine(&Text_);
    assert(Text_.cursor.position == Buffer + 6);

    puts("tab columns ok");
}

static void testComment(void)
{
    setup("x = 1\n");
    Text_.cursor.position = Buffer;

    commentLine(&Text_);
    assert(strcmp(Buffer, "--x = 1\n") == 0);

    Text_.cursor.position = Buffer;
    commentLine(&Text_);
    assert(strcmp(Buffer, "x = 1\n") == 0);

    puts("comment ok");
}

static void testDuplicate(void)
{
    setup("ab\ncd\n");
    Text_.cursor.position = Buffer;

    assert(text_duplicate_line(&Text_));
    assert(strcmp(Buffer, "ab\nab\ncd\n") == 0);
    assert(Text_.cursor.position == Buffer + 3);

    // A line that would pass the cap is left alone.
    setup("");
    memset(Buffer, 'a', MAX_CODE - 1);
    Buffer[MAX_CODE - 1] = '\0';
    Text_.cursor.position = Buffer;

    assert(!text_duplicate_line(&Text_));
    assert(strlen(Buffer) == (size_t)MAX_CODE - 1);

    puts("duplicate ok");
}

static void testLines(void)
{
    setup("a\nb\nc");
    assert(getLinesCount(&Text_) == 2);

    setup("a");
    assert(getLinesCount(&Text_) == 0);

    setup("");
    assert(getLinesCount(&Text_) == 0);

    puts("lines ok");
}

static void testTrim(void)
{
    setup("a  \nb\t\n");

    text_trim(&Text_);

    assert(strcmp(Buffer, "a\nb\n") == 0);
    assert(Text_.cursor.position <= Buffer + strlen(Buffer));
    assert(Text_.cursor.selection == NULL);

    puts("trim ok");
}

static const char Box[] = "\xE2\x94\x82"; // U+2502, three bytes

static void testUtf8(void)
{
    // A code point is one cell: "a│b" is three columns, five bytes.
    setup("a"
          "\xE2\x94\x82"
          "b\n");

    assert(text_columns(Buffer, Buffer + strlen(Buffer)) == 4);
    assert(text_next(Buffer) == Buffer + 1);
    assert(text_next(Buffer + 1) == Buffer + 4);
    assert(text_next(Buffer + 4) == Buffer + 5);
    assert(text_prev(Buffer, Buffer + 4) == Buffer + 1);
    assert(text_prev(Buffer, Buffer + 1) == Buffer);

    Text_.cursor.position = Buffer + 1;
    rightColumn(&Text_);
    assert(Text_.cursor.position == Buffer + 4);
    assert(Text_.cursor.column == 2);

    rightColumn(&Text_);
    assert(Text_.cursor.position == Buffer + 5);
    assert(Text_.cursor.column == 3);

    leftColumn(&Text_);
    assert(Text_.cursor.position == Buffer + 4);
    assert(Text_.cursor.column == 2);

    // A caret inside a sequence snaps to its first byte.
    assert(text_snap(Buffer, Buffer + 3) == Buffer + 1);
    assert(text_snap(Buffer, Buffer + 4) == Buffer + 4);

    // Up and down keep the code point column.
    Text_.cursor.position = Buffer + 4;
    downLine(&Text_);
    assert(Text_.cursor.position == Buffer + strlen(Buffer));

    // Backspace removes the whole character, and one undo restores it.
    Text_.cursor.position = Buffer + 4;
    text_backspace_char(&Text_);
    assert(strcmp(Buffer, "ab\n") == 0);
    assert(Text_.cursor.position == Buffer + 1);

    text_undo(&Text_);
    assert(strcmp(Buffer, "a"
                          "\xE2\x94\x82"
                          "b\n") == 0);

    // Delete removes the whole character too, the caret staying before it.
    setup("a"
          "\xE2\x94\x82"
          "b\n");
    Text_.cursor.position = Buffer + 1;
    text_delete_char(&Text_);
    assert(strcmp(Buffer, "ab\n") == 0);
    assert(Text_.cursor.position == Buffer + 1);

    // A selection over a character deletes all of its bytes.
    setup("a"
          "\xE2\x94\x82"
          "b\n");
    Text_.cursor.position = Buffer + 4;
    Text_.cursor.selection = Buffer + 1;
    assert(replaceSelection(&Text_));
    assert(strcmp(Buffer, "ab\n") == 0);
    assert(Text_.cursor.position == Buffer + 1);

    // An insert adds the UTF-8 bytes; the column counts one cell.
    setup("ab\n");
    Text_.cursor.position = Buffer + 1;
    insertCode(&Text_, Text_.cursor.position, Box);
    Text_.cursor.position += (s32)strlen(Box);
    history(&Text_);
    updateColumn(&Text_);

    assert(strcmp(Buffer, "a"
                          "\xE2\x94\x82"
                          "b\n") == 0);
    assert(Text_.cursor.column == 2);
    assert(Text_.cursor.position == Buffer + 4);

    // The per-byte state follows the whole character through an undo.
    parseSyntaxColor(&Text_);
    text_undo(&Text_);
    assert(strcmp(Buffer, "ab\n") == 0);

    // A line start snaps out of a multi-byte first character.
    setup("\xE2\x94\x82"
          "a\n");
    Text_.cursor.position = Buffer + 4;
    startLine(&Text_);
    assert(Text_.cursor.position == Buffer);
    assert(Text_.cursor.column == 0);

    // An unknown byte sequence steps one byte: no boundary is invented.
    static const char Invalid[] = {(char)0x80, 'a', 0};
    assert(text_next(Invalid) == Invalid + 1);
    assert(text_prev(Invalid, Invalid + 1) == Invalid);
    assert(text_snap(Invalid, Invalid + 1) == Invalid + 1);
    assert(text_columns(Invalid, Invalid + 2) == 2);

    static const char Overlong[] = {(char)0xC0, (char)0x80, 'a', 0};
    assert(text_next(Overlong) == Overlong + 1);
    assert(text_next(Overlong + 1) == Overlong + 2);

    static const char Truncated[] = {(char)0xE2, (char)0x94, 0};
    assert(text_next(Truncated) == Truncated + 1);
    assert(text_next(Truncated + 1) == Truncated + 2);

    static const char Surrogate[] = {(char)0xED, (char)0xA0, (char)0x80, 'a', 0};
    static const char LowOverlong[] = {(char)0xE0, (char)0x80, (char)0x80, 'a', 0};
    static const char HighOverlong[] = {(char)0xF0, (char)0x8F, (char)0xBF, (char)0xBF, 'a', 0};
    static const char TooHigh[] = {(char)0xF4, (char)0x90, (char)0x80, (char)0x80, 'a', 0};
    assert(text_next(Surrogate) == Surrogate + 1);
    assert(text_next(LowOverlong) == LowOverlong + 1);
    assert(text_next(HighOverlong) == HighOverlong + 1);
    assert(text_next(TooHigh) == TooHigh + 1);

    // An invalid byte is the cart's own: the model keeps the bytes it was
    // given instead of rewriting them to valid UTF-8.
    setup("\x80"
          "a");
    assert(strcmp(Buffer, "\x80"
                          "a") == 0);
    assert(text_next(Buffer) == Buffer + 1);
    assert(text_columns(Buffer, Buffer + 2) == 2);

    // The last valid code point is one character.
    setup("\xF4\x8F\xBF\xBF");
    assert(text_next(Buffer) == Buffer + 4);
    assert(text_columns(Buffer, Buffer + 4) == 1);

    puts("utf8 ok");
}

static void testUtf8Syntax(void)
{
    // The whole character is a comment, its continuation bytes included.
    setup("-- "
          "\xE2\x94\x82"
          " note\n");
    parseSyntaxColor(&Text_);

    assert(getState(&Text_, Buffer + 3)->syntax == SyntaxType_COMMENT);
    assert(getState(&Text_, Buffer + 4)->syntax == SyntaxType_COMMENT);
    assert(getState(&Text_, Buffer + 5)->syntax == SyntaxType_COMMENT);

    // And a string, where the language delimits one.
    setup("\""
          "\xE2\x94\x82"
          "\"\n");
    parseSyntaxColor(&Text_);
    assert(getState(&Text_, Buffer + 1)->syntax == SyntaxType_STRING);
    assert(getState(&Text_, Buffer + 2)->syntax == SyntaxType_STRING);
    assert(getState(&Text_, Buffer + 3)->syntax == SyntaxType_STRING);

    puts("utf8 syntax ok");
}

// A source at the buffer's edge keeps every byte: binary long strings are
// ordinary cart code, not text the model may rewrite.
static void testRawSource(void)
{
    text_free(&Text_);
    memset(Buffer, 0, sizeof Buffer);

    const s32 size = TIC_CODE_SIZE - 1;

    memset(Buffer, 'A', size - 1);
    Buffer[size - 1] = (char)0xFF;
    Buffer[size] = '\0';

    text_init(&Text_, Buffer, Options, NULL, NULL);

    assert(strlen(Buffer) == (size_t)size);
    assert(Buffer[size - 1] == (char)0xFF);
    assert(Buffer[size - 2] == 'A');
    assert(text_next(Buffer + size - 1) == Buffer + size);

    text_free(&Text_);
    puts("raw source ok");
}

int main(void)
{
    testCap();
    testState();
    testUndoRedo();
    testNavigation();
    testSyntax();
    testSyntaxOtherLanguage();
    testBookmarkLine();
    testBookmarkToggle();
    testTab();
    testTabColumns();
    testComment();
    testDuplicate();
    testLines();
    testTrim();
    testUtf8();
    testUtf8Syntax();
    testRawSource();

    return 0;
}
