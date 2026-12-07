#include "asm_documentation.h"
#include "editor.h"
#ifdef UVIM_ENABLE_CLANGD_SERVER_LSP
#include "json_utils.h"
#include <atomic>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#endif
#include "log.h"
#include "os_compat.h"
#include "session.h"
#include "text_utils.h"
#include "theme.h"
#include <algorithm>
#include <array>
#include <cctype>
#include <chrono>
#include <clocale>
#include <cstdlib>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

#include <filesystem>
#include <memory>

namespace fs = std::filesystem;

static bool is_directory(std::string_view p)
{
    std::error_code ec;
    return fs::is_directory(fs::path(p), ec);
}

static bool is_regular_file(std::string_view p)
{
    std::error_code ec;
    return fs::is_regular_file(fs::path(p), ec);
}

static fs::path find_workspace_root(const std::vector<std::string>& args)
{
    std::error_code ec;
    fs::path base = fs::current_path(ec);
    if(!args.empty())
    {
        fs::path first = fs::path(args[0]);
        if(is_directory(args[0]))
            base = first;
        else if(is_regular_file(args[0]))
            base = first.parent_path();
    }
    if(base.empty())
        return fs::current_path(ec);

    fs::path dir = fs::absolute(base, ec);
    if(ec)
        dir = base;

    for(;;)
    {
        if(fs::exists(dir / ".clangd", ec) || fs::exists(dir / ".mlangd", ec))
            return dir;
        if(dir.has_parent_path())
        {
            fs::path parent = dir.parent_path();
            if(parent == dir)
                break;
            dir = parent;
        }
        else
        {
            break;
        }
    }

    return base;
}

static fs::path determine_browse_root(const std::vector<std::string>& args)
{
    std::error_code ec;
    fs::path base = fs::current_path(ec);
    if(!args.empty())
    {
        fs::path first = fs::path(args[0]);
        if(is_directory(args[0]))
            base = first;
        else if(is_regular_file(args[0]))
            base = first.parent_path();
    }

    if(base.empty())
        return fs::current_path(ec);

    fs::path absBase = fs::absolute(base, ec);
    if(!ec)
        return absBase;
    return base;
}

[[noreturn]] static void die(std::string_view msg, std::string_view arg = {});

#ifdef UVIM_ENABLE_CLANGD_SERVER_LSP
namespace ju = json_utils;

static bool is_ascii_alpha(char ch)
{
    return (ch >= 'A' && ch <= 'Z') || (ch >= 'a' && ch <= 'z');
}

static std::string maybe_windows_to_wsl_path(std::string_view input)
{
    if(input.size() < 3 || !is_ascii_alpha(input[0]) || input[1] != ':' ||
       (input[2] != '\\' && input[2] != '/'))
    {
        return {};
    }

    std::string out = "/mnt/";
    out.push_back(
        static_cast<char>(std::tolower(static_cast<unsigned char>(input[0]))));
    out.push_back('/');

    size_t i = 2;
    while(i < input.size() && (input[i] == '\\' || input[i] == '/'))
        ++i;

    for(; i < input.size(); ++i)
    {
        char ch = input[i];
        out.push_back(ch == '\\' ? '/' : ch);
    }
    return out;
}

static std::string rewrite_windows_paths_in_text(std::string_view text)
{
    auto is_delim = [](char ch)
    {
        return ch == ' ' || ch == '\t' || ch == '\r' || ch == '\n' ||
               ch == '\'' || ch == '"';
    };

    std::string out;
    out.reserve(text.size());

    size_t i = 0;
    while(i < text.size())
    {
        const bool maybePath = i + 2 < text.size() && is_ascii_alpha(text[i]) &&
                               text[i + 1] == ':' &&
                               (text[i + 2] == '\\' || text[i + 2] == '/');
        if(!maybePath)
        {
            out.push_back(text[i]);
            ++i;
            continue;
        }

        const bool quoted = (i > 0 && text[i - 1] == '"');
        size_t end = i + 3;
        if(quoted)
        {
            while(end < text.size() && text[end] != '"')
                ++end;
        }
        else
        {
            while(end < text.size() && !is_delim(text[end]))
                ++end;
        }

        std::string converted = maybe_windows_to_wsl_path(
            std::string_view(text.data() + i, end - i));
        if(converted.empty())
            out.append(text.data() + i, end - i);
        else
            out.append(converted);
        i = end;
    }
    return out;
}

static std::vector<fs::path> find_compile_commands_files_recursively(
    const fs::path& root);

static fs::path detect_compile_commands_file(
    const fs::path& sourceRoot,
    const std::string& ccdir)
{
    std::error_code ec;

    auto pick_from_dir = [&](const fs::path& dir) -> fs::path
    {
        fs::path direct = dir / "compile_commands.json";
        if(fs::exists(direct, ec) && fs::is_regular_file(direct, ec))
            return direct;
        const std::vector<fs::path> buildDirs = {
            "build",
            "build-debug",
            "build-release",
            "build_Debug",
            "build_Release",
            "Debug",
            "Release",
            "cmake-build-debug",
            "cmake-build-release",
            fs::path("out") / "build",
        };
        for(const fs::path& buildDir : buildDirs)
        {
            fs::path nested = dir / buildDir / "compile_commands.json";
            if(fs::exists(nested, ec) && fs::is_regular_file(nested, ec))
                return nested;
            ec.clear();
        }
        return {};
    };

    if(!ccdir.empty())
    {
        fs::path p(ccdir);
        if(fs::exists(p, ec) && fs::is_regular_file(p, ec))
            return p;
        if(fs::exists(p, ec) && fs::is_directory(p, ec))
            return pick_from_dir(p);
        return {};
    }

    return pick_from_dir(sourceRoot);
}

static void maybe_rewrite_entry_for_wsl(ju::Value& entry, ju::Alloc& alloc)
{
    auto rewrite_string_member = [&](const char* key, bool treatAsPath)
    {
        auto it = entry.FindMember(key);
        if(it == entry.MemberEnd() || !it->value.IsString())
            return;
        std::string value(it->value.GetString(), it->value.GetStringLength());
        std::string converted = treatAsPath
                                    ? maybe_windows_to_wsl_path(value)
                                    : rewrite_windows_paths_in_text(value);
        if(converted.empty())
            return;
        it->value.SetString(
            converted.c_str(),
            static_cast<ju::SizeType>(converted.size()),
            alloc);
    };

    rewrite_string_member("file", true);
    rewrite_string_member("directory", true);
    rewrite_string_member("command", false);
    rewrite_string_member("output", true);

    auto argsIt = entry.FindMember("arguments");
    if(argsIt == entry.MemberEnd() || !argsIt->value.IsArray())
        return;
    for(auto& arg : argsIt->value.GetArray())
    {
        if(!arg.IsString())
            continue;
        std::string value(arg.GetString(), arg.GetStringLength());
        std::string converted = maybe_windows_to_wsl_path(value);
        if(converted.empty())
            converted = rewrite_windows_paths_in_text(value);
        if(converted.empty())
            continue;
        arg.SetString(
            converted.c_str(),
            static_cast<ju::SizeType>(converted.size()),
            alloc);
    }
}

static std::string compile_entry_key(const ju::Value& entry)
{
    if(!entry.IsObject())
        return {};
    auto fileIt = entry.FindMember("file");
    if(fileIt == entry.MemberEnd() || !fileIt->value.IsString())
        return {};
    std::string
        file(fileIt->value.GetString(), fileIt->value.GetStringLength());
    fs::path filePath(file);

    auto dirIt = entry.FindMember("directory");
    if(!filePath.is_absolute() && dirIt != entry.MemberEnd() &&
       dirIt->value.IsString())
    {
        std::string
            directory(dirIt->value.GetString(), dirIt->value.GetStringLength());
        filePath = fs::path(directory) / filePath;
    }
    return filePath.lexically_normal().string();
}

static std::vector<fs::path> find_compile_commands_files_recursively(
    const fs::path& root)
{
    std::vector<fs::path> files;
    std::error_code ec;
    if(!fs::exists(root, ec) || !fs::is_directory(root, ec))
        return files;

    fs::recursive_directory_iterator
        it(root, fs::directory_options::skip_permission_denied, ec);
    fs::recursive_directory_iterator end;
    for(; it != end; it.increment(ec))
    {
        if(ec)
        {
            ec.clear();
            continue;
        }
        const fs::path p = it->path();
        if(it->is_directory(ec))
        {
            const std::string name = p.filename().string();
            if(name == ".git" || name == ".uvim")
                it.disable_recursion_pending();
            continue;
        }
        if(!it->is_regular_file(ec))
            continue;
        if(p.filename() == "compile_commands.json")
            files.push_back(p);
    }
    std::sort(files.begin(), files.end());
    return files;
}

static std::vector<fs::path> discover_compile_commands_sources(
    const fs::path& sourceRoot,
    const std::string& ccdir,
    bool collectAll)
{
    std::vector<fs::path> sourceFiles;
    if(collectAll)
    {
        fs::path searchBase = ccdir.empty() ? sourceRoot : fs::path(ccdir);
        sourceFiles = find_compile_commands_files_recursively(searchBase);
    }
    else
    {
        fs::path single = detect_compile_commands_file(sourceRoot, ccdir);
        if(!single.empty())
            sourceFiles.push_back(single);
    }
    return sourceFiles;
}

static bool regenerate_clangd_compile_commands(
    const fs::path& outputRoot,
    const std::vector<fs::path>& sourceFiles,
    bool windowsToWsl,
    bool failHard)
{
    if(sourceFiles.empty())
    {
        if(failHard)
            die("no compile_commands.json sources found");
        return false;
    }

    ju::Document merged;
    merged.SetArray();
    ju::Alloc& alloc = merged.GetAllocator();
    std::unordered_set<std::string> seen;

    for(const fs::path& dbPath : sourceFiles)
    {
        std::ifstream in(dbPath);
        if(!in.is_open())
        {
            std::cerr << "warning: cannot open " << dbPath.string() << "\n";
            continue;
        }
        ju::Document doc;
        if(!ju::parse(doc, in) || !doc.IsArray())
        {
            std::cerr << "warning: invalid compile_commands.json at "
                      << dbPath.string() << "\n";
            continue;
        }

        for(const auto& item : doc.GetArray())
        {
            if(!item.IsObject())
                continue;
            ju::Value outItem(ju::kObjectType);
            outItem.CopyFrom(item, alloc);
            if(windowsToWsl)
                maybe_rewrite_entry_for_wsl(outItem, alloc);

            std::string key = compile_entry_key(outItem);
            if(!key.empty() && seen.find(key) != seen.end())
                continue;
            if(!key.empty())
                seen.insert(std::move(key));
            merged.PushBack(outItem, alloc);
        }
    }

    fs::path outDir = outputRoot / ".uvim" / "clangd";
    std::error_code ec;
    fs::create_directories(outDir, ec);
    if(ec)
    {
        if(failHard)
            die("cannot create clangd compile_commands output dir",
                outDir.string());
        return false;
    }

    fs::path outFile = outDir / "compile_commands.json";
    fs::path tmpFile = outFile;
    tmpFile += ".tmp";
    std::ofstream out(tmpFile, std::ios::trunc);
    if(!out.is_open())
    {
        if(failHard)
            die("cannot write generated compile_commands.json",
                outFile.string());
        return false;
    }
    out << ju::stringify_pretty(merged, 2);
    out.close();
    if(!out)
    {
        if(failHard)
            die("failed writing generated compile_commands.json",
                outFile.string());
        return false;
    }

    fs::rename(tmpFile, outFile, ec);
    if(ec)
    {
        if(failHard)
            die("cannot replace generated compile_commands.json",
                outFile.string());
        return false;
    }
    return true;
}

static std::string prepare_clangd_compile_commands(
    const fs::path& sourceRoot,
    const fs::path& outputRoot,
    const std::string& ccdir,
    bool collectAll,
    bool windowsToWsl)
{
    if(!collectAll && !windowsToWsl)
    {
        fs::path single = detect_compile_commands_file(sourceRoot, ccdir);
        if(!single.empty())
            return single.parent_path().string();

        if(ccdir.empty())
        {
            std::vector<fs::path> sourceFiles =
                find_compile_commands_files_recursively(sourceRoot);
            if(sourceFiles.size() == 1)
                return sourceFiles.front().parent_path().string();
            if(sourceFiles.size() > 1 && regenerate_clangd_compile_commands(
                                             outputRoot,
                                             sourceFiles,
                                             false,
                                             false))
            {
                return (outputRoot / ".uvim" / "clangd").string();
            }
        }
        return ccdir;
    }

    std::vector<fs::path> sourceFiles =
        discover_compile_commands_sources(sourceRoot, ccdir, collectAll);
    if(sourceFiles.empty())
    {
        if(!ccdir.empty())
            die("no compile_commands.json found under", ccdir);
        if(collectAll)
            die("no compile_commands.json found under", sourceRoot.string());
        return ccdir;
    }

    if(!regenerate_clangd_compile_commands(
           outputRoot,
           sourceFiles,
           windowsToWsl,
           true))
    {
        return ccdir;
    }
    return (outputRoot / ".uvim" / "clangd").string();
}

class CompileCommandsSyncer
{
public:
    CompileCommandsSyncer(
        fs::path sourceRoot,
        fs::path outputRoot,
        std::string ccdir,
        bool collectAll,
        bool windowsToWsl)
        : sourceRoot_(std::move(sourceRoot)),
          outputRoot_(std::move(outputRoot)), sourceCcdir_(std::move(ccdir)),
          collectAll_(collectAll), windowsToWsl_(windowsToWsl)
    {
    }

    ~CompileCommandsSyncer()
    {
        stop();
    }

    void start()
    {
        if(!windowsToWsl_)
            return;
        running_.store(true, std::memory_order_release);
        worker_ = std::thread([this]() { run(); });
    }

    void stop()
    {
        running_.store(false, std::memory_order_release);
        if(worker_.joinable())
            worker_.join();
    }

private:
    void run()
    {
        while(running_.load(std::memory_order_acquire))
        {
            std::vector<fs::path> sources = discover_compile_commands_sources(
                sourceRoot_,
                sourceCcdir_,
                collectAll_);
            if(has_changes(sources))
            {
                if(!sources.empty())
                {
                    regenerate_clangd_compile_commands(
                        outputRoot_,
                        sources,
                        windowsToWsl_,
                        false);
                }
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(1500));
        }
    }

    bool has_changes(const std::vector<fs::path>& sources)
    {
        if(sources != lastSources_)
        {
            lastSources_ = sources;
            lastWriteTimes_.clear();
            for(const auto& p : sources)
            {
                std::error_code ec;
                fs::file_time_type t = fs::last_write_time(p, ec);
                if(!ec)
                    lastWriteTimes_[p.string()] = t;
            }
            return true;
        }

        for(const auto& p : sources)
        {
            std::error_code ec;
            fs::file_time_type t = fs::last_write_time(p, ec);
            if(ec)
                continue;
            const std::string key = p.string();
            auto it = lastWriteTimes_.find(key);
            if(it == lastWriteTimes_.end() || it->second != t)
            {
                lastWriteTimes_[key] = t;
                return true;
            }
        }
        return false;
    }

    fs::path sourceRoot_;
    fs::path outputRoot_;
    std::string sourceCcdir_;
    bool collectAll_ = false;
    bool windowsToWsl_ = false;
    std::atomic<bool> running_{false};
    std::thread worker_;
    std::vector<fs::path> lastSources_;
    std::unordered_map<std::string, fs::file_time_type> lastWriteTimes_;
};

#endif

[[noreturn]] static void die(std::string_view msg, std::string_view arg)
{
    std::cerr << "Error: " << msg;
    if(!arg.empty())
        std::cerr << ": " << arg;
    std::cerr << "\n";
    std::exit(2);
}

static bool split_eq(
    std::string_view s,
    std::string_view& key,
    std::string_view& value)
{
    if(auto pos = s.find('='); text_utils::is_found(pos))
    {
        key = s.substr(0, pos);
        value = s.substr(pos + 1);
        return true;
    }
    return false;
}

static std::string_view require_value(
    std::string_view opt,
    int& i,
    int argc,
    char* argv[],
    std::string_view inline_value)
{
    if(!inline_value.empty())
        return inline_value;
    if(i + 1 >= argc)
        die("missing value for option", opt);
    return std::string_view{argv[++i]};
}

static std::string_view default_config_contents()
{
    static constexpr char kDefaultConfig[] = R"([editor]
tabspaces = 4
autobraces = true
autoquotes = true
autobracesinstrings = true
autotags = true
autocomplete = true
autodetectlsps = true
emitlsp = true
formatonsave = true
gdcenter = true
# Alt-H/J/K/L/X for the Ctrl+Shift keys (:help keys). Detected by default.
# iskitty = false

[editor.filebrowser]
fuzzy = false

[editor.status]
lspgap = 7

[editor.syntax]
json = true
yaml = true

[editor.syntax.cpp]
semantic_tokens = true
locals_color = "normal"
member_color = "member"

[editor.syntax.mlang]
semantic_tokens = true
highlight_types = true
highlight_builtin_docs = true

[editor.syntax.robot]
keywords = "if, else, end, for, while, try, except, finally, return, break, continue, skip, fail, run, keyword, library, resource, variables, documentation, tags, metadata, setup, teardown, suite, test, task, template, timeout, default, force"
highlight_titles = true
highlight_calls = true
custom_keywords = ""
settings = "resource, library, variables, documentation, metadata, suite setup, suite teardown, test setup, test teardown, task setup, task teardown, test template, task template, test timeout, task timeout, force tags, default tags"

[editor.python]
formatter = "ruff"

[theme.base]
fg = "#e0def4"
bg = "#1f1d2e"

[theme.ui]
dim = "#6e6a86"
accent = "#c4a7e7"
info = "#9ccfd8"
warning = "#f6c177"
success = "#9ece6a"
error = "#eb6f92"
directory = "#3e8fb0"
gutter = "#3e8fb0"
prompt = "#9ece6a"

[theme.statusline]
fg = "#e0def4"
bg = "#26233a"

[theme.selection]
fg = "#e0def4"
bg = "#403d52"

[theme.cursor]
fg = "#1f1d2e"
bg = "#f6c177"

[theme.search]
fg = "#1f1d2e"
bg = "#ebbcba"

[theme.panel]
fg = "#e0def4"
bg = "#2a283e"

[theme.syntax]
normal = "#e0def4"
keyword = "#c4a7e7"
type = "#b7a3db"
string = "#9ece6a"
char = "#9ece6a"
comment = "#6e6a86"
preprocessor = "#f6c177"
number = "#eb6f92"
operator = "#f6c177"
function = "#6b86c9"
member = "#a6a4b5"
)";
    return std::string_view{kDefaultConfig, sizeof(kDefaultConfig) - 1};
}

static std::vector<std::string> split_args(std::string_view input)
{
    std::vector<std::string> out;
    size_t i = 0;
    while(i < input.size())
    {
        while(i < input.size() && (input[i] == ' ' || input[i] == '\t'))
            ++i;
        if(i >= input.size())
            break;
        size_t start = i;
        while(i < input.size() && input[i] != ' ' && input[i] != '\t')
            ++i;
        out.emplace_back(input.substr(start, i - start));
    }
    return out;
}

static std::string strip_surrounding_quotes(std::string path)
{
    while(path.size() >= 2)
    {
        const char first = path.front();
        const char last = path.back();
        if((first == '"' && last == '"') || (first == '\'' && last == '\''))
            path = path.substr(1, path.size() - 2);
        else
            break;
    }
    return path;
}

static std::string find_in_path(const std::string& exe)
{
    if(exe.empty())
        return "";

    std::vector<std::string> executableNames{exe};
#ifdef _WIN32
    const bool hasExtension = fs::path(exe).has_extension();
    if(!hasExtension)
    {
        const char* pathext = std::getenv("PATHEXT");
        std::string extensions =
            (pathext && *pathext) ? pathext : ".COM;.EXE;.BAT;.CMD";
        size_t extStart = 0;
        while(extStart <= extensions.size())
        {
            size_t extEnd = extensions.find(';', extStart);
            if(text_utils::is_not_found(extEnd))
                extEnd = extensions.size();
            if(extEnd > extStart)
            {
                std::string ext =
                    extensions.substr(extStart, extEnd - extStart);
                if(!ext.empty() && ext[0] != '.')
                    ext.insert(ext.begin(), '.');
                executableNames.push_back(exe + ext);
            }
            if(extEnd == extensions.size())
                break;
            extStart = extEnd + 1;
        }
    }
#endif

    auto existing_regular_file = [](const fs::path& candidate) -> bool
    {
        std::error_code ec;
        return fs::exists(candidate, ec) && fs::is_regular_file(candidate, ec);
    };

    fs::path exePath(exe);
    if(exePath.is_absolute() || text_utils::contains(exe, '/') ||
       text_utils::contains(exe, '\\'))
    {
        for(const auto& name : executableNames)
        {
            fs::path candidate = (name == exe) ? exePath : fs::path(name);
            if(existing_regular_file(candidate))
                return candidate.string();
        }
        return "";
    }

    const char* path = std::getenv("PATH");
    if(!path || !*path)
        return "";

    std::string_view pathView{path};
    size_t start = 0;
    while(start < pathView.size())
    {
#ifdef _WIN32
        size_t end = pathView.find(';', start);
#else
        size_t end = pathView.find(':', start);
#endif
        if(text_utils::is_not_found(end))
            end = pathView.size();
        if(end > start)
        {
            fs::path dir(std::string(pathView.substr(start, end - start)));
            for(const auto& name : executableNames)
            {
                fs::path candidate = dir / name;
                if(existing_regular_file(candidate))
                    return candidate.string();
            }
        }
        start = end + 1;
    }
    return "";
}

static std::string find_site_packages(const fs::path& venv)
{
    std::error_code ec;
    fs::path lib = venv / "lib";
    if(!fs::exists(lib, ec))
        lib = venv / "lib64";
    if(!fs::exists(lib, ec) || !fs::is_directory(lib, ec))
        return "";

    for(const auto& entry : fs::directory_iterator(lib, ec))
    {
        if(ec)
            break;
        if(!entry.is_directory(ec))
            continue;
        std::string name = entry.path().filename().string();
        if(name.rfind("python", 0) != 0)
            continue;
        fs::path sp = entry.path() / "site-packages";
        if(fs::exists(sp, ec) && fs::is_directory(sp, ec))
            return sp.string();
    }
    return "";
}

static void prepend_env_path(const char* key, const std::string& value)
{
    if(value.empty())
        return;
    const char* old = std::getenv(key);
    std::string merged = value;
    if(old && *old)
    {
        merged += ":";
        merged += old;
    }
    setenv(key, merged.c_str(), 1);
}

static std::string find_project_config()
{
    std::vector<std::string> names = {"uvim.toml", ".uvim.toml"};
    std::error_code ec;
    fs::path cwd = fs::current_path(ec);
    if(ec)
        return "";

    for(const auto& name : names)
    {
        fs::path candidate = cwd / name;
        if(fs::exists(candidate, ec) && fs::is_regular_file(candidate, ec))
            return candidate.string();
    }
    return "";
}

namespace cli
{
constexpr std::string_view kHelp = "--help";
constexpr std::string_view kVersion = "--version";
constexpr std::string_view kBin = "--bin";
constexpr std::string_view kHex = "--hex";
constexpr std::string_view kConfig = "--config";
constexpr std::string_view kInitConfig = "--init-config";
constexpr std::string_view kClangd = "--clangd";
constexpr std::string_view kCcdir = "--ccdir";
constexpr std::string_view kCcCollectAll = "--cc-collect-all";
constexpr std::string_view kCcWindowsToWsl = "--cc-windows-to-wsl";
constexpr std::string_view kClangdPath = "--clangd-path";
constexpr std::string_view kQueryDriver = "--query-driver";
constexpr std::string_view kRobotLsp = "--robot-lsp";
constexpr std::string_view kRobotLspPath = "--robot-lsp-path";
constexpr std::string_view kRobotLspArgs = "--robot-lsp-args";
constexpr std::string_view kPythonLsp = "--python-lsp";
constexpr std::string_view kPythonLspPath = "--python-lsp-path";
constexpr std::string_view kPythonLspArgs = "--python-lsp-args";
constexpr std::string_view kMlangLsp = "--mlang-lsp";
constexpr std::string_view kMlangLspPath = "--mlang-lsp-path";
constexpr std::string_view kMlangLspArgs = "--mlang-lsp-args";
constexpr std::string_view kHtmlLsp = "--html-lsp";
constexpr std::string_view kHtmlLspPath = "--html-lsp-path";
constexpr std::string_view kHtmlLspArgs = "--html-lsp-args";
constexpr std::string_view kCssLsp = "--css-lsp";
constexpr std::string_view kCssLspPath = "--css-lsp-path";
constexpr std::string_view kCssLspArgs = "--css-lsp-args";
constexpr std::string_view kJsonLsp = "--json-lsp";
constexpr std::string_view kJsonLspPath = "--json-lsp-path";
constexpr std::string_view kJsonLspArgs = "--json-lsp-args";
constexpr std::string_view kTsLsp = "--ts-lsp";
constexpr std::string_view kTsLspPath = "--ts-lsp-path";
constexpr std::string_view kTsLspArgs = "--ts-lsp-args";
constexpr std::string_view kCSharpLsp = "--csharp-lsp";
constexpr std::string_view kCSharpLspPath = "--csharp-lsp-path";
constexpr std::string_view kCSharpLspArgs = "--csharp-lsp-args";
constexpr std::string_view kTheme = "--theme";
constexpr std::string_view kNoGitIndex = "--no-git-index";
constexpr std::string_view kNoGitignore = "--no-gitignore";
constexpr std::string_view kLogFile = "--log-file";
constexpr std::string_view kLogColors = "--log-colors";
constexpr std::string_view kLogDir = "--log-dir";
constexpr std::string_view kEnableLog = "--enable-log";
constexpr std::string_view kMlangLogLevel = "--log-level";
constexpr std::string_view kAsmDocsFetch = "--asm-docs-fetch";

struct HelpRow
{
    std::string_view option;
    std::string_view description;
};

constexpr HelpRow kHelpGeneral[] = {
    {kHelp, "Show this help and exit"},
    {kVersion, "Show version and exit"},
#ifdef UVIM_ENABLE_HEX_EDITOR
    {"-b, --bin", "Open files in the binary bit editor (0s and 1s)"},
    {kHex, "Open files in the hex editor"},
#endif
};

#ifdef UVIM_ENABLE_SESSIONS
constexpr HelpRow kHelpSessions[] = {
    {"-ns, --newsession <name>", "Start and attach to a named server"},
    {"--ip <host>", "Start the server on this SSH host (default: 127.0.0.1)"},
    {"--port <port>", "Listen on this server port (default: a free port)"},
    {"--attach, --session <name>", "Attach to a saved local or remote session"},
    {"--close <name>", "Stop the named server if its buffers are saved"},
    {"-s, --sessions", "Refresh and list saved session names and their endpoints"},
    {"--updatesessions", "Check saved endpoints and remove stale sessions"},
    {"--clearsessions", "Force-close all saved sessions and remove stale entries"},
};
#endif

constexpr std::array<HelpRow, 3> kHelpConfig = {{
    {"--config <path>", "Use custom config path"},
    {"--init-config [path]",
     "Write default config to $XDG_CONFIG_HOME/uvim/config.toml (defaults to "
     "~/.config/uvim/config.toml) and exit"},
    {"--theme <path>", "Load theme TOML from path"},
}};

[[maybe_unused]] constexpr std::array<HelpRow, 2> kHelpFileIndex = {{
    {kNoGitIndex, "Disable git-backed file indexing for fuzzy find and grep"},
    {kNoGitignore, "Disable .gitignore filtering at startup"},
}};

[[maybe_unused]] constexpr std::array<HelpRow, 6> kHelpClangdLsp = {{
    {kClangd, "Enable clangd LSP"},
    {"--ccdir <dir>", "Compile commands dir for clangd"},
    {"--cc-collect-all",
     "Merge all compile_commands.json files recursively for clangd"},
    {"--cc-windows-to-wsl",
     "WSL mode: rewrite Windows paths and write merged db under startup dir"},
    {"--clangd-path <path>", "Path to clangd binary"},
    {"--query-driver <list>", "clangd query-driver allowlist"},
}};

[[maybe_unused]] constexpr std::array<HelpRow, 3> kHelpRobotLsp = {{
    {kRobotLsp, "Enable Robot Framework LSP"},
    {"--robot-lsp-path <path>", "Path to Robot LSP server"},
    {"--robot-lsp-args <args>", "Extra args for Robot LSP (space-separated)"},
}};

[[maybe_unused]] constexpr std::array<HelpRow, 3> kHelpPythonLsp = {{
    {kPythonLsp, "Enable Python LSP"},
    {"--python-lsp-path <path>", "Path to Python LSP server"},
    {"--python-lsp-args <args>", "Extra args for Python LSP (space-separated)"},
}};

[[maybe_unused]] constexpr std::array<HelpRow, 3> kHelpMlangLsp = {{
    {kMlangLsp, "Enable Mlang LSP"},
    {"--mlang-lsp-path <path>", "Path to Mlang LSP server"},
    {"--mlang-lsp-args <args>", "Extra args for Mlang LSP (space-separated)"},
}};

[[maybe_unused]] constexpr std::array<HelpRow, 3> kHelpHtmlLsp = {{
    {kHtmlLsp, "Enable HTML LSP"},
    {"--html-lsp-path <path>", "Path to HTML LSP server"},
    {"--html-lsp-args <args>", "Extra args for HTML LSP (space-separated)"},
}};

[[maybe_unused]] constexpr std::array<HelpRow, 3> kHelpCssLsp = {{
    {kCssLsp, "Enable CSS LSP"},
    {"--css-lsp-path <path>", "Path to CSS LSP server"},
    {"--css-lsp-args <args>", "Extra args for CSS LSP (space-separated)"},
}};

[[maybe_unused]] constexpr std::array<HelpRow, 3> kHelpJsonLsp = {{
    {kJsonLsp, "Enable JSON LSP"},
    {"--json-lsp-path <path>", "Path to JSON LSP server"},
    {"--json-lsp-args <args>", "Extra args for JSON LSP (space-separated)"},
}};

[[maybe_unused]] constexpr std::array<HelpRow, 3> kHelpTsLsp = {{
    {kTsLsp, "Enable TypeScript/JavaScript LSP"},
    {"--ts-lsp-path <path>", "Path to TS/JS LSP server"},
    {"--ts-lsp-args <args>", "Extra args for TS/JS LSP (space-separated)"},
}};

[[maybe_unused]] constexpr std::array<HelpRow, 3> kHelpCSharpLsp = {{
    {kCSharpLsp,
     "Start the C# LSP at startup (otherwise on the first .cs file)"},
    {"--csharp-lsp-path <path>",
     "C# LSP server: csharp-ls (default) or OmniSharp"},
    {"--csharp-lsp-args <args>", "Extra args for the C# LSP (space-separated)"},
}};

[[maybe_unused]] constexpr std::array<HelpRow, 4> kHelpMlangLogging = {{
    {"--enable-log[=info|debug|verbose]",
     "Enable mlangd-mla logging; info=INFO/WARN/ERROR, debug=+DEBUG, "
     "verbose=+VERBOSE"},
    {"--log-level <info|debug|verbose>",
     "Set mlangd-mla log level (implies --enable-log)"},
    {"--log-colors",
     "Enable colored [INFO/WARN/ERROR/DEBUG/VERBOSE] tags in mlangd-mla log"},
    {"--log-dir <dir>",
     "Set mlangd-mla log directory (default file: /tmp/mlangd-mla.log)"},
}};

[[maybe_unused]] constexpr std::array<HelpRow, 1> kHelpUvimLogging = {{
    {"--log-file <path>", "uvim log file (requires logging-enabled build)"},
}};

[[maybe_unused]] constexpr std::array<HelpRow, 1> kHelpAsmDocs = {{
    {kAsmDocsFetch, "Fetch original asm instruction docs for gd cache"},
}};

struct Options
{
    bool showHelp = false;
    bool showVersion = false;
    std::optional<HexBuffer::Format> byteFormat;
    bool initConfig = false;
    bool logColors = false;
    bool mlangEnableLog = false;
    bool mlangLogColors = false;
    std::string mlangEnableLogMode = "info";
    bool useClangd = false;
    bool useRobotLsp = false;
    bool usePythonLsp = false;
    bool useMlangLsp = false;
    bool useHtmlLsp = false;
    bool useCssLsp = false;
    bool useJsonLsp = false;
    bool useTsLsp = false;
    bool useCSharpLsp = false;
    bool ccCollectAll = false;
    bool ccWindowsToWsl = false;
    bool useGitFileIndex = true;
    bool respectGitignore = true;
    bool asmDocsFetch = false;

    std::string ccdir;
    std::string clangdPath = "clangd";
    std::string queryDriver;
    std::string robotLspPath = "robotframework-lsp";
    std::string robotLspArgs;
    std::string pythonLspPath = "pyright-langserver";
    std::string pythonLspArgs;
    std::string mlangLspPath = "mlangd-mla";
    std::string mlangLspArgs;
    std::string htmlLspPath = "vscode-html-language-server";
    std::string htmlLspArgs;
    std::string cssLspPath = "vscode-css-language-server";
    std::string cssLspArgs;
    std::string jsonLspPath = "vscode-json-language-server";
    std::string jsonLspArgs;
    std::string tsLspPath = "typescript-language-server";
    std::string tsLspArgs;
    std::string csharpLspPath = "csharp-ls";
    std::string csharpLspArgs;
    std::string logFile;
    std::string mlangLogDir;
    std::string customConfig;
    std::string initConfigPath;
    std::string themePath;
    std::vector<std::string> args;
};

class CommandLine
{
public:
    static void print_help(const char* exe)
    {
        std::cout << "Usage:\n"
                  << "  " << exe << " [options] [file"
#ifdef UVIM_ENABLE_BROWSER_TOOLS
                  << "|dir"
#endif
                  << "]\n"
#ifdef UVIM_ENABLE_SESSIONS
                  << "  " << exe << " --newsession <name> [--ip <host>] [--port <port>] [file|dir]\n"
                  << "  " << exe << " --attach <name>\n"
                  << "  " << exe << " --close <name>\n"
                  << "  " << exe << " --sessions | -s\n"
                  << "  " << exe << " --updatesessions | --clearsessions\n"
#endif
                  << "\nOptions:\n";

        size_t maxOptLen = 0;
        auto scan = [&](const auto& rows)
        {
            for(const auto& row : rows)
                maxOptLen = std::max(maxOptLen, row.option.size());
        };
        scan(kHelpGeneral);
#ifdef UVIM_ENABLE_SESSIONS
        scan(kHelpSessions);
#endif
        scan(kHelpConfig);
#if defined(UVIM_ENABLE_BROWSER_TOOLS) || defined(UVIM_ENABLE_SEARCH_TOOLS) || \
    defined(UVIM_ENABLE_AUXILIARY_VIEWS)
        scan(kHelpFileIndex);
#endif
#ifdef UVIM_ENABLE_CLANGD_SERVER_LSP
        scan(kHelpClangdLsp);
#endif
#ifdef UVIM_ENABLE_ROBOT_LSP
        scan(kHelpRobotLsp);
#endif
#ifdef UVIM_ENABLE_PYTHON_LSP
        scan(kHelpPythonLsp);
#endif
#ifdef UVIM_ENABLE_MLANG_LSP
        scan(kHelpMlangLsp);
#endif
#ifdef UVIM_ENABLE_HTML_LSP
        scan(kHelpHtmlLsp);
#endif
#ifdef UVIM_ENABLE_CSS_LSP
        scan(kHelpCssLsp);
#endif
#ifdef UVIM_ENABLE_JSON_LSP
        scan(kHelpJsonLsp);
#endif
#ifdef UVIM_ENABLE_TS_LSP
        scan(kHelpTsLsp);
#endif
#ifdef UVIM_ENABLE_CSHARP_LSP
        scan(kHelpCSharpLsp);
#endif
#ifdef UVIM_ENABLE_MLANG_LSP
        scan(kHelpMlangLogging);
#endif
#if defined(UVIM_DEBUG_LOGGING) || defined(UVIM_DEBUG_LSP)
        scan(kHelpUvimLogging);
#endif
#ifdef UVIM_ENABLE_ASM_DOCS
        scan(kHelpAsmDocs);
#endif

        auto print_section = [&](std::string_view title, const auto& rows)
        {
            std::cout << "  " << title << "\n";
            for(const auto& row : rows)
            {
                std::cout << "    " << std::left
                          << std::setw((int)maxOptLen + 2) << row.option
                          << row.description << "\n";
            }
            std::cout << "\n";
        };

        print_section("General:", kHelpGeneral);
#ifdef UVIM_ENABLE_SESSIONS
        print_section("Sessions:", kHelpSessions);
#endif
        print_section("Config:", kHelpConfig);
#if defined(UVIM_ENABLE_BROWSER_TOOLS) || defined(UVIM_ENABLE_SEARCH_TOOLS) || \
    defined(UVIM_ENABLE_AUXILIARY_VIEWS)
        print_section("File indexing:", kHelpFileIndex);
#endif
#ifdef UVIM_ENABLE_CLANGD_SERVER_LSP
        print_section("clangd LSP:", kHelpClangdLsp);
#endif
#ifdef UVIM_ENABLE_ROBOT_LSP
        print_section("Robot LSP:", kHelpRobotLsp);
#endif
#ifdef UVIM_ENABLE_PYTHON_LSP
        print_section("Python LSP:", kHelpPythonLsp);
#endif
#ifdef UVIM_ENABLE_MLANG_LSP
        print_section("Mlang LSP:", kHelpMlangLsp);
#endif
#ifdef UVIM_ENABLE_HTML_LSP
        print_section("HTML LSP:", kHelpHtmlLsp);
#endif
#ifdef UVIM_ENABLE_CSS_LSP
        print_section("CSS LSP:", kHelpCssLsp);
#endif
#ifdef UVIM_ENABLE_JSON_LSP
        print_section("JSON LSP:", kHelpJsonLsp);
#endif
#ifdef UVIM_ENABLE_TS_LSP
        print_section("TypeScript/JavaScript LSP:", kHelpTsLsp);
#endif
#ifdef UVIM_ENABLE_CSHARP_LSP
        print_section("C# LSP:", kHelpCSharpLsp);
#endif
#ifdef UVIM_ENABLE_MLANG_LSP
        print_section("mlangd-mla Logging:", kHelpMlangLogging);
#endif
#if defined(UVIM_DEBUG_LOGGING) || defined(UVIM_DEBUG_LSP)
        print_section("uvim Debug Logging:", kHelpUvimLogging);
#endif
#ifdef UVIM_ENABLE_ASM_DOCS
        print_section("Assembly docs:", kHelpAsmDocs);
#endif
    }

    static Options parse(int argc, char* argv[])
    {
        Options opts;
        bool parse_options = true;
        bool sawOptionValue = false;

        for(int i = 1; i < argc; ++i)
        {
            std::string_view a{argv[i]};

            if(parse_options && a == "--")
            {
                parse_options = false;
                continue;
            }

            if(parse_options && (a == "-b" || a == kHex || a == kBin))
            {
#ifdef UVIM_ENABLE_HEX_EDITOR
                opts.byteFormat = a == kHex ? HexBuffer::Format::Hex
                                            : HexBuffer::Format::Bits;
                continue;
#else
                die("hex and bit editors are disabled in this build", a);
#endif
            }

            if(parse_options && a.rfind("--", 0) == 0)
            {
                std::string_view key, val;
                if(!split_eq(a, key, val))
                {
                    key = a;
                    val = {};
                }

                if(key == kHelp)
                {
                    opts.showHelp = true;
                }
                else if(key == "--binary")
                {
                    die("unknown option", key);
                }
                else if(key == kVersion)
                {
                    opts.showVersion = true;
                }
                else if(key == kClangd)
                {
                    opts.useClangd = true;
                }
                else if(key == kCcdir)
                {
                    opts.ccdir =
                        std::string(require_value(key, i, argc, argv, val));
                    sawOptionValue = true;
                }
                else if(key == kCcCollectAll)
                {
                    opts.ccCollectAll = true;
                }
                else if(key == kCcWindowsToWsl)
                {
                    opts.ccWindowsToWsl = true;
                }
                else if(key == kClangdPath)
                {
                    opts.clangdPath =
                        std::string(require_value(key, i, argc, argv, val));
                    sawOptionValue = true;
                }
                else if(key == kQueryDriver)
                {
                    opts.queryDriver =
                        std::string(require_value(key, i, argc, argv, val));
                    sawOptionValue = true;
                }
                else if(key == kRobotLsp)
                {
                    opts.useRobotLsp = true;
                }
                else if(key == kRobotLspPath)
                {
                    opts.robotLspPath =
                        std::string(require_value(key, i, argc, argv, val));
                    sawOptionValue = true;
                }
                else if(key == kRobotLspArgs)
                {
                    opts.robotLspArgs =
                        std::string(require_value(key, i, argc, argv, val));
                    sawOptionValue = true;
                }
                else if(key == kPythonLsp)
                {
                    opts.usePythonLsp = true;
                }
                else if(key == kPythonLspPath)
                {
                    opts.pythonLspPath =
                        std::string(require_value(key, i, argc, argv, val));
                    sawOptionValue = true;
                }
                else if(key == kPythonLspArgs)
                {
                    opts.pythonLspArgs =
                        std::string(require_value(key, i, argc, argv, val));
                    sawOptionValue = true;
                }
                else if(key == kMlangLsp)
                {
                    opts.useMlangLsp = true;
                }
                else if(key == kMlangLspPath)
                {
                    opts.mlangLspPath =
                        std::string(require_value(key, i, argc, argv, val));
                    sawOptionValue = true;
                }
                else if(key == kMlangLspArgs)
                {
                    opts.mlangLspArgs =
                        std::string(require_value(key, i, argc, argv, val));
                    sawOptionValue = true;
                }
                else if(key == kHtmlLsp)
                {
                    opts.useHtmlLsp = true;
                }
                else if(key == kHtmlLspPath)
                {
                    opts.htmlLspPath =
                        std::string(require_value(key, i, argc, argv, val));
                    sawOptionValue = true;
                }
                else if(key == kHtmlLspArgs)
                {
                    opts.htmlLspArgs =
                        std::string(require_value(key, i, argc, argv, val));
                    sawOptionValue = true;
                }
                else if(key == kCssLsp)
                {
                    opts.useCssLsp = true;
                }
                else if(key == kCssLspPath)
                {
                    opts.cssLspPath =
                        std::string(require_value(key, i, argc, argv, val));
                    sawOptionValue = true;
                }
                else if(key == kCssLspArgs)
                {
                    opts.cssLspArgs =
                        std::string(require_value(key, i, argc, argv, val));
                    sawOptionValue = true;
                }
                else if(key == kJsonLsp)
                {
                    opts.useJsonLsp = true;
                }
                else if(key == kJsonLspPath)
                {
                    opts.jsonLspPath =
                        std::string(require_value(key, i, argc, argv, val));
                    sawOptionValue = true;
                }
                else if(key == kJsonLspArgs)
                {
                    opts.jsonLspArgs =
                        std::string(require_value(key, i, argc, argv, val));
                    sawOptionValue = true;
                }
                else if(key == kTsLsp)
                {
                    opts.useTsLsp = true;
                }
                else if(key == kTsLspPath)
                {
                    opts.tsLspPath =
                        std::string(require_value(key, i, argc, argv, val));
                    sawOptionValue = true;
                }
                else if(key == kTsLspArgs)
                {
                    opts.tsLspArgs =
                        std::string(require_value(key, i, argc, argv, val));
                    sawOptionValue = true;
                }
                else if(key == kCSharpLsp)
                {
                    opts.useCSharpLsp = true;
                }
                else if(key == kCSharpLspPath)
                {
                    opts.csharpLspPath =
                        std::string(require_value(key, i, argc, argv, val));
                    sawOptionValue = true;
                }
                else if(key == kCSharpLspArgs)
                {
                    opts.csharpLspArgs =
                        std::string(require_value(key, i, argc, argv, val));
                    sawOptionValue = true;
                }
                else if(key == kTheme)
                {
                    opts.themePath =
                        std::string(require_value(key, i, argc, argv, val));
                    sawOptionValue = true;
                }
                else if(key == kNoGitIndex)
                {
                    opts.useGitFileIndex = false;
                }
                else if(key == kNoGitignore)
                {
                    opts.respectGitignore = false;
                }
                else if(key == kAsmDocsFetch)
                {
                    opts.asmDocsFetch = true;
                }
                else if(key == kLogFile)
                {
                    opts.logFile =
                        std::string(require_value(key, i, argc, argv, val));
                    sawOptionValue = true;
                }
                else if(key == kLogColors)
                {
                    opts.logColors = true;
                    opts.mlangLogColors = true;
                }
                else if(key == kLogDir)
                {
                    opts.mlangLogDir =
                        std::string(require_value(key, i, argc, argv, val));
                    opts.mlangEnableLog = true;
                    sawOptionValue = true;
                }
                else if(key == kEnableLog)
                {
                    opts.mlangEnableLog = true;
                    if(val.empty())
                    {
                        opts.mlangEnableLogMode = "info";
                    }
                    else if(val == "debug" || val == "DEBUG")
                    {
                        opts.mlangEnableLogMode = "debug";
                    }
                    else if(val == "verbose" || val == "VERBOSE")
                    {
                        opts.mlangEnableLogMode = "verbose";
                    }
                    else if(val == "info" || val == "INFO")
                    {
                        opts.mlangEnableLogMode = "info";
                    }
                    else
                    {
                        die("invalid value for --enable-log (use "
                            "info|debug|verbose)",
                            val);
                    }
                }
                else if(key == kMlangLogLevel)
                {
                    std::string_view lvl =
                        require_value(key, i, argc, argv, val);
                    opts.mlangEnableLog = true;
                    if(lvl == "debug" || lvl == "DEBUG")
                    {
                        opts.mlangEnableLogMode = "debug";
                    }
                    else if(lvl == "verbose" || lvl == "VERBOSE")
                    {
                        opts.mlangEnableLogMode = "verbose";
                    }
                    else if(lvl == "info" || lvl == "INFO")
                    {
                        opts.mlangEnableLogMode = "info";
                    }
                    else
                    {
                        die("invalid value for --log-level (use "
                            "info|debug|verbose)",
                            lvl);
                    }
                    sawOptionValue = true;
                }
                else if(key == kConfig)
                {
                    opts.customConfig =
                        std::string(require_value(key, i, argc, argv, val));
                    sawOptionValue = true;
                }
                else if(key == kInitConfig)
                {
                    opts.initConfig = true;
                    if(!val.empty())
                    {
                        opts.initConfigPath = std::string(val);
                        sawOptionValue = true;
                    }
                    else if(i + 1 < argc && argv[i + 1][0] != '-')
                    {
                        opts.initConfigPath = std::string(argv[++i]);
                        sawOptionValue = true;
                    }
                }
                else
                {
                    opts.args.emplace_back(std::string(a));
                }
            }
            else
            {
                opts.args.emplace_back(std::string(a));
            }
        }

        if(opts.args.empty() && argc > 1 && !sawOptionValue)
        {
            std::string_view fallback{argv[argc - 1]};
            if(!fallback.empty() && fallback[0] != '-')
            {
                opts.args.emplace_back(std::string(fallback));
            }
        }

        return opts;
    }
};
} // namespace cli

struct EditorSettings
{
    bool useClangd = false;
    bool useRobotLsp = false;
    bool usePythonLsp = false;
    bool useMlangLsp = false;
    bool useHtmlLsp = false;
    bool useCssLsp = false;
    bool useJsonLsp = false;
    bool useTsLsp = false;
    bool useCSharpLsp = false;
    bool ccCollectAll = false;
    bool ccWindowsToWsl = false;
    bool useGitFileIndex = true;
    bool respectGitignore = true;

    std::string ccdir;
    std::string clangdPath = "clangd";
    std::string queryDriver;
    std::string robotLspPath = "robotframework-lsp";
    std::string robotLspArgs;
    std::string pythonLspPath = "pyright-langserver";
    std::string pythonLspArgs;
    std::string mlangLspPath = "mlangd-mla";
    std::string mlangLspArgs;
    std::string htmlLspPath = "vscode-html-language-server";
    std::string htmlLspArgs;
    std::string cssLspPath = "vscode-css-language-server";
    std::string cssLspArgs;
    std::string jsonLspPath = "vscode-json-language-server";
    std::string jsonLspArgs;
    std::string tsLspPath = "typescript-language-server";
    std::string tsLspArgs;
    std::string csharpLspPath = "csharp-ls";
    std::string csharpLspArgs;
    bool mlangEnableLog = false;
    bool mlangLogColors = false;
    std::string mlangEnableLogMode = "info";
    std::string mlangLogDir;

    // Background discovery of compile_commands.json (walks the tree); the
    // clangd startup step waits for it.
    std::uint64_t ccdirTask = 0;
    std::shared_ptr<std::string> ccdirResult;

    bool hasExplicitLspRequest() const
    {
        return useClangd || useRobotLsp || usePythonLsp || useMlangLsp ||
               useHtmlLsp || useCssLsp || useJsonLsp || useTsLsp ||
               useCSharpLsp;
    }

    static EditorSettings fromOptions(const cli::Options& opts)
    {
        EditorSettings out;
        out.useClangd = opts.useClangd;
        out.useRobotLsp = opts.useRobotLsp;
        out.usePythonLsp = opts.usePythonLsp;
        out.useMlangLsp = opts.useMlangLsp;
        out.useHtmlLsp = opts.useHtmlLsp;
        out.useCssLsp = opts.useCssLsp;
        out.useJsonLsp = opts.useJsonLsp;
        out.useTsLsp = opts.useTsLsp;
        out.useCSharpLsp = opts.useCSharpLsp;
        out.ccCollectAll = opts.ccCollectAll;
        out.ccWindowsToWsl = opts.ccWindowsToWsl;
        out.useGitFileIndex = opts.useGitFileIndex;
        out.respectGitignore = opts.respectGitignore;
        out.ccdir = opts.ccdir;
        out.clangdPath = opts.clangdPath.empty() ? "clangd" : opts.clangdPath;
        out.queryDriver = opts.queryDriver;
        out.robotLspPath = opts.robotLspPath;
        out.robotLspArgs = opts.robotLspArgs;
        out.pythonLspPath = opts.pythonLspPath;
        out.pythonLspArgs = opts.pythonLspArgs;
        out.mlangLspPath = opts.mlangLspPath;
        out.mlangLspArgs = opts.mlangLspArgs;
        out.htmlLspPath = opts.htmlLspPath;
        out.htmlLspArgs = opts.htmlLspArgs;
        out.cssLspPath = opts.cssLspPath;
        out.cssLspArgs = opts.cssLspArgs;
        out.jsonLspPath = opts.jsonLspPath;
        out.jsonLspArgs = opts.jsonLspArgs;
        out.tsLspPath = opts.tsLspPath;
        out.tsLspArgs = opts.tsLspArgs;
        out.csharpLspPath = opts.csharpLspPath;
        out.csharpLspArgs = opts.csharpLspArgs;
        out.mlangEnableLog = opts.mlangEnableLog;
        out.mlangLogColors = opts.mlangLogColors;
        out.mlangEnableLogMode = opts.mlangEnableLogMode;
        out.mlangLogDir = opts.mlangLogDir;
        return out;
    }

    void applyLspSettings(Editor& editor) const
    {
#ifdef UVIM_ENABLE_CLANGD_LSP
        const bool autoDetect = editor.autoDetectLsps;
        auto binary_exists = [&](const std::string& path) -> bool
        {
            std::string normalized = strip_surrounding_quotes(path);
            if(normalized.empty())
                return false;
            if(text_utils::contains(normalized, '/') ||
               text_utils::contains(normalized, '\\'))
            {
                std::error_code ec;
                return fs::exists(normalized, ec) &&
                       fs::is_regular_file(normalized, ec);
            }
            return !find_in_path(normalized).empty();
        };

        if(useClangd || autoDetect)
        {
            std::string resolved = strip_surrounding_quotes(clangdPath);
            if(resolved == "clangd")
            {
                std::string found = find_in_path("clangd");
#ifdef _WIN32
                // The LLVM installer does not add itself to PATH by default.
                if(found.empty())
                {
                    const char* programFiles = std::getenv("ProgramFiles");
                    fs::path llvmClangd = fs::path(
                                              programFiles && *programFiles
                                                  ? programFiles
                                                  : "C:\\Program Files") /
                                          "LLVM" / "bin" / "clangd.exe";
                    std::error_code ec;
                    if(fs::is_regular_file(llvmClangd, ec))
                        found = llvmClangd.string();
                }
#endif
                if(!found.empty())
                    resolved = found;
            }
            if(useClangd || binary_exists(resolved))
            {
                // Last: lets the other servers start while compile_commands
                // discovery is still walking the tree.
                editor.addStartupStep(
                    "starting clangd",
                    [this, &editor, resolved]
                    {
                        auto launch = [&editor,
                                       result = ccdirResult,
                                       requested = ccdir,
                                       resolved,
                                       queryDriver = queryDriver]
                        {
                            editor.enableClangdLsp(
                                true,
                                result ? *result : requested,
                                resolved,
                                queryDriver);
                        };
                        if(ccdirTask != 0)
                        {
                            // Same-channel work and ordered completions keep
                            // discovery ahead of startup without waiting in
                            // the input loop.
                            editor.submitTask(
                                "clangd: waiting for compile_commands",
                                "startup",
                                [](TaskQueue::Context&) {},
                                std::move(launch));
                        }
                        else
                            launch();
                    },
                    true);
            }
            else if(autoDetect && !useClangd)
            {
                editor.clangdLspEnabled = false;
                editor.clangdLspPath = resolved;
                editor.clangdLspStartupAttempted = false;
                editor.clangdLspLastError = "startup skipped: binary not found";
                editor.setStatusMessage("clangd: not found");
            }
        }

        if(useRobotLsp || autoDetect)
        {
            std::vector<std::string> args;
            if(!robotLspArgs.empty())
                args = split_args(robotLspArgs);

            std::string robotPath = robotLspPath;
            if(robotPath == "robotframework-lsp")
            {
                fs::path venv = fs::current_path() / ".venv" / "bin";
                fs::path robotPathVenv = venv / "robotframework-lsp";
                fs::path pythonPath = venv / "python";
                std::error_code ec;
                if(fs::exists(robotPathVenv, ec) &&
                   fs::is_regular_file(robotPathVenv, ec))
                {
                    robotPath = robotPathVenv.string();
                }
                else if(
                    fs::exists(pythonPath, ec) &&
                    fs::is_regular_file(pythonPath, ec))
                {
                    robotPath = pythonPath.string();
                    if(args.empty())
                    {
                        args.push_back("-m");
                        args.push_back("robotframework_ls");
                    }
                }
            }
            if(robotPath == "robotframework-lsp")
            {
                std::string found = find_in_path("robotframework-lsp");
                if(!found.empty())
                    robotPath = found;
            }
            {
                fs::path venvRoot = fs::current_path() / ".venv";
                std::error_code ec;
                if(fs::exists(venvRoot, ec) && fs::is_directory(venvRoot, ec))
                {
                    setenv("VIRTUAL_ENV", venvRoot.string().c_str(), 1);
                    prepend_env_path("PATH", (venvRoot / "bin").string());
                    std::string sp = find_site_packages(venvRoot);
                    prepend_env_path("PYTHONPATH", sp);
                    prepend_env_path("ROBOT_PYTHONPATH", sp);
                }
            }
            if(args.empty())
                args.push_back("--stdio");
            if(useRobotLsp || binary_exists(robotPath))
            {
                editor.addStartupStep(
                    "starting robot LSP",
                    [&editor, robotPath, args]
                    { editor.enableRobotLsp(true, robotPath, args); });
            }
            else if(autoDetect && !useRobotLsp)
            {
                editor.setStatusMessage("robot LSP: not found");
            }
        }

        if(usePythonLsp || autoDetect)
        {
            std::string pyPath = pythonLspPath;
            std::vector<std::string> args;
            if(!pythonLspArgs.empty())
            {
                args = split_args(pythonLspArgs);
            }

            {
                fs::path venvRoot = fs::current_path() / ".venv";
                std::error_code ec;
                if(fs::exists(venvRoot, ec) && fs::is_directory(venvRoot, ec))
                {
                    setenv("VIRTUAL_ENV", venvRoot.string().c_str(), 1);
                    prepend_env_path("PATH", (venvRoot / "bin").string());
                    std::string sp = find_site_packages(venvRoot);
                    prepend_env_path("PYTHONPATH", sp);
                }
            }

            if(pyPath == "pyright-langserver")
            {
                fs::path venv = fs::current_path() / ".venv" / "bin";
                fs::path pyrightPath = venv / "pyright-langserver";
                std::error_code ec;
                if(fs::exists(pyrightPath, ec) &&
                   fs::is_regular_file(pyrightPath, ec))
                {
                    pyPath = pyrightPath.string();
                }
                else
                {
                    std::string found = find_in_path("pyright-langserver");
                    if(!found.empty())
                    {
                        pyPath = found;
                    }
                    else
                    {
                        fs::path brewPath =
                            "/opt/homebrew/bin/pyright-langserver";
                        fs::path localPath =
                            "/usr/local/bin/pyright-langserver";
                        if(fs::exists(brewPath, ec) &&
                           fs::is_regular_file(brewPath, ec))
                        {
                            pyPath = brewPath.string();
                        }
                        else if(
                            fs::exists(localPath, ec) &&
                            fs::is_regular_file(localPath, ec))
                        {
                            pyPath = localPath.string();
                        }
                    }
                }
            }
            if(pyPath == "pylsp")
            {
                fs::path venv = fs::current_path() / ".venv" / "bin";
                fs::path pylspPath = venv / "pylsp";
                fs::path pyrightPath = venv / "pyright-langserver";
                fs::path pythonPath = venv / "python";
                std::error_code ec;
                if(fs::exists(pylspPath, ec) &&
                   fs::is_regular_file(pylspPath, ec))
                {
                    pyPath = pylspPath.string();
                }
                else if(
                    fs::exists(pyrightPath, ec) &&
                    fs::is_regular_file(pyrightPath, ec))
                {
                    pyPath = pyrightPath.string();
                }
                else if(
                    fs::exists(pythonPath, ec) &&
                    fs::is_regular_file(pythonPath, ec))
                {
                    pyPath = pythonPath.string();
                    if(args.empty())
                    {
                        args.push_back("-m");
                        args.push_back("pylsp");
                    }
                }
            }
            if(pyPath == "pylsp")
            {
                std::string found = find_in_path("pylsp");
                if(!found.empty())
                {
                    pyPath = found;
                }
                else
                {
                    found = find_in_path("pyright-langserver");
                    if(!found.empty())
                        pyPath = found;
                }
            }

            if(text_utils::contains(pyPath, "pyright-langserver"))
            {
                bool hasStdio = false;
                for(const auto& a : args)
                {
                    if(a == "--stdio")
                    {
                        hasStdio = true;
                        break;
                    }
                }
                if(!hasStdio)
                    args.push_back("--stdio");
            }
            if(usePythonLsp || binary_exists(pyPath))
            {
                editor.addStartupStep(
                    "starting python LSP",
                    [&editor, pyPath, args]
                    { editor.enablePythonLsp(true, pyPath, args); });
            }
            else if(autoDetect && !usePythonLsp)
            {
                editor.setStatusMessage("python LSP: not found");
            }
        }

        if(useMlangLsp || autoDetect)
        {
            std::string mlangPath = mlangLspPath;
            std::vector<std::string> args;
            if(!mlangLspArgs.empty())
            {
                args = split_args(mlangLspArgs);
            }
            if(mlangPath == "mlangd-mla" || mlangPath == "mlangd")
            {
                std::vector<std::string> candidates = {"mlangd-mla", "mlangd"};
                for(const auto& candidate : candidates)
                {
                    std::string found = find_in_path(candidate);
                    if(!found.empty())
                    {
                        mlangPath = found;
                        break;
                    }
                }

                if(mlangPath == "mlangd-mla" || mlangPath == "mlangd")
                {
                    std::error_code ec;
                    std::vector<fs::path> localBuildCandidates =
                        {fs::current_path() / "build" / "mlangd-mla",
                         fs::current_path() / "build" / "mlangd",
                         fs::current_path() / ".." / "mlang" / "build" /
                             "mlangd-mla",
                         fs::current_path() / ".." / "mlang" / "build" /
                             "mlangd"};
                    for(const auto& localPath : localBuildCandidates)
                    {
                        if(fs::exists(localPath, ec) &&
                           fs::is_regular_file(localPath, ec))
                        {
                            mlangPath = localPath.lexically_normal().string();
                            break;
                        }
                    }
                }

                if(mlangPath == "mlangd-mla" || mlangPath == "mlangd")
                {
                    std::error_code ec;
                    fs::path tmpPath = "/tmp/mlangd-mla";
                    if(fs::exists(tmpPath, ec) &&
                       fs::is_regular_file(tmpPath, ec))
                    {
                        mlangPath = tmpPath.string();
                    }
                }

                if(mlangPath == "mlangd-mla" || mlangPath == "mlangd")
                {
                    const char* home = std::getenv("HOME");
                    if(home && *home)
                    {
                        std::vector<fs::path> localCandidates =
                            {fs::path(home) / ".local" / "bin" / "mlangd-mla",
                             fs::path(home) / ".local" / "bin" / "mlangd"};
                        for(const auto& localPath : localCandidates)
                        {
                            std::error_code ec;
                            if(fs::exists(localPath, ec) &&
                               fs::is_regular_file(localPath, ec))
                            {
                                mlangPath = localPath.string();
                                break;
                            }
                        }
                    }
                }

                if(mlangPath == "mlangd-mla" || mlangPath == "mlangd")
                {
                    std::error_code ec;
                    std::vector<fs::path> sysCandidates =
                        {"/opt/homebrew/bin/mlangd-mla",
                         "/usr/local/bin/mlangd-mla",
                         "/opt/homebrew/bin/mlangd",
                         "/usr/local/bin/mlangd"};
                    for(const auto& sysPath : sysCandidates)
                    {
                        if(fs::exists(sysPath, ec) &&
                           fs::is_regular_file(sysPath, ec))
                        {
                            mlangPath = sysPath.string();
                            break;
                        }
                    }
                }
            }
            if(args.empty())
            {
                args.push_back("--stdio");
            }

            auto has_arg = [&](std::string_view key) -> bool
            {
                for(const auto& a : args)
                {
                    if(a == key)
                        return true;
                    if(a.rfind(std::string(key) + "=", 0) == 0)
                        return true;
                }
                return false;
            };

            if(mlangEnableLog && text_utils::contains(mlangPath, "mlangd-mla"))
            {
                if(!has_arg("--enable-log"))
                    args.push_back("--enable-log");
                if(!has_arg("--log-level"))
                {
                    if(mlangEnableLogMode == "debug")
                    {
                        args.push_back("--log-level");
                        args.push_back("DEBUG");
                    }
                    else if(mlangEnableLogMode == "verbose")
                    {
                        args.push_back("--log-level");
                        args.push_back("VERBOSE");
                    }
                    else
                    {
                        args.push_back("--log-level");
                        args.push_back("INFO");
                    }
                }
                if(mlangLogColors && !has_arg("--log-colors"))
                    args.push_back("--log-colors");
                if(!mlangLogDir.empty() && !has_arg("--log-dir"))
                {
                    args.push_back("--log-dir");
                    args.push_back(mlangLogDir);
                }
            }

            if(useMlangLsp || binary_exists(mlangPath))
            {
                editor.addStartupStep(
                    "starting mlang LSP",
                    [&editor, mlangPath, args]
                    { editor.enableMlangLsp(true, mlangPath, args); });
            }
            else if(autoDetect && !useMlangLsp)
            {
                editor.setStatusMessage("mlang LSP: not found");
            }
        }

        if(useHtmlLsp || autoDetect)
        {
            std::string htmlPath = htmlLspPath;
            std::vector<std::string> args;
            if(!htmlLspArgs.empty())
                args = split_args(htmlLspArgs);
            if(args.empty())
                args.push_back("--stdio");

            if(useHtmlLsp || binary_exists(htmlPath))
            {
                editor.addStartupStep(
                    "starting html LSP",
                    [&editor, htmlPath, args]
                    { editor.enableHtmlLsp(true, htmlPath, args); });
            }
            else if(autoDetect && !useHtmlLsp)
            {
                editor.setStatusMessage("html LSP: not found");
            }
        }

        if(useCssLsp || autoDetect)
        {
            std::string cssPath = cssLspPath;
            std::vector<std::string> args;
            if(!cssLspArgs.empty())
                args = split_args(cssLspArgs);
            if(args.empty())
                args.push_back("--stdio");

            if(useCssLsp || binary_exists(cssPath))
            {
                editor.addStartupStep(
                    "starting css LSP",
                    [&editor, cssPath, args]
                    { editor.enableCssLsp(true, cssPath, args); });
            }
            else if(autoDetect && !useCssLsp)
            {
                editor.setStatusMessage("css LSP: not found");
            }
        }

        if(useJsonLsp || autoDetect)
        {
            std::string jsonPath = jsonLspPath;
            std::vector<std::string> args;
            if(!jsonLspArgs.empty())
                args = split_args(jsonLspArgs);
            if(args.empty())
                args.push_back("--stdio");

            if(useJsonLsp || binary_exists(jsonPath))
            {
                editor.addStartupStep(
                    "starting json LSP",
                    [&editor, jsonPath, args]
                    { editor.enableJsonLsp(true, jsonPath, args); });
            }
            else if(autoDetect && !useJsonLsp)
            {
                editor.setStatusMessage("json LSP: not found");
            }
        }

        if(useTsLsp || autoDetect)
        {
            std::string tsPath = tsLspPath;
            std::vector<std::string> args;
            if(!tsLspArgs.empty())
                args = split_args(tsLspArgs);
            if(args.empty())
                args.push_back("--stdio");

            if(useTsLsp || binary_exists(tsPath))
            {
                editor.addStartupStep(
                    "starting ts LSP",
                    [&editor, tsPath, args]
                    { editor.enableTsLsp(true, tsPath, args); });
            }
            else if(autoDetect && !useTsLsp)
            {
                editor.setStatusMessage("ts LSP: not found");
            }
        }

        // C#: csharp-ls loads the whole solution, so it starts at startup
        // only when asked; otherwise with the first .cs file opened.
        editor.csharpLspPath = csharpLspPath;
        editor.csharpLspArgs = split_args(csharpLspArgs);
        if(useCSharpLsp)
        {
            editor.addStartupStep(
                "starting C# LSP",
                [&editor,
                 path = csharpLspPath,
                 args = split_args(csharpLspArgs)]
                { editor.enableCSharpLsp(true, path, args); });
        }
#else
        (void)editor;
#endif
    }

    void apply(Editor& editor, bool skipAutoDetectStartup = false) const
    {
        editor.useGitFileIndex = useGitFileIndex;
        editor.respectGitignore = respectGitignore;
        editor.gitFileIndexLockedOff = !useGitFileIndex;
        editor.gitignoreLockedOff = !respectGitignore;

        if(skipAutoDetectStartup && editor.autoDetectLsps &&
           !hasExplicitLspRequest())
        {
            return;
        }

        applyLspSettings(editor);
    }
};

static int runEditor(int argc, char* argv[])
{
    std::setlocale(LC_CTYPE, "");
    const cli::Options opts = cli::CommandLine::parse(argc, argv);
    if(opts.showHelp)
    {
        cli::CommandLine::print_help(argv[0]);
        return 0;
    }
    if(opts.showVersion)
    {
#ifdef UVIM_VERSION
        // "uvim 0.3.0 (build 12)"; scripts read the second word.
        std::cout << "uvim " << UVIM_VERSION;
#ifdef UVIM_BUILD_NUMBER
        std::cout << " (build " << UVIM_BUILD_NUMBER << ")";
#endif
        std::cout << "\n";
#else
        std::cout << "uvim\n";
#endif
        return 0;
    }

#ifdef UVIM_ENABLE_HEX_EDITOR
    if(opts.byteFormat)
    {
        if(opts.args.empty())
            die(opts.byteFormat == HexBuffer::Format::Bits
                    ? "--bin requires a file"
                    : "--hex requires a file");
        for(const auto& path : opts.args)
        {
            if(!is_regular_file(path))
                die("not a regular file", path);
        }
    }
#endif

    if(opts.initConfig)
    {
        std::string path = opts.initConfigPath.empty()
                               ? Theme::defaultConfigPath()
                               : opts.initConfigPath;
        if(path.empty())
            die("cannot determine config path");
        std::error_code ec;
        fs::path outPath(path);
        if(fs::exists(outPath, ec))
            die("config already exists", path);
        fs::create_directories(outPath.parent_path(), ec);
        std::ofstream out(outPath);
        if(!out.is_open())
            die("cannot write config", path);
        out << default_config_contents();
        out.close();
        std::cout << "Wrote default config to " << outPath.string() << "\n";

        fs::path themesDir = outPath.parent_path() / "themes";
        fs::create_directories(themesDir, ec);
        if(ec)
            die("cannot create themes dir", themesDir.string());

        fs::path exePath = fs::absolute(argv[0], ec);
        fs::path repoRoot = exePath.parent_path();
        fs::path bundledThemes = repoRoot / "themes";
        if(fs::exists(bundledThemes, ec) && fs::is_directory(bundledThemes, ec))
        {
            for(const auto& entry : fs::directory_iterator(bundledThemes, ec))
            {
                if(ec)
                    break;
                if(!entry.is_regular_file(ec))
                    continue;
                auto ext = entry.path().extension().string();
                if(ext != ".toml")
                    continue;
                fs::path dest = themesDir / entry.path().filename();
                if(fs::exists(dest, ec))
                    continue;
                fs::copy_file(entry.path(), dest, ec);
                if(ec)
                {
                    std::cerr << "theme copy failed: " << entry.path().string()
                              << " -> " << dest.string() << "\n";
                    ec.clear();
                }
            }
        }
        else
        {
            std::cerr << "warning: bundled themes not found at "
                      << bundledThemes.string() << "\n";
        }

        return 0;
    }

#ifndef UVIM_ENABLE_BROWSER_TOOLS
    if(!opts.args.empty() && is_directory(opts.args[0]))
        die("directory arguments require file browser support", opts.args[0]);
#endif

    // Logging is compiled in only for UVIM_DEBUG_LOGGING or UVIM_DEBUG_LSP
    // builds.
#if defined(UVIM_DEBUG_LOGGING) || defined(UVIM_DEBUG_LSP)
    if(!opts.logFile.empty())
    {
        mla::log::setLogFilePath(opts.logFile);
    }
#endif
#ifdef UVIM_DEBUG_LOGGING
    if(opts.logColors)
    {
        mla::log::setUseColors(true);
    }
#endif

    std::string projectConfig = find_project_config();
    std::string defaultConfig = Theme::defaultConfigPath();
    std::string_view configView;
    if(!projectConfig.empty())
        configView = projectConfig;
    else if(!opts.customConfig.empty())
        configView = opts.customConfig;
    else
        configView = defaultConfig;
    std::string configPath = std::string(configView);
    asm_documentation::setFetchOriginalDocs(opts.asmDocsFetch);

    // Create editor with flag indicating whether we have files to open
    Editor editor(!opts.args.empty(), configPath, opts.themePath);
    std::error_code cwdEc;
    fs::path startupDir = fs::current_path(cwdEc);
    if(cwdEc)
        startupDir = ".";
    fs::path browseRoot = determine_browse_root(opts.args);
    fs::path workspaceRoot = find_workspace_root(opts.args);
    editor.setProjectRoot(workspaceRoot.string());
    EditorSettings settings = EditorSettings::fromOptions(opts);
#ifdef UVIM_ENABLE_CLANGD_SERVER_LSP
    std::string sourceCcdir = settings.ccdir;
    fs::path clangdCcOutputRoot =
        settings.ccWindowsToWsl ? startupDir : workspaceRoot;
    if(!settings.ccCollectAll && !settings.ccWindowsToWsl)
    {
        // The default discovery walks the whole tree (slow for large
        // directories); run it in the background so the UI appears at once.
        // Explicit collect/WSL modes may abort on bad input, so they stay
        // synchronous.
        auto ccResult = std::make_shared<std::string>(settings.ccdir);
        const std::string requestedCcdir = settings.ccdir;
        settings.ccdirResult = ccResult;
        settings.ccdirTask =
            editor
                .submitTask(
                    "clangd: compile_commands",
                    "startup",
                    [ccResult, browseRoot, clangdCcOutputRoot, requestedCcdir](
                        TaskQueue::Context& ctx)
                    {
                        ctx.detail("searching");
                        *ccResult = prepare_clangd_compile_commands(
                            browseRoot,
                            clangdCcOutputRoot,
                            requestedCcdir,
                            false,
                            false);
                    })
                .id;
    }
    else
    {
        settings.ccdir = prepare_clangd_compile_commands(
            browseRoot,
            clangdCcOutputRoot,
            settings.ccdir,
            settings.ccCollectAll,
            settings.ccWindowsToWsl);
    }
    CompileCommandsSyncer ccSyncer(
        browseRoot,
        clangdCcOutputRoot,
        sourceCcdir,
        settings.ccCollectAll,
        settings.ccWindowsToWsl);
    ccSyncer.start();
#endif
    settings.apply(editor);

    if(!opts.args.empty())
    {
        // If first argument is a directory, open file browser when compiled in.
        if(!opts.byteFormat && is_directory(opts.args[0]))
        {
#ifdef UVIM_ENABLE_BROWSER_TOOLS
            editor.openFileBrowser(opts.args[0]);
#endif
        }
        else
        {
            // Open all files as separate buffers
            for(const auto& f : opts.args)
            {
                editor.openFile(f, !opts.byteFormat, opts.byteFormat);
            }
        }
    }
    else
    {
        editor.setMode(WELCOME);
    }

    editor.run();
    return 0;
}

int main(int argc, char* argv[])
{
    if(const auto result = session::dispatch(argc, argv, runEditor))
        return *result;
    return runEditor(argc, argv);
}
