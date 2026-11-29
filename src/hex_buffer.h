#pragma once

#include <cstddef>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

struct HexBuffer
{
    enum class Input
    {
        Navigate,
        Insert,
        Replace
    };

    struct Edit
    {
        std::size_t offset;
        std::optional<char> before;
        std::optional<char> after;
    };

    std::string bytes;
    std::size_t cursor = 0;
    std::size_t topRow = 0;
    bool ascii = false;
    Input input = Input::Navigate;
    int highNibble = -1;

    void record(Edit change);
    void undo();
    void redo();

    void markSaved()
    {
        savedPosition = historyPosition;
    }

    bool isDirty() const
    {
        return savedPosition != historyPosition;
    }

    static std::optional<HexBuffer> read(const std::filesystem::path& path);
    bool write(const std::filesystem::path& path) const;

private:
    void apply(
        std::size_t offset,
        std::optional<char> from,
        std::optional<char> to);

    std::vector<Edit> history;
    std::size_t historyPosition = 0;
    std::optional<std::size_t> savedPosition = 0;
};
