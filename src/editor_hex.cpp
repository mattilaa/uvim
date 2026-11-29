#include "editor.h"
#include "editor_drawing_controller.h"
#include "os_compat.h"
#include "terminal.h"

#include <algorithm>
#include <charconv>
#include <fstream>
#include <limits>

namespace
{
constexpr std::string_view digits = "0123456789ABCDEF";
constexpr int bitsPerByte = 8;

std::string hexOffset(std::size_t offset, std::size_t minWidth = 8)
{
    char buffer[sizeof(offset) * 2];
    const auto result =
        std::to_chars(buffer, buffer + sizeof(buffer), offset, 16);
    std::string text(buffer, result.ptr);
    for(char& digit : text)
        if(digit >= 'a')
            digit -= 'a' - 'A';
    if(text.size() < minWidth)
        text.insert(0, minWidth - text.size(), '0');
    return text;
}

int hexDigit(int key)
{
    if(key >= '0' && key <= '9')
        return key - '0';
    if(key >= 'a' && key <= 'f')
        return key - 'a' + 10;
    if(key >= 'A' && key <= 'F')
        return key - 'A' + 10;
    return -1;
}

bool isPrintableAscii(int byte)
{
    return byte >= 0x20 && byte <= 0x7e;
}

int bitsPerDigit(HexBuffer::Format format)
{
    return format == HexBuffer::Format::Bits ? 1 : 4;
}

void appendDigits(std::string& output, unsigned value, int count, int bits)
{
    const unsigned mask = (1u << bits) - 1;
    for(int digit = count - 1; digit >= 0; --digit)
        output += digits[(value >> (digit * bits)) & mask];
}

struct ByteLayout
{
    std::size_t offsetWidth;
    std::size_t bytesPerRow;
    int digitsPerByte;

    std::size_t numberStart() const
    {
        return offsetWidth + 2;
    }

    std::size_t asciiStart() const
    {
        return numberStart() + bytesPerRow * groupWidth() + 2;
    }

    std::size_t groupWidth() const
    {
        return digitsPerByte + 1;
    }
};

ByteLayout layoutFor(int columns, const HexBuffer& buffer)
{
    const int offsetWidth =
        static_cast<int>(hexOffset(buffer.bytes.size()).size());
    const int digitCount = bitsPerByte / bitsPerDigit(buffer.format);
    // Each byte takes its digits, a space and one ASCII cell.
    const int count =
        std::clamp((columns - offsetWidth - 5) / (digitCount + 2), 1, 16);
    return {
        static_cast<std::size_t>(offsetWidth),
        static_cast<std::size_t>(count),
        digitCount};
}

std::size_t lastOffset(const HexBuffer& hex)
{
    if(hex.bytes.empty() || hex.input != HexBuffer::Input::Navigate)
        return hex.bytes.size();
    return hex.bytes.size() - 1;
}

void appendByteColumn(
    std::string& output,
    std::string_view text,
    std::size_t columns,
    std::size_t match,
    std::size_t matchWidth,
    const std::string& foreground,
    const Theme& theme)
{
    text = text.substr(0, columns);
    output += foreground;
    if(match >= text.size())
    {
        output += text;
        return;
    }

    matchWidth = std::min(matchWidth, text.size() - match);
    output += text.substr(0, match);
    const auto& background = theme.hexMatchBackground();
    output += background.empty() ? Terminal::ESC_REVERSE : background;
    output += text.substr(match, matchWidth);
    output += theme.reset().empty() ? Terminal::ESC_RESET_ALL : theme.reset();
    output += foreground;
    output += text.substr(match + matchWidth);
}
} // namespace

void HexBuffer::apply(
    std::size_t offset,
    std::optional<char> from,
    std::optional<char> to)
{
    if(to)
        bytes.replace(offset, from ? 1 : 0, 1, *to);
    else
        bytes.erase(offset, 1);
}

void HexBuffer::record(Edit change)
{
    if(change.before == change.after)
        return;
    history.resize(historyPosition);
    if(savedPosition && *savedPosition > historyPosition)
        savedPosition.reset();
    history.push_back(change);
    apply(change.offset, change.before, change.after);
    ++historyPosition;
}

void HexBuffer::undo()
{
    if(historyPosition == 0)
        return;
    const Edit& change = history[--historyPosition];
    apply(change.offset, change.after, change.before);
    cursor = change.offset;
    bitIndex = change.bitIndex;
}

void HexBuffer::redo()
{
    if(historyPosition == history.size())
        return;
    const Edit& change = history[historyPosition++];
    apply(change.offset, change.before, change.after);
    cursor = change.offset;
    bitIndex = change.bitIndex;
}

std::optional<HexBuffer> HexBuffer::read(const std::filesystem::path& path)
{
    std::error_code ec;
    if(!std::filesystem::is_regular_file(path, ec))
        return std::nullopt;
    std::ifstream file(path, std::ios::binary);
    if(!file)
        return std::nullopt;

    HexBuffer hex;
    char chunk[65536];
    do
    {
        file.read(chunk, sizeof(chunk));
        hex.bytes.append(chunk, static_cast<std::size_t>(file.gcount()));
    } while(file);
    if(file.bad() || !file.eof())
        return std::nullopt;
    return hex;
}

bool HexBuffer::write(const std::filesystem::path& path) const
{
    namespace fs = std::filesystem;
    std::error_code ec;
    const auto target = fs::weakly_canonical(path, ec);
    if(ec || bytes.size() > static_cast<std::size_t>(
                                std::numeric_limits<std::streamsize>::max()))
        return false;
    const bool exists = fs::exists(target, ec);
    if(ec)
        return false;
    fs::perms permissions = fs::perms::unknown;
    if(exists)
    {
        const auto status = fs::status(target, ec);
        if(ec || !fs::is_regular_file(status))
            return false;
        // Respect the destination's write permissions before replacing it.
        std::ofstream writable(target, std::ios::binary | std::ios::app);
        if(!writable)
            return false;
        permissions = status.permissions();
    }

    const auto temporary = os_make_temp_file(".uvim-hex", target.parent_path());
    if(temporary.empty())
        return false;
    std::ofstream file(temporary, std::ios::binary);
    file.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    file.close();
    if(file)
    {
        if(exists)
            fs::permissions(temporary, permissions, ec);
        if(!ec)
            fs::rename(temporary, target, ec);
        if(!ec)
            return true;
    }
    fs::remove(temporary, ec);
    return false;
}

bool Editor::isByteBuffer() const
{
    return currentBuffer && currentBuffer->hex.has_value();
}

void Editor::toggleByteView(HexBuffer::Format format)
{
    if(isByteBuffer() && currentBuffer->hex->format == format)
        disableByteEditing();
    else
        enableByteEditing(format);
}

void Editor::enableByteEditing(HexBuffer::Format format)
{
    if(isByteBuffer())
    {
        auto& hex = *currentBuffer->hex;
        if(hex.format != format)
        {
            hex.format = format;
            hex.pendingDigits = 0;
            hex.pendingValue = 0;
            hex.input = HexBuffer::Input::Navigate;
            hex.cursor = std::min(hex.cursor, lastOffset(hex));
            needsFullRedraw = true;
            setStatusMessage("");
        }
        return;
    }
    if(!currentBuffer)
        createNewBuffer();
    if(*dirty)
    {
        setStatusMessage(
            "Save the current buffer before opening the byte view");
        return;
    }
    if(filename->empty())
        currentBuffer->hex.emplace();
    else if(auto hex = HexBuffer::read(*filename))
    {
        currentBuffer->hex = std::move(hex);
        std::error_code ec;
        const auto time = std::filesystem::last_write_time(*filename, ec);
        if(!ec)
            currentBuffer->lastModificationTime = time;
    }
    else
    {
        setStatusMessage("Cannot read binary file: " + *filename);
        return;
    }
    currentBuffer->hex->format = format;
    *lines = {""};
    *cursorX = *cursorY = *offsetX = *offsetY = *wantedX = 0;
    currentBuffer->undoStack.clear();
    currentBuffer->lspSyncNeeded = false;
    currentBuffer->lspOpenDeferred = false;
    currentBuffer->cppSyntaxIndexPrewarmDeferred = false;
    needsFullRedraw = true;
    setStatusMessage("");
}

void Editor::disableByteEditing()
{
    const auto& hex = *currentBuffer->hex;
    if(hex.isDirty())
    {
        setStatusMessage(
            hex.format == HexBuffer::Format::Hex
                ? "Save hex edits with :w before returning to text view"
                : "Save binary edits with :w before returning to text view");
        return;
    }

    const std::string_view bytes = hex.bytes;
    std::vector<std::string> textLines;
    int textX = 0;
    int textY = 0;
    for(std::size_t start = 0; start < bytes.size();)
    {
        const std::size_t end = std::min(bytes.find('\n', start), bytes.size());
        const bool hasTrailingCr = end > start && bytes[end - 1] == '\r';
        const std::size_t length = end - start - hasTrailingCr;
        if(hex.cursor >= start && hex.cursor <= end)
        {
            textX = static_cast<int>(std::min(hex.cursor - start, length));
            textY = static_cast<int>(textLines.size());
        }
        textLines.emplace_back(bytes.substr(start, length));
        if(end == bytes.size())
            break;
        start = end + 1;
    }
    if(textLines.empty())
        textLines.emplace_back();

    currentBuffer->hex.reset();
    *lines = std::move(textLines);
    *cursorX = *wantedX = textX;
    *cursorY = textY;
    *offsetX = *offsetY = 0;
    currentBuffer->undoStack.clear();
    currentBuffer->undoIndex = -1;
    currentBuffer->savedUndoIndex = -1;
    currentBuffer->savedContentHash = Buffer::contentHash(*lines);
    currentBuffer->savedContentHashValid = true;
    currentBuffer->lspHashValid = false;
    currentBuffer->lspSemanticTokensValid = false;
    currentBuffer->lspSemanticTokens.clear();
    currentBuffer->lspSemanticTokensRevision = 0;
    currentBuffer->lspDiagnosticsSeenValid = false;
    saveState();
    currentBuffer->savedUndoIndex = currentBuffer->undoIndex;
    needsFullRedraw = true;
    setStatusMessage("");
}

void Editor::handleByteKey(int key)
{
    auto& hex = *currentBuffer->hex;
    using Input = HexBuffer::Input;
    using Key = navigation::NavigationKey;
    const auto layout = layoutFor(screenCols, hex);
    const std::size_t stride = layout.bytesPerRow;
    const std::size_t last = lastOffset(hex);
    const std::size_t page = stride * static_cast<std::size_t>(screenRows);
    const bool navigating = hex.input == Input::Navigate;
    const bool canEditBit = navigating &&
                            hex.format == HexBuffer::Format::Bits &&
                            !hex.ascii && hex.cursor < hex.bytes.size();
    const int digit = hexDigit(key);
    const int bits = bitsPerDigit(hex.format);
    const bool validDigit = digit >= 0 && digit < (1 << bits);

    if(key == keyCode(control::ControlKey::ESC))
        hex.input = Input::Navigate;
    else if(key == keyCode(control::ControlKey::TAB))
        hex.ascii = !hex.ascii;
    else if(canEditBit && (key == 'H' || key == 'L'))
    {
        const int nextBit = hex.bitIndex + (key == 'H' ? -1 : 1);
        if(nextBit < 0 && hex.cursor > 0)
        {
            --hex.cursor;
            hex.bitIndex = bitsPerByte - 1;
        }
        else if(nextBit >= bitsPerByte && hex.cursor < last)
        {
            ++hex.cursor;
            hex.bitIndex = 0;
        }
        else if(nextBit >= 0 && nextBit < bitsPerByte)
            hex.bitIndex = nextBit;
    }
    else if(canEditBit && key == keyCode(control::ControlKey::SPACE))
    {
        const char before = hex.bytes[hex.cursor];
        const unsigned mask = 1u << (bitsPerByte - 1 - hex.bitIndex);
        const char after =
            static_cast<char>(static_cast<unsigned char>(before) ^ mask);
        hex.record({hex.cursor, before, after, hex.bitIndex});
        setStatusMessage("");
    }
    else if(key == keyCode(Key::ARROW_LEFT) || (navigating && key == 'h'))
        hex.cursor -= hex.cursor > 0;
    else if(key == keyCode(Key::ARROW_RIGHT) || (navigating && key == 'l'))
        hex.cursor += hex.cursor < last;
    else if(key == keyCode(Key::ARROW_UP) || (navigating && key == 'k'))
        hex.cursor -= hex.cursor >= stride ? stride : 0;
    else if(key == keyCode(Key::ARROW_DOWN) || (navigating && key == 'j'))
    {
        if(hex.cursor / stride < last / stride)
            hex.cursor += std::min(last - hex.cursor, stride);
    }
    else if(key == keyCode(Key::PAGE_UP))
        hex.cursor -= std::min(hex.cursor, page);
    else if(key == keyCode(Key::PAGE_DOWN))
        hex.cursor += std::min(last - hex.cursor, page);
    else if(key == keyCode(Key::HOME) || (navigating && key == '0'))
        hex.cursor -= hex.cursor % stride;
    else if(key == keyCode(Key::END) || (navigating && key == '$'))
        hex.cursor +=
            std::min(last - hex.cursor, stride - 1 - hex.cursor % stride);
    else if(navigating)
    {
        switch(key)
        {
        case ':':
            setMode(COMMAND);
            break;
        case 'i':
            hex.input = Input::Insert;
            setStatusMessage("");
            break;
        case 'A':
            hex.cursor = hex.bytes.size();
            hex.input = Input::Insert;
            setStatusMessage("");
            break;
        case 'r':
            if(!hex.bytes.empty())
            {
                hex.input = Input::Replace;
                setStatusMessage("");
            }
            break;
        case 'x':
        case keyCode(Key::DELETE_KEY):
            if(hex.cursor < hex.bytes.size())
                hex.record({hex.cursor, hex.bytes[hex.cursor], std::nullopt});
            break;
        case 'u':
            hex.undo();
            break;
        case keyCode(control::ControlKey::CTRL_R):
            hex.redo();
            break;
        }
    }
    else if(hex.ascii ? isPrintableAscii(key) : validDigit)
    {
        if(hex.input == Input::Replace && hex.cursor == hex.bytes.size())
            return;
        if(!hex.ascii)
        {
            hex.pendingValue =
                (hex.pendingValue << bits) | static_cast<unsigned>(digit);
            if(++hex.pendingDigits < layout.digitsPerByte)
                return;
        }
        const char byte = hex.ascii ? static_cast<char>(key)
                                    : static_cast<char>(hex.pendingValue);
        const std::optional<char> before =
            hex.input == Input::Replace ? std::optional{hex.bytes[hex.cursor]}
                                        : std::nullopt;
        hex.record({hex.cursor, before, byte});
        hex.cursor += hex.cursor < lastOffset(hex);
    }
    else
        return;

    hex.pendingDigits = 0;
    hex.pendingValue = 0;
    hex.cursor = std::min(hex.cursor, lastOffset(hex));
    *dirty = hex.isDirty();
}

void Editor::drawByteBuffer()
{
    auto& hex = *currentBuffer->hex;
    const auto layout = layoutFor(screenCols, hex);
    const std::size_t stride = layout.bytesPerRow;
    const auto columns = static_cast<std::size_t>(screenCols);
    const bool binary = hex.format == HexBuffer::Format::Bits;
    const bool navigating = hex.input == HexBuffer::Input::Navigate;
    const int selectedDigit =
        binary && navigating ? hex.bitIndex : hex.pendingDigits;
    const int digitBits = bitsPerDigit(hex.format);
    const std::string_view border = utf8Mode ? "│" : "|";
    const std::size_t cursorRow = hex.cursor / stride;
    const std::size_t cell = hex.cursor % stride;
    const bool showAsciiCursor =
        hex.ascii && layout.asciiStart() + cell < columns;
    const int rowCount = screenRows;
    if(cursorRow < hex.topRow)
        hex.topRow = cursorRow;
    else if(cursorRow - hex.topRow >= static_cast<std::size_t>(rowCount))
        hex.topRow = cursorRow - rowCount + 1;

    std::string output = Terminal::ESC_HIDE_CURSOR;
    output += theme.reset();
    for(int row = 0; row < rowCount; ++row)
    {
        output += Terminal::cursorPos(row + 1, 1);
        output += Terminal::ESC_CLEAR_LINE;
        const std::size_t dataRow = hex.topRow + row;
        const std::size_t offset = dataRow * stride;
        if(offset > lastOffset(hex))
            continue;

        output += theme.uiGutter();
        output.append(hexOffset(offset, layout.offsetWidth) + "  ", 0, columns);
        if(columns <= layout.numberStart())
            continue;

        std::string numbers;
        std::string ascii;
        for(std::size_t i = 0; i < stride; ++i)
        {
            if(i > 0)
                numbers += ' ';
            const std::size_t index = offset + i;
            if(index == hex.cursor && hex.pendingDigits > 0)
            {
                appendDigits(
                    numbers,
                    hex.pendingValue,
                    hex.pendingDigits,
                    digitBits);
                numbers.append(layout.digitsPerByte - hex.pendingDigits, '_');
            }
            else if(index < hex.bytes.size())
                appendDigits(
                    numbers,
                    static_cast<unsigned char>(hex.bytes[index]),
                    layout.digitsPerByte,
                    digitBits);
            else
                numbers.append(layout.digitsPerByte, ' ');

            if(index < hex.bytes.size())
            {
                const unsigned char byte =
                    static_cast<unsigned char>(hex.bytes[index]);
                ascii += isPrintableAscii(byte) ? static_cast<char>(byte) : '.';
            }
        }
        numbers += "  ";
        const bool matchRow =
            dataRow == cursorRow && hex.cursor < hex.bytes.size();
        appendByteColumn(
            output,
            numbers,
            columns - layout.numberStart(),
            matchRow && showAsciiCursor ? cell * layout.groupWidth()
                                        : std::string_view::npos,
            layout.digitsPerByte,
            theme.baseFg(),
            theme);
        if(columns < layout.asciiStart())
            continue;

        const std::size_t asciiColumns = columns - layout.asciiStart();
        output += theme.uiAccent();
        output += border;
        ascii.resize(stride, ' ');
        appendByteColumn(
            output,
            ascii,
            asciiColumns,
            matchRow && !showAsciiCursor ? cell : std::string_view::npos,
            1,
            theme.uiInfo(),
            theme);
        if(asciiColumns > stride)
        {
            output += theme.uiAccent();
            output += border;
        }
    }

    output += theme.reset();
    output += Terminal::cursorPos(screenRows + 1, 1);
    output += Terminal::ESC_CLEAR_LINE;
    using Input = HexBuffer::Input;
    const std::string mode = hex.input == Input::Insert    ? "INSERT"
                             : hex.input == Input::Replace ? "REPLACE"
                             : binary                      ? "BIN"
                                                           : "HEX";
    const std::string column = hex.ascii ? "ASCII" : binary ? "bits" : "hex";
    const std::string name = filename->empty() ? "[No Name]" : *filename;
    const std::string bitPosition =
        binary && !hex.ascii && hex.cursor < hex.bytes.size()
            ? " bit " + std::to_string(bitsPerByte - 1 - selectedDigit)
            : "";
    appendStatusLine(
        output,
        " " + mode + " [" + column + "] " + (*dirty ? "[+] " : "") + name,
        " 0x" + hexOffset(hex.cursor, 1) + bitPosition + " / " +
            std::to_string(hex.bytes.size()) + " B ",
        screenRows + 1);
    output += Terminal::cursorPos(screenRows + 2, 1);
    output += Terminal::ESC_CLEAR_LINE;
    if(currentMode == COMMAND || !statusMessage.empty())
        drawingController->appendMessageBar(output, currentMode == COMMAND);
    else
    {
        const std::string_view command = binary ? ":bin" : ":hex";
        std::string hint = "Esc finish editing   Tab switches columns";
        if(navigating && binary && !hex.ascii)
            hint = "H/L bit  Space flip  Tab ASCII  i insert  r replace  "
                   "x delete  :w save  :bin text";
        else if(navigating)
            hint = "i insert  r replace  x delete  Tab column  :w save  " +
                   std::string(command) + " text view";
        output.append(hint, 0, screenCols);
    }

    const int byteColumn = static_cast<int>(
        showAsciiCursor ? layout.asciiStart() + cell
                        : layout.numberStart() + cell * layout.groupWidth() +
                              selectedDigit);
    const int row = currentMode == COMMAND
                        ? screenRows + 2
                        : static_cast<int>(cursorRow - hex.topRow) + 1;
    const int col = currentMode == COMMAND
                        ? static_cast<int>(commandBuffer.size()) + 1
                        : byteColumn + 1;
    const int visibleColumn = std::clamp(col, 1, screenCols);
    drawingController->setLastCursorScreenPosition(row, visibleColumn);
    output += Terminal::cursorPos(row, visibleColumn);
    output += Terminal::ESC_SHOW_CURSOR;
    Terminal::write(output);
}
