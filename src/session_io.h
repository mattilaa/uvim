#pragma once

#include <array>
#include <cerrno>
#include <charconv>
#include <chrono>
#include <cstdint>
#include <fcntl.h>
#include <poll.h>
#include <stdexcept>
#include <string>
#include <string_view>
#include <sys/socket.h>
#include <system_error>
#include <unistd.h>
#include <utility>

namespace session::io
{
using Clock = std::chrono::steady_clock;
using namespace std::chrono_literals;

[[noreturn]] inline void fail(const char* operation)
{
    throw std::system_error(errno, std::generic_category(), operation);
}

class Fd
{
    int fd = -1;

public:
    Fd() = default;

    explicit Fd(int value) : fd(value) {}

    Fd(const Fd&) = delete;
    Fd& operator=(const Fd&) = delete;

    Fd(Fd&& other) noexcept : fd(std::exchange(other.fd, -1)) {}

    Fd& operator=(Fd&& other) noexcept
    {
        if(this != &other)
        {
            reset();
            fd = std::exchange(other.fd, -1);
        }
        return *this;
    }

    ~Fd()
    {
        reset();
    }

    int get() const
    {
        return fd;
    }

    explicit operator bool() const
    {
        return fd >= 0;
    }

    void reset()
    {
        if(fd >= 0)
            ::close(std::exchange(fd, -1));
    }
};

inline void closeOnExec(int fd)
{
    if(fcntl(fd, F_SETFD, FD_CLOEXEC) < 0)
        fail("fcntl(FD_CLOEXEC)");
}

inline void nonblocking(int fd)
{
    const int flags = fcntl(fd, F_GETFL);
    if(flags < 0 || fcntl(fd, F_SETFL, flags | O_NONBLOCK) < 0)
        fail("fcntl(O_NONBLOCK)");
}

inline std::array<Fd, 2> socketPair()
{
    int sockets[2];
    if(socketpair(AF_UNIX, SOCK_STREAM, 0, sockets) < 0)
        fail("socketpair");
    std::array<Fd, 2> pair{Fd(sockets[0]), Fd(sockets[1])};
    for(const auto& end : pair)
        closeOnExec(end.get());
    return pair;
}

inline bool writeAll(int fd, std::string_view bytes)
{
    while(!bytes.empty())
    {
        const auto count = ::write(fd, bytes.data(), bytes.size());
        if(count <= 0)
            return false;
        bytes.remove_prefix(static_cast<std::size_t>(count));
    }
    return true;
}

// The relay drains ready descriptors incrementally. Each connection owns its
// queues, so a detached client's input and partial frames can't be replayed.
constexpr std::size_t maxPayload = 4 * 1024 * 1024;
constexpr std::size_t maxQueue = 2 * maxPayload + 1024;

inline bool readReady(int fd, std::string& bytes)
{
    char buffer[16384];
    const auto count = ::read(fd, buffer, sizeof(buffer));
    if(count > 0)
    {
        bytes.append(buffer, static_cast<std::size_t>(count));
        return bytes.size() <= maxQueue;
    }
    return count < 0 &&
           (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR);
}

inline bool writeReady(int fd, std::string& bytes)
{
    if(bytes.empty())
        return true;
    const auto count = ::write(fd, bytes.data(), bytes.size());
    if(count > 0)
    {
        bytes.erase(0, static_cast<std::size_t>(count));
        return true;
    }
    return count < 0 &&
           (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR);
}

inline void appendNumber(std::string& bytes, std::uint32_t value)
{
    for(int shift : {24, 16, 8, 0})
        bytes.push_back(static_cast<char>((value >> shift) & 0xff));
}

inline std::uint32_t number(std::string_view bytes)
{
    std::uint32_t value = 0;
    for(unsigned char byte : bytes)
        value = (value << 8) | byte;
    return value;
}

enum class Message : char
{
    Hello = 'H',
    Ready = 'A',
    Busy = 'B',
    Input = 'I',
    Output = 'O',
    Resize = 'R',
    Detach = 'D',
    End = 'E',
    Close = 'C',
    ForceClose = 'F',
    Probe = 'P',
    Missing = 'M',
    Unsaved = 'U',
    ClipboardRead = 'G',
    ClipboardWrite = 'W',
    ClipboardText = 'T'
};

struct Frame
{
    Message type;
    std::string payload;
};

inline void queue(
    std::string& bytes,
    Message type,
    std::string_view payload = {})
{
    if(payload.size() > maxPayload ||
       bytes.size() + payload.size() + 5 > maxQueue)
        throw std::runtime_error(
            "session connection exceeded its buffer limit");
    bytes.push_back(static_cast<char>(type));
    appendNumber(bytes, static_cast<std::uint32_t>(payload.size()));
    bytes += payload;
}

inline bool take(std::string& bytes, Frame& frame)
{
    if(bytes.size() < 5)
        return false;
    const auto size = number(std::string_view(bytes).substr(1, 4));
    if(size > maxPayload)
        throw std::runtime_error("invalid session message length");
    if(bytes.size() < 5 + size)
        return false;
    frame = {static_cast<Message>(bytes.front()), bytes.substr(5, size)};
    bytes.erase(0, 5 + size);
    return true;
}

inline bool waitFor(int fd, short events, Clock::time_point deadline)
{
    for(;;)
    {
        const auto remaining =
            std::chrono::duration_cast<std::chrono::milliseconds>(
                deadline - Clock::now());
        if(remaining.count() <= 0)
            return false;
        pollfd ready{fd, events, 0};
        const int result = poll(&ready, 1, static_cast<int>(remaining.count()));
        if(result < 0 && errno == EINTR)
            continue;
        return result > 0 && (ready.revents & events);
    }
}

inline unsigned portNumber(std::string_view value, bool allowZero = false)
{
    unsigned port = 0;
    const auto [end, error] =
        std::from_chars(value.data(), value.data() + value.size(), port);
    if(error != std::errc{} || end != value.data() + value.size() ||
       port > 65535 || (!allowZero && port == 0))
        throw std::runtime_error("invalid session port");
    return port;
}

inline bool validToken(std::string_view token)
{
    return token.size() == 64 && token.find_first_not_of("0123456789abcdef") ==
                                     std::string_view::npos;
}
} // namespace session::io
