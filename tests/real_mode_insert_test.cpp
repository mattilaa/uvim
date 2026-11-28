#include "real_mode_test_utils.h"
#include <array>

using namespace uvim_test;

TEST(RealModeTransitionsTest, InsertModeAutoPairsDoubleQuote)
{
    Editor editor = Editor::createForTests();
    editor.createNewBuffer();
    editor.currentBuffer->lines = {""};
    *editor.cursorX = 0;
    *editor.cursorY = 0;

    auto sm = makeMachine(editor, NormalMode{});
    sm.dispatch('i');
    sm.dispatch('"');

    ASSERT_EQ(editor.currentBuffer->lines.size(), 1u);
    EXPECT_EQ(editor.currentBuffer->lines[0], "\"\"");
    EXPECT_EQ(*editor.cursorX, 1);
    EXPECT_STREQ(sm.currentStateName(), "INSERT");

    sm.dispatch('"');
    EXPECT_EQ(editor.currentBuffer->lines[0], "\"\"");
    EXPECT_EQ(*editor.cursorX, 2);
}

TEST(RealModeTransitionsTest, InsertModeAutoPairsSingleQuote)
{
    Editor editor = Editor::createForTests();
    editor.createNewBuffer();
    editor.currentBuffer->lines = {""};
    *editor.cursorX = 0;
    *editor.cursorY = 0;

    auto sm = makeMachine(editor, NormalMode{});
    sm.dispatch('i');
    sm.dispatch('\'');

    ASSERT_EQ(editor.currentBuffer->lines.size(), 1u);
    EXPECT_EQ(editor.currentBuffer->lines[0], "''");
    EXPECT_EQ(*editor.cursorX, 1);
    EXPECT_STREQ(sm.currentStateName(), "INSERT");

    sm.dispatch('\'');
    EXPECT_EQ(editor.currentBuffer->lines[0], "''");
    EXPECT_EQ(*editor.cursorX, 2);
}

TEST(RealModeTransitionsTest, InsertModeAutoPairsBacktick)
{
    Editor editor = Editor::createForTests();
    editor.createNewBuffer();
    editor.currentBuffer->lines = {""};
    *editor.cursorX = 0;
    *editor.cursorY = 0;

    auto sm = makeMachine(editor, NormalMode{});
    sm.dispatch('i');
    sm.dispatch('`');

    ASSERT_EQ(editor.currentBuffer->lines.size(), 1u);
    EXPECT_EQ(editor.currentBuffer->lines[0], "``");
    EXPECT_EQ(*editor.cursorX, 1);
    EXPECT_STREQ(sm.currentStateName(), "INSERT");

    sm.dispatch('`');
    EXPECT_EQ(editor.currentBuffer->lines[0], "``");
    EXPECT_EQ(*editor.cursorX, 2);
}

TEST(RealModeTransitionsTest, InsertModeAutoQuotesDisabled)
{
    Editor editor = Editor::createForTests();
    editor.createNewBuffer();
    editor.autoQuotes = false;
    editor.currentBuffer->lines = {""};
    *editor.cursorX = 0;
    *editor.cursorY = 0;

    auto sm = makeMachine(editor, NormalMode{});
    sm.dispatch('i');
    sm.dispatch('"');

    ASSERT_EQ(editor.currentBuffer->lines.size(), 1u);
    EXPECT_EQ(editor.currentBuffer->lines[0], "\"");
    EXPECT_EQ(*editor.cursorX, 1);
}

TEST(RealModeTransitionsTest, InsertModeAutoBracesInStrings)
{
    Editor editor = Editor::createForTests();
    editor.createNewBuffer();
    editor.currentBuffer->lines = {""};
    *editor.cursorX = 0;
    *editor.cursorY = 0;

    auto sm = makeMachine(editor, NormalMode{});
    sm.dispatch('i');
    sm.dispatch('"');
    sm.dispatch('{');

    ASSERT_EQ(editor.currentBuffer->lines.size(), 1u);
    EXPECT_EQ(editor.currentBuffer->lines[0], "\"{}\"");
    EXPECT_EQ(*editor.cursorX, 2);
}

TEST(RealModeTransitionsTest, InsertModeAutoBracesInStringsDisabled)
{
    Editor editor = Editor::createForTests();
    editor.createNewBuffer();
    editor.autoBracesInStrings = false;
    editor.currentBuffer->lines = {""};
    *editor.cursorX = 0;
    *editor.cursorY = 0;

    auto sm = makeMachine(editor, NormalMode{});
    sm.dispatch('i');
    sm.dispatch('"');
    sm.dispatch('{');

    ASSERT_EQ(editor.currentBuffer->lines.size(), 1u);
    EXPECT_EQ(editor.currentBuffer->lines[0], "\"{\"");
    EXPECT_EQ(*editor.cursorX, 2);
}

#ifdef UVIM_ENABLE_AUXILIARY_VIEWS
TEST(RealModeTransitionsTest, EmojiAcceptInNormalModeStaysNormal)
{
    Editor editor = Editor::createForTests();
    editor.createNewBuffer();
    editor.currentBuffer->lines = {"ab"};
    *editor.cursorX = 0;
    *editor.cursorY = 0;

    Editor::EmojiPopupEntry entry;
    entry.emoji = "\xF0\x9F\x98\x80"; // 😀
    entry.emojiDisplay = entry.emoji;
    entry.name = "grinning_face";
    entry.label = entry.emoji + " " + entry.name;
    editor.emojiEntries = {entry};
    editor.emojiFiltered = {0};
    editor.emojiSelected = 0;
    editor.emojiPopupActive = true;

    auto sm = makeMachine(editor, NormalMode{});
    sm.dispatch(keyCode(control::ControlKey::ENTER));

    ASSERT_EQ(editor.currentBuffer->lines.size(), 1u);
    EXPECT_EQ(
        editor.currentBuffer->lines[0],
        std::string("a") + "\xF0\x9F\x98\x80" + "b");
    EXPECT_EQ(*editor.cursorX, 1);
    EXPECT_STREQ(sm.currentStateName(), "NORMAL");
}

#endif

TEST(RealModeTransitionsTest, EscFromInsertAfterEmojiMovesToUtf8Boundary)
{
    Editor editor = Editor::createForTests();
    editor.createNewBuffer();
    editor.currentBuffer->lines = {std::string("a") + "\xF0\x9F\x98\x80" + "b"};
    *editor.cursorX = 5; // between emoji and 'b'
    *editor.cursorY = 0;
    editor.utf8Mode = true;

    auto sm = makeMachine(editor, InsertMode{});
    sm.dispatch(keyCode(control::ControlKey::ESC));

    EXPECT_EQ(*editor.cursorX, 1); // emoji start, not inside UTF-8 bytes
    EXPECT_STREQ(sm.currentStateName(), "NORMAL");
}

TEST(RealModeTransitionsTest, AutoBraceInsertUsesIndentWidth)
{
    Editor editor = Editor::createForTests();
    editor.createNewBuffer();
    editor.currentBuffer->lines = {"fn main()"};
    set_buffer_filename(editor, "main.mla");
    editor.currentBuffer->clangIndentWidthValid = true;
    editor.currentBuffer->clangIndentWidth = 4;
    *editor.cursorX = 0;
    *editor.cursorY = 0;

    auto sm = makeMachine(editor, NormalMode{});
    sm.dispatch('A');
    sm.dispatch('{');

    ASSERT_EQ(editor.currentBuffer->lines.size(), 3u);
    EXPECT_EQ(editor.currentBuffer->lines[0], "fn main(){");
    EXPECT_EQ(editor.currentBuffer->lines[1], "    ");
    EXPECT_EQ(editor.currentBuffer->lines[2], "}");
    EXPECT_EQ(*editor.cursorY, 1);
    EXPECT_EQ(*editor.cursorX, 4);
    EXPECT_STREQ(sm.currentStateName(), "INSERT");
}

TEST(RealModeTransitionsTest, EnterAfterCppBraceJumpsToColumn4)
{
    Editor editor = Editor::createForTests();
    editor.createNewBuffer();
    editor.autoBraces = false;
    editor.currentBuffer->lines = {"fn main() {"};
    set_buffer_filename(editor, "main.cpp");
    editor.currentBuffer->clangIndentWidthValid = true;
    editor.currentBuffer->clangIndentWidth = 4;
    *editor.cursorX = (int)editor.currentBuffer->lines[0].size();
    *editor.cursorY = 0;

    auto sm = makeMachine(editor, InsertMode{});
    sm.dispatch(keyCode(control::ControlKey::ENTER));

    ASSERT_EQ(editor.currentBuffer->lines.size(), 2u);
    EXPECT_EQ(editor.currentBuffer->lines[0], "fn main() {");
    EXPECT_EQ(editor.currentBuffer->lines[1], "    ");
    EXPECT_EQ(*editor.cursorY, 1);
    EXPECT_EQ(*editor.cursorX, 4);
    EXPECT_STREQ(sm.currentStateName(), "INSERT");
}

TEST(RealModeTransitionsTest, EnterBetweenBracesAlignsClosingBraceWithBlock)
{
    for(const char* filename :
        {"main.cpp", "main.mla", "main.js", "untitled.txt"})
    {
        for(const std::string indent : {"", "    ", "\t"})
        {
            SCOPED_TRACE(std::string(filename) + " indent=" + indent);
            Editor editor = Editor::createForTests();
            editor.createNewBuffer();
            set_buffer_filename(editor, filename);
            editor.currentBuffer->lines = {
                indent + "if (something) {  }; // keep"};
            *editor.cursorX = static_cast<int>(indent.size()) + 16;
            *editor.cursorY = 0;

            auto sm = makeMachine(editor, InsertMode{});
            editor.currentBuffer->clangIndentWidthValid = true;
            editor.currentBuffer->clangIndentWidth = 2;
            sm.dispatch(keyCode(control::ControlKey::ENTER));

            EXPECT_EQ(
                editor.currentBuffer->lines,
                (std::vector<std::string>{
                    indent + "if (something) {",
                    indent + "  ",
                    indent + "}; // keep"}));
            EXPECT_EQ(*editor.cursorY, 1);
            EXPECT_EQ(*editor.cursorX, static_cast<int>(indent.size()) + 2);
            EXPECT_STREQ(sm.currentStateName(), "INSERT");
        }
    }
}

TEST(RealModeTransitionsTest, EnterExpandsTypedInlineBracePair)
{
    Editor editor = Editor::createForTests();
    editor.createNewBuffer();
    set_buffer_filename(editor, "main.cpp");
    editor.currentBuffer->lines = {"    return "};
    *editor.cursorX = static_cast<int>(editor.currentBuffer->lines[0].size());
    *editor.cursorY = 0;

    auto sm = makeMachine(editor, InsertMode{});
    sm.dispatch('{');
    ASSERT_EQ(editor.currentBuffer->lines[0], "    return {}");
    sm.dispatch(keyCode(control::ControlKey::ENTER));

    EXPECT_EQ(
        editor.currentBuffer->lines,
        (std::vector<std::string>{"    return {", "        ", "    }"}));
    EXPECT_EQ(*editor.cursorY, 1);
    EXPECT_EQ(*editor.cursorX, 8);
}

TEST(RealModeTransitionsTest, SplitBracesSettingRestoresPreviousEnterBehavior)
{
    Editor editor = Editor::createForTests();
    editor.createNewBuffer();
    set_buffer_filename(editor, "main.cpp");
    EXPECT_TRUE(editor.splitBraces);
    ASSERT_TRUE(editor.handleSetCommand("set splitbraces=false"));
    EXPECT_FALSE(editor.splitBraces);
    ASSERT_TRUE(editor.handleSetCommand("set splitbraces=invalid"));
    EXPECT_FALSE(editor.splitBraces);

    editor.currentBuffer->lines = {"    if (something) {}"};
    *editor.cursorX = 20;
    *editor.cursorY = 0;
    auto sm = makeMachine(editor, InsertMode{});
    sm.dispatch(keyCode(control::ControlKey::ENTER));
    EXPECT_EQ(
        editor.currentBuffer->lines,
        (std::vector<std::string>{"    if (something) {", "        }"}));
    EXPECT_EQ(*editor.cursorX, 8);

    ASSERT_TRUE(editor.handleSetCommand("set splitbraces=true"));
    EXPECT_TRUE(editor.splitBraces);
    ASSERT_TRUE(editor.handleSetCommand("set nosplitbraces"));
    EXPECT_FALSE(editor.splitBraces);
    ASSERT_TRUE(editor.handleSetCommand("set splitbraces"));
    EXPECT_TRUE(editor.splitBraces);
    ASSERT_TRUE(editor.handleSetCommand("set splitbraces?"));
}

TEST(RealModeTransitionsTest, NormalOpenBelowAfterCppBraceUsesIndentWidth)
{
    Editor editor = Editor::createForTests();
    editor.createNewBuffer();
    editor.currentBuffer->lines = {"fn main() {"};
    set_buffer_filename(editor, "main.cpp");
    editor.currentBuffer->clangIndentWidthValid = true;
    editor.currentBuffer->clangIndentWidth = 4;
    *editor.cursorX = 0;
    *editor.cursorY = 0;

    auto sm = makeMachine(editor, NormalMode{});
    sm.dispatch('o');

    ASSERT_EQ(editor.currentBuffer->lines.size(), 2u);
    EXPECT_EQ(editor.currentBuffer->lines[1], "    ");
    EXPECT_EQ(*editor.cursorY, 1);
    EXPECT_EQ(*editor.cursorX, 4);
    EXPECT_STREQ(sm.currentStateName(), "INSERT");
}

TEST(RealModeTransitionsTest, NormalOpenAboveClosingCppBraceUsesIndentWidth)
{
    Editor editor = Editor::createForTests();
    editor.createNewBuffer();
    editor.currentBuffer->lines = {"fn main() {", "}"};
    set_buffer_filename(editor, "main.cpp");
    editor.currentBuffer->clangIndentWidthValid = true;
    editor.currentBuffer->clangIndentWidth = 4;
    *editor.cursorX = 0;
    *editor.cursorY = 1;

    auto sm = makeMachine(editor, NormalMode{});
    sm.dispatch('O');

    ASSERT_EQ(editor.currentBuffer->lines.size(), 3u);
    EXPECT_EQ(editor.currentBuffer->lines[1], "    ");
    EXPECT_EQ(editor.currentBuffer->lines[2], "}");
    EXPECT_EQ(*editor.cursorY, 1);
    EXPECT_EQ(*editor.cursorX, 4);
    EXPECT_STREQ(sm.currentStateName(), "INSERT");
}

TEST(RealModeTransitionsTest, AutoBraceReturnInitializerStaysInlineInCpp)
{
    Editor editor = Editor::createForTests();
    editor.createNewBuffer();
    editor.currentBuffer->lines = {"return "};
    set_buffer_filename(editor, "main.cpp");
    *editor.cursorX = (int)editor.currentBuffer->lines[0].size();
    *editor.cursorY = 0;

    auto sm = makeMachine(editor, InsertMode{});
    sm.dispatch('{');

    ASSERT_EQ(editor.currentBuffer->lines.size(), 1u);
    EXPECT_EQ(editor.currentBuffer->lines[0], "return {}");
    EXPECT_EQ(*editor.cursorX, 8);
    EXPECT_STREQ(sm.currentStateName(), "INSERT");
}

TEST(RealModeTransitionsTest, AutoBraceReturnInitializerStaysInlineInMla)
{
    Editor editor = Editor::createForTests();
    editor.createNewBuffer();
    editor.currentBuffer->lines = {"return "};
    set_buffer_filename(editor, "main.mla");
    *editor.cursorX = (int)editor.currentBuffer->lines[0].size();
    *editor.cursorY = 0;

    auto sm = makeMachine(editor, InsertMode{});
    sm.dispatch('{');

    ASSERT_EQ(editor.currentBuffer->lines.size(), 1u);
    EXPECT_EQ(editor.currentBuffer->lines[0], "return {}");
    EXPECT_EQ(*editor.cursorX, 8);
    EXPECT_STREQ(sm.currentStateName(), "INSERT");
}

TEST(RealModeTransitionsTest, AutoBraceFunctionArgumentStaysInline)
{
    Editor editor = Editor::createForTests();
    editor.createNewBuffer();
    editor.currentBuffer->lines = {"call()"};
    set_buffer_filename(editor, "main.mla");
    *editor.cursorX = 5;
    *editor.cursorY = 0;

    auto sm = makeMachine(editor, InsertMode{});
    sm.dispatch('{');

    ASSERT_EQ(editor.currentBuffer->lines.size(), 1u);
    EXPECT_EQ(editor.currentBuffer->lines[0], "call({})");
    EXPECT_EQ(*editor.cursorX, 6);
    EXPECT_STREQ(sm.currentStateName(), "INSERT");
}

TEST(RealModeTransitionsTest, SquareBracketPairTypingSkippingAndBackspace)
{
    Editor editor = Editor::createForTests();
    editor.createNewBuffer();
    auto sm = makeMachine(editor, InsertMode{});
    sm.dispatch('[');
    ASSERT_EQ(editor.currentBuffer->lines[0], "[]");
    EXPECT_EQ(*editor.cursorX, 1);
    sm.dispatch(']');
    EXPECT_EQ(editor.currentBuffer->lines[0], "[]");
    EXPECT_EQ(*editor.cursorX, 2);

    *editor.cursorX = 1;
    sm.dispatch(keyCode(control::ControlKey::BACKSPACE));
    EXPECT_EQ(editor.currentBuffer->lines[0], "");
    EXPECT_EQ(*editor.cursorX, 0);

    sm.dispatch('[');
    sm.dispatch('[');
    EXPECT_EQ(editor.currentBuffer->lines[0], "[[]]");
    sm.dispatch(keyCode(control::ControlKey::BACKSPACE));
    EXPECT_EQ(editor.currentBuffer->lines[0], "[]");
    sm.dispatch('x');
    sm.dispatch(keyCode(control::ControlKey::BACKSPACE));
    EXPECT_EQ(editor.currentBuffer->lines[0], "[]");
}

TEST(RealModeTransitionsTest, EnterBetweenSquareBracketsAlignsClosingBracket)
{
    for(const char* filename :
        {"main.cpp", "main.js", "data.json", "untitled.txt"})
    {
        for(const std::string indent : {"", "    ", "\t"})
        {
            SCOPED_TRACE(std::string(filename) + " indent=" + indent);
            Editor editor = Editor::createForTests();
            editor.createNewBuffer();
            set_buffer_filename(editor, filename);
            editor.currentBuffer
                ->lines = {indent + "items = ; // keep", "next"};
            *editor.cursorX = static_cast<int>(indent.size()) + 8;
            *editor.cursorY = 0;
            auto sm = makeMachine(editor, InsertMode{});
            editor.currentBuffer->clangIndentWidthValid = true;
            editor.currentBuffer->clangIndentWidth = 2;
            sm.dispatch('[');
            ASSERT_EQ(
                editor.currentBuffer->lines[0],
                indent + "items = []; // keep");
            sm.dispatch(keyCode(control::ControlKey::ENTER));
            EXPECT_EQ(
                editor.currentBuffer->lines,
                (std::vector<std::string>{
                    indent + "items = [",
                    indent + "  ",
                    indent + "]; // keep",
                    "next"}));
            EXPECT_EQ(*editor.cursorY, 1);
            EXPECT_EQ(*editor.cursorX, static_cast<int>(indent.size()) + 2);
        }
    }
}

TEST(RealModeTransitionsTest, SquareBracketSettingsControlPairingAndEnter)
{
    Editor editor = Editor::createForTests();
    editor.createNewBuffer();
    auto sm = makeMachine(editor, InsertMode{});
    EXPECT_TRUE(editor.autoBrackets);
    EXPECT_TRUE(editor.splitBrackets);
    ASSERT_TRUE(editor.handleSetCommand("set autobrackets=false"));
    sm.dispatch('[');
    EXPECT_EQ(editor.currentBuffer->lines[0], "[");
    editor.currentBuffer->lines = {"[]"};
    *editor.cursorX = 1;
    sm.dispatch(']');
    EXPECT_EQ(editor.currentBuffer->lines[0], "[]]");
    editor.currentBuffer->lines = {"[]"};
    *editor.cursorX = 1;
    sm.dispatch(keyCode(control::ControlKey::BACKSPACE));
    EXPECT_EQ(editor.currentBuffer->lines[0], "]");

    ASSERT_TRUE(editor.handleSetCommand("set autobrackets"));
    EXPECT_TRUE(editor.autoBrackets);
    ASSERT_TRUE(editor.handleSetCommand("set noautobrackets"));
    EXPECT_FALSE(editor.autoBrackets);
    ASSERT_TRUE(editor.handleSetCommand("set autobrackets=true"));
    ASSERT_TRUE(editor.handleSetCommand("set autobrackets?"));
    ASSERT_TRUE(editor.handleSetCommand("set autobrackets=invalid"));
    EXPECT_TRUE(editor.autoBrackets);

    ASSERT_TRUE(editor.handleSetCommand("set splitbrackets=false"));
    editor.currentBuffer->lines = {"    items = []"};
    *editor.cursorX = 13;
    sm.dispatch(keyCode(control::ControlKey::ENTER));
    EXPECT_EQ(
        editor.currentBuffer->lines,
        (std::vector<std::string>{"    items = [", "    ]"}));
    EXPECT_EQ(*editor.cursorX, 4);
    ASSERT_TRUE(editor.handleSetCommand("set splitbrackets=true"));
    EXPECT_TRUE(editor.splitBrackets);
    ASSERT_TRUE(editor.handleSetCommand("set nosplitbrackets"));
    EXPECT_FALSE(editor.splitBrackets);
    ASSERT_TRUE(editor.handleSetCommand("set splitbrackets"));
    ASSERT_TRUE(editor.handleSetCommand("set splitbrackets?"));
    ASSERT_TRUE(editor.handleSetCommand("set splitbrackets=invalid"));
    EXPECT_TRUE(editor.splitBrackets);
    EXPECT_TRUE(editor.splitBraces);
}

TEST(RealModeTransitionsTest, SquareBracketsRespectStringAndMasterPairSettings)
{
    for(const bool inStrings : {true, false})
    {
        Editor editor = Editor::createForTests();
        editor.createNewBuffer();
        editor.currentBuffer->lines = {"\"\""};
        *editor.cursorX = 1;
        auto sm = makeMachine(editor, InsertMode{});
        editor.autoBracesInStrings = inStrings;
        sm.dispatch('[');
        EXPECT_EQ(
            editor.currentBuffer->lines[0],
            inStrings ? "\"[]\"" : "\"[\"");
    }
    Editor editor = Editor::createForTests();
    editor.createNewBuffer();
    editor.autoBraces = false;
    auto sm = makeMachine(editor, InsertMode{});
    sm.dispatch('[');
    EXPECT_EQ(editor.currentBuffer->lines[0], "[");
}

TEST(RealModeTransitionsTest, EnterIndentsCollectionItemsAfterComma)
{
    for(const std::string prefix :
        {"    auto v = ['a', ", "    auto v = {'a': 1, ", "    call('a', "})
    {
        Editor editor = Editor::createForTests();
        editor.createNewBuffer();
        editor.currentBuffer->lines = {prefix + "'b'];"};
        *editor.cursorX = static_cast<int>(prefix.size());
        auto sm = makeMachine(editor, InsertMode{});
        sm.dispatch(keyCode(control::ControlKey::ENTER));
        EXPECT_EQ(
            editor.currentBuffer->lines,
            (std::vector<std::string>{prefix, "        'b'];"}));
        EXPECT_EQ(*editor.cursorX, 8);
    }
}

TEST(RealModeTransitionsTest, EnterContinuesListIndentWithoutAccumulatingIt)
{
    Editor editor = Editor::createForTests();
    editor.createNewBuffer();
    editor.currentBuffer->lines = {"    v = ['a',", "        'b', 'c'];"};
    *editor.cursorY = 1;
    *editor.cursorX = 13;
    auto sm = makeMachine(editor, InsertMode{});
    sm.dispatch(keyCode(control::ControlKey::ENTER));
    EXPECT_EQ(
        editor.currentBuffer->lines,
        (std::vector<
            std::string>{"    v = ['a',", "        'b', ", "        'c'];"}));
    EXPECT_EQ(*editor.cursorX, 8);
}

#ifdef UVIM_ENABLE_MARKDOWN_RENDER
TEST(RealModeTransitionsTest, MarkdownEnterContinuesListThenLeavesBlankLine)
{
    for(const auto& [item, marker] :
        {std::pair{"- Item", "- "},
         {"  + Nested", "  + "},
         {"  9) Numbered", "  10) "},
         {"* [x] Done", "* [ ] "}})
    {
        Editor editor = Editor::createForTests();
        editor.createNewBuffer();
        set_buffer_filename(editor, "notes.md");
        *editor.lines = {item, "Next paragraph"};
        *editor.cursorX = static_cast<int>((*editor.lines)[0].size());
        auto sm = makeMachine(editor, InsertMode{});
        sm.dispatch(keyCode(control::ControlKey::ENTER));
        EXPECT_EQ(
            *editor.lines,
            (std::vector<std::string>{item, marker, "Next paragraph"}));
        EXPECT_EQ(*editor.cursorY, 1);
        EXPECT_EQ(
            *editor.cursorX,
            static_cast<int>(std::string_view(marker).size()));

        sm.dispatch(keyCode(control::ControlKey::ENTER));
        EXPECT_EQ(
            *editor.lines,
            (std::vector<std::string>{item, "", "Next paragraph"}));
        EXPECT_EQ(*editor.cursorY, 1);
        EXPECT_EQ(*editor.cursorX, 0);
    }
}

TEST(RealModeTransitionsTest, MarkdownEnterSplitsItemAndSkipsLiteralMarkers)
{
    Editor editor = Editor::createForTests();
    editor.createNewBuffer();
    set_buffer_filename(editor, "notes.md");
    *editor.lines = {"- One Two", "```", "- Code", "```", "- - -", "- Source"};
    *editor.cursorX = 5;
    auto sm = makeMachine(editor, InsertMode{});
    sm.dispatch(keyCode(control::ControlKey::ENTER));
    ASSERT_EQ((*editor.lines)[0], "- One");
    ASSERT_EQ((*editor.lines)[1], "- Two");
    EXPECT_EQ(*editor.cursorX, 2);

    auto enterAtEnd = [&](int row)
    {
        *editor.cursorY = row;
        *editor.cursorX = static_cast<int>((*editor.lines)[row].size());
        sm.dispatch(keyCode(control::ControlKey::ENTER));
        EXPECT_EQ((*editor.lines)[row + 1], "");
    };
    enterAtEnd(3); // fenced code
    enterAtEnd(6); // horizontal rule
    ASSERT_TRUE(editor.handleSetCommand("set nomarkdownrender"));
    enterAtEnd(8);
}

TEST(RealModeTransitionsTest, MarkdownTabNestsNewListItems)
{
    for(const auto& [parent, child, next] :
        {std::array{"- Parent", "  - ", "  - "},
         {"  + Parent", "    + ", "    + "},
         {"9) Parent", "   1) ", "   2) "},
         {"* [x] Parent", "  * [ ] ", "  * [ ] "},
         {"-\tParent", "    - ", "    - "}})
    {
        Editor editor = Editor::createForTests();
        editor.createNewBuffer();
        set_buffer_filename(editor, "notes.md");
        *editor.lines = {parent};
        *editor.cursorX = static_cast<int>((*editor.lines)[0].size());
        auto sm = makeMachine(editor, InsertMode{});
        sm.dispatch(keyCode(control::ControlKey::ENTER));
        sm.dispatch(keyCode(control::ControlKey::TAB));

        ASSERT_EQ(*editor.lines, (std::vector<std::string>{parent, child}));
        EXPECT_EQ(*editor.cursorY, 1);
        EXPECT_EQ(
            *editor.cursorX,
            static_cast<int>(std::string_view(child).size()));
        sm.dispatch('x');
        sm.dispatch(keyCode(control::ControlKey::ENTER));
        EXPECT_EQ((*editor.lines)[1], std::string(child) + "x");
        EXPECT_EQ((*editor.lines)[2], next);
        sm.dispatch(keyCode(control::ControlKey::ENTER));
        EXPECT_EQ((*editor.lines)[2], "");
    }
}

TEST(RealModeTransitionsTest, MarkdownNormalOpenCreatesListItemAboveOrBelow)
{
    for(const auto& [item, above, below] :
        {std::array{"- Item", "- ", "- "},
         {"  + Nested", "  + ", "  + "},
         {"  9) Numbered", "  9) ", "  10) "},
         {"* [x] Done", "* [ ] ", "* [ ] "},
         {"  - ", "  - ", "  - "}})
    {
        for(const char key : {'o', 'O'})
        {
            Editor editor = Editor::createForTests();
            editor.createNewBuffer();
            set_buffer_filename(editor, "notes.md");
            *editor.lines = {"Before", item, "# After"};
            *editor.cursorY = 1;
            auto sm = makeMachine(editor, NormalMode{});
            sm.dispatch(key);

            const bool opensBelow = key == 'o';
            EXPECT_EQ(
                *editor.lines,
                (opensBelow
                     ? std::vector<std::string>{"Before", item, below, "# After"}
                     : std::vector<
                           std::string>{"Before", above, item, "# After"}));
            EXPECT_EQ(*editor.cursorY, opensBelow ? 2 : 1);
            EXPECT_EQ(
                *editor.cursorX,
                static_cast<int>(
                    std::string_view(opensBelow ? below : above).size()));
            EXPECT_STREQ(sm.currentStateName(), "INSERT");
        }
    }
}

TEST(RealModeTransitionsTest, MarkdownNormalOpenSkipsFencesAndSourceView)
{
    for(const bool rendered : {true, false})
    {
        Editor editor = Editor::createForTests();
        editor.createNewBuffer();
        set_buffer_filename(editor, "notes.md");
        *editor.lines = rendered
                            ? std::vector<std::string>{"```", "  - Code", "```"}
                            : std::vector<std::string>{"  - Source"};
        *editor.cursorY = rendered ? 1 : 0;
        editor.markdownRender = rendered;
        auto sm = makeMachine(editor, NormalMode{});
        sm.dispatch('o');
        EXPECT_EQ((*editor.lines)[*editor.cursorY], "  ");
        EXPECT_EQ(*editor.cursorX, 2);
    }
}

TEST(RealModeTransitionsTest, MarkdownEnterAndTabFollowMultilineListItem)
{
    Editor editor = Editor::createForTests();
    editor.createNewBuffer();
    set_buffer_filename(editor, "notes.md");
    *editor
         .lines = {"  3) [x] Parent", "     wrapped text", "lazy continuation"};
    *editor.cursorY = 2;
    *editor.cursorX = static_cast<int>(editor.lines->back().size());
    auto sm = makeMachine(editor, InsertMode{});
    sm.dispatch(keyCode(control::ControlKey::ENTER));
    ASSERT_EQ(editor.lines->back(), "  4) [ ] ");
    sm.dispatch(keyCode(control::ControlKey::TAB));
    EXPECT_EQ(editor.lines->back(), "     1) [ ] ");
    sm.dispatch(keyCode(control::ControlKey::SHIFT_TAB));
    EXPECT_EQ(editor.lines->back(), "  4) [ ] ");
    sm.dispatch(keyCode(control::ControlKey::ENTER));
    EXPECT_EQ(editor.lines->back(), "");
}

TEST(RealModeTransitionsTest, MarkdownShiftTabOutdentsOneListLevelAtATime)
{
    Editor editor = Editor::createForTests();
    editor.createNewBuffer();
    set_buffer_filename(editor, "notes.md");
    *editor.lines =
        {"8. Parent",
         "   - Child",
         "     + [x] Grandchild",
         "     wrapped text",
         "     + [ ] "};
    *editor.cursorY = 4;
    *editor.cursorX = static_cast<int>(editor.lines->back().size());
    auto sm = makeMachine(editor, InsertMode{});
    const int shiftTab = keyCode(control::ControlKey::SHIFT_TAB);
    sm.dispatch(shiftTab);
    EXPECT_EQ(editor.lines->back(), "   - ");
    EXPECT_EQ(*editor.cursorX, 5);
    sm.dispatch(shiftTab);
    EXPECT_EQ(editor.lines->back(), "9. ");
    EXPECT_EQ(*editor.cursorX, 3);
    sm.dispatch(shiftTab);
    EXPECT_EQ(editor.lines->back(), "9. ");
    EXPECT_EQ(*editor.cursorY, 4);
}

TEST(RealModeTransitionsTest, MarkdownShiftTabMovesWrappedItemAndChildren)
{
    for(const bool normal : {false, true})
    {
        Editor editor = Editor::createForTests();
        editor.createNewBuffer();
        set_buffer_filename(editor, "notes.md");
        *editor.lines =
            {"- Parent",
             "  - Child",
             "    wrapped text",
             "    - Grandchild",
             "      grandchild text",
             "- Sibling"};
        *editor.cursorY = 2;
        *editor.cursorX = normal ? 8 : 0;
        auto sm = makeMachine(editor, InsertMode{});
        if(normal)
            sm.dispatch(keyCode(control::ControlKey::ESC));
        const int cursor = *editor.cursorX;

        sm.dispatch(keyCode(control::ControlKey::SHIFT_TAB));
        EXPECT_EQ(
            *editor.lines,
            (std::vector<std::string>{
                "- Parent",
                "- Child",
                "  wrapped text",
                "  - Grandchild",
                "    grandchild text",
                "- Sibling"}));
        EXPECT_EQ(*editor.cursorY, 2);
        EXPECT_EQ(*editor.cursorX, std::max(0, cursor - 2));
        EXPECT_STREQ(sm.currentStateName(), normal ? "NORMAL" : "INSERT");
    }
}

TEST(RealModeTransitionsTest, MarkdownNormalOpenKeepsWrappedItemTogether)
{
    for(const int row : {0, 1, 3})
    {
        for(const char key : {'o', 'O'})
        {
            Editor editor = Editor::createForTests();
            editor.createNewBuffer();
            set_buffer_filename(editor, "notes.md");
            const std::vector<std::string> original =
                {"- Parent",
                 "  Wrapped line",
                 "",
                 "  More text",
                 "",
                 "Outside"};
            *editor.lines = original;
            *editor.cursorY = row;
            auto sm = makeMachine(editor, NormalMode{});
            sm.dispatch(key);
            auto expected = original;
            const int opened = key == 'O' ? 0 : 4;
            expected.insert(expected.begin() + opened, "- ");
            EXPECT_EQ(*editor.lines, expected);
            EXPECT_EQ(*editor.cursorY, opened);
            EXPECT_EQ(*editor.cursorX, 2);
        }
    }
}

TEST(RealModeTransitionsTest, MarkdownContinuationStopsAtSeparateParagraph)
{
    Editor editor = Editor::createForTests();
    editor.createNewBuffer();
    set_buffer_filename(editor, "notes.md");
    *editor.lines = {"- List", "  Wrapped", "", "Standalone"};
    *editor.cursorY = 3;
    *editor.cursorX = static_cast<int>(editor.lines->back().size());
    auto sm = makeMachine(editor, InsertMode{});
    sm.dispatch(keyCode(control::ControlKey::ENTER));
    EXPECT_EQ(editor.lines->back(), "");
}
#endif

TEST(
    RealModeTransitionsTest,
    ContinuationIndentIgnoresQuotedAndCommentDelimiters)
{
    for(const std::string line :
        {"    text = '[', next",
         "    text = \"{\", next",
         "    // [, next",
         "    /* [ */ next"})
    {
        Editor editor = Editor::createForTests();
        editor.createNewBuffer();
        editor.currentBuffer->lines = {line};
        *editor.cursorX = static_cast<int>(line.size());
        auto sm = makeMachine(editor, InsertMode{});
        sm.dispatch(keyCode(control::ControlKey::ENTER));
        EXPECT_EQ(editor.currentBuffer->lines[1], "    ");
    }
}

TEST(
    RealModeTransitionsTest,
    CollectionIndentSettingsControlContinuationAndWidth)
{
    Editor editor = Editor::createForTests();
    editor.createNewBuffer();
    auto sm = makeMachine(editor, InsertMode{});
    ASSERT_TRUE(editor.handleSetCommand("set continuationindent=false"));
    editor.currentBuffer->lines = {"    v = ['a', 'b'];"};
    *editor.cursorX = 14;
    sm.dispatch(keyCode(control::ControlKey::ENTER));
    EXPECT_EQ(editor.currentBuffer->lines[1], "    'b'];");
    ASSERT_TRUE(editor.handleSetCommand("set continuationindent"));
    ASSERT_TRUE(editor.handleSetCommand("set collectionindentwidth=2"));
    editor.currentBuffer->lines = {"    v = ['a', 'b'];"};
    *editor.cursorY = 0;
    *editor.cursorX = 14;
    sm.dispatch(keyCode(control::ControlKey::ENTER));
    EXPECT_EQ(editor.currentBuffer->lines[1], "      'b'];");
    ASSERT_TRUE(editor.handleSetCommand("set collectionindentwidth=99"));
    EXPECT_EQ(editor.collectionIndentSpaces, 2);
    ASSERT_TRUE(editor.handleSetCommand("set collectionindentwidth=2oops"));
    EXPECT_EQ(editor.collectionIndentSpaces, 2);
    ASSERT_TRUE(editor.handleSetCommand("set collectionindentwidth?"));
    ASSERT_TRUE(editor.handleSetCommand("set continuationindent?"));
}

TEST(
    RealModeTransitionsTest,
    CollectionShortcutReindentsNestedMapAndListAndUndoes)
{
    Editor editor = Editor::createForTests();
    editor.createNewBuffer();
    const std::vector<std::string> before =
        {"    v = {", "'a': [", "'x',", "'y'],", "'b': 2,", "};", "untouched"};
    editor.currentBuffer->lines = before;
    editor.saveState();
    *editor.cursorX = 4;
    auto sm = makeMachine(editor, NormalMode{});
    sm.dispatch(keyCode(control::ControlKey::CTRL_T));
    EXPECT_EQ(
        editor.currentBuffer->lines,
        (std::vector<std::string>{
            "    v = {",
            "        'a': [",
            "            'x',",
            "            'y'],",
            "        'b': 2,",
            "    };",
            "untouched"}));
    EXPECT_STREQ(sm.currentStateName(), "NORMAL");
    EXPECT_TRUE(editor.currentBuffer->lspSyncNeeded);
    editor.undo();
    EXPECT_EQ(editor.currentBuffer->lines, before);
}

TEST(
    RealModeTransitionsTest,
    CollectionShortcutWorksInInsertModeAndCanBeRebound)
{
    Editor editor = Editor::createForTests();
    editor.createNewBuffer();
    editor.currentBuffer->lines = {"v = [", "'a',", "'b'];"};
    *editor.cursorY = 1;
    *editor.cursorX = 2;
    auto sm = makeMachine(editor, InsertMode{});
    ASSERT_TRUE(editor.handleSetCommand("set collectionindentkey=ctrl-y"));
    sm.dispatch(keyCode(control::ControlKey::CTRL_T));
    EXPECT_EQ(editor.currentBuffer->lines[1], "'a',");
    sm.dispatch(keyCode(control::ControlKey::CTRL_Y));
    EXPECT_EQ(editor.currentBuffer->lines[1], "    'a',");
    EXPECT_EQ(editor.currentBuffer->lines[2], "    'b'];");
    EXPECT_EQ(*editor.cursorX, 6);
    EXPECT_STREQ(sm.currentStateName(), "INSERT");
    ASSERT_TRUE(editor.handleSetCommand("set collectionindentkey=off"));
    EXPECT_EQ(editor.collectionIndentKey, 0);
    ASSERT_TRUE(editor.handleSetCommand("set collectionindentkey=invalid"));
    EXPECT_EQ(editor.collectionIndentKey, 0);
    ASSERT_TRUE(editor.handleSetCommand("set collectionindentkey?"));
}

TEST(
    RealModeTransitionsTest,
    CollectionShortcutChoosesInnermostListAndPreservesComments)
{
    Editor editor = Editor::createForTests();
    editor.createNewBuffer();
    editor.currentBuffer->lines =
        {"outer = {",
         "    'a': [",
         "']', // }",
         "/* [",
         " do not indent ]",
         "*/",
         "'x'",
         "]",
         "}"};
    *editor.cursorY = 2;
    *editor.cursorX = 0;
    auto sm = makeMachine(editor, NormalMode{});
    sm.dispatch(keyCode(control::ControlKey::CTRL_T));
    EXPECT_EQ(
        editor.currentBuffer->lines,
        (std::vector<std::string>{
            "outer = {",
            "    'a': [",
            "        ']', // }",
            "        /* [",
            " do not indent ]",
            "*/",
            "        'x'",
            "    ]",
            "}"}));
}

TEST(
    RealModeTransitionsTest,
    CollectionShortcutLeavesUnmatchedAndSingleLineListsAlone)
{
    for(const std::vector<std::string> before :
        {std::vector<std::string>{"v = ['a', 'b'];"},
         std::vector<std::string>{"v = [", "'a'"}})
    {
        Editor editor = Editor::createForTests();
        editor.createNewBuffer();
        editor.currentBuffer->lines = before;
        auto sm = makeMachine(editor, NormalMode{});
        sm.dispatch(keyCode(control::ControlKey::CTRL_T));
        EXPECT_EQ(editor.currentBuffer->lines, before);
    }
}
