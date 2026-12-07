#pragma once

#include <optional>
#include <string>

namespace session
{
using EditorMain = int (*)(int, char**);
std::optional<int> dispatch(int argc, char** argv, EditorMain editorMain);

// Hooks used by the editor only while it is hosted by uvimserver.
inline bool hosted = false;
inline void (*detachClient)() = nullptr;
inline bool (*closePending)() = nullptr;
enum class CloseRequest
{
    None,
    SaveChecked,
    Force
};
inline CloseRequest (*takeCloseRequest)() = nullptr;
inline void (*rejectCloseRequest)() = nullptr;
inline std::string (*readClipboard)() = nullptr;
inline void (*writeClipboard)(const std::string&) = nullptr;
} // namespace session
