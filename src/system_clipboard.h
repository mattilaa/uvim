#pragma once

#include "process_pipe.h"

#include <cstdlib>

namespace system_clipboard
{
inline std::vector<std::string> getClipboardCommand()
{
#ifdef __APPLE__
    return {"pbpaste"};
#elif defined(_WIN32)
    // TODO: Win32 clipboard via OpenClipboard/GetClipboardData(CF_UNICODETEXT)
    return {};
#else
    if(system("which xclip > /dev/null 2>&1") == 0)
        return {"xclip", "-selection", "clipboard", "-o"};
    if(system("which xsel > /dev/null 2>&1") == 0)
        return {"xsel", "--clipboard", "--output"};
    return {};
#endif
}

inline std::vector<std::string> setClipboardCommand()
{
#ifdef __APPLE__
    return {"pbcopy"};
#elif defined(_WIN32)
    // TODO: Win32 clipboard via OpenClipboard/SetClipboardData
    return {};
#else
    if(system("which xclip > /dev/null 2>&1") == 0)
        return {"xclip", "-selection", "clipboard"};
    if(system("which xsel > /dev/null 2>&1") == 0)
        return {"xsel", "--clipboard", "--input"};
    return {};
#endif
}

inline std::string read()
{
    auto cmd = getClipboardCommand();
    if(cmd.empty())
        return "";

    ProcessPipe pipe(cmd);
    if(!pipe)
        return "";

    return pipe.readAll(256);
}

inline void write(const std::string& text)
{
    if(text.empty())
        return;

    auto cmd = setClipboardCommand();
    if(cmd.empty())
        return;

    ProcessPipe pipe(cmd, "w");
    if(!pipe)
        return;

    pipe.write(text);
    pipe.flush();
    pipe.close();
}
} // namespace system_clipboard
