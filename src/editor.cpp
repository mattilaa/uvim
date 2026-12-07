#include <iostream>
#include "editor.h"
#include "ascii.h"
#include "config_parser.h"
#include "constants.h"
#include "cpp_navigation_utilities.h"
#include "csharp_lsp.h"
#include "editor_buffer_controller.h"
#include "editor_command_controller.h"
#include "editor_cursor_controller.h"
#include "editor_definition_controller.h"
#include "editor_drawing_controller.h"
#include "editor_editing_controller.h"
#include "editor_execution_command_helpers.h"
#include "editor_file_controller.h"
#include "editor_file_type_controller.h"
#include "editor_git_controller.h"
#include "editor_indent_controller.h"
#include "editor_lsp_controller.h"
#include "editor_mode_controller.h"
#include "editor_operator_controller.h"
#include "editor_path_utilities.h"
#include "editor_references_controller.h"
#include "editor_settings_controller.h"
#include "editor_split_controller.h"
#include "editor_utils.h"
#include "editor_visual_controller.h"
#include "enablelog.h"
#include "formatter.h"
#include "gitignore.h"
#include "mlang_utilities.h"
#include "mode_state_machine.h"
#include "process_pipe.h"
#include "robot_utilities.h"
#include "session.h"
#include "stdlib_goto.h"
#include "symbol_popup_utilities.h"
#include "syntax_highlighter.h"
#include "terminal.h"
#include "text_utils.h"
#include "widgets/command_history_popup.h"
#include "widgets/command_popup.h"
using namespace editor::statemachine;
#ifdef UVIM_ENABLE_CLANGD_LSP
#include "lsp_client.h"
#endif
#include "os_compat.h"
#include <algorithm>
#include <cctype>
#include <chrono>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <memory>
#include <mutex>
#include <optional>
#include <sstream>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#ifdef UVIM_ENABLE_CLANGD_LSP
static int utf16ToUtf8ByteOffset(const std::string& line, int utf16Offset);
#endif

namespace fs = std::filesystem;

#ifdef UVIM_ENABLE_CLANGD_LSP
template <FileType... Types, typename EnableFn>
void ensure_lsp_for_file_type(
    Editor& editor,
    bool enabled,
    const std::string& path,
    const std::vector<std::string>& args,
    EnableFn&& enableFn)
{
    if(enabled || !((editor.isFileType<Types>()) || ...))
        return;

    enableFn(true, path, args);
}
#endif

using editor::config::parseTomlMap;
using editor::helper::ascii_lower;
using editor::helper::collect_js_ts_imports;
using editor::helper::collectLocFiles;
using editor::helper::css_import_path_under_cursor;
using editor::helper::expand_tsconfig_paths;
using editor::helper::expandTildePath;
using editor::helper::extract_html_stylesheets;
using editor::helper::extract_js_ts_module_specifier;
using editor::helper::find_css_selector_in_file;
using editor::helper::find_js_ts_def_in_file;
using editor::helper::find_python_def_in_file;
using editor::helper::find_robot_keyword_in_file;
using editor::helper::find_ts_member_in_type;
using editor::helper::find_ts_type_definition;
using editor::helper::find_ts_type_for_identifier;
using editor::helper::find_word_pos;
using editor::helper::fuzzyScore;
using editor::helper::getLocPathCompletions;
using editor::helper::getPathCompletions;
using editor::helper::getRecursivePathCompletions;
using editor::helper::hash_lines;
using editor::helper::html_path_under_cursor;
using editor::helper::infer_ts_type_from_array_method_line;
using editor::helper::is_skip_dir;
using editor::helper::js_ts_decl_line;
using editor::helper::load_json_file;
using editor::helper::load_tsconfig_paths;
using editor::helper::locCommentRulesForPath;
using editor::helper::locCountInFile;
using editor::helper::locCountInLines;
using editor::helper::locIsTextFile;
using editor::helper::longestCommonPrefix;
using editor::helper::parse_int;
using editor::helper::parse_token_type;
using editor::helper::parse_ts_type_name;
using editor::helper::python_def_line;
using editor::helper::resolve_js_ts_from_dir;
using editor::helper::resolve_js_ts_module;
using editor::helper::resolve_js_ts_module_path;
using editor::helper::resolve_node_module;
using editor::helper::robot_first_cell;
using editor::helper::robot_is_keyword_def;
using editor::helper::robot_keyword_section;
using editor::helper::robot_section_header;
using editor::helper::split_csv;
using editor::helper::token_type_name;
using editor::helper::trim_ascii_ws;
using editor::helper::trim_view;
using editor::helper::TsConfigPaths;

namespace
{
constexpr uintmax_t kColdOpenCacheMaxFileSize = 8ull * 1024ull * 1024ull;

std::string coldOpenCacheKeyForPath(const fs::path& requestedPath)
{
    fs::path normalized = requestedPath.lexically_normal();
    std::string path = normalized.string();
    try
    {
        path = fs::canonical(requestedPath).string();
    }
    catch(...)
    {
        std::error_code ec;
        fs::path absolutePath = fs::absolute(requestedPath, ec);
        if(!ec)
            path = absolutePath.lexically_normal().string();
    }
    return path;
}

long long fileTimeCount(const fs::file_time_type& time)
{
    return static_cast<long long>(time.time_since_epoch().count());
}

} // namespace

#if defined(UVIM_TERMINAL_POSIX)
static volatile sig_atomic_t g_pending_resize = 0;

static void handle_sigwinch(int)
{
    g_pending_resize = 1;
}
#endif

void Editor::setIsKitty(bool value)
{
    isKitty = value;
    Terminal::setAltChords(!value);
    needsFullRedraw = true;
}

Editor::Editor(
    bool skipInitialBuffer,
    const std::string& configPath,
    const std::string& themePath)
{
    needsFullRedraw.bind(this);
    Terminal::enableRawMode();
    Terminal::getWindowSize(screenRows, screenCols);
    screenRows -= 2; // Status bar and message bar
    theme = Theme::defaults();
    this->configPath = configPath;
    robotKeywordSet = RobotUtilities::defaultKeywords();
    robotCustomKeywordSet = RobotUtilities::defaultCustomKeywords();
    robotSettingSet = RobotUtilities::defaultSettings();
    mlangTokenCache = std::make_shared<MlangTokenCache>();
    commandPrompt = std::make_shared<CommandPrompt>();
    setIsKitty(Terminal::detectKittyKeyboard());
    if(!configPath.empty())
    {
        std::ifstream in(configPath);
        if(in.is_open())
        {
            std::ostringstream buf;
            buf << in.rdbuf();
            auto values = parseTomlMap(buf.str());
            std::string resolvedThemePath = themePath;
            if(resolvedThemePath.empty())
            {
                auto itThemeFile = values.find("theme.file");
                if(itThemeFile == values.end())
                    itThemeFile = values.find("theme.path");
                if(itThemeFile != values.end())
                    resolvedThemePath = itThemeFile->second;
                auto itThemeName = values.find("theme.name");
                if(resolvedThemePath.empty() && itThemeName != values.end())
                {
                    std::string name = itThemeName->second;
                    if(!name.empty())
                    {
                        bool hasExt = name.size() >= 5 &&
                                      name.rfind(".toml") == name.size() - 5;
                        if(!hasExt)
                            name += ".toml";
                        std::string dir =
                            EditorPathUtilities::defaultThemeDir();
                        if(!dir.empty())
                            resolvedThemePath = dir + "/" + name;
                    }
                }
            }
            if(!resolvedThemePath.empty())
            {
                if(!theme.loadFromFile(resolvedThemePath))
                {
                    std::cerr << "theme: failed to load " << resolvedThemePath
                              << "\n";
                }
            }
            theme.loadFromFile(configPath);
            auto it = values.find("editor.tabspaces");
            if(it == values.end())
                it = values.find("settings.tabspaces");
            if(it == values.end())
                it = values.find("tabspaces");
            if(it != values.end())
            {
                try
                {
                    int v = std::stoi(it->second);
                    if(v >= 1 && v <= 16)
                        tabSpaces = v;
                }
                catch(...)
                {
                }
            }
            auto itb = values.find("editor.autobraces");
            if(itb == values.end())
                itb = values.find("settings.autobraces");
            if(itb == values.end())
                itb = values.find("autobraces");
            if(itb != values.end())
            {
                std::string v = itb->second;
                if(v == "true" || v == "1" || v == "on")
                    autoBraces = true;
                else if(v == "false" || v == "0" || v == "off")
                    autoBraces = false;
            }
            auto itq = values.find("editor.autoquotes");
            if(itq == values.end())
                itq = values.find("settings.autoquotes");
            if(itq == values.end())
                itq = values.find("autoquotes");
            if(itq != values.end())
            {
                std::string v = itq->second;
                if(v == "true" || v == "1" || v == "on")
                    autoQuotes = true;
                else if(v == "false" || v == "0" || v == "off")
                    autoQuotes = false;
            }
            auto itbs = values.find("editor.autobracesinstrings");
            if(itbs == values.end())
                itbs = values.find("settings.autobracesinstrings");
            if(itbs == values.end())
                itbs = values.find("autobracesinstrings");
            if(itbs != values.end())
            {
                std::string v = itbs->second;
                if(v == "true" || v == "1" || v == "on")
                    autoBracesInStrings = true;
                else if(v == "false" || v == "0" || v == "off")
                    autoBracesInStrings = false;
            }
            auto itsb = values.find("editor.splitbraces");
            if(itsb == values.end())
                itsb = values.find("settings.splitbraces");
            if(itsb == values.end())
                itsb = values.find("splitbraces");
            if(itsb != values.end())
            {
                std::string v = itsb->second;
                if(v == "true" || v == "1" || v == "on")
                    splitBraces = true;
                else if(v == "false" || v == "0" || v == "off")
                    splitBraces = false;
            }
            auto itab = values.find("editor.autobrackets");
            if(itab == values.end())
                itab = values.find("settings.autobrackets");
            if(itab == values.end())
                itab = values.find("autobrackets");
            if(itab != values.end())
            {
                std::string v = itab->second;
                if(v == "true" || v == "1" || v == "on")
                    autoBrackets = true;
                else if(v == "false" || v == "0" || v == "off")
                    autoBrackets = false;
            }
            auto itsq = values.find("editor.splitbrackets");
            if(itsq == values.end())
                itsq = values.find("settings.splitbrackets");
            if(itsq == values.end())
                itsq = values.find("splitbrackets");
            if(itsq != values.end())
            {
                std::string v = itsq->second;
                if(v == "true" || v == "1" || v == "on")
                    splitBrackets = true;
                else if(v == "false" || v == "0" || v == "off")
                    splitBrackets = false;
            }
            auto continuationSetting = values.find("editor.continuationindent");
            if(continuationSetting == values.end())
                continuationSetting =
                    values.find("settings.continuationindent");
            if(continuationSetting == values.end())
                continuationSetting = values.find("continuationindent");
            if(continuationSetting != values.end())
            {
                std::string v = continuationSetting->second;
                if(v == "true" || v == "1" || v == "on")
                    continuationIndent = true;
                else if(v == "false" || v == "0" || v == "off")
                    continuationIndent = false;
            }
            auto asmDimSetting = values.find("editor.asmdimunmapped");
            if(asmDimSetting == values.end())
                asmDimSetting = values.find("settings.asmdimunmapped");
            if(asmDimSetting == values.end())
                asmDimSetting = values.find("asmdimunmapped");
            if(asmDimSetting != values.end())
            {
                std::string v = asmDimSetting->second;
                if(v == "true" || v == "1" || v == "on")
                    asmDimUnmapped = true;
                else if(v == "false" || v == "0" || v == "off")
                    asmDimUnmapped = false;
            }
            auto asmDocsApiSetting = values.find("editor.asmdocsapi");
            if(asmDocsApiSetting == values.end())
                asmDocsApiSetting = values.find("settings.asmdocsapi");
            if(asmDocsApiSetting == values.end())
                asmDocsApiSetting = values.find("asmdocsapi");
            if(asmDocsApiSetting != values.end())
            {
                std::string v = asmDocsApiSetting->second;
                if(v == "true" || v == "1" || v == "on")
                    asmDocsApi = true;
                else if(v == "false" || v == "0" || v == "off")
                    asmDocsApi = false;
            }
            const std::string previousStatus = statusMessage;
            for(const char* option :
                {"collectionindentkey", "collectionindentwidth"})
            {
                auto setting = values.find(std::string("editor.") + option);
                if(setting == values.end())
                    setting = values.find(std::string("settings.") + option);
                if(setting == values.end())
                    setting = values.find(option);
                if(setting != values.end())
                    handleSetCommandImpl(
                        std::string("set ") + option + "=" + setting->second);
            }
            statusMessage = previousStatus;
            auto ittg = values.find("editor.autotags");
            if(ittg == values.end())
                ittg = values.find("settings.autotags");
            if(ittg == values.end())
                ittg = values.find("autotags");
            if(ittg != values.end())
            {
                std::string v = ittg->second;
                if(v == "true" || v == "1" || v == "on")
                    autoTags = true;
                else if(v == "false" || v == "0" || v == "off")
                    autoTags = false;
            }
            auto itc = values.find("editor.autocomplete");
            if(itc == values.end())
                itc = values.find("settings.autocomplete");
            if(itc == values.end())
                itc = values.find("autocomplete");
            if(itc != values.end())
            {
                std::string v = itc->second;
                if(v == "true" || v == "1" || v == "on")
                    autoCompletion = true;
                else if(v == "false" || v == "0" || v == "off")
                    autoCompletion = false;
            }
            auto itcap = values.find("editor.completionautoparens");
            if(itcap == values.end())
                itcap = values.find("settings.completionautoparens");
            if(itcap == values.end())
                itcap = values.find("completionautoparens");
            if(itcap != values.end())
            {
                std::string v = itcap->second;
                if(v == "true" || v == "1" || v == "on")
                    completionAutoParens = true;
                else if(v == "false" || v == "0" || v == "off")
                    completionAutoParens = false;
            }
            auto itsc = values.find("editor.usesystemclipboard");
            if(itsc == values.end())
                itsc = values.find("settings.usesystemclipboard");
            if(itsc == values.end())
                itsc = values.find("usesystemclipboard");
            if(itsc != values.end())
            {
                std::string v = itsc->second;
                if(v == "true" || v == "1" || v == "on")
                    useSystemClipboard = true;
                else if(v == "false" || v == "0" || v == "off")
                    useSystemClipboard = false;
            }
            auto itutf = values.find("editor.utf8");
            if(itutf == values.end())
                itutf = values.find("settings.utf8");
            if(itutf == values.end())
                itutf = values.find("utf8");
            if(itutf != values.end())
            {
                std::string v = itutf->second;
                if(v == "true" || v == "1" || v == "on")
                    utf8Mode = true;
                else if(v == "false" || v == "0" || v == "off")
                    utf8Mode = false;
            }
            auto itt = values.find("editor.showtabs");
            if(itt == values.end())
                itt = values.find("settings.showtabs");
            if(itt == values.end())
                itt = values.find("showtabs");
            if(itt != values.end())
            {
                std::string v = itt->second;
                if(v == "true" || v == "1" || v == "on")
                    showTabs = true;
                else if(v == "false" || v == "0" || v == "off")
                    showTabs = false;
            }
            auto ittn = values.find("editor.tabnumbers");
            if(ittn == values.end())
                ittn = values.find("settings.tabnumbers");
            if(ittn == values.end())
                ittn = values.find("tabnumbers");
            if(ittn != values.end())
            {
                std::string v = ittn->second;
                if(v == "true" || v == "1" || v == "on")
                    showTabNumbers = true;
                else if(v == "false" || v == "0" || v == "off")
                    showTabNumbers = false;
            }
            auto itrn = values.find("editor.relativenumber");
            if(itrn == values.end())
                itrn = values.find("settings.relativenumber");
            if(itrn == values.end())
                itrn = values.find("relativenumber");
            if(itrn != values.end())
            {
                std::string v = itrn->second;
                if(v == "true" || v == "1" || v == "on")
                    showRelativeLineNumbers = true;
                else if(v == "false" || v == "0" || v == "off")
                    showRelativeLineNumbers = false;
            }
            auto itgc = values.find("editor.gitdefaultcolors");
            if(itgc == values.end())
                itgc = values.find("settings.gitdefaultcolors");
            if(itgc == values.end())
                itgc = values.find("gitdefaultcolors");
            if(itgc != values.end())
            {
                std::string v = itgc->second;
                if(v == "true" || v == "1" || v == "on")
                    gitUseDefaultColors = true;
                else if(v == "false" || v == "0" || v == "off")
                    gitUseDefaultColors = false;
            }
            auto itctp = values.find("editor.commenttogglepartial");
            if(itctp == values.end())
                itctp = values.find("settings.commenttogglepartial");
            if(itctp == values.end())
                itctp = values.find("commenttogglepartial");
            if(itctp != values.end())
            {
                std::string v = itctp->second;
                if(v == "true" || v == "1" || v == "on")
                    commentTogglePartial = true;
                else if(v == "false" || v == "0" || v == "off")
                    commentTogglePartial = false;
            }
            auto itfol = values.find("editor.formatoninsertleave");
            if(itfol == values.end())
                itfol = values.find("settings.formatoninsertleave");
            if(itfol == values.end())
                itfol = values.find("formatoninsertleave");
            if(itfol != values.end())
            {
                std::string v = itfol->second;
                if(v == "true" || v == "1" || v == "on")
                    formatOnInsertLeave = true;
                else if(v == "false" || v == "0" || v == "off")
                    formatOnInsertLeave = false;
            }
            auto itfbf = values.find("editor.filebrowser.fuzzy");
            if(itfbf == values.end())
                itfbf = values.find("settings.filebrowser.fuzzy");
            if(itfbf == values.end())
                itfbf = values.find("filebrowser.fuzzy");
            if(itfbf != values.end())
            {
                std::string v = itfbf->second;
                if(v == "true" || v == "1" || v == "on")
                    fileBrowserFuzzy = true;
                else if(v == "false" || v == "0" || v == "off")
                    fileBrowserFuzzy = false;
            }
#ifdef UVIM_ENABLE_RG_CACHE
            auto itrgc = values.find("editor.rgcache");
            if(itrgc == values.end())
                itrgc = values.find("settings.rgcache");
            if(itrgc == values.end())
                itrgc = values.find("rgcache");
            if(itrgc != values.end())
            {
                std::string v = itrgc->second;
                if(v == "true" || v == "1" || v == "on")
                    rgCacheEnabled = true;
                else if(v == "false" || v == "0" || v == "off")
                    rgCacheEnabled = false;
            }
            auto itrgu = values.find("editor.rgupdate");
            if(itrgu == values.end())
                itrgu = values.find("settings.rgupdate");
            if(itrgu == values.end())
                itrgu = values.find("rgupdate");
            if(itrgu != values.end())
            {
                try
                {
                    int ms = std::stoi(itrgu->second);
                    if(ms >= 0 && ms <= 5000)
                        rgUpdateMs = ms;
                }
                catch(...)
                {
                }
            }
#endif
            auto findSetting = [&](const std::string& key)
            {
                auto setting = values.find("editor." + key);
                if(setting == values.end())
                    setting = values.find("settings." + key);
                if(setting == values.end())
                    setting = values.find(key);
                return setting;
            };
            if(auto setting = findSetting("pickerstyle");
               setting != values.end())
            {
                if(setting->second == "float" || setting->second == "floating")
                    pickerFloating = true;
                else if(
                    setting->second == "fullscreen" ||
                    setting->second == "full")
                    pickerFloating = false;
            }
            auto parsePercent = [&](const char* key, int& out)
            {
                if(auto setting = findSetting(key); setting != values.end())
                {
                    try
                    {
                        const int value = std::stoi(setting->second);
                        if(value >= 10 && value <= 100)
                            out = value;
                    }
                    catch(...)
                    {
                    }
                }
            };
            parsePercent("picker.width", pickerWidthPercent);
            parsePercent("picker.height", pickerHeightPercent);
            if(auto setting = findSetting("picker.preview");
               setting != values.end())
            {
                if(setting->second == "true" || setting->second == "1" ||
                   setting->second == "on")
                    pickerPreview = true;
                else if(
                    setting->second == "false" || setting->second == "0" ||
                    setting->second == "off")
                    pickerPreview = false;
            }
            auto itps = values.find("editor.progressstyle");
            if(itps == values.end())
                itps = values.find("settings.progressstyle");
            if(itps == values.end())
                itps = values.find("progressstyle");
            if(itps != values.end())
                widgets::parseProgressStyle(itps->second, progressStyle);
            auto itlspg = values.find("editor.status.lspgap");
            if(itlspg == values.end())
                itlspg = values.find("settings.status.lspgap");
            if(itlspg == values.end())
                itlspg = values.find("status.lspgap");
            if(itlspg != values.end())
            {
                std::string v = itlspg->second;
                try
                {
                    int gap = std::stoi(v);
                    if(gap >= 0 && gap <= 20)
                        lspStatusGap = gap;
                }
                catch(...)
                {
                }
            }
            auto itcmp = values.find("editor.commandline.messageprefix");
            if(itcmp == values.end())
                itcmp = values.find("settings.commandline.messageprefix");
            if(itcmp == values.end())
                itcmp = values.find("commandline.messageprefix");
            if(itcmp != values.end())
            {
                std::string v = itcmp->second;
                if(v == "true" || v == "1" || v == "on")
                    commandLineMessagePrefix = true;
                else if(v == "false" || v == "0" || v == "off")
                    commandLineMessagePrefix = false;
            }
            auto itadl = values.find("editor.autodetectlsps");
            if(itadl == values.end())
                itadl = values.find("settings.autodetectlsps");
            if(itadl == values.end())
                itadl = values.find("autodetectlsps");
            if(itadl != values.end())
            {
                std::string v = itadl->second;
                if(v == "true" || v == "1" || v == "on")
                    autoDetectLsps = true;
                else if(v == "false" || v == "0" || v == "off")
                    autoDetectLsps = false;
            }
            auto itemitlsp = values.find("editor.emitlsp");
            if(itemitlsp == values.end())
                itemitlsp = values.find("settings.emitlsp");
            if(itemitlsp == values.end())
                itemitlsp = values.find("emitlsp");
            if(itemitlsp != values.end())
            {
                std::string v = itemitlsp->second;
                if(v == "true" || v == "1" || v == "on")
                    emitLspDiagnostics = true;
                else if(v == "false" || v == "0" || v == "off")
                    emitLspDiagnostics = false;
            }
            auto itfs = values.find("editor.formatonsave");
            if(itfs == values.end())
                itfs = values.find("settings.formatonsave");
            if(itfs == values.end())
                itfs = values.find("formatonsave");
            if(itfs != values.end())
            {
                std::string v = itfs->second;
                if(v == "true" || v == "1" || v == "on")
                    formatOnSave = true;
                else if(v == "false" || v == "0" || v == "off")
                    formatOnSave = false;
            }
            auto itkitty = values.find("editor.iskitty");
            if(itkitty == values.end())
                itkitty = values.find("settings.iskitty");
            if(itkitty == values.end())
                itkitty = values.find("iskitty");
            if(itkitty != values.end())
            {
                const std::string& v = itkitty->second;
                if(v == "true" || v == "1" || v == "on")
                    setIsKitty(true);
                else if(v == "false" || v == "0" || v == "off")
                    setIsKitty(false);
            }
            auto itfmt = values.find("editor.formatondoubleesctimeoutms");
            if(itfmt == values.end())
                itfmt = values.find("settings.formatondoubleesctimeoutms");
            if(itfmt == values.end())
                itfmt = values.find("formatondoubleesctimeoutms");
            if(itfmt != values.end())
            {
                std::string v = itfmt->second;
                try
                {
                    int ms = std::stoi(v);
                    if(ms > 0 && ms <= 5000)
                        formatOnDoubleEscTimeoutMs = ms;
                }
                catch(...)
                {
                }
            }
            auto itgdc = values.find("editor.gdcenter");
            if(itgdc == values.end())
                itgdc = values.find("settings.gdcenter");
            if(itgdc == values.end())
                itgdc = values.find("gdcenter");
            if(itgdc != values.end())
            {
                std::string v = itgdc->second;
                if(v == "true" || v == "1" || v == "on")
                    gdCenterScreen = true;
                else if(v == "false" || v == "0" || v == "off")
                    gdCenterScreen = false;
            }
            auto itj = values.find("editor.syntax.json");
            if(itj == values.end())
                itj = values.find("syntax.json");
            if(itj != values.end())
            {
                std::string v = itj->second;
                syntaxJson = !(v == "false" || v == "0" || v == "off");
            }
            auto ity = values.find("editor.syntax.yaml");
            if(ity == values.end())
                ity = values.find("syntax.yaml");
            if(ity != values.end())
            {
                std::string v = ity->second;
                syntaxYaml = !(v == "false" || v == "0" || v == "off");
            }
            auto itrk = values.find("editor.syntax.robot.keywords");
            if(itrk == values.end())
                itrk = values.find("syntax.robot.keywords");
            if(itrk != values.end())
            {
                std::string v = itrk->second;
                std::string lower = ascii_lower(v);
                if(lower == "false" || lower == "0" || lower == "off" ||
                   lower == "none")
                {
                    syntaxRobotKeywords = false;
                    robotKeywordSet.clear();
                }
                else
                {
                    auto list = split_csv(v);
                    if(!list.empty())
                    {
                        syntaxRobotKeywords = true;
                        robotKeywordSet.clear();
                        for(const auto& item : list)
                            robotKeywordSet.insert(ascii_lower(item));
                    }
                }
            }
            auto itrkt = values.find("editor.syntax.robot.highlight_titles");
            if(itrkt == values.end())
                itrkt = values.find("syntax.robot.highlight_titles");
            if(itrkt != values.end())
            {
                std::string v = ascii_lower(itrkt->second);
                syntaxRobotHighlightTitles =
                    !(v == "false" || v == "0" || v == "off");
            }
            auto itrkc = values.find("editor.syntax.robot.highlight_calls");
            if(itrkc == values.end())
                itrkc = values.find("syntax.robot.highlight_calls");
            if(itrkc != values.end())
            {
                std::string v = ascii_lower(itrkc->second);
                syntaxRobotHighlightCalls =
                    !(v == "false" || v == "0" || v == "off");
            }
            auto itcm = values.find("editor.syntax.cpp.highlight_members");
            if(itcm == values.end())
                itcm = values.find("syntax.cpp.highlight_members");
            if(itcm != values.end())
            {
                std::string v = ascii_lower(itcm->second);
                syntaxCppHighlightMembers =
                    !(v == "false" || v == "0" || v == "off");
            }
            auto itct = values.find("editor.syntax.cpp.highlight_type_names");
            if(itct == values.end())
                itct = values.find("syntax.cpp.highlight_type_names");
            if(itct != values.end())
            {
                std::string v = ascii_lower(itct->second);
                syntaxCppHighlightTypeNames =
                    !(v == "false" || v == "0" || v == "off");
            }
            auto itci =
                values.find("editor.syntax.cpp.highlight_implicit_members");
            if(itci == values.end())
                itci = values.find("syntax.cpp.highlight_implicit_members");
            if(itci != values.end())
            {
                std::string v = ascii_lower(itci->second);
                syntaxCppHighlightImplicitMembers =
                    !(v == "false" || v == "0" || v == "off");
            }
            auto itcp = values.find("editor.syntax.cpp.highlight_param_types");
            if(itcp == values.end())
                itcp = values.find("syntax.cpp.highlight_param_types");
            if(itcp != values.end())
            {
                std::string v = ascii_lower(itcp->second);
                syntaxCppHighlightParamTypes =
                    !(v == "false" || v == "0" || v == "off");
            }
            auto itcs =
                values.find("editor.syntax.cpp.highlight_system_includes");
            if(itcs == values.end())
                itcs = values.find("syntax.cpp.highlight_system_includes");
            if(itcs != values.end())
            {
                std::string v = ascii_lower(itcs->second);
                syntaxCppHighlightSystemIncludes =
                    !(v == "false" || v == "0" || v == "off");
            }
            auto itcst = values.find("editor.syntax.cpp.semantic_tokens");
            if(itcst == values.end())
                itcst = values.find("syntax.cpp.semantic_tokens");
            if(itcst != values.end())
            {
                std::string v = ascii_lower(itcst->second);
                syntaxCppSemanticTokens =
                    !(v == "false" || v == "0" || v == "off");
            }
            auto itmst = values.find("editor.syntax.mlang.semantic_tokens");
            if(itmst == values.end())
                itmst = values.find("syntax.mlang.semantic_tokens");
            if(itmst != values.end())
            {
                std::string v = ascii_lower(itmst->second);
                syntaxMlangSemanticTokens =
                    !(v == "false" || v == "0" || v == "off");
            }
            auto itmt = values.find("editor.syntax.mlang.highlight_types");
            if(itmt == values.end())
                itmt = values.find("syntax.mlang.highlight_types");
            if(itmt != values.end())
            {
                std::string v = ascii_lower(itmt->second);
                syntaxMlangHighlightTypes =
                    !(v == "false" || v == "0" || v == "off");
            }
            auto itmd =
                values.find("editor.syntax.mlang.highlight_builtin_docs");
            if(itmd == values.end())
                itmd = values.find("syntax.mlang.highlight_builtin_docs");
            if(itmd != values.end())
            {
                std::string v = ascii_lower(itmd->second);
                syntaxMlangHighlightBuiltinDocs =
                    !(v == "false" || v == "0" || v == "off");
            }
            auto itrc = values.find("editor.syntax.robot.custom_keywords");
            if(itrc == values.end())
                itrc = values.find("syntax.robot.custom_keywords");
            if(itrc != values.end())
            {
                auto list = split_csv(itrc->second);
                robotCustomKeywordSet.clear();
                for(const auto& item : list)
                    robotCustomKeywordSet.insert(ascii_lower(item));
            }
            auto itrs = values.find("editor.syntax.robot.settings");
            if(itrs == values.end())
                itrs = values.find("syntax.robot.settings");
            if(itrs != values.end())
            {
                auto list = split_csv(itrs->second);
                if(!list.empty())
                {
                    robotSettingSet.clear();
                    for(const auto& item : list)
                        robotSettingSet.insert(ascii_lower(item));
                }
            }
            auto itpf = values.find("editor.python.formatter");
            if(itpf == values.end())
                itpf = values.find("python.formatter");
            if(itpf != values.end())
            {
                std::string v = ascii_lower(itpf->second);
                if(v == "black" || v == "ruff")
                    pythonFormatter = v;
            }

            auto get = [&](std::string_view key) -> std::optional<std::string>
            {
                auto it = values.find(std::string(key));
                if(it != values.end())
                    return it->second;
                return std::nullopt;
            };

            auto set_token = [&](std::string_view key, TokenType& target)
            {
                auto v = get(key);
                if(v)
                    target = parse_token_type(*v, target);
            };

            set_token("editor.syntax.markup.heading_token", markupHeadingToken);
            set_token("syntax.markup.heading_token", markupHeadingToken);
            set_token("editor.syntax.markup.bold_token", markupBoldToken);
            set_token("syntax.markup.bold_token", markupBoldToken);
            set_token("editor.syntax.markup.italic_token", markupItalicToken);
            set_token("syntax.markup.italic_token", markupItalicToken);
            set_token("editor.syntax.markup.code_token", markupCodeToken);
            set_token("syntax.markup.code_token", markupCodeToken);
            set_token(
                "editor.syntax.markup.blockquote_token",
                markupBlockquoteToken);
            set_token("syntax.markup.blockquote_token", markupBlockquoteToken);
            set_token("editor.syntax.markup.fence_token", markupFenceToken);
            set_token("syntax.markup.fence_token", markupFenceToken);
            set_token(
                "editor.syntax.markup.link_text_token",
                markupLinkTextToken);
            set_token("syntax.markup.link_text_token", markupLinkTextToken);
            set_token(
                "editor.syntax.markup.link_url_token",
                markupLinkUrlToken);
            set_token("syntax.markup.link_url_token", markupLinkUrlToken);
            set_token(
                "editor.syntax.markup.link_title_token",
                markupLinkTitleToken);
            set_token("syntax.markup.link_title_token", markupLinkTitleToken);
            set_token(
                "editor.syntax.markup.rdoc_topic_token",
                markupRdocTopicToken);
            set_token("syntax.markup.rdoc_topic_token", markupRdocTopicToken);

            set_token("editor.syntax.cpp.locals_color", syntaxCppLocalToken);
            set_token("syntax.cpp.locals_color", syntaxCppLocalToken);
            set_token("editor.syntax.cpp.member_color", syntaxCppMemberToken);
            set_token("syntax.cpp.member_color", syntaxCppMemberToken);
        }
    }
    if(!themePath.empty())
    {
        if(!theme.loadFromFile(themePath))
            std::cerr << "theme: failed to load " << themePath << "\n";
    }

    // No buffers on start unless files are explicitly opened.
    (void)skipInitialBuffer;

#if defined(UVIM_TERMINAL_POSIX)
    std::signal(SIGWINCH, handle_sigwinch);
#endif

    modeStateMachine =
        std::make_unique<ModeStateMachine>(createModeContext(this));
    settingsController = std::make_unique<EditorSettingsController>(*this);
    bufferController = std::make_unique<EditorBufferController>(*this);
    commandController = std::make_unique<EditorCommandController>(*this);
    definitionController = std::make_unique<EditorDefinitionController>(*this);
    drawingController = std::make_unique<EditorDrawingController>(*this);
    cursorController = std::make_unique<EditorCursorController>(*this);
    editingController = std::make_unique<EditorEditingController>(*this);
    fileController = std::make_unique<EditorFileController>(*this);
    fileTypeController = std::make_unique<EditorFileTypeController>(*this);
    gitController = std::make_unique<EditorGitController>(*this);
    indentController = std::make_unique<EditorIndentController>(*this);
    lspController = std::make_unique<EditorLspController>(*this);
    modeController = std::make_unique<EditorModeController>(*this);
    operatorController = std::make_unique<EditorOperatorController>(*this);
    referencesController = std::make_unique<EditorReferencesController>(*this);
    splitController = std::make_unique<EditorSplitController>(*this);
    visualController = std::make_unique<EditorVisualController>(*this);
    syntaxHighlighter = std::make_unique<SyntaxHighlighter>(this);
    formatter = std::make_unique<Formatter>(*this);
}

#ifdef UVIM_TESTING
Editor::Editor(TestTag /* tag */, int rows, int cols)
{
    needsFullRedraw.bind(this);
    screenRows = std::max(1, rows - 2);
    screenCols = std::max(1, cols);
    theme = Theme::defaults();
    configPath.clear();
    robotKeywordSet = RobotUtilities::defaultKeywords();
    robotCustomKeywordSet = RobotUtilities::defaultCustomKeywords();
    robotSettingSet = RobotUtilities::defaultSettings();
    mlangTokenCache = std::make_shared<MlangTokenCache>();
    commandPrompt = std::make_shared<CommandPrompt>();
    settingsController = std::make_unique<EditorSettingsController>(*this);
    bufferController = std::make_unique<EditorBufferController>(*this);
    commandController = std::make_unique<EditorCommandController>(*this);
    definitionController = std::make_unique<EditorDefinitionController>(*this);
    drawingController = std::make_unique<EditorDrawingController>(*this);
    cursorController = std::make_unique<EditorCursorController>(*this);
    editingController = std::make_unique<EditorEditingController>(*this);
    fileController = std::make_unique<EditorFileController>(*this);
    fileTypeController = std::make_unique<EditorFileTypeController>(*this);
    gitController = std::make_unique<EditorGitController>(*this);
    indentController = std::make_unique<EditorIndentController>(*this);
    lspController = std::make_unique<EditorLspController>(*this);
    modeController = std::make_unique<EditorModeController>(*this);
    operatorController = std::make_unique<EditorOperatorController>(*this);
    referencesController = std::make_unique<EditorReferencesController>(*this);
    splitController = std::make_unique<EditorSplitController>(*this);
    visualController = std::make_unique<EditorVisualController>(*this);
    syntaxHighlighter = std::make_unique<SyntaxHighlighter>(this);
    formatter = std::make_unique<Formatter>(*this);
}

Editor Editor::createForTests(int rows, int cols)
{
    return Editor(TestTag{}, rows, cols);
}

void Editor::setModeStateMachineForTests(std::unique_ptr<ModeStateMachine> sm)
{
    modeStateMachine = std::move(sm);
}

std::string Editor::testInferTsTypeForIdentifier(
    const std::vector<std::string>& lines,
    std::string_view ident,
    int startY)
{
    return find_ts_type_for_identifier(lines, ident, startY);
}

std::string Editor::testInferTsTypeFromArrayMethodLine(
    std::string_view line,
    std::string_view param,
    const std::vector<std::string>& lines,
    int lineNo)
{
    return infer_ts_type_from_array_method_line(line, param, lines, lineNo);
}

bool Editor::testFindTsTypeDefinition(
    const std::vector<std::string>& lines,
    std::string_view typeName,
    int& outY,
    int& outX)
{
    return find_ts_type_definition(lines, typeName, outY, outX);
}

bool Editor::testFindTsMemberInType(
    const std::vector<std::string>& lines,
    int typeStartY,
    std::string_view member,
    int& outY,
    int& outX)
{
    return find_ts_member_in_type(lines, typeStartY, member, outY, outX);
}

std::string Editor::testResolveJsTsModule(
    const std::string& fromFile,
    std::string_view module)
{
    return resolve_js_ts_module(fromFile, module);
}

std::string Editor::testResolveMlangModule(
    const std::string& fromFile,
    std::string_view modulePath)
{
    std::string out;
    if(MlangUtilities::resolveModuleFile(modulePath, fromFile, out))
        return out;
    return {};
}

#endif

bool Editor::isFileType(FileType type) const
{
    if(fileTypeMaskOverride_)
        return (*fileTypeMaskOverride_ &
                (1ull << static_cast<unsigned>(type))) != 0;
    return fileTypeController && fileTypeController->isFileType(type);
}

void Editor::highlightPreviewLines(
    PreviewHighlight& cache,
    const std::string& path,
    const std::vector<std::string>& previewLines,
    size_t upTo)
{
    if(!syntaxHighlighter || !fileTypeController)
        return;
    if(cache.path != path)
    {
        cache = PreviewHighlight{};
        cache.path = path;
        cache.fileTypeMask =
            fileTypeController->detectFileTypeMask(path, &previewLines);
    }
    const size_t end = std::min(upTo, previewLines.size());
    if(cache.tokens.size() >= end)
        return;

    // Tokenize as the previewed file's type, not the current buffer's.
    struct OverrideGuard
    {
        std::optional<uint64_t>& slot;

        ~OverrideGuard()
        {
            slot.reset();
        }
    } guard{fileTypeMaskOverride_};

    fileTypeMaskOverride_ = cache.fileTypeMask;

    cache.tokens.reserve(end);
    for(size_t i = cache.tokens.size(); i < end; ++i)
    {
        cache.tokens.push_back(syntaxHighlighter->tokenizeLine(
            previewLines[i],
            cache.inBlockComment,
            cache.inTomlMultiline,
            cache.tomlQuote,
            cache.inMarkupFence,
            cache.markupFenceChar));
    }
}

std::optional<FileType> Editor::getFileType() const
{
    if(isFileType<FileType::Cpp>())
    {
        return FileType::Cpp;
    }
    else if(isFileType<FileType::Mla>())
    {
        return FileType::Mla;
    }
    else if(isFileType<FileType::Asm>())
    {
        return FileType::Asm;
    }
    else if(isFileType<FileType::Flex>())
    {
        return FileType::Flex;
    }
    else if(isFileType<FileType::Bison>())
    {
        return FileType::Bison;
    }
    else if(isFileType<FileType::Robot>())
    {
        return FileType::Robot;
    }
    else if(isFileType<FileType::Python>())
    {
        return FileType::Python;
    }
    else if(isFileType<FileType::Json>())
    {
        return FileType::Json;
    }
    else if(isFileType<FileType::Yaml>())
    {
        return FileType::Yaml;
    }
    else if(isFileType<FileType::FormatterConfig>())
    {
        return FileType::FormatterConfig;
    }
    else if(isFileType<FileType::Toml>())
    {
        return FileType::Toml;
    }
    else if(isFileType<FileType::Html>())
    {
        return FileType::Html;
    }
    else if(isFileType<FileType::Css>())
    {
        return FileType::Css;
    }
    else if(isFileType<FileType::JavaScript>())
    {
        return FileType::JavaScript;
    }
    else if(isFileType<FileType::TypeScript>())
    {
        return FileType::TypeScript;
    }
    else if(isFileType<FileType::CSharp>())
    {
        return FileType::CSharp;
    }
    else if(isFileType<FileType::PowerShell>())
    {
        return FileType::PowerShell;
    }
    else if(isFileType<FileType::Xml>())
    {
        return FileType::Xml;
    }

    return {};
}

std::optional<FileType> Editor::getFormatterFileType() const
{
    return getFileType();
}

bool Editor::formatBuffer()
{
    if(auto type = getFormatterFileType(); type.has_value())
    {
        return formatter->format(*type, currentMode);
    }
    return false;
}

std::string Editor::resolveEditorPathString(const std::string& input) const
{
    return EditorPathUtilities::resolveEditorPath(fs::path(input)).string();
}

void Editor::ensureMlangTokensLoaded() const
{
    if(syntaxHighlighter)
        syntaxHighlighter->ensureMlangTokensLoaded();
}

std::optional<TokenType> Editor::lookupMlangTokenType(
    std::string_view word) const
{
    if(!syntaxHighlighter)
        return std::nullopt;
    return syntaxHighlighter->lookupMlangTokenType(word);
}

std::string Editor::getColorCode(TokenType type) const
{
    if(!syntaxHighlighter)
        return {};
    return syntaxHighlighter->getColorCode(type);
}

std::vector<Token> Editor::tokenizeLine(
    const std::string& line,
    bool& inBlockComment,
    bool& inTomlMultiline,
    char& tomlQuote,
    bool& inMarkupFence,
    char& markupFenceChar,
    bool inCppMethodContext,
    bool inCppFunctionContext,
    bool inCppParamListContext) const
{
    if(!syntaxHighlighter)
        return {};
    return syntaxHighlighter->tokenizeLine(
        line,
        inBlockComment,
        inTomlMultiline,
        tomlQuote,
        inMarkupFence,
        markupFenceChar,
        inCppMethodContext,
        inCppFunctionContext,
        inCppParamListContext);
}

void Editor::renderLineWithSyntax(
    std::string& output,
    const std::string& line,
    int start,
    int len,
    int fileRow)
{
    if(syntaxHighlighter)
        syntaxHighlighter
            ->renderLineWithSyntax(output, line, start, len, fileRow);
}

bool Editor::isRobotKeyword(std::string_view word) const
{
    if(!syntaxRobotKeywords || robotKeywordSet.empty())
        return false;
    return robotKeywordSet.find(ascii_lower(word)) != robotKeywordSet.end();
}

bool Editor::isRobotCustomKeyword(std::string_view word) const
{
    if(robotCustomKeywordSet.empty())
        return false;
    return robotCustomKeywordSet.find(ascii_lower(word)) !=
           robotCustomKeywordSet.end();
}

bool Editor::isRobotSetting(std::string_view cell) const
{
    if(robotSettingSet.empty())
        return false;
    return robotSettingSet.find(ascii_lower(cell)) != robotSettingSet.end();
}

Editor::~Editor()
{
    ProcessPipe::setForegroundRunner({});
    Terminal::clearScreen();
    Terminal::moveCursor(1, 1);
}

void Editor::enableClangdLsp(
    bool enable,
    const std::string& compileCommandsDir,
    const std::string& clangdPath,
    const std::string& queryDriverAllowList)
{
    lspController->enableClangdLsp(
        enable,
        compileCommandsDir,
        clangdPath,
        queryDriverAllowList);
}

bool Editor::isClangdLspEnabled() const
{
    return lspController->isClangdLspEnabled();
}

void Editor::enableRobotLsp(
    bool enable,
    const std::string& serverPath,
    const std::vector<std::string>& serverArgs)
{
    lspController->enableRobotLsp(enable, serverPath, serverArgs);
}

bool Editor::isRobotLspEnabled() const
{
    return lspController->isRobotLspEnabled();
}

void Editor::enablePythonLsp(
    bool enable,
    const std::string& serverPath,
    const std::vector<std::string>& serverArgs)
{
    lspController->enablePythonLsp(enable, serverPath, serverArgs);
}

bool Editor::isPythonLspEnabled() const
{
    return lspController->isPythonLspEnabled();
}

void Editor::enableMlangLsp(
    bool enable,
    const std::string& serverPath,
    const std::vector<std::string>& serverArgs)
{
    lspController->enableMlangLsp(enable, serverPath, serverArgs);
}

bool Editor::isMlangLspEnabled() const
{
    return lspController->isMlangLspEnabled();
}

void Editor::findReferences()
{
    referencesController->findReferences();
}

void Editor::clearReferences()
{
    referencesController->clearReferences();
}

bool Editor::selectReference()
{
    return referencesController->selectReference();
}

void Editor::openReferencePreview()
{
    referencesController->openReferencePreview();
}

void Editor::referencesUp()
{
    referencesController->referencesUp();
}

void Editor::referencesDown()
{
    referencesController->referencesDown();
}

void Editor::referencesHalfPageUp()
{
    referencesController->referencesHalfPageUp();
}

void Editor::referencesHalfPageDown()
{
    referencesController->referencesHalfPageDown();
}

void Editor::referencesFirst()
{
    referencesController->referencesFirst();
}

void Editor::referencesLast()
{
    referencesController->referencesLast();
}

void Editor::toggleReferencesPreview()
{
    referencesController->toggleReferencesPreview();
}

void Editor::drawReferences()
{
    referencesController->drawReferences();
}

bool Editor::hasReferences() const
{
    return referencesController->hasReferences();
}

void Editor::enableHtmlLsp(
    bool enable,
    const std::string& serverPath,
    const std::vector<std::string>& serverArgs)
{
    lspController->enableHtmlLsp(enable, serverPath, serverArgs);
}

bool Editor::isHtmlLspEnabled() const
{
    return lspController->isHtmlLspEnabled();
}

void Editor::enableCssLsp(
    bool enable,
    const std::string& serverPath,
    const std::vector<std::string>& serverArgs)
{
    lspController->enableCssLsp(enable, serverPath, serverArgs);
}

bool Editor::isCssLspEnabled() const
{
    return lspController->isCssLspEnabled();
}

void Editor::enableJsonLsp(
    bool enable,
    const std::string& serverPath,
    const std::vector<std::string>& serverArgs)
{
    lspController->enableJsonLsp(enable, serverPath, serverArgs);
}

bool Editor::isJsonLspEnabled() const
{
    return lspController->isJsonLspEnabled();
}

void Editor::enableTsLsp(
    bool enable,
    const std::string& serverPath,
    const std::vector<std::string>& serverArgs)
{
    lspController->enableTsLsp(enable, serverPath, serverArgs);
}

bool Editor::isTsLspEnabled() const
{
    return lspController->isTsLspEnabled();
}

void Editor::enableCSharpLsp(
    bool enable,
    const std::string& serverPath,
    const std::vector<std::string>& serverArgs)
{
    lspController->enableCSharpLsp(enable, serverPath, serverArgs);
}

bool Editor::isCSharpLspEnabled() const
{
    return lspController->isCSharpLspEnabled();
}

void Editor::enterOperatorPending(char op)
{
    operatorController->enterOperatorPending(op);
}

bool Editor::getTextObjectRange(
    char objChar,
    bool around,
    int& outStartY,
    int& outStartX,
    int& outEndY,
    int& outEndX)
{
    return operatorController->getTextObjectRange(
        objChar,
        around,
        outStartY,
        outStartX,
        outEndY,
        outEndX);
}

void Editor::applyOperatorToRange(
    char op,
    int startY,
    int startX,
    int endY,
    int endX)
{
    operatorController->applyOperatorToRange(op, startY, startX, endY, endX);
}

// yankRange and deleteRange are now in text_operations.cpp

void Editor::setMode(Mode mode)
{
    ensureBufferForMode(mode);
    currentMode = mode;
    needsFullRedraw = true;

    if(!modeStateMachine)
    {
        if(mode == INSERT)
        {
            Terminal::setCursorBarBlinking();
        }
        else
        {
            Terminal::setCursorBlock();
        }
        return;
    }

    modeStateMachine->transitionToMode(mode);
    modeController->syncModeFromStateMachine();
}

std::string Editor::getModeString() const
{
    switch(currentMode)
    {
    case WELCOME:
        return "WELCOME";
    case NORMAL:
        return "NORMAL";
    case INSERT:
        return "INSERT";
    case REPLACE:
        return "REPLACE";
    case VISUAL:
        return "VISUAL";
    case VISUAL_LINE:
        return "VISUAL LINE";
    case VISUAL_BLOCK:
        return "VISUAL BLOCK";
    case COMMAND:
        return "COMMAND";
    case SEARCH_FORWARD:
        return "/";
    case SEARCH_BACKWARD:
        return "?";
    case FILE_BROWSER:
        return "BROWSE";
    case FUZZY_FIND:
        return "FUZZY";
    case BUFFER_BROWSER:
        return "BUFFERS";
    case FUNCTION_BROWSER:
        return "FUNCTIONS";
    case GREP_SEARCH:
        return "GREP";
    case REGEX_SEARCH:
        return "REGEX";
    case LSP_INFO:
        return "LSP INFO";
    case TOOL_INFO:
        return "TOOL INFO";
    case TASK_LIST:
        return "TASKS";
    case COMMAND_PALETTE:
        return "PALETTE";
    case REFERENCES:
        return "REFERENCES";
    case LOC_LIST:
        return "LOC";
    case MLANG_FORMAT_ERRORS:
        return "MLANG FORMAT";
    case OP_PENDING:
        return "OP_PENDING";
    case HELP:
        return "HELP";
    case GIT_SHOW:
        return "GITSHOW";
    case GIT_LOG:
        return "GITLOG";
    case GIT_STAGE:
        return "GIT STAGE";
    case GIT_STATUS:
        return "GIT STATUS";
    case GIT_COMMIT:
        return "GIT COMMIT";
    case GIT_FIXUP:
        return "GIT FIXUP";
    case GIT_PATCH:
        return "GIT PATCH";
    case COMMAND_OUTPUT:
        return "RUN";
    case ASSEMBLY:
        return "ASM";
    case DEBUGGER:
        return "DEBUG";
    case GLYPH_SELECT:
        return "GLYPH";
    case ANSI_TOOLS:
        return "ANSI";
    case COLOR_PICKER:
        return "COLOR";
    case COLOR_SELECTOR:
        return "RGB";
    }
    return "";
}

bool Editor::prewarmColdOpenFile(std::string_view fname)
{
    fs::path requestedPath =
        EditorPathUtilities::resolveEditorPath(fs::path(std::string(fname)));
    const std::string path = coldOpenCacheKeyForPath(requestedPath);

    if(findBufferByFilename(path) >= 0)
        return false;

    std::error_code ec;
    auto status = fs::status(path, ec);
    if(ec || !fs::is_regular_file(status))
    {
        coldOpenCache.erase(path);
        return false;
    }

    const uintmax_t size = fs::file_size(path, ec);
    if(ec || size > kColdOpenCacheMaxFileSize)
    {
        coldOpenCache.erase(path);
        return false;
    }

    const auto ftime = fs::last_write_time(path, ec);
    if(ec)
    {
        coldOpenCache.erase(path);
        return false;
    }

    const auto now = std::chrono::steady_clock::now();
    auto cached = coldOpenCache.find(path);
    if(cached != coldOpenCache.end() &&
       cached->second.lastModificationTime == ftime &&
       cached->second.size == size)
    {
        cached->second.lastTouched = now;
        return false;
    }

    std::ifstream file(path);
    if(!file.is_open())
    {
        coldOpenCache.erase(path);
        return false;
    }

    ColdOpenCacheEntry entry;
    entry.size = size;
    entry.lastModificationTime = ftime;
    entry.lastTouched = now;

    std::string line;
    while(std::getline(file, line))
    {
        if(!line.empty() && line.back() == '\r')
            line.pop_back();
        entry.lines.push_back(line);
    }
    if(entry.lines.empty())
        entry.lines.push_back("");

    coldOpenCache[path] = std::move(entry);

    while(coldOpenCache.size() > coldOpenCacheMaxEntries)
    {
        auto oldest = std::min_element(
            coldOpenCache.begin(),
            coldOpenCache.end(),
            [](const auto& a, const auto& b)
            { return a.second.lastTouched < b.second.lastTouched; });
        if(oldest == coldOpenCache.end())
            break;
        coldOpenCache.erase(oldest);
    }
    return true;
}

void Editor::prewarmColdOpenFiles(const std::vector<std::string>& filenames)
{
#ifdef _WIN32
    // Avoid adding synchronous path and file I/O for nearby search results on
    // Windows. Opening only the selected file keeps the transition responsive.
    (void)filenames;
    return;
#else
    constexpr int kMaxNewReadsPerPrewarm = 6;
    int newReads = 0;
    for(const auto& fname : filenames)
    {
        if(prewarmColdOpenFile(fname) && ++newReads >= kMaxNewReadsPerPrewarm)
        {
            break;
        }
    }
#endif
}

void Editor::openFile(
    std::string_view fname,
    bool notifyLspOnOpen,
    [[maybe_unused]] std::optional<HexBuffer::Format> byteFormat)
{
    locMessage.clear();
    // Normalize path (CRITICAL for buffer matching). Resolve relative paths
    // against the editor's logical working directory instead of changing the
    // process-wide current directory.
    fs::path requestedPath =
        EditorPathUtilities::resolveEditorPath(fs::path(std::string(fname)));
    std::string path = requestedPath.lexically_normal().string();
    int existing = findBufferByFilename(path);
    if(existing >= 0)
    {
        switchToBuffer(existing);
#ifdef UVIM_ENABLE_HEX_EDITOR
        if(byteFormat)
            enableByteEditing(*byteFormat);
#endif
        return;
    }

    try
    {
        path = fs::canonical(requestedPath).string();
    }
    catch(...)
    {
        std::error_code ec;
        fs::path absolutePath = fs::absolute(requestedPath, ec);
        if(!ec)
            path = absolutePath.string();
    }

    // Check if file already open
    existing = findBufferByFilename(path);
    if(existing >= 0)
    {
        switchToBuffer(existing);
#ifdef UVIM_ENABLE_HEX_EDITOR
        if(byteFormat)
            enableByteEditing(*byteFormat);
#endif
        return;
    }

#ifdef UVIM_ENABLE_HEX_EDITOR
    std::optional<HexBuffer> hex;
    if(byteFormat)
    {
        hex = HexBuffer::read(path);
        if(!hex)
        {
            setStatusMessage("Cannot read binary file: " + path);
            return;
        }
        hex->format = *byteFormat;
    }
#endif

    // Reuse a clean unnamed buffer if it exists, otherwise create a new one.
    bool reused = false;
    for(size_t i = 0; i < buffers.size(); ++i)
    {
        Buffer* buf = buffers[i].get();
        if(!buf->isByteBuffer() && buf->filename.empty() && !buf->dirty &&
           buf->lines.size() == 1 && buf->lines[0].empty())
        {
            switchToBuffer((int)i);
            reused = true;
            break;
        }
    }
    if(!reused)
        createNewBuffer();

    *filename = path;
    bufferIndexByFilename[path] = currentBufferIndex;
#ifdef UVIM_ENABLE_HEX_EDITOR
    if(hex)
    {
        currentBuffer->hex = std::move(hex);
        std::error_code ec;
        const auto time = fs::last_write_time(path, ec);
        if(!ec)
            currentBuffer->lastModificationTime = time;
        setStatusMessage("");
        needsFullRedraw = true;
        return;
    }
#endif
    lines->clear();

    std::optional<std::filesystem::file_time_type> loadedModificationTime;
    bool loadedFromColdCache = false;
    std::error_code metaEc;
    const uintmax_t currentSize = std::filesystem::file_size(path, metaEc);
    std::error_code timeEc;
    const auto currentFtime = std::filesystem::last_write_time(path, timeEc);
    auto cached = coldOpenCache.find(path);
    if(cached != coldOpenCache.end())
    {
        if(!metaEc && !timeEc && cached->second.size == currentSize &&
           cached->second.lastModificationTime == currentFtime)
        {
            *lines = std::move(cached->second.lines);
            loadedModificationTime = cached->second.lastModificationTime;
            loadedFromColdCache = true;
        }
        coldOpenCache.erase(cached);
    }

#ifdef UVIM_ENABLE_RG_CACHE
    if(!loadedFromColdCache && rgCacheLoaded && !metaEc && !timeEc)
    {
        const long long currentMtime = fileTimeCount(currentFtime);
        for(const auto& rgCached : rgCachedFiles)
        {
            if(rgCached.size != currentSize || rgCached.mtime != currentMtime)
                continue;

            fs::path cachedPath =
                EditorPathUtilities::resolveEditorPath(fs::path(rgCached.path));
            if(coldOpenCacheKeyForPath(cachedPath) != path)
                continue;

            *lines = rgCached.lines;
            loadedModificationTime = currentFtime;
            loadedFromColdCache = true;
            break;
        }
    }
#endif

    if(!loadedFromColdCache)
    {
        std::ifstream file(path);
        if(file.is_open())
        {
            std::string line;
            while(std::getline(file, line))
            {
                if(!line.empty() && line.back() == '\r')
                    line.pop_back();
                lines->push_back(line);
            }
            file.close();
        }
        if(!timeEc)
            loadedModificationTime = currentFtime;
    }

    if(lines->empty())
        lines->push_back("");

    *dirty = false;
    *cursorX = *cursorY = 0;
    *offsetX = *offsetY = 0;
    currentBuffer->lspSyncNeeded = notifyLspOnOpen;
    currentBuffer->lspOpenDeferred = notifyLspOnOpen;
    currentBuffer->lspOpenDeferUntil =
        std::chrono::steady_clock::now() + std::chrono::milliseconds(250);
    currentBuffer->cppSyntaxIndexPrewarmDeferred = true;
    currentBuffer->cppSyntaxIndexPrewarmUntil =
        std::chrono::steady_clock::now() + std::chrono::milliseconds(1000);
    currentBuffer->lspHashValid = false;
    currentBuffer->lspDiagnosticsSeenValid = false;
    currentBuffer->lspDiagnosticsSeenRevision = 0;
    currentBuffer->lspSemanticTokensValid = false;
    currentBuffer->lspSemanticTokensRevision = 0;
    currentBuffer->lspSemanticTokensHash = 0;
    currentBuffer->lspSemanticTokens.clear();
    currentBuffer->clangIndentWidthValid = false;
    currentBuffer->clangIndentWidth = -1;
    currentBuffer->clangBraceStyleValid = false;
    currentBuffer->clangBraceNewLine = false;
    currentBuffer->savedContentHash = hash_lines(*lines);
    currentBuffer->savedContentHashValid = true;

#ifdef UVIM_ENABLE_CLANGD_LSP
    if(notifyLspOnOpen)
    {
        ensure_lsp_for_file_type<FileType::Html>(
            *this,
            isHtmlLspEnabled() || lspController->starting(htmlLspClient),
            htmlLspPath,
            htmlLspArgs,
            [&](bool on,
                const std::string& p,
                const std::vector<std::string>& a)
            { enableHtmlLsp(on, p, a); });
        ensure_lsp_for_file_type<FileType::Css>(
            *this,
            isCssLspEnabled() || lspController->starting(cssLspClient),
            cssLspPath,
            cssLspArgs,
            [&](bool on,
                const std::string& p,
                const std::vector<std::string>& a) { enableCssLsp(on, p, a); });
        ensure_lsp_for_file_type<FileType::Json>(
            *this,
            isJsonLspEnabled() || lspController->starting(jsonLspClient),
            jsonLspPath,
            jsonLspArgs,
            [&](bool on,
                const std::string& p,
                const std::vector<std::string>& a)
            { enableJsonLsp(on, p, a); });
        ensure_lsp_for_file_type<FileType::JavaScript, FileType::TypeScript>(
            *this,
            isTsLspEnabled() || lspController->starting(tsLspClient),
            tsLspPath,
            tsLspArgs,
            [&](bool on,
                const std::string& p,
                const std::vector<std::string>& a) { enableTsLsp(on, p, a); });
        // csharp-ls may only be in ~/.dotnet/tools, or OmniSharp is used.
        ensure_lsp_for_file_type<FileType::CSharp>(
            *this,
            isCSharpLspEnabled() || lspController->starting(csharpLspClient),
            csharpLspPath,
            csharpLspArgs,
            [&](bool on,
                const std::string& p,
                const std::vector<std::string>& a)
            { enableCSharpLsp(on, p, a); });
    }
#endif

    // Record file modification time for external change detection
    if(loadedModificationTime)
    {
        currentBuffer->lastModificationTime = *loadedModificationTime;
    }

    // Reset undo state cleanly
    currentBuffer->undoStack.clear();
    currentBuffer->undoIndex = -1;
    saveState();
    currentBuffer->savedUndoIndex = currentBuffer->undoIndex;

    needsFullRedraw = true;
}

void Editor::openFileBrowser(
    std::string_view path,
    bool focusCurrentFile,
    bool acceptSecondLeaderX)
{
#ifndef UVIM_ENABLE_BROWSER_TOOLS
    (void)path;
    (void)focusCurrentFile;
    (void)acceptSecondLeaderX;
    setStatusMessage("file browser is not compiled in");
    needsFullRedraw = true;
#else
    std::string prev;
    if(currentMode != FILE_BROWSER && currentBuffer != nullptr && filename)
    {
        prev = *filename;
    }

    if(modeStateMachine)
    {
        modeStateMachine->transitionTo(
            FileBrowserMode{
                std::string(path),
                prev,
                focusCurrentFile,
                acceptSecondLeaderX});
        modeController->syncModeFromStateMachine();
    }
    else
    {
        setMode(FILE_BROWSER);
    }
#endif
}

bool Editor::formatBufferForSave()
{
#ifdef UVIM_TESTING
    if(formatOnSaveTestHook)
        return formatOnSaveTestHook();
#endif
    return formatBuffer();
}

bool Editor::saveFile()
{
    return fileController->saveFile();
}

void Editor::checkFileChanges()
{
    fileController->checkFileChanges();
}

void Editor::reloadCurrentFile()
{
    fileController->reloadCurrentFile();
}

// Jump between header and source file
bool Editor::fileExists(const std::string& path)
{
    return fileController->fileExists(path);
}

std::string Editor::getSymbolUnderCursor()
{
    return fileController->getSymbolUnderCursor();
}

std::string Editor::findAlternateFile(const std::string& currentFile)
{
    return fileController->findAlternateFile(currentFile);
}

void Editor::jumpToAlternateFile()
{
    fileController->jumpToAlternateFile();
}

// Movement implementations are delegated to EditorCursorController.

bool Editor::isWordChar(char c) const
{
    if(std::isspace((unsigned char)c))
        return false;
    if(std::isalnum((unsigned char)c) || c == '_')
        return true; // letters/numbers
    // punctuation counts as “word” for w/dw/cw
    return true;
}

// Editing operations

// Text operations (insertChar through pasteBefore) are now in
// text_operations.cpp

void Editor::startVisualMode()
{
    visualController->startVisualMode();
}

void Editor::startVisualLineMode()
{
    visualController->startVisualLineMode();
}

void Editor::startVisualBlockMode()
{
    visualController->startVisualBlockMode();
}

void Editor::updateVisualSelection()
{
    visualController->updateVisualSelection();
}

void Editor::updateVisualBlockSelection()
{
    visualController->updateVisualBlockSelection();
}

bool Editor::isInSelection(int row, int col)
{
    return visualController->isInSelection(row, col);
}

bool Editor::isInVisualBlock(int row, int col)
{
    return visualController->isInVisualBlock(row, col);
}

void Editor::getVisualBlockBounds(
    int& startY,
    int& startX,
    int& endY,
    int& endX)
{
    visualController->getVisualBlockBounds(startY, startX, endY, endX);
}

void Editor::getSelectionBounds(int& startY, int& startX, int& endY, int& endX)
{
    visualController->getSelectionBounds(startY, startX, endY, endX);
}

// deleteVisualBlock, yankVisualBlock, changeVisualBlock,
// applyVisualBlockInsert, deleteSelection are now in text_operations.cpp

std::string Editor::toLowerCase(const std::string& str)
{
    return indentController->toLowerCase(str);
}

int Editor::getLineIndent(int line)
{
    return indentController->getLineIndent(line);
}

void Editor::indentLine(int line, int spaces)
{
    indentController->indentLine(line, spaces);
}

void Editor::autoIndentLine(int line)
{
    indentController->autoIndentLine(line);
}

void Editor::autoIndentRange(int startLine, int endLine)
{
    indentController->autoIndentRange(startLine, endLine);
}

void Editor::refreshScreen()
{
    drawingController->refreshScreen();
}

void Editor::updateCursorPosition(bool flushNow)
{
    drawingController->updateCursorPosition(flushNow);
}

void Editor::draw()
{
    drawingController->draw();
}

void Editor::setStatusMessage(const std::string& msg)
{
    statusMessage = msg;
}

bool Editor::noteDoubleEscStatusClear()
{
    auto now = std::chrono::steady_clock::now();
    auto timeSinceLastEsc =
        std::chrono::duration_cast<std::chrono::milliseconds>(now - lastEscTime)
            .count();
    if(timeSinceLastEsc <= DOUBLE_ESC_TIMEOUT_MS)
    {
        setStatusMessage("");
        needsFullRedraw = true;
        lastEscTime = std::chrono::steady_clock::time_point();
        return true;
    }
    lastEscTime = now;
    return false;
}

int Editor::tabBarRows() const
{
    return splitController->tabBarRows();
}

int Editor::contentRows() const
{
    return splitController->contentRows();
}

Editor::PaneLayout Editor::getPaneLayout(int pane) const
{
    return splitController->getPaneLayout(pane);
}

void Editor::setPanePointers(int pane)
{
    splitController->setPanePointers(pane);
}

void Editor::enableSplit(bool vertical)
{
    splitController->enableSplit(vertical);
}

void Editor::closeSplit()
{
    splitController->closeSplit();
}

void Editor::switchPane()
{
    splitController->switchPane();
}

void Editor::switchPaneDirection(int dx, int dy)
{
    splitController->switchPaneDirection(dx, dy);
}

void Editor::syncBufferStateFromActivePane()
{
    splitController->syncBufferStateFromActivePane();
}

void Editor::initSplitPanesFromBuffer()
{
    splitController->initSplitPanesFromBuffer();
}

void Editor::switchToBufferInActivePane(int index)
{
    splitController->switchToBufferInActivePane(index);
}

bool Editor::canSplit() const
{
    return splitController->canSplit();
}

int Editor::lineNumberWidth() const
{
#ifdef UVIM_EMBEDDED_UI
    return 0;
#else
    return gitController->lineNumberWidth();
#endif
}

int Editor::gitBlameWidth() const
{
    return gitController->gitBlameWidth();
}

int Editor::gutterWidth() const
{
#ifdef UVIM_EMBEDDED_UI
    return 1;
#else
    return gitController->gutterWidth();
#endif
}

void Editor::toggleGitBlame(bool includeDateTime)
{
    gitController->toggleGitBlame(includeDateTime);
}

void Editor::updateGitBlameForVisibleRange()
{
    gitController->updateGitBlameForVisibleRange();
}

std::string Editor::blameDisplayForLine(int row) const
{
    return gitController->blameDisplayForLine(row);
}

std::string Editor::blameFullForLine(int row) const
{
    return gitController->blameFullForLine(row);
}

void Editor::openGitShowCommitMode()
{
    gitController->openGitShowCommitMode();
}

std::vector<std::string> Editor::loadGitShowLines(const std::string& hash)
{
    return gitController->loadGitShowLines(hash);
}

void Editor::openGitLogMode()
{
    gitController->openGitLogMode();
}

void Editor::openGitLogModeForBlameLine()
{
    gitController->openGitLogModeForBlameLine();
}

void Editor::openGitPrettyLogMode()
{
    gitController->openGitPrettyLogMode();
}

void Editor::openGitLogModeForFile()
{
    gitController->openGitLogModeForFile();
}

void Editor::openGitStageMode()
{
    gitController->openGitStageMode();
}

void Editor::openGitStatusMode()
{
    gitController->openGitStatusMode();
}

void Editor::openGitDiffMode()
{
    gitController->openGitDiffMode();
}

void Editor::reloadGitLog(editor::statemachine::GitLogMode& log)
{
#ifndef UVIM_ENABLE_GIT_TOOLS
    (void)log;
#else
    auto entries = gitController->reloadGitLogEntries(
        log.repoRoot,
        log.fileOnly ? log.filePath : std::string{});
    if(entries.empty())
        return;
    log.entries = std::move(entries);
    log.previewCache.clear();
    log.previewCacheOrder.clear();
    log.previewHash.clear();
    log.selectedHashes.clear();
    log.diffDirty = true;
#endif
}

void Editor::openUnsavedChangesMode()
{
    gitController->openUnsavedChangesMode();
}

std::vector<std::string> Editor::unsavedChangesDiff(
    std::string& title,
    std::string& message)
{
    return gitController->unsavedChangesDiff(title, message);
}

void Editor::openGitCommitMode()
{
    gitController->openGitCommitMode();
}

void Editor::openGitFixupMode()
{
    gitController->openGitFixupMode();
}

void Editor::addCurrentBuffer()
{
    gitController->addCurrentBuffer();
}

bool Editor::runGitStash(std::string& outMessage)
{
    return gitController->runGitStash(outMessage);
}

bool Editor::runGitStashPop(std::string& outMessage)
{
    return gitController->runGitStashPop(outMessage);
}

void Editor::updateClangFormatIndentWidth()
{
    indentController->updateClangFormatIndentWidth();
}

int Editor::indentWidthForBraces() const
{
    return indentController->indentWidthForBraces();
}

bool Editor::braceNewLineForAutoBraces() const
{
    return indentController->braceNewLineForAutoBraces();
}

void Editor::commentLines(int startY, int endY)
{
    indentController->commentLines(startY, endY);
}

void Editor::commentBlock(int startY, int endY)
{
    indentController->commentBlock(startY, endY);
}

void Editor::commentBlockRange(int startY, int startX, int endY, int endX)
{
    indentController->commentBlockRange(startY, startX, endY, endX);
}

bool Editor::insertTodoLineComment(int row)
{
    return indentController->insertTodoLineComment(row);
}

bool Editor::insertTodoBlockComment(int row)
{
    return indentController->insertTodoBlockComment(row);
}

void Editor::syncClangdDiagnosticsIfNeeded(
    bool force,
    bool updateDiagnosticPopup)
{
#ifdef UVIM_ENABLE_CLANGD_LSP
    if(!currentBuffer || !isClangdLspEnabled() ||
       !isFileType<FileType::Cpp>() || !lspClient)
        return;
    if(currentBuffer->lspOpenDeferred)
    {
        if(!force &&
           std::chrono::steady_clock::now() < currentBuffer->lspOpenDeferUntil)
            return;
        currentBuffer->lspOpenDeferred = false;
    }

    bool wantSemantic =
        syntaxCppSemanticTokens && !currentBuffer->lspSemanticTokensValid;
    bool shouldCheck = force || currentBuffer->lspSyncNeeded || *dirty;
    if(!shouldCheck && !wantSemantic)
        return;

    size_t newHash = 0;
    if(shouldCheck || wantSemantic)
    {
        newHash = hash_lines(*lines);
    }
    if(shouldCheck && (!currentBuffer->lspHashValid ||
                       newHash != currentBuffer->lspContentHash))
    {
        std::string text;
        text.reserve(lines->size() * 80);
        for(size_t i = 0; i < lines->size(); ++i)
        {
            text += (*lines)[i];
            if(i + 1 < lines->size())
                text.push_back('\n');
        }
        lspClient->didChange(currentBuffer->filename, text, "cpp");
        currentBuffer->lspContentHash = newHash;
        currentBuffer->lspHashValid = true;
    }

    if(syntaxCppSemanticTokens && (wantSemantic || shouldCheck))
    {
        bool refreshSemantic =
            !currentBuffer->lspSemanticTokensValid ||
            (newHash != 0 && newHash != currentBuffer->lspSemanticTokensHash);
        if(refreshSemantic)
            lspClient->requestSemanticTokens(currentBuffer->filename);

        size_t semRev =
            lspClient->semanticTokensRevision(currentBuffer->filename);
        if(semRev != currentBuffer->lspSemanticTokensRevision)
        {
            std::vector<LspClient::SemanticToken> tokens =
                lspClient->semanticTokens(currentBuffer->filename);
            currentBuffer->lspSemanticTokens.clear();
            currentBuffer->lspSemanticTokens.resize(lines->size());

            for(const auto& token : tokens)
            {
                if(token.line < 0 || token.line >= (int)lines->size())
                    continue;
                const std::string& line = (*lines)[token.line];
                int startByte = utf16ToUtf8ByteOffset(line, token.character);
                int endByte =
                    utf16ToUtf8ByteOffset(line, token.character + token.length);
                if(endByte <= startByte)
                    continue;
                if(startByte >= (int)line.size())
                    continue;
                if(endByte > (int)line.size())
                    endByte = (int)line.size();
                int length = endByte - startByte;
                if(length <= 0)
                    continue;
                bool isDecl = lspClient->semanticTokenHasModifier(
                    token.modifiers,
                    "declaration");
                bool isDef = lspClient->semanticTokenHasModifier(
                    token.modifiers,
                    "definition");
                currentBuffer->lspSemanticTokens[token.line].push_back(
                    {startByte, length, token.tokenType, isDecl, isDef});
            }
            currentBuffer->lspSemanticTokensRevision = semRev;
            currentBuffer->lspSemanticTokensValid = true;
            if(newHash != 0)
                currentBuffer->lspSemanticTokensHash = newHash;
            needsFullRedraw = true;
        }
    }

    if(updateDiagnosticPopup && diagnosticPopupActive)
    {
        std::optional<LspDiagnosticSummary> diag =
            getClangdDiagnosticForLine(diagnosticPopupLine);
        if(!diag || diag->severity <= 0 || diag->severity > 2)
        {
            closeDiagnosticPopup();
        }
        else
        {
            diagnosticPopupData = *diag;
        }
    }

    currentBuffer->lspSyncNeeded = false;
#else
    (void)force;
    (void)updateDiagnosticPopup;
#endif
}

void Editor::syncMlangSemanticTokensIfNeeded(
    bool force,
    bool updateDiagnosticPopup)
{
#ifdef UVIM_ENABLE_CLANGD_LSP
    if(!currentBuffer || !isMlangLspEnabled() || !isFileType<FileType::Mla>() ||
       !mlangLspClient)
        return;
    if(!force && currentBuffer->lspOpenDeferred)
    {
        if(std::chrono::steady_clock::now() < currentBuffer->lspOpenDeferUntil)
            return;
        currentBuffer->lspOpenDeferred = false;
    }

    if(!syntaxMlangSemanticTokens && currentBuffer->lspSemanticTokensValid)
    {
        currentBuffer->lspSemanticTokens.clear();
        currentBuffer->lspSemanticTokensValid = false;
        currentBuffer->lspSemanticTokensRevision = 0;
        needsFullRedraw = true;
    }

    bool wantSemantic =
        syntaxMlangSemanticTokens && !currentBuffer->lspSemanticTokensValid;
    bool shouldCheck = force || currentBuffer->lspSyncNeeded || *dirty;
    if(!shouldCheck && !wantSemantic)
        return;

    size_t newHash = 0;
    if(shouldCheck || wantSemantic)
        newHash = hash_lines(*lines);

    if(shouldCheck && (force || !currentBuffer->lspHashValid ||
                       newHash != currentBuffer->lspContentHash))
    {
        std::string text;
        text.reserve(lines->size() * 80);
        for(size_t i = 0; i < lines->size(); ++i)
        {
            text += (*lines)[i];
            if(i + 1 < lines->size())
                text.push_back('\n');
        }
        mlangLspClient->didChange(currentBuffer->filename, text, "mlang");
        currentBuffer->lspContentHash = newHash;
        currentBuffer->lspHashValid = true;
    }

    if(syntaxMlangSemanticTokens && (wantSemantic || shouldCheck))
    {
        bool refreshSemantic =
            force || !currentBuffer->lspSemanticTokensValid ||
            (newHash != 0 && newHash != currentBuffer->lspSemanticTokensHash);
        if(refreshSemantic)
            mlangLspClient->requestSemanticTokens(currentBuffer->filename);

        size_t semRev =
            mlangLspClient->semanticTokensRevision(currentBuffer->filename);
        if(semRev != currentBuffer->lspSemanticTokensRevision)
        {
            std::vector<LspClient::SemanticToken> tokens =
                mlangLspClient->semanticTokens(currentBuffer->filename);
            currentBuffer->lspSemanticTokens.clear();
            currentBuffer->lspSemanticTokens.resize(lines->size());

            for(const auto& token : tokens)
            {
                if(token.line < 0 || token.line >= (int)lines->size())
                    continue;
                const std::string& line = (*lines)[token.line];
                int startByte = utf16ToUtf8ByteOffset(line, token.character);
                int endByte =
                    utf16ToUtf8ByteOffset(line, token.character + token.length);
                if(endByte <= startByte)
                    continue;
                if(startByte >= (int)line.size())
                    continue;
                if(endByte > (int)line.size())
                    endByte = (int)line.size();
                int length = endByte - startByte;
                if(length <= 0)
                    continue;
                bool isDecl = mlangLspClient->semanticTokenHasModifier(
                    token.modifiers,
                    "declaration");
                bool isDef = mlangLspClient->semanticTokenHasModifier(
                    token.modifiers,
                    "definition");
                currentBuffer->lspSemanticTokens[token.line].push_back(
                    {startByte, length, token.tokenType, isDecl, isDef});
            }
            currentBuffer->lspSemanticTokensRevision = semRev;
            currentBuffer->lspSemanticTokensValid = true;
            if(newHash != 0)
                currentBuffer->lspSemanticTokensHash = newHash;
            needsFullRedraw = true;
        }
    }

    if(updateDiagnosticPopup && diagnosticPopupActive)
    {
        std::optional<LspDiagnosticSummary> diag =
            getClangdDiagnosticForLine(diagnosticPopupLine);
        if(!diag || diag->severity <= 0 || diag->severity > 2)
        {
            closeDiagnosticPopup();
        }
        else
        {
            diagnosticPopupData = *diag;
        }
    }

    currentBuffer->lspSyncNeeded = false;
#else
    (void)force;
    (void)updateDiagnosticPopup;
#endif
}

bool Editor::handleSetCommand(std::string_view cmd)
{
    return settingsController->handleSetCommand(cmd);
}

void Editor::handleResize()
{
#if defined(UVIM_TERMINAL_POSIX)
    const bool signalPending = g_pending_resize != 0;
    g_pending_resize = 0;

    int rows = 0;
    int cols = 0;
    Terminal::getWindowSize(rows, cols);
    const int newScreenRows = std::max(1, rows - 2);
    const int newScreenCols = std::max(1, cols);

    if(!signalPending && newScreenRows == screenRows &&
       newScreenCols == screenCols)
        return;

    screenRows = newScreenRows;
    screenCols = newScreenCols;
    needsFullRedraw = true;

    std::string output;
    output += Terminal::ESC_RESET_SCROLL_REGION;
    output += Terminal::ESC_CURSOR_HOME;
    output += Terminal::ESC_CLEAR_SCREEN;
    Terminal::write(output);
    Terminal::flush();
    invalidatePickerBackground(); // the screen was wiped
#endif
}

#ifdef UVIM_TESTING
int Editor::testCountLocForFile(const std::string& filepath)
{
    auto rules = editor::helper::locCommentRulesForPath(filepath);
    return editor::helper::locCountInFile(filepath, rules);
}
#endif

void Editor::executeCommand(std::string_view cmd)
{
    commandController->executeCommand(cmd);
}

void Editor::refreshFileSearchCaches()
{
#ifndef UVIM_ENABLE_SEARCH_TOOLS
    fuzzyProjectFiles.clear();
    fuzzyFileIndexInitialized = false;
    grepProjectFiles.clear();
    grepFileIndexInitialized = false;
    setStatusMessage("file search tools are not compiled in");
    needsFullRedraw = true;
    return;
#else
    fuzzyProjectFiles.clear();
    fuzzyFileIndexInitialized = false;
    grepProjectFiles.clear();
    grepFileIndexInitialized = false;
#ifdef UVIM_ENABLE_RG_CACHE
    cancelRgCacheIndexing();
    rgCacheLoaded = false;
    rgCachedFiles.clear();
    rgCacheLineIndex.clear();
#endif

    if(modeStateMachine)
    {
        if(auto* fuzzy = modeStateMachine->getState<FuzzyFindMode>())
            fuzzy->refreshFileIndex(*this);
        if(auto* grep = modeStateMachine->getState<GrepSearchMode>())
            grep->refreshFileIndex(*this);
        if(auto* regex = modeStateMachine->getState<RegexSearchMode>())
            regex->refreshFileIndex(*this);
    }

    setStatusMessage("File search cache refreshed");
    needsFullRedraw = true;
#endif
}

void Editor::forceQuit()
{
    Terminal::restoreTerminal();
    std::exit(0);
}

std::string Editor::getAlternateFilePath()
{
    if(!currentBuffer || currentBuffer->filename.empty())
        return "";

    return findAlternateFile(currentBuffer->filename);
}

void Editor::createNewBuffer()
{
    bufferController->createNewBuffer();
}

void Editor::updateCurrentBufferPointers()
{
    bufferController->updateCurrentBufferPointers();
}

void Editor::clearCurrentBufferPointers()
{
    bufferController->clearCurrentBufferPointers();
}

bool Editor::hasBuffer() const
{
    return bufferController->hasBuffer();
}

void Editor::ensureBufferForMode(Mode mode)
{
    bufferController->ensureBufferForMode(mode);
}

void Editor::switchToBuffer(int index)
{
    bufferController->switchToBuffer(index);
}

void Editor::nextBuffer()
{
    bufferController->nextBuffer();
}

void Editor::previousBuffer()
{
    bufferController->previousBuffer();
}

void Editor::moveBufferLeft()
{
    bufferController->moveBufferLeft();
}

void Editor::moveBufferRight()
{
    bufferController->moveBufferRight();
}

void Editor::closeCurrentBuffer()
{
    bufferController->closeCurrentBuffer();
}

void Editor::listBuffers()
{
    bufferController->listBuffers();
}

int Editor::findBufferByFilename(const std::string& fname)
{
    return bufferController->findBufferByFilename(fname);
}

void Editor::saveBufferState()
{
    bufferController->saveBufferState();
}

void Editor::restoreBufferState()
{
    bufferController->restoreBufferState();
}

bool Editor::searchDefinitionInBuffer(
    Buffer* buf,
    const std::string& symbol,
    int& outY,
    int& outX)
{
    for(int y = 0; static_cast<size_t>(y) < buf->lines.size(); ++y)
    {
        const std::string& line = buf->lines[y];
        if(CppNavigationUtilities::isLikelyDefinition(line, symbol))
        {
            size_t pos = line.find(symbol);
            if(text_utils::is_found(pos))
            {
                outY = y;
                outX = static_cast<int>(pos);
                return true;
            }
        }
    }
    return false;
}

void Editor::openSymbolPopupForCursor()
{
#if !defined(UVIM_MINIMAL)

    closeSymbolPopup();
    if(!currentBuffer || !lines)
        return;

    std::string symbol = getSymbolUnderCursor();
    if(symbol.empty())
    {
        setStatusMessage("No symbol");
        needsFullRedraw = true;
        return;
    }

    int defY = -1;
    int defX = 0;
    std::string signature;

    bool memberCall = false;
    std::string memberObject;
    {
        const std::string& line = (*lines)[*cursorY];
        int x = *cursorX;
        if(x >= 0 && x < (int)line.size() &&
           CppNavigationUtilities::isIdent(line[x]))
        {
            int l = x;
            while(l > 0 && CppNavigationUtilities::isIdent(line[l - 1]))
                l--;
            int p = l - 1;
            while(p >= 0 && std::isspace((unsigned char)line[p]))
                --p;
            if(p >= 0 && line[p] == '.')
            {
                memberCall = true;
                int end = p - 1;
                while(end >= 0 && std::isspace((unsigned char)line[end]))
                    --end;
                int start = end;
                while(start >= 0 &&
                      CppNavigationUtilities::isIdent(line[start]))
                    --start;
                if(end >= 0)
                    memberObject =
                        line.substr((size_t)start + 1, (size_t)(end - start));
            }
            else if(p >= 1 && line[p] == '>' && line[p - 1] == '-')
            {
                memberCall = true;
                int end = p - 2;
                while(end >= 0 && std::isspace((unsigned char)line[end]))
                    --end;
                int start = end;
                while(start >= 0 &&
                      CppNavigationUtilities::isIdent(line[start]))
                    --start;
                if(end >= 0)
                    memberObject =
                        line.substr((size_t)start + 1, (size_t)(end - start));
            }
        }
    }

    auto resolve_return_type_for_function =
        [&](const std::string& funcName,
            const std::string& candidate,
            const std::vector<std::string>& currentLines) -> std::string
    {
        if(funcName.empty())
            return "";
        int y = -1;
        int x = 0;
        if(SymbolPopupUtilities::findDeclarationInLines(
               currentLines,
               funcName,
               y,
               x))
        {
            std::string type = SymbolPopupUtilities::extractTypeBeforeName(
                currentLines[y],
                funcName);
            if(!type.empty())
                return type;
        }

        std::string alternate = findAlternateFile(currentBuffer->filename);
        if(!alternate.empty())
        {
            std::vector<std::string> altLines;
            if(SymbolPopupUtilities::loadFileLines(alternate, altLines))
            {
                if(SymbolPopupUtilities::findDeclarationInLines(
                       altLines,
                       funcName,
                       y,
                       x))
                {
                    std::string type =
                        SymbolPopupUtilities::extractTypeBeforeName(
                            altLines[y],
                            funcName);
                    if(!type.empty())
                        return type;
                }
            }
        }

        if(candidate.rfind("std::", 0) == 0)
        {
            std::string base =
                SymbolPopupUtilities::lastQualifier(candidate.substr(5));
            std::string header = stdlib_goto::headerForSymbol(base);
            if(header.empty())
                header = stdlib_goto::headerForSymbol(funcName);
            if(!header.empty())
            {
                std::string headerPath =
                    CppNavigationUtilities::resolveSystemInclude(header);
                if(!headerPath.empty())
                {
                    std::vector<std::string> headerLines;
                    if(SymbolPopupUtilities::loadFileLines(
                           headerPath,
                           headerLines))
                    {
                        if(SymbolPopupUtilities::findDeclarationInLines(
                               headerLines,
                               funcName,
                               y,
                               x))
                        {
                            std::string type =
                                SymbolPopupUtilities::extractTypeBeforeName(
                                    headerLines[y],
                                    funcName);
                            if(!type.empty())
                                return type;
                        }
                    }
                }
            }
        }

        return "";
    };

    auto infer_auto_type_from_decl =
        [&](const std::string& declLine,
            const std::vector<std::string>& currentLines) -> std::string
    {
        size_t eq = declLine.find('=');
        if(text_utils::is_not_found(eq))
            return "";
        std::string_view rhs = std::string_view(declLine).substr(eq + 1);
        std::string candidate =
            SymbolPopupUtilities::extractInitializerTypeCandidate(rhs);
        if(candidate.empty())
            return "";
        std::string funcName = SymbolPopupUtilities::lastQualifier(candidate);
        std::string type =
            resolve_return_type_for_function(funcName, candidate, currentLines);
        if(!type.empty())
            return type;
        return candidate;
    };

    if(memberCall && !memberObject.empty())
    {
        int objY = -1;
        int objX = 0;
        if(CppNavigationUtilities::searchLocalDefinition(
               *lines,
               memberObject,
               *cursorY,
               *cursorX,
               objY,
               objX) ||
           CppNavigationUtilities::searchMemberDefinition(
               *lines,
               memberObject,
               objY,
               objX))
        {
            std::string declLine = (*lines)[objY];
            std::string typeToken = SymbolPopupUtilities::extractTypeBeforeName(
                declLine,
                memberObject);
            if(typeToken == "auto")
            {
                typeToken = infer_auto_type_from_decl(declLine, *lines);
            }
            if(!typeToken.empty())
            {
                std::string base =
                    SymbolPopupUtilities::lastQualifier(typeToken);
                std::string header = stdlib_goto::headerForSymbol(base);
                if(!header.empty())
                {
                    std::string headerPath =
                        CppNavigationUtilities::resolveSystemInclude(header);
                    if(!headerPath.empty())
                    {
                        std::vector<std::string> headerLines;
                        if(SymbolPopupUtilities::loadFileLines(
                               headerPath,
                               headerLines))
                        {
                            if(SymbolPopupUtilities::findDeclarationInLines(
                                   headerLines,
                                   symbol,
                                   defY,
                                   defX))
                            {
                                signature =
                                    SymbolPopupUtilities::collectSignatureLine(
                                        headerLines,
                                        defY,
                                        3);
                            }
                        }
                    }
                }
            }
        }
    }

    if(signature.empty() && symbolPrefix.rfind("std::", 0) == 0)
    {
        std::string base =
            SymbolPopupUtilities::lastQualifier(symbolPrefix.substr(5));
        std::string header = stdlib_goto::headerForSymbol(base);
        if(header.empty())
            header = stdlib_goto::headerForSymbol(symbol);
        if(!header.empty())
        {
            std::string headerPath =
                CppNavigationUtilities::resolveSystemInclude(header);
            if(!headerPath.empty())
            {
                std::vector<std::string> headerLines;
                if(SymbolPopupUtilities::loadFileLines(headerPath, headerLines))
                {
                    if(SymbolPopupUtilities::findDeclarationInLines(
                           headerLines,
                           symbol,
                           defY,
                           defX))
                    {
                        signature = SymbolPopupUtilities::collectSignatureLine(
                            headerLines,
                            defY,
                            3);
                    }
                }
            }
        }
    }

    if(signature.empty())
    {
        std::string alternate = findAlternateFile(currentBuffer->filename);
        if(!alternate.empty())
        {
            std::vector<std::string> altLines;
            if(SymbolPopupUtilities::loadFileLines(alternate, altLines))
            {
                if(SymbolPopupUtilities::findDeclarationInLines(
                       altLines,
                       symbol,
                       defY,
                       defX))
                    signature = SymbolPopupUtilities::collectSignatureLine(
                        altLines,
                        defY,
                        3);
            }
        }
    }

    if(signature.empty())
    {
        if(SymbolPopupUtilities::findDeclarationInLines(
               *lines,
               symbol,
               defY,
               defX))
        {
            signature =
                SymbolPopupUtilities::collectSignatureLine(*lines, defY, 3);
        }
        else if(
            CppNavigationUtilities::searchMemberDefinition(
                *lines,
                symbol,
                defY,
                defX))
        {
            signature =
                SymbolPopupUtilities::collectSignatureLine(*lines, defY, 1);
        }
        else if(
            CppNavigationUtilities::searchLocalDefinition(
                *lines,
                symbol,
                *cursorY,
                *cursorX,
                defY,
                defX))
        {
            signature =
                SymbolPopupUtilities::collectSignatureLine(*lines, defY, 1);
        }
    }

    if(signature.empty())
    {
        std::string qualified =
            symbolPrefix.empty() ? symbol : symbolPrefix + symbol;
        signature = qualified + "()";
    }

    symbolPopupText = std::move(signature);
    symbolPopupActive = true;
    symbolPopupModal = false;
    symbolPopupCursorX = *cursorX;
    symbolPopupCursorY = *cursorY;
    needsFullRedraw = true;
#else
    setStatusMessage("symbol tools disabled in this build");
#endif
}

void Editor::closeSymbolPopup()
{
    symbolPopupActive = false;
    symbolPopupModal = false;
    symbolPopupCursorX = -1;
    symbolPopupCursorY = -1;
    symbolPopupScroll = 0;
    symbolPopupText.clear();
    sizePopupEntries.clear();
    sizePopupBaseText.clear();
    sizePopupSelection = -1;
    needsFullRedraw = true;
}

void Editor::run()
{
    //    setStatusMessage("Welcome to uVim!");
    enableInteractiveTasks();
    draw();
    markFirstFrameDrawn();

    while(true)
    {
        if(session::takeCloseRequest)
        {
            const auto request = session::takeCloseRequest();
            if(request == session::CloseRequest::Force)
                command::execution::detail::clearAndExit();
            if(request == session::CloseRequest::SaveChecked)
            {
                if(!command::execution::detail::hasDirtyBuffers(*this))
                    command::execution::detail::clearAndExit();
                session::rejectCloseRequest();
            }
        }

        handleResize();
        serviceTasks();
        int c = Terminal::readKeyTimeout(50);
        if(c < 0)
        {
            // No key pressed, check if file has changed externally
            checkFileChanges();
#ifdef UVIM_ENABLE_SEARCH_TOOLS
            if(modeStateMachine)
            {
                if(auto* grep = modeStateMachine->getState<GrepSearchMode>())
                {
                    if(grep->processIdle(*this))
                        needsFullRedraw = true;
                }
            }
#endif
#ifdef UVIM_ENABLE_CLANGD_LSP
            if(currentMode != INSERT && !showGitBlame && !isByteBuffer())
            {
                syncClangdDiagnosticsIfNeeded(false);
                syncMlangSemanticTokensIfNeeded(false);
                syncCSharpLspIfNeeded(false);
            }
#endif
            if(currentBuffer && syntaxHighlighter &&
               currentBuffer->cppSyntaxIndexPrewarmDeferred &&
               isFileType<FileType::Cpp>() &&
               !syntaxHighlighter->isCppMemberIndexLoaded() &&
               std::chrono::steady_clock::now() >=
                   currentBuffer->cppSyntaxIndexPrewarmUntil)
            {
                currentBuffer->cppSyntaxIndexPrewarmDeferred = false;
                syntaxHighlighter->ensureCppMemberIndexLoaded();
                needsFullRedraw = true;
            }
            if(needsFullRedraw)
                draw();
            continue;
        }
        // Apply a burst of ready keys first, then render once.
        modeController->handleKeypress(c);
        while(!session::closePending || !session::closePending())
        {
            int next = Terminal::readKeyTimeout(0);
            if(next < 0)
                break;
            modeController->handleKeypress(next);
        }
        draw();
    }
}

void Editor::insertTab()
{
    editingController->insertTab();
}

void Editor::toggleCase()
{
    editingController->toggleCase();
}

void Editor::joinLines()
{
    editingController->joinLines();
}

void Editor::insertLineAbove()
{
    editingController->insertLineAbove();
}

void Editor::insertLineBelow()
{
    editingController->insertLineBelow();
}

void Editor::deleteCurrentLine()
{
    editingController->deleteCurrentLine();
}

void Editor::deleteToLineStart()
{
    editingController->deleteToLineStart();
}

void Editor::deleteCharAtCursor()
{
    editingController->deleteCharAtCursor();
}

void Editor::deleteCharBeforeCursor()
{
    editingController->deleteCharBeforeCursor();
}

void Editor::deleteWordBackward()
{
    editingController->deleteWordBackward();
}

void Editor::deleteWord()
{
    editingController->deleteWord();
}

void Editor::yankWord()
{
    editingController->yankWord();
}

void Editor::handleBackspace()
{
    editingController->handleBackspace();
}

void Editor::replaceCharAtCursor(char c)
{
    editingController->replaceCharAtCursor(c);
}

void Editor::beginChangeRecording(int count)
{
    editingController->beginChangeRecording(count);
}

void Editor::recordChangeKey(int key)
{
    editingController->recordChangeKey(key);
}

void Editor::deferChangeRecordingCommit()
{
    editingController->deferChangeRecordingCommit();
}

void Editor::commitChangeRecording()
{
    editingController->commitChangeRecording();
}

void Editor::cancelChangeRecording()
{
    editingController->cancelChangeRecording();
}

void Editor::finishChangeRecordingIfDeferred()
{
    editingController->finishChangeRecordingIfDeferred();
}

bool Editor::isRecordingChange() const
{
    return editingController->isRecordingChange();
}

bool Editor::isReplayingChange() const
{
    return editingController->isReplayingChange();
}

int Editor::readKeyRecorded()
{
    return editingController->readKeyRecorded();
}

void Editor::repeatLastChange(int times)
{
    editingController->repeatLastChange(times);
}

void Editor::insertUtf8Char(int c)
{
    editingController->insertUtf8Char(c);
}

void Editor::indentCurrentLine()
{
    editingController->indentCurrentLine();
}

void Editor::dedentCurrentLine()
{
    editingController->dedentCurrentLine();
}

void Editor::handleLinewiseOperator(char op, int count)
{
    editingController->handleLinewiseOperator(op, count);
}

// ============================================================================
// Extended Visual Mode Commands
// ============================================================================

void Editor::setVisualRange()
{
    visualController->setVisualRange();
}

void Editor::swapVisualEnds()
{
    visualController->swapVisualEnds();
}

void Editor::swapVisualBlockCorner()
{
    visualController->swapVisualBlockCorner();
}

void Editor::prepareBlockInsert(bool atEnd)
{
    visualController->prepareBlockInsert(atEnd);
}

void Editor::indentSelection()
{
    visualController->indentSelection();
}

void Editor::dedentSelection()
{
    visualController->dedentSelection();
}

void Editor::autoIndentSelection()
{
    visualController->autoIndentSelection();
}

void Editor::lowercaseSelection()
{
    visualController->lowercaseSelection();
}

void Editor::uppercaseSelection()
{
    visualController->uppercaseSelection();
}

void Editor::toggleCaseSelection()
{
    visualController->toggleCaseSelection();
}

void Editor::yankLineSelection()
{
    visualController->yankLineSelection();
}

void Editor::deleteLineSelection()
{
    visualController->deleteLineSelection();
}

void Editor::indentLineSelection()
{
    visualController->indentLineSelection();
}

void Editor::dedentLineSelection()
{
    visualController->dedentLineSelection();
}

void Editor::autoIndentLineSelection()
{
    visualController->autoIndentLineSelection();
}

void Editor::moveLeft(int count)
{
    cursorController->moveLeft(count);
}

void Editor::moveRight(int count)
{
    cursorController->moveRight(count);
}

void Editor::moveUp(int count)
{
    cursorController->moveUp(count);
}

void Editor::moveDown(int count)
{
    cursorController->moveDown(count);
}

void Editor::moveWordForward()
{
    cursorController->moveWordForward();
}

void Editor::moveWordBackward()
{
    cursorController->moveWordBackward();
}

void Editor::moveToEndOfWord()
{
    cursorController->moveToEndOfWord();
}

void Editor::moveToLineStart()
{
    cursorController->moveToLineStart();
}

void Editor::moveToLineEnd()
{
    cursorController->moveToLineEnd();
}

void Editor::moveToFirstLine()
{
    cursorController->moveToFirstLine();
}

void Editor::moveToLastLine()
{
    cursorController->moveToLastLine();
}

void Editor::moveToLine(int line)
{
    cursorController->moveToLine(line);
}

void Editor::jumpToRequestedLine(int line)
{
    if(!lines || lines->empty())
        return;
    const int count = static_cast<int>(lines->size());
    std::string message;
    if(line > count)
    {
        moveToLine(count - 1);
        message = "line " + std::to_string(line) + " not found (file has " +
                  std::to_string(count) + " lines): jumped to end";
    }
    else if(line < 1)
    {
        moveToLine(0);
        message =
            "line " + std::to_string(line) + " not found: jumped to start";
    }
    else
    {
        moveToLine(line - 1);
    }
    // Replace (or clear) only our own previous message, never others.
    if(!message.empty())
        setStatusMessage(message);
    else if(
        !lastLineJumpMessage_.empty() && statusMessage == lastLineJumpMessage_)
        setStatusMessage("");
    lastLineJumpMessage_ = message;
    centerScreen();
    needsFullRedraw = true;
}

void Editor::pushJumpLocation()
{
    cursorController->pushJumpLocation();
}

void Editor::jumpForward()
{
    cursorController->jumpForward();
}

void Editor::jumpBack()
{
    cursorController->jumpBack();
}

void Editor::restoreJumpLocation(const JumpLocation& loc)
{
    cursorController->restoreJumpLocation(loc);
}

void Editor::scrollHalfPageDown(bool visual)
{
    cursorController->scrollHalfPageDown(visual);
}

void Editor::scrollHalfPageUp(bool visual)
{
    cursorController->scrollHalfPageUp(visual);
}

void Editor::moveToMatchingBracket()
{
    cursorController->moveToMatchingBracket();
}

void Editor::findCharForward(char c)
{
    cursorController->findCharForward(c);
}

void Editor::findCharBackward(char c)
{
    cursorController->findCharBackward(c);
}

void Editor::moveToFirstNonBlank()
{
    cursorController->moveToFirstNonBlank();
}

void Editor::moveParagraphForward()
{
    cursorController->moveParagraphForward();
}

void Editor::moveParagraphBackward()
{
    cursorController->moveParagraphBackward();
}

void Editor::moveWordForwardBig()
{
    cursorController->moveWordForwardBig();
}

void Editor::moveWordBackwardBig()
{
    cursorController->moveWordBackwardBig();
}

void Editor::moveToEndOfWordBig()
{
    cursorController->moveToEndOfWordBig();
}

void Editor::findCharForwardBefore(char c)
{
    cursorController->findCharForwardBefore(c);
}

void Editor::findCharBackwardAfter(char c)
{
    cursorController->findCharBackwardAfter(c);
}

void Editor::scrollToTop()
{
    cursorController->scrollToTop();
}

void Editor::scrollToBottom()
{
    cursorController->scrollToBottom();
}

void Editor::scrollPageUp()
{
    cursorController->scrollPageUp();
}

void Editor::scrollPageDown()
{
    cursorController->scrollPageDown();
}

void Editor::moveToScreenTop()
{
    cursorController->moveToScreenTop();
}

void Editor::moveToScreenMiddle()
{
    cursorController->moveToScreenMiddle();
}

void Editor::moveToScreenBottom()
{
    cursorController->moveToScreenBottom();
}

void Editor::adjustViewport()
{
    cursorController->adjustViewport();
}

void Editor::adjustViewportForPane(PaneState& pane, int rows, int cols)
{
    cursorController->adjustViewportForPane(pane, rows, cols);
}

void Editor::centerScreen()
{
    cursorController->centerScreen();
}

void Editor::setMark(char mark)
{
    cursorController->setMark(mark);
}

void Editor::jumpToMark(char mark)
{
    cursorController->jumpToMark(mark);
}

// ============================================================================
// Misc Utilities
// ============================================================================

void Editor::goToFile()
{
    fileController->goToFile();
}

void Editor::showFileInfo()
{
    fileController->showFileInfo();
}

void Editor::forceFullRedraw()
{
    drawingController->forceFullRedraw();
}

Editor::RedrawFlag& Editor::RedrawFlag::operator=(bool value)
{
    if(editor)
        editor->setNeedsFullRedraw(value);
    return *this;
}

Editor::RedrawFlag::operator bool() const
{
    return editor && editor->needsFullRedrawValue();
}

void Editor::setNeedsFullRedraw(bool value)
{
    if(drawingController)
        drawingController->setNeedsFullRedraw(value);
}

bool Editor::needsFullRedrawValue() const
{
    return drawingController && drawingController->needsFullRedraw();
}

void Editor::setLastCursorScreenPosition(int row, int col)
{
    if(drawingController)
        drawingController->setLastCursorScreenPosition(row, col);
}

void Editor::executeOneNormalCommand(int key)
{
    switch(key)
    {
    case keyCode(typed::TypedKey::KEY_W):
        moveWordForward();
        break;
    case keyCode(typed::TypedKey::KEY_B):
        moveWordBackward();
        break;
    case keyCode(typed::TypedKey::KEY_E):
        moveToEndOfWord();
        break;
    case keyCode(typed::TypedKey::KEY_0):
        moveToLineStart();
        break;
    case keyCode(command::CommandKey::KEY_DOLLAR):
        moveToLineEnd();
        break;
    case keyCode(typed::TypedKey::KEY_H):
        moveLeft();
        break;
    case keyCode(typed::TypedKey::KEY_L):
        moveRight();
        break;
    case keyCode(typed::TypedKey::KEY_J):
        moveDown();
        adjustViewport();
        break;
    case keyCode(typed::TypedKey::KEY_K):
        moveUp();
        adjustViewport();
        break;
    default:
        break;
    }
}

// ============================================================================
// Command History
// ============================================================================

std::optional<std::string> Editor::commandHistoryUp()
{
    return commandController->commandHistoryUp();
}

std::optional<std::string> Editor::commandHistoryDown()
{
    return commandController->commandHistoryDown();
}

void Editor::startCommandPopup()
{
    commandController->startCommandPopup();
}

void Editor::cancelCommandPopup()
{
    commandController->cancelCommandPopup();
}

void Editor::updateCommandPopup(std::string_view query)
{
    commandController->updateCommandPopup(query);
}

void Editor::moveCommandPopupCursor(int delta)
{
    commandController->moveCommandPopupCursor(delta);
}

bool Editor::isCommandPopupActive() const
{
    return commandController->isCommandPopupActive();
}

std::optional<std::string> Editor::commandPopupSelection() const
{
    return commandController->commandPopupSelection();
}

void Editor::startCommandHistorySearch(std::string_view seed)
{
    commandController->startCommandHistorySearch(seed);
}

std::string Editor::cancelCommandHistorySearch()
{
    return commandController->cancelCommandHistorySearch();
}

std::string Editor::acceptCommandHistorySearch()
{
    return commandController->acceptCommandHistorySearch();
}

void Editor::updateCommandHistorySearchQuery(std::string_view query)
{
    commandController->updateCommandHistorySearchQuery(query);
}

void Editor::moveCommandHistorySearchCursor(int delta)
{
    commandController->moveCommandHistorySearchCursor(delta);
}

bool Editor::isCommandHistorySearchActive() const
{
    return commandController->isCommandHistorySearchActive();
}

const std::string& Editor::commandHistorySearchQuery() const
{
    return commandController->commandHistorySearchQuery();
}

void Editor::drawCommandPopup(std::string& output) const
{
    commandController->drawCommandPopup(output);
}

void Editor::drawCommandHistoryPopup(std::string& output) const
{
    commandController->drawCommandHistoryPopup(output);
}

std::vector<std::string> Editor::getCommandCompletions(std::string_view prefix)
{
    return commandController->getCommandCompletions(prefix);
}

std::vector<std::string> Editor::getCommandCompletions(
    std::string_view prefix,
    Mode mode)
{
    return commandController->getCommandCompletions(prefix, mode);
}

std::vector<std::string> Editor::getHelpCompletions(std::string_view prefix)
{
    return commandController->getHelpCompletions(prefix);
}

std::vector<std::string> Editor::getSetCompletions(std::string_view prefix)
{
    return commandController->getSetCompletions(prefix);
}

std::vector<std::string> Editor::getPathCompletions(std::string_view path)
{
    return commandController->getPathCompletions(path);
}

std::vector<std::string> Editor::getPathCompletionsRecursive(
    std::string_view path)
{
    return commandController->getPathCompletionsRecursive(path);
}

std::vector<std::string> Editor::getLocPathCompletions(std::string_view path)
{
    return commandController->getLocPathCompletions(path);
}

void Editor::deleteFilePrompt()
{
    fileController->deleteFilePrompt();
}

void Editor::renameFilePrompt()
{
    fileController->renameFilePrompt();
}

void Editor::createNewFilePrompt()
{
    fileController->createNewFilePrompt();
}

void Editor::createNewDirectoryPrompt()
{
    fileController->createNewDirectoryPrompt();
}

// ============================================================================
// Completion Helpers (for insert mode)
// ============================================================================

bool Editor::shouldTriggerCompletion()
{
    // Check if we should auto-trigger completion
    // Typically after typing an identifier character
    if(*cursorY >= (int)lines->size())
        return false;
    const std::string& line = (*lines)[*cursorY];
    if(*cursorX == 0)
        return false;

    char prevChar = line[*cursorX - 1];
    return text_utils::isIdent(prevChar) || prevChar == '-' || prevChar == '.';
}

void Editor::triggerCompletion()
{
    requestCompletion();
}

void Editor::nextCompletion()
{
    completionNext();
}

void Editor::previousCompletion()
{
    completionPrev();
}

#ifdef UVIM_ENABLE_CLANGD_LSP
static int utf16ToUtf8ByteOffset(const std::string& line, int utf16Offset)
{
    if(utf16Offset <= 0)
        return 0;

    int u16 = 0;
    int i = 0;
    while(i < (int)line.size() && u16 < utf16Offset)
    {
        unsigned char c = (unsigned char)line[i];
        int codepoint = 0;
        int len = 1;

        if(c < 0x80)
        {
            codepoint = c;
            len = 1;
        }
        else if((c & 0xE0) == 0xC0 && i + 1 < (int)line.size())
        {
            codepoint = ((c & 0x1F) << 6) | ((unsigned char)line[i + 1] & 0x3F);
            len = 2;
        }
        else if((c & 0xF0) == 0xE0 && i + 2 < (int)line.size())
        {
            codepoint = ((c & 0x0F) << 12) |
                        (((unsigned char)line[i + 1] & 0x3F) << 6) |
                        ((unsigned char)line[i + 2] & 0x3F);
            len = 3;
        }
        else if((c & 0xF8) == 0xF0 && i + 3 < (int)line.size())
        {
            codepoint = ((c & 0x07) << 18) |
                        (((unsigned char)line[i + 1] & 0x3F) << 12) |
                        (((unsigned char)line[i + 2] & 0x3F) << 6) |
                        ((unsigned char)line[i + 3] & 0x3F);
            len = 4;
        }

        int u16len = (codepoint <= 0xFFFF) ? 1 : 2;
        if(u16 + u16len > utf16Offset)
            break;

        u16 += u16len;
        i += len;
    }
    return i;
}
#endif

// ============================================================================
// Compatibility Aliases
// ============================================================================

void Editor::deleteToEndOfLine()
{
    deleteToLineEnd();
}

void Editor::switchToAlternateFile()
{
    jumpToAlternateFile();
}
