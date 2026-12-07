#include "editor_command_controller.h"
#include "editor.h"
#include "editor_utils.h"
#include "session.h"
#include "substitute_command.h"
#ifndef UVIM_MINIMAL
#include "widgets/command_history_popup.h"
#include "widgets/command_popup.h"
#endif

EditorCommandController::EditorCommandController(Editor& editor)
    : editor(editor)
{
}

std::optional<std::string> EditorCommandController::commandHistoryUp()
{
    return editor.commandHistoryUpImpl();
}

std::optional<std::string> EditorCommandController::commandHistoryDown()
{
    return editor.commandHistoryDownImpl();
}

void EditorCommandController::startCommandPopup()
{
    editor.startCommandPopupImpl();
}

void EditorCommandController::cancelCommandPopup()
{
    editor.cancelCommandPopupImpl();
}

void EditorCommandController::updateCommandPopup(std::string_view query)
{
    editor.updateCommandPopupImpl(query);
}

void EditorCommandController::moveCommandPopupCursor(int delta)
{
    editor.moveCommandPopupCursorImpl(delta);
}

bool EditorCommandController::isCommandPopupActive() const
{
    return editor.isCommandPopupActiveImpl();
}

std::optional<std::string> EditorCommandController::commandPopupSelection()
    const
{
    return editor.commandPopupSelectionImpl();
}

void EditorCommandController::startCommandHistorySearch(std::string_view seed)
{
    editor.startCommandHistorySearchImpl(seed);
}

std::string EditorCommandController::cancelCommandHistorySearch()
{
    return editor.cancelCommandHistorySearchImpl();
}

std::string EditorCommandController::acceptCommandHistorySearch()
{
    return editor.acceptCommandHistorySearchImpl();
}

void EditorCommandController::updateCommandHistorySearchQuery(
    std::string_view query)
{
    editor.updateCommandHistorySearchQueryImpl(query);
}

void EditorCommandController::moveCommandHistorySearchCursor(int delta)
{
    editor.moveCommandHistorySearchCursorImpl(delta);
}

bool EditorCommandController::isCommandHistorySearchActive() const
{
    return editor.isCommandHistorySearchActiveImpl();
}

const std::string& EditorCommandController::commandHistorySearchQuery() const
{
    return editor.commandHistorySearchQueryImpl();
}

void EditorCommandController::drawCommandPopup(std::string& output) const
{
    editor.drawCommandPopupImpl(output);
}

void EditorCommandController::drawCommandHistoryPopup(std::string& output) const
{
    editor.drawCommandHistoryPopupImpl(output);
}

std::vector<std::string> EditorCommandController::getCommandCompletions(
    std::string_view prefix)
{
    return editor.getCommandCompletionsImpl(prefix);
}

std::vector<std::string> EditorCommandController::getCommandCompletions(
    std::string_view prefix,
    Mode mode)
{
    return editor.getCommandCompletionsImpl(prefix, mode);
}

std::vector<std::string> EditorCommandController::getHelpCompletions(
    std::string_view prefix)
{
    return editor.getHelpCompletionsImpl(prefix);
}

std::vector<std::string> EditorCommandController::getSetCompletions(
    std::string_view prefix)
{
    return editor.getSetCompletionsImpl(prefix);
}

std::vector<std::string> EditorCommandController::getPathCompletions(
    std::string_view path)
{
    return editor.getPathCompletionsImpl(path);
}

std::vector<std::string> EditorCommandController::getPathCompletionsRecursive(
    std::string_view path)
{
    return editor.getPathCompletionsRecursiveImpl(path);
}

std::vector<std::string> EditorCommandController::getLocPathCompletions(
    std::string_view path)
{
    return editor.getLocPathCompletionsImpl(path);
}

std::optional<std::string> Editor::commandHistoryUpImpl()
{
    if(commandHistory.empty())
        return std::nullopt;
    if(commandHistoryIndex < 0)
    {
        commandHistoryIndex = static_cast<int>(commandHistory.size() - 1);
    }
    else if(commandHistoryIndex > 0)
    {
        commandHistoryIndex--;
    }
    commandInput = commandHistory[commandHistoryIndex];
    return commandInput;
}

std::optional<std::string> Editor::commandHistoryDownImpl()
{
    if(commandHistory.empty() || commandHistoryIndex < 0)
        return std::nullopt;
    if(commandHistoryIndex < (int)commandHistory.size() - 1)
    {
        commandHistoryIndex++;
        commandInput = commandHistory[commandHistoryIndex];
        return commandInput;
    }

    commandHistoryIndex = -1;
    commandInput.clear();
    return commandInput;
}

void Editor::startCommandPopupImpl()
{
    commandPopupTitle.clear();
    commandPopupEmptyMessage = "No matches";
#ifdef UVIM_MINIMAL
    commandPopupActive = false;
    commandPopupQuery.clear();
    commandPopupFiltered.clear();
    commandPopupCursor = 0;
    commandPopupOffset = 0;
    return;
#else
    commandPopupActive = true;
    commandPopupQuery.clear();
    commandPopupCursor = 0;
    commandPopupOffset = 0;
    commandPopupAll = getCommandCompletions("");
    updateCommandPopup("");
#endif
}

void Editor::cancelCommandPopupImpl()
{
    commandPopupTitle.clear();
    commandPopupEmptyMessage = "No matches";
    commandPopupActive = false;
    commandPopupQuery.clear();
    commandPopupFiltered.clear();
    commandPopupCursor = 0;
    commandPopupOffset = 0;
    needsFullRedraw = true;
}

void Editor::updateCommandPopupImpl(std::string_view query)
{
    if(!commandPopupActive)
        return;

    auto isLineJumpQuery = [](std::string_view q) -> bool
    {
        if(q.empty())
            return false;
        size_t i = 0;
        while(i < q.size() && (q[i] == ' ' || q[i] == '\t'))
            ++i;
        if(i >= q.size())
            return false;
        if(q[i] == '+' || q[i] == '-')
            ++i;
        size_t digitsStart = i;
        while(i < q.size() && q[i] >= '0' && q[i] <= '9')
            ++i;
        return i > digitsStart;
    };

    std::string_view effectiveQuery = query;
    if(effectiveQuery.empty() && !commandBuffer.empty() &&
       commandBuffer.front() == ':')
    {
        effectiveQuery = std::string_view(commandBuffer).substr(1);
    }

    if(command::execution::isSubstituteCommand(effectiveQuery) &&
       effectiveQuery != "s" && effectiveQuery != "substitute")
    {
        cancelCommandPopup();
        return;
    }

    if(isLineJumpQuery(effectiveQuery))
    {
        cancelCommandPopup();
        return;
    }

    commandPopupQuery = std::string(effectiveQuery);
    commandPopupEmptyMessage =
        editor::helper::regexQueryError(commandPopupQuery);
    if(commandPopupEmptyMessage.empty())
        commandPopupEmptyMessage = "No matches";
    commandPopupFiltered.clear();
    commandPopupCursor = 0;
    commandPopupOffset = 0;

    bool isSetQuery = commandPopupQuery.rfind("set", 0) == 0;
    bool isHelpQuery = commandPopupQuery == "help" ||
                       commandPopupQuery.rfind("help ", 0) == 0 ||
                       commandPopupQuery.rfind("h ", 0) == 0;
    constexpr std::string_view rebasePrefix = "git rebase --";
    const bool isRebaseQuery =
        commandPopupQuery.starts_with(rebasePrefix) &&
        commandPopupQuery.substr(rebasePrefix.size()).find(' ') ==
            std::string::npos;
    commandPopupTitle.clear();
    if(isSetQuery)
    {
        commandPopupAll = getSetCompletions("");
    }
    else if(isRebaseQuery)
    {
        commandPopupTitle = "Git rebase";
        commandPopupAll = {
            "git rebase --interactive",
            "git rebase --continue",
            "git rebase --abort",
            "git rebase --skip",
            "git rebase --quit"};
    }
    else if(isHelpQuery)
    {
        std::string cmd = (commandPopupQuery.rfind("h", 0) == 0 &&
                           commandPopupQuery.rfind("help", 0) != 0)
                              ? "h"
                              : "help";
        std::string topicPrefix;
        if(commandPopupQuery.size() > cmd.size() &&
           commandPopupQuery[cmd.size()] == ' ')
        {
            topicPrefix = commandPopupQuery.substr(cmd.size() + 1);
        }
        auto topics = getHelpCompletions(topicPrefix);
        commandPopupEmptyMessage = editor::helper::regexQueryError(topicPrefix);
        if(commandPopupEmptyMessage.empty())
            commandPopupEmptyMessage = "No matches";
        commandPopupAll.clear();
        if(topicPrefix.empty())
            commandPopupAll.push_back(cmd);
        for(const auto& topic : topics)
            commandPopupAll.push_back(cmd + " " + topic);
    }
    else
    {
        commandPopupAll = getCommandCompletions("");
    }

    if(commandPopupQuery.empty())
    {
        for(int i = 0; i < (int)commandPopupAll.size(); ++i)
            commandPopupFiltered.push_back(i);
        needsFullRedraw = true;
        return;
    }

    if(isHelpQuery)
    {
        // Topics have already been ranked against the argument query.
        for(int i = 0; i < (int)commandPopupAll.size(); ++i)
            commandPopupFiltered.push_back(i);
        needsFullRedraw = true;
        return;
    }

    if(isRebaseQuery)
    {
        const std::string option = commandPopupQuery.substr(rebasePrefix.size());
        std::vector<std::pair<int, int>> scored;
        std::vector<int> positions;
        for(int i = 0; i < (int)commandPopupAll.size(); ++i)
        {
            const std::string& candidate = commandPopupAll[i];
            const int score = editor::helper::fuzzyScoreWithPositions(
                option, candidate.substr(rebasePrefix.size()), positions);
            if(score >= 0)
                scored.emplace_back(i, score);
        }
        std::stable_sort(scored.begin(), scored.end(),
                         [](const auto& a, const auto& b)
                         { return a.second > b.second; });
        for(const auto& item : scored)
            commandPopupFiltered.push_back(item.first);
        needsFullRedraw = true;
        return;
    }

    std::vector<std::pair<int, int>> scored;
    std::vector<int> positions;
    scored.reserve(commandPopupAll.size());

    for(int i = 0; i < (int)commandPopupAll.size(); ++i)
    {
        int score = editor::helper::fuzzyScoreWithPositions(
            commandPopupQuery,
            commandPopupAll[i],
            positions);
        if(score >= 0)
            scored.emplace_back(i, score);
    }

    std::stable_sort(
        scored.begin(),
        scored.end(),
        [](const std::pair<int, int>& left, const std::pair<int, int>& right)
        {
            if(left.second != right.second)
                return left.second > right.second;
            return left.first < right.first;
        });

    for(const auto& entry : scored)
        commandPopupFiltered.push_back(entry.first);

    needsFullRedraw = true;
}

void Editor::moveCommandPopupCursorImpl(int delta)
{
    if(!commandPopupActive || commandPopupFiltered.empty())
        return;

    int next = commandPopupCursor + delta;
    if(next < 0)
        next = 0;
    if(next >= (int)commandPopupFiltered.size())
        next = (int)commandPopupFiltered.size() - 1;
    commandPopupCursor = next;

    const int window = std::min(8, (int)commandPopupFiltered.size());
    if(commandPopupCursor < commandPopupOffset)
        commandPopupOffset = commandPopupCursor;
    else if(commandPopupCursor >= commandPopupOffset + window)
        commandPopupOffset = commandPopupCursor - window + 1;

    needsFullRedraw = true;
}

bool Editor::isCommandPopupActiveImpl() const
{
    return commandPopupActive;
}

std::optional<std::string> Editor::commandPopupSelectionImpl() const
{
    if(!commandPopupActive || commandPopupFiltered.empty())
        return std::nullopt;
    int idx = commandPopupFiltered[commandPopupCursor];
    if(idx < 0 || idx >= (int)commandPopupAll.size())
        return std::nullopt;
    return commandPopupAll[idx];
}

void Editor::startCommandHistorySearchImpl(std::string_view seed)
{
    commandHistorySearchActive = true;
    commandHistorySearchOriginal = std::string(seed);
    commandHistorySearchQueryValue = std::string(seed);
    commandHistorySearchCursor = 0;
    commandHistorySearchOffset = 0;
    updateCommandHistorySearchQuery(commandHistorySearchQueryValue);
}

std::string Editor::cancelCommandHistorySearchImpl()
{
    std::string restored = commandHistorySearchOriginal;
    commandHistorySearchActive = false;
    commandHistorySearchQueryValue.clear();
    commandHistorySearchOriginal.clear();
    commandHistorySearchMatches.clear();
    commandHistorySearchCursor = 0;
    commandHistorySearchOffset = 0;
    needsFullRedraw = true;
    return restored;
}

std::string Editor::acceptCommandHistorySearchImpl()
{
    std::string selected;
    if(!commandHistorySearchMatches.empty() &&
       commandHistorySearchCursor >= 0 &&
       commandHistorySearchCursor < (int)commandHistorySearchMatches.size())
    {
        int idx = commandHistorySearchMatches[commandHistorySearchCursor];
        if(idx >= 0 && idx < (int)commandHistory.size())
            selected = commandHistory[idx];
    }
    if(selected.empty())
        selected = commandHistorySearchQueryValue;

    commandHistorySearchActive = false;
    commandHistorySearchQueryValue.clear();
    commandHistorySearchOriginal.clear();
    commandHistorySearchMatches.clear();
    commandHistorySearchCursor = 0;
    commandHistorySearchOffset = 0;
    needsFullRedraw = true;
    return selected;
}

void Editor::updateCommandHistorySearchQueryImpl(std::string_view query)
{
    commandHistorySearchQueryValue = std::string(query);
    commandHistorySearchMatches.clear();
    commandHistorySearchCursor = 0;
    commandHistorySearchOffset = 0;

    if(commandHistory.empty())
    {
        needsFullRedraw = true;
        return;
    }

    if(commandHistorySearchQueryValue.empty())
    {
        for(int i = (int)commandHistory.size() - 1; i >= 0; --i)
            commandHistorySearchMatches.push_back(i);
        needsFullRedraw = true;
        return;
    }

    std::vector<std::pair<int, int>> scored;
    scored.reserve(commandHistory.size());
    std::vector<int> positions;

    for(int i = 0; i < (int)commandHistory.size(); ++i)
    {
        int score = editor::helper::fuzzyScoreWithPositions(
            commandHistorySearchQueryValue,
            commandHistory[i],
            positions);
        if(score >= 0)
            scored.emplace_back(i, score);
    }

    if(!scored.empty())
    {
        std::stable_sort(
            scored.begin(),
            scored.end(),
            [](const std::pair<int, int>& left,
               const std::pair<int, int>& right)
            {
                if(left.second != right.second)
                    return left.second > right.second;
                return left.first > right.first;
            });
        for(const auto& entry : scored)
            commandHistorySearchMatches.push_back(entry.first);
    }

    needsFullRedraw = true;
}

void Editor::moveCommandHistorySearchCursorImpl(int delta)
{
    if(!commandHistorySearchActive || commandHistorySearchMatches.empty())
        return;
    int next = commandHistorySearchCursor + delta;
    if(next < 0)
        next = 0;
    if(next >= (int)commandHistorySearchMatches.size())
        next = (int)commandHistorySearchMatches.size() - 1;
    commandHistorySearchCursor = next;

    const int window = std::min(8, (int)commandHistorySearchMatches.size());
    if(commandHistorySearchCursor < commandHistorySearchOffset)
        commandHistorySearchOffset = commandHistorySearchCursor;
    else if(commandHistorySearchCursor >= commandHistorySearchOffset + window)
        commandHistorySearchOffset = commandHistorySearchCursor - window + 1;

    needsFullRedraw = true;
}

bool Editor::isCommandHistorySearchActiveImpl() const
{
    return commandHistorySearchActive;
}

const std::string& Editor::commandHistorySearchQueryImpl() const
{
    return commandHistorySearchQueryValue;
}

void Editor::drawCommandPopupImpl(std::string& output) const
{
#ifdef UVIM_MINIMAL
    (void)output;
    return;
#else
    if(!commandPopupActive)
        return;
    if(commandHistorySearchActive)
        return;

    auto isLineJumpQuery = [](std::string_view q) -> bool
    {
        if(q.empty())
            return false;
        size_t i = 0;
        while(i < q.size() && (q[i] == ' ' || q[i] == '\t'))
            ++i;
        if(i >= q.size())
            return false;
        if(q[i] == '+' || q[i] == '-')
            ++i;
        size_t digitsStart = i;
        while(i < q.size() && q[i] >= '0' && q[i] <= '9')
            ++i;
        return i > digitsStart;
    };

    if(currentMode == COMMAND && !commandBuffer.empty() &&
       commandBuffer.front() == ':')
    {
        std::string_view q(commandBuffer);
        q.remove_prefix(1);
        if(isLineJumpQuery(q))
            return;
    }

    widgets::CommandPopupView view{
        .frame =
            {.theme = theme,
             .screenRows = screenRows,
             .screenCols = screenCols},
        .entries = commandPopupAll,
        .filtered = commandPopupFiltered,
        .offset = commandPopupOffset,
        .cursor = commandPopupCursor,
        .title = commandPopupTitle,
        .emptyMessage = commandPopupEmptyMessage,
    };
    widgets::drawCommandPopup(output, view);
#endif
}

void Editor::drawCommandHistoryPopupImpl(std::string& output) const
{
#ifdef UVIM_MINIMAL
    (void)output;
    return;
#else
    if(!commandHistorySearchActive)
        return;
    widgets::CommandHistoryPopupView view{
        .frame =
            {.theme = theme,
             .screenRows = screenRows,
             .screenCols = screenCols},
        .history = commandHistory,
        .matches = commandHistorySearchMatches,
        .offset = commandHistorySearchOffset,
        .cursor = commandHistorySearchCursor,
    };
    widgets::drawCommandHistoryPopup(output, view);
#endif
}

std::vector<std::string> Editor::getCommandCompletionsImpl(
    std::string_view prefix)
{
    return getCommandCompletions(prefix, currentMode);
}

std::vector<std::string> Editor::getCommandCompletionsImpl(
    std::string_view prefix,
    Mode mode)
{
    // Commands that require an argument include a trailing space so
    // selecting a completion leaves the prompt ready for the argument.
    static const std::vector<std::string> baseCommands = {
        "w",
        "w ",
        "q",
        "q!",
        "qa",
        "qall",
        "qa!",
        "qall!",
        "wq",
        "x",
        "qw",
        "qw!",
        "wa",
        "wall",
        "wa!",
        "wqa",
        "wqall",
        "wqa!",
        "wqall!",
        "xa",
        "e ",
        "edit ",
        "e%",
        "edit%",
        "e!%",
        "edit!%",
#ifdef UVIM_ENABLE_HEX_EDITOR
        "hex",
        "bin",
#endif
        "enew",
        "bn",
        "bnext",
        "bp",
        "bprev",
        "bprevious",
        "bd",
        "bd!",
        "bdelete",
        "b ",
        "buffer ",
        "ls",
        "buffers",
        "vs",
        "hs",
        "sc",
#ifdef UVIM_ENABLE_BROWSER_TOOLS
        "se",
        "ve",
        "functions",
#endif
#ifdef UVIM_ENABLE_DEBUGGER
        "dbgrun",
        "dbgattach",
#endif
        "tabnew",
        "tabe ",
        "tabn",
        "tabnext",
        "tabp",
        "tabprev",
        "set",
        "ss",
        "gs",
        "s/",
        "%s/",
        "%%s/",
        "substitute/",
#ifdef UVIM_ENABLE_FORMATTERS
        "format",
        "fmt",
#endif
#ifdef UVIM_ENABLE_AUXILIARY_VIEWS
        "lspinfo",
        "toolinfo",
        "tasks",
        "palette",
#endif
#ifdef UVIM_ENABLE_ASM_VIEW
        "asm",
        "asm .",
#endif
#ifdef UVIM_ENABLE_ASM_DOCS
        "emitasm",
        "emitasm --raw",
#endif
#ifdef UVIM_ENABLE_AUXILIARY_VIEWS
        "emoji",
        "em",
        "glyphselect",
#endif
#ifdef UVIM_ENABLE_COLOR_TOOLS
        "ansitools",
        "colorpicker",
        "colorselect",
#endif
#ifdef UVIM_ENABLE_AUXILIARY_VIEWS
        "help",
        "h",
#endif
        "cd",
        "cdr",
        "pwd",
#ifdef UVIM_ENABLE_AUXILIARY_VIEWS
        "loc",
        "loc!",
        "loc%",
        "loctotal",
#endif
#ifdef UVIM_ENABLE_SEARCH_TOOLS
        "rfs",
#endif
#ifdef UVIM_ENABLE_GIT_TOOLS
        "git add",
        "git blame",
        "git stage",
        "git status",
        "git log",
        "git rebase",
        "git push",
        "git prettylog",
        "git diff",
        "showchanges",
        "git commit",
        "git fixup",
        "git stash",
        "git stash pop",
#endif
    };

    auto hasCommand = [](const std::vector<std::string>& list,
                         const std::string& value) -> bool
    { return std::find(list.begin(), list.end(), value) != list.end(); };

    const auto* activeList = &baseCommands;
#ifdef UVIM_ENABLE_SESSIONS
    if(session::detachClient)
    {
        static const auto sessionCommands = []
        {
            auto commands = baseCommands;
            commands.emplace_back("detach");
            return commands;
        }();
        activeList = &sessionCommands;
    }
#endif
    std::vector<std::string> fileBrowserCommands;
    if(mode == FILE_BROWSER)
    {
        fileBrowserCommands = *activeList;
        const std::vector<std::string> extras = {
            "delete",
            "d",
            "rm",
            "rename",
            "r",
            "mv",
            "mkdir",
            "md",
            "touch",
            "new",
            "run ",
            "?",
        };
        for(const auto& extra : extras)
        {
            if(!hasCommand(fileBrowserCommands, extra))
                fileBrowserCommands.push_back(extra);
        }

        const std::vector<std::string> notApplicable =
            {"wq", "x", "se", "ve", "sc"};
        fileBrowserCommands.erase(
            std::remove_if(
                fileBrowserCommands.begin(),
                fileBrowserCommands.end(),
                [&](const std::string& cmd)
                {
                    return std::find(
                               notApplicable.begin(),
                               notApplicable.end(),
                               cmd) != notApplicable.end();
                }),
            fileBrowserCommands.end());

        activeList = &fileBrowserCommands;
    }

    return editor::helper::fuzzyCompletions(*activeList, prefix);
}

std::vector<std::string> Editor::getHelpCompletionsImpl(std::string_view prefix)
{
    static const std::vector<std::string> topics =
        {"commands",
         "modes",
         "navigation",
         "editing",
         "files",
#ifdef UVIM_ENABLE_HEX_EDITOR
         "hex",
         "bin",
#endif
         "filebrowser",
         "run",
         "buffers",
         "windows",
         "search",
         "regex",
         "clipboard",
         "git",
         "ga",
         "gb",
         "gbb",
         "gbl",
         "gj",
         "gbv",
         "gs",
#ifdef UVIM_ENABLE_ASM_VIEW
         "asm",
#endif
         "emitasm",
         "lsp",
         "diagnostics",
         "logging",
         "help",
         "keys",
         "palette",
#ifdef UVIM_ENABLE_MARKDOWN_RENDER
         "markdown",
#endif
         "functions"
#ifdef UVIM_ENABLE_DEBUGGER
         ,
         "dbgrun",
         "dbgattach"
#endif
        };

    return editor::helper::fuzzyCompletions(topics, prefix);
}

std::vector<std::string> Editor::getSetCompletionsImpl(std::string_view prefix)
{
    static const std::vector<std::string> options = {
        "set autobraces",
        "set noautobraces",
        "set autobraces?",
        "set autobraces=",
        "set autoquotes",
        "set noautoquotes",
        "set autoquotes?",
        "set autoquotes=",
        "set autobracesinstrings",
        "set noautobracesinstrings",
        "set autobracesinstrings?",
        "set autobracesinstrings=",
        "set splitbraces",
        "set nosplitbraces",
        "set splitbraces?",
        "set splitbraces=",
        "set splitbraces=true",
        "set splitbraces=false",
        "set autobrackets",
        "set noautobrackets",
        "set autobrackets?",
        "set autobrackets=",
        "set autobrackets=true",
        "set autobrackets=false",
        "set splitbrackets",
        "set nosplitbrackets",
        "set splitbrackets?",
        "set splitbrackets=",
        "set splitbrackets=true",
        "set splitbrackets=false",
        "set continuationindent",
        "set nocontinuationindent",
        "set continuationindent?",
        "set continuationindent=",
        "set continuationindent=true",
        "set continuationindent=false",
        "set asmdimunmapped",
        "set noasmdimunmapped",
        "set asmdimunmapped?",
        "set asmdimunmapped=true",
        "set asmdimunmapped=false",
        "set asmdocsapi",
        "set noasmdocsapi",
        "set asmdocsapi?",
        "set asmdocsapi=true",
        "set asmdocsapi=false",
        "set collectionindentwidth?",
        "set collectionindentwidth=",
        "set collectionindentwidth=0",
        "set collectionindentwidth=2",
        "set collectionindentwidth=4",
        "set collectionindentkey?",
        "set collectionindentkey=ctrl-t",
        "set collectionindentkey=ctrl-y",
        "set collectionindentkey=off",
        "set autocomplete",
        "set noautocomplete",
        "set autocomplete?",
        "set autocomplete=",
        "set completionautoparens",
        "set nocompletionautoparens",
        "set completionautoparens?",
        "set completionautoparens=",
        "set showtabs",
        "set noshowtabs",
        "set showtabs?",
        "set showtabs=",
        "set tabnumbers",
        "set notabnumbers",
        "set tabnumbers?",
        "set tabnumbers=",
        "set tabspaces?",
        "set tabspaces=",
        "set tabspaces=2",
        "set tabspaces=4",
        "set tabspaces=8",
        "set tabspaces=1",
        "set tabspaces=3",
        "set tabspaces=5",
        "set tabspaces=6",
        "set tabspaces=7",
        "set tabspaces=9",
        "set tabspaces=10",
        "set tabspaces=12",
        "set tabspaces=16",
        "set commenttogglepartial",
        "set nocommenttogglepartial",
        "set commenttogglepartial?",
        "set gdcenter",
        "set nogdcenter",
        "set gdcenter?",
        "set gdcenter=",
        "set formatoninsertleave",
        "set noformatoninsertleave",
        "set formatoninsertleave?",
        "set formatonsave",
        "set noformatonsave",
        "set formatonsave?",
        "set formatonsave=",
        "set autodetectlsps",
        "set noautodetectlsps",
        "set autodetectlsps?",
        "set autodetectlsps=",
        "set emitlsp",
        "set noemitlsp",
        "set emitlsp?",
        "set emitlsp=",
#ifdef UVIM_ENABLE_MARKDOWN_RENDER
        "set markdownrender",
        "set nomarkdownrender",
        "set markdownrender?",
        "set markdownrender=",
#endif
        "set filebrowser.fuzzy",
        "set nofilebrowser.fuzzy",
        "set filebrowser.fuzzy?",
        "set filebrowser.fuzzy=",
        "set searchcontrast?",
        "set searchcontrast=",
        "set searchcontrast=100",
        "set searchcontrast+=10",
        "set searchcontrast-=10",
#ifdef UVIM_ENABLE_RG_CACHE
        "set rgcache",
        "set norgcache",
        "set rgcache?",
        "set rgcache=",
        "set rgupdate?",
        "set rgupdate=",
        "set rgupdate=300",
#endif
        "set status.lspgap",
        "set status.lspgap?",
        "set status.lspgap=",
        "set commandline.messageprefix",
        "set nocommandline.messageprefix",
        "set commandline.messageprefix?",
        "set commandline.messageprefix=",
        "set formatondoubleesctimeoutms?",
        "set formatondoubleesctimeoutms=",
        "set gitdefaultcolors?",
        "set enablegitdefaultcolors",
        "set disablegitdefaultcolors",
        "set iskitty?",
        "set iskitty=true",
        "set iskitty=false",
        "set gitignore?",
        "set gitignore",
        "set nogitignore",
        "set gitblameinfo?",
        "set gitblameinfo",
        "set nogitblameinfo",
        "set gitignore=",
        "set syntax.cpp.highlight_system_includes",
        "set nosyntax.cpp.highlight_system_includes",
        "set syntax.cpp.highlight_system_includes?",
        "set syntax.cpp.highlight_param_types",
        "set nosyntax.cpp.highlight_param_types",
        "set syntax.cpp.highlight_param_types?",
        "set syntax.cpp.locals_color",
        "set syntax.cpp.locals_color?",
        "set syntax.cpp.locals_color=normal",
        "set syntax.cpp.locals_color=keyword",
        "set syntax.cpp.locals_color=type",
        "set syntax.cpp.locals_color=string",
        "set syntax.cpp.locals_color=char",
        "set syntax.cpp.locals_color=comment",
        "set syntax.cpp.locals_color=preprocessor",
        "set syntax.cpp.locals_color=number",
        "set syntax.cpp.locals_color=operator",
        "set syntax.cpp.locals_color=function",
        "set syntax.cpp.locals_color=member",
        "set syntax.cpp.member_color",
        "set syntax.cpp.member_color?",
        "set syntax.cpp.member_color=normal",
        "set syntax.cpp.member_color=keyword",
        "set syntax.cpp.member_color=type",
        "set syntax.cpp.member_color=string",
        "set syntax.cpp.member_color=char",
        "set syntax.cpp.member_color=comment",
        "set syntax.cpp.member_color=preprocessor",
        "set syntax.cpp.member_color=number",
        "set syntax.cpp.member_color=operator",
        "set syntax.cpp.member_color=function",
        "set syntax.cpp.member_color=member",
        "set syntax.cpp.semantic_tokens",
        "set nosyntax.cpp.semantic_tokens",
        "set syntax.cpp.semantic_tokens?",
        "set syntax.mlang.semantic_tokens",
        "set nosyntax.mlang.semantic_tokens",
        "set syntax.mlang.semantic_tokens?",
        "set syntax.mlang.highlight_types",
        "set nosyntax.mlang.highlight_types",
        "set syntax.mlang.highlight_types?",
        "set syntax.mlang.highlight_builtin_docs",
        "set nosyntax.mlang.highlight_builtin_docs",
        "set syntax.mlang.highlight_builtin_docs?",
        "set python.formatter?",
        "set python.formatter=ruff",
        "set python.formatter=black",
        "set pyfmt=ruff",
        "set pyfmt=black",
        "set pyfmt?",
        "set utf8",
        "set noutf8",
        "set utf8?",
        "set utf8=",
    };

    return editor::helper::fuzzyCompletions(options, prefix);
}

std::vector<std::string> Editor::getPathCompletionsImpl(std::string_view path)
{
    return ::editor::helper::getPathCompletions(path);
}

std::vector<std::string> Editor::getPathCompletionsRecursiveImpl(
    std::string_view path)
{
    return ::editor::helper::getRecursivePathCompletions(
        path,
        respectGitignore);
}

std::vector<std::string> Editor::getLocPathCompletionsImpl(
    std::string_view path)
{
    return ::editor::helper::getLocPathCompletions(path, respectGitignore);
}
