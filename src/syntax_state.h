#pragma once

#ifdef UVIM_ENABLE_MARKDOWN_RENDER
#include "file_type.h"
#include <cstddef>
#include <optional>

// State after scanning a line inside a rendered Markdown code block.
struct MarkdownFenceState
{
    char marker = 0;
    std::size_t length = 0;
    std::optional<FileType> language;
    bool inBlockComment = false;
    bool inTomlMultiline = false;
    char tomlQuote = 0;
};
#endif

struct CppMethodScanState
{
    bool inBlockComment = false;
    bool inMethod = false;
    bool pendingMethod = false;
    int braceDepth = 0;
    int methodBraceDepth = 0;
};

struct CppFunctionScanState
{
    bool inBlockComment = false;
    bool inFunction = false;
    bool pendingFunction = false;
    int braceDepth = 0;
    int functionBraceDepth = 0;
};

struct CppParamListScanState
{
    bool inBlockComment = false;
    bool inParamList = false;
    int parenDepth = 0;
};
