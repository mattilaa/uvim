#pragma once

#include "file_type.h"
#include "syntax_state.h"
#include "token_type.h"
#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

class Editor;

class SyntaxHighlighter
{
public:
    explicit SyntaxHighlighter(Editor* editor);

    bool isFileType(FileType type) const;

    template <FileType Type>
    bool isFileType() const
    {
        return isFileType(Type);
    }

    void ensureMlangTokensLoaded() const;
    std::optional<TokenType> lookupMlangTokenType(std::string_view word) const;
    std::string getColorCode(TokenType type) const;
    std::vector<Token> tokenizeLine(
        const std::string& line,
        bool& inBlockComment,
        bool& inTomlMultiline,
        char& tomlQuote,
        bool& inMarkupFence,
        char& markupFenceChar,
        bool inCppMethodContext = false,
        bool inCppFunctionContext = false,
        bool inCppParamListContext = false) const;
    void renderLineWithSyntax(
        std::string& output,
        const std::string& line,
        int start,
        int len,
        int fileRow) const;

    struct MarkdownLineLayout
    {
        int hiddenPrefix = 0;
        int displayIndent = 0;
        std::vector<std::pair<int, int>> hiddenSpans;
        bool hides(int byte) const;
        int hiddenBytes(int start, int end) const;
    };
    MarkdownLineLayout markdownLineLayout(std::string_view line, int fileRow) const;
    enum class MarkdownListEdit
    {
        Enter,
        OpenAbove,
        OpenBelow,
    };
    struct MarkdownListInsert
    {
        std::string prefix;
        int itemRow;
        int insertionRow;
    };
    // On Enter, an empty prefix ends the list. No value uses the ordinary edit.
    std::optional<MarkdownListInsert> markdownListContinuation(
        std::string_view line,
        int fileRow,
        size_t cursor,
        MarkdownListEdit edit = MarkdownListEdit::Enter) const;
    struct MarkdownListOutdent
    {
        int firstRow = 0;
        int cursorColumn = 0;
        std::vector<std::string> lines;
    };
    std::optional<MarkdownListOutdent> markdownListOutdent(
        int fileRow, int cursor) const;
    bool isCppMemberIndexLoaded() const;
    void ensureCppMemberIndexLoaded() const;

private:
    struct LineSyntaxContext
    {
        struct SourceState
        {
            bool blockCommentState = false;
            bool tomlMultilineState = false;
            char tomlQuote = 0;
            bool markupFenceState = false;
            char markupFenceChar = 0;
            bool inCppMethodContext = false;
            bool inCppFunctionContext = false;
            bool inCppParamListContext = false;
        } source;
#ifdef UVIM_ENABLE_MARKDOWN_RENDER
        MarkdownFenceState markdownFence;
#endif
    };

    LineSyntaxContext lineSyntaxContext(int fileRow) const;
    bool rendersMarkdown() const;
#ifdef UVIM_ENABLE_MARKDOWN_RENDER
    void scanMarkdownFence(const std::string& line, MarkdownFenceState& fence)
        const;
    std::vector<Token> tokenizeMarkdownCode(
        const std::string& line,
        MarkdownFenceState& fence) const;
    mutable std::optional<FileType> fencedCodeFileType;
#endif
    Editor* editor;
    mutable bool cppMemberIndexLoaded = false;
    mutable bool cppMemberIndexPending = false;
    static void collectCppMemberIndex(
        const std::filesystem::path& root,
        std::unordered_set<std::string>& cppMemberNames,
        std::unordered_set<std::string>& cppClassNames,
        const std::function<bool()>& cancelled);
    mutable std::unordered_set<std::string> cppMemberNames;
    mutable std::unordered_set<std::string> cppClassNames;
    mutable bool systemIncludeDirsLoaded = false;
    mutable bool systemIncludeDirsPending = false;
    mutable std::unordered_map<std::string, bool> systemIncludeCache;
    mutable std::unordered_set<std::string> systemIncludePending;
    static void collectSystemIncludeDirs(
        std::filesystem::path baseDir,
        std::vector<std::filesystem::path>& systemIncludeDirs,
        const std::function<bool()>& cancelled);
    mutable std::vector<std::filesystem::path> systemIncludeDirs;

    void ensureCppMemberIndex() const;
    void ensureSystemIncludeDirsLoaded() const;
    bool isSystemInclude(std::string_view header) const;
};
