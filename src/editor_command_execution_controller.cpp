#include "editor.h"
#include "editor_command_controller.h"
#include "editor_execution_commands.h"
#include "editor_utils.h"
#include "session.h"

#include <algorithm>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#ifdef UVIM_ENABLE_HEX_EDITOR
namespace
{
bool isByteViewCommand(std::string_view command)
{
    constexpr std::string_view commands[] = {
        "w",
        "wa",
        "wa!",
        "wall",
        "wq",
        "x",
        "wqa",
        "wqall",
        "xa",
        "qw",
        "wqa!",
        "wqall!",
        "qw!",
        "q",
        "q!",
        "qa",
        "qa!",
        "qall",
        "qall!",
        "e",
        "e%",
        "e!%",
        "edit",
        "edit%",
        "edit!%",
        "enew",
        "b",
        "buffer",
        "bn",
        "bnext",
        "bp",
        "bprev",
        "bprevious",
        "bd",
        "bdelete",
        "bd!",
        "bdelete!",
        "ls",
        "buffers",
        "tabnew",
        "tabe",
        "tabn",
        "tabnext",
        "tabp",
        "tabprev",
        "tabprevious",
        "sc",
        "help",
        "h",
        "pwd",
        "cd",
        "cdroot",
    };
    const auto name = command.substr(0, command.find(' '));
    return std::ranges::find(commands, name) != std::end(commands);
}
} // namespace
#endif

void EditorCommandController::executeCommand(std::string_view cmd)
{
    if(!cmd.empty())
    {
        if(editor.commandHistory.empty() || editor.commandHistory.back() != cmd)
            editor.commandHistory.push_back(std::string(cmd));
        editor.commandHistoryIndex = -1;
    }

    command::execution::CommandRequest
        request{std::string(cmd), editor::helper::trim_view(cmd)};
    if(request.trimmed == "detach" && session::detachClient)
    {
        session::detachClient();
        return;
    }
#ifdef UVIM_ENABLE_HEX_EDITOR
    const auto separator = request.trimmed.find(' ');
    const auto name = request.trimmed.substr(0, separator);
    if(name == "hex" || name == "bin")
    {
        const auto format =
            name == "hex" ? HexBuffer::Format::Hex : HexBuffer::Format::Bits;
        if(separator == std::string_view::npos)
            editor.toggleByteView(format);
        else
        {
            const auto path = editor::helper::trim_view(
                request.trimmed.substr(separator + 1));
            editor.openFile(path, false, format);
        }
        return;
    }
    if(editor.isByteBuffer() && !isByteViewCommand(request.text))
    {
        editor.setStatusMessage("Command unavailable in byte view");
        return;
    }

#endif
    static const std::vector<
        std::unique_ptr<command::execution::EditorExecutionCommand>>
        commands = command::execution::buildCommands();

    for(const auto& command : commands)
    {
        if(command->execute(editor, request))
            return;
    }
}
