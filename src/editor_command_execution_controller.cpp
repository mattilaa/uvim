#include "editor.h"
#include "editor_command_controller.h"
#include "editor_execution_commands.h"
#include "editor_utils.h"

#include <algorithm>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace
{
bool isHexCommand(std::string_view command)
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
    if(request.trimmed == "hex")
    {
        if(editor.isHexBuffer())
            editor.disableHexEditing();
        else
            editor.enableHexEditing();
        return;
    }
    if(request.trimmed.starts_with("hex "))
    {
        const auto path = editor::helper::trim_view(request.trimmed.substr(4));
        editor.openFile(path, false, true);
        return;
    }
    if(editor.isHexBuffer() && !isHexCommand(request.text))
    {
        editor.setStatusMessage("Command unavailable in hex view");
        return;
    }

    static const std::vector<
        std::unique_ptr<command::execution::EditorExecutionCommand>>
        commands = command::execution::buildCommands();

    for(const auto& command : commands)
    {
        if(command->execute(editor, request))
            return;
    }
}
