#include "session.h"

#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <string_view>

#ifdef UVIM_ENABLE_SESSIONS
#include "session_io.h"
#include "session_server.h"
#include "terminal.h"
#ifdef UVIM_ENABLE_SYSTEM_CLIPBOARD
#include "system_clipboard.h"
#endif

#include <algorithm>
#include <csignal>
#include <cstdlib>
#include <netinet/in.h>
#include <sstream>
#include <sys/file.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <vector>
#endif

namespace session
{
namespace fs = std::filesystem;

namespace
{
#ifdef UVIM_ENABLE_SESSIONS
using namespace io;

struct Endpoint
{
    std::string host = "127.0.0.1";
    unsigned port = 0;
    std::string token;

    bool local() const
    {
        return host == "127.0.0.1" || host == "localhost" || host == "::1";
    }

    bool operator==(const Endpoint&) const = default;
};

bool validHost(std::string_view host)
{
    return !host.empty() && host.front() != '-' &&
           host.find_first_not_of(
               "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789."
               "-_:@") == std::string_view::npos;
}

constexpr std::string_view recordExtension = ".session";

bool validName(std::string_view name)
{
    return !name.empty() && name.size() <= 80 && name.front() != '.' &&
           name.find_first_not_of(
               "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789."
               "_-") == std::string_view::npos;
}

class SessionRegistry
{
public:
    fs::path directory;
    Fd fd;

    explicit SessionRegistry(bool create)
    {
        const char* state = std::getenv("XDG_STATE_HOME");
        const char* home = std::getenv("HOME");
        if((!state || !*state) && (!home || !*home))
            throw std::runtime_error("cannot locate the uVim session registry");
        directory = (state && *state ? fs::path(state)
                                     : fs::path(home) / ".local/state") /
                    "uvim/sessions";
        if(create)
        {
            fs::create_directories(directory.parent_path());
            if(mkdir(directory.c_str(), 0700) < 0 && errno != EEXIST)
                fail("create session registry");
        }
        fd = Fd(open(
            directory.c_str(),
            O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC));
        if(!fd && !create && errno == ENOENT)
            return;
        struct stat info{};
        if(!fd || fstat(fd.get(), &info) < 0 || info.st_uid != geteuid() ||
           (info.st_mode & 077))
            throw std::runtime_error(
                "session registry must be private to the current user");
    }
};

class SessionRecord
{
    const SessionRegistry& registry;
    const std::string filename;
    Fd file;

public:
    SessionRecord(
        const SessionRegistry& registry,
        std::string_view name,
        bool create = false)
        : registry(registry),
          filename(std::string(name) + std::string(recordExtension))
    {
        if(!registry.fd)
            return;

        int flags = O_RDWR | O_NOFOLLOW | O_CLOEXEC | O_NONBLOCK;
        if(create)
            flags |= O_CREAT;

        for(;;)
        {
            file = Fd(openat(registry.fd.get(), filename.c_str(), flags, 0600));
            if(!file && !create && errno == ENOENT)
                return;
            struct stat info{};
            if(!file || fstat(file.get(), &info) < 0 ||
               !S_ISREG(info.st_mode) || info.st_uid != geteuid() ||
               (info.st_mode & 077))
                throw std::runtime_error(
                    "session record must be a private regular file");
            if(flock(file.get(), LOCK_EX) < 0)
                fail("lock session record");

            // A previous lock holder may have removed the record while we
            // waited. Reopen by name so we never lock or write a stale inode.
            struct stat current{};
            if(fstatat(
                   registry.fd.get(),
                   filename.c_str(),
                   &current,
                   AT_SYMLINK_NOFOLLOW) == 0)
            {
                if(info.st_dev == current.st_dev &&
                   info.st_ino == current.st_ino)
                    return;
            }
            else if(errno != ENOENT)
                fail("check session record after locking");
            file.reset();
        }
    }

    ~SessionRecord()
    {
        // Remove legacy empty records and placeholders from failed starts.
        // Keep the lock held until after unlinking.
        struct stat info{};
        if(file && fstat(file.get(), &info) == 0 && info.st_size == 0)
            unlinkat(registry.fd.get(), filename.c_str(), 0);
    }

    std::optional<Endpoint> load() const
    {
        if(!file)
            return {};
        char buffer[512];
        const auto size = pread(file.get(), buffer, sizeof(buffer), 0);
        if(size < 0)
            fail("read session record");
        if(size == 0)
            return {};

        Endpoint endpoint;
        std::string port;
        std::string extra;
        std::istringstream input(
            std::string(buffer, static_cast<std::size_t>(size)));
        if(size == sizeof(buffer) ||
           !(input >> endpoint.host >> port >> endpoint.token) ||
           input >> extra || !validHost(endpoint.host) ||
           !validToken(endpoint.token))
            throw std::runtime_error("invalid session record");
        endpoint.port = portNumber(port);
        return endpoint;
    }

    void save(const Endpoint& endpoint) const
    {
        const auto data = endpoint.host + " " + std::to_string(endpoint.port) +
                          " " + endpoint.token + "\n";
        if(lseek(file.get(), 0, SEEK_SET) < 0 || !writeAll(file.get(), data) ||
           ftruncate(file.get(), static_cast<off_t>(data.size())) < 0)
            fail("save session record");
    }

    void remove()
    {
        if(unlinkat(registry.fd.get(), filename.c_str(), 0) < 0 &&
           errno != ENOENT)
            fail("remove session record");
        file.reset();
    }
};

std::vector<std::string> sessionNames(const SessionRegistry& registry)
{
    std::vector<std::string> names;
    if(registry.fd)
    {
        for(const auto& entry : fs::directory_iterator(registry.directory))
        {
            if(entry.path().extension() == recordExtension)
            {
                auto name = entry.path().stem().string();
                if(validName(name))
                    names.push_back(std::move(name));
            }
        }
    }

    std::sort(names.begin(), names.end());
    return names;
}

int listSessions(const SessionRegistry& registry)
{
    bool listed = false;
    for(const auto& name : sessionNames(registry))
    {
        const SessionRecord record(registry, name);
        if(const auto endpoint = record.load())
        {
            const bool ipv6 = endpoint->host.find(':') != std::string::npos;
            std::cout << name << '\t' << (ipv6 ? "[" : "") << endpoint->host
                      << (ipv6 ? "]" : "") << ':' << endpoint->port << '\n';
            listed = true;
        }
    }
    if(!listed)
        std::cout << "No saved sessions.\n";
    return 0;
}

struct Child
{
    Fd channel;
    pid_t pid = -1;

    Child() = default;
    Child(const Child&) = delete;
    Child& operator=(const Child&) = delete;

    ~Child()
    {
        channel.reset();
        if(pid > 0 && waitpid(pid, nullptr, WNOHANG) == 0)
        {
            kill(pid, SIGTERM);
            while(waitpid(pid, nullptr, 0) < 0 && errno == EINTR)
            {
            }
        }
    }

    void start(std::vector<std::string>& arguments, bool forwardInput)
    {
        auto sockets = socketPair();
        std::vector<char*> argv;
        for(auto& argument : arguments)
            argv.push_back(argument.data());
        argv.push_back(nullptr);

        pid = fork();
        if(pid < 0)
            fail("launch session command");
        if(pid == 0)
        {
            std::signal(SIGPIPE, SIG_DFL);
            if(dup2(sockets[1].get(), STDOUT_FILENO) < 0 ||
               (forwardInput && dup2(sockets[1].get(), STDIN_FILENO) < 0))
                _exit(126);
            execvp(argv.front(), argv.data());
            std::perror(argv.front());
            _exit(127);
        }
        channel = std::move(sockets[0]);
    }
};

Fd connectLocal(unsigned port)
{
    Fd socketFd(socket(AF_INET, SOCK_STREAM, 0));
    if(!socketFd)
        fail("open session connection");
    closeOnExec(socketFd.get());
    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_port = htons(port);
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if(connect(
           socketFd.get(),
           reinterpret_cast<sockaddr*>(&address),
           sizeof(address)) < 0)
    {
        if(errno == ECONNREFUSED)
            return {};
        fail("connect to session");
    }
    return socketFd;
}

std::string shellArgument(std::string_view value)
{
    std::string result = "'";
    for(char ch : value)
    {
        if(ch == '\'')
            result += "'\\''";
        else
            result += ch;
    }
    result += "'";
    return result;
}

void startSession(
    Endpoint& endpoint,
    std::string_view name,
    const char* client,
    const std::vector<std::string>& editorArgs)
{
    const char* term = std::getenv("TERM");
    std::vector<std::string> command =
        {"uvimserver",
         "--start-session",
         std::string(name),
         std::to_string(endpoint.port),
         term && *term ? term : "xterm-256color"};
    command.insert(command.end(), editorArgs.begin(), editorArgs.end());
    if(endpoint.local())
    {
        const fs::path executable(client);
        if(executable.has_parent_path())
            command[0] = (executable.parent_path() / "uvimserver").string();
    }
    else
    {
        std::string remoteCommand = command.front();
        for(std::size_t i = 1; i < command.size(); ++i)
            remoteCommand += " " + shellArgument(command[i]);
        command = {"ssh", "-nT", "--", endpoint.host, std::move(remoteCommand)};
    }

    Child launcher;
    launcher.start(command, false);
    std::string response;
    const auto deadline = Clock::now() + 60s;
    while(response.size() < 512 && response.find('\n') == std::string::npos &&
          waitFor(launcher.channel.get(), POLLIN, deadline) &&
          readReady(launcher.channel.get(), response))
    {
    }

    std::istringstream stream(response);
    std::string version;
    std::string port;
    if(response.find('\n') == std::string::npos ||
       !(stream >> version >> port >> endpoint.token) || version != "UVIM1" ||
       !validToken(endpoint.token))
        throw std::runtime_error(
            "uvimserver did not report a session endpoint");
    endpoint.port = portNumber(port);
}

volatile sig_atomic_t interrupted = 0;

class ClientTerminal
{
    static constexpr int stopSignals[] = {SIGHUP, SIGINT, SIGTERM, SIGQUIT};
    struct sigaction previous[std::size(stopSignals)]{};

public:
    ClientTerminal()
    {
        interrupted = 0;
        for(std::size_t i = 0; i < std::size(stopSignals); ++i)
        {
            struct sigaction action{};
            action.sa_handler = [](int) { interrupted = 1; };
            sigemptyset(&action.sa_mask);
            sigaction(stopSignals[i], &action, &previous[i]);
        }
        Terminal::enableRawMode();
        Terminal::clearScreen();
    }

    ~ClientTerminal()
    {
        Terminal::write(Terminal::ESC_SYNC_UPDATE_END);
        Terminal::restoreTerminal();
        for(std::size_t i = 0; i < std::size(stopSignals); ++i)
            sigaction(stopSignals[i], &previous[i], nullptr);
    }
};

enum class AttachResult
{
    Detached,
    Ended,
    Missing
};

class SessionConnection
{
    Child tunnel;
    Fd localSocket;

public:
    int fd = -1;
    std::string incoming;

    explicit SessionConnection(const Endpoint& endpoint)
    {
        if(endpoint.local())
        {
            localSocket = connectLocal(endpoint.port);
            fd = localSocket.get();
        }
        else
        {
            std::vector<std::string> command{
                "ssh",
                "-T",
                "-W",
                "127.0.0.1:" + std::to_string(endpoint.port),
                "--",
                endpoint.host};
            tunnel.start(command, true);
            fd = tunnel.channel.get();
        }
        if(fd >= 0)
            nonblocking(fd);
    }

    Frame request(
        Message type,
        std::string_view token,
        std::chrono::seconds timeout = 60s)
    {
        std::string outgoing;
        queue(outgoing, type, token);
        const auto deadline = Clock::now() + timeout;
        while(!outgoing.empty())
        {
            if(!waitFor(fd, POLLOUT, deadline) || !writeReady(fd, outgoing))
                throw std::runtime_error("could not send the session request");
        }

        Frame frame{};
        while(!take(incoming, frame))
        {
            if(!waitFor(fd, POLLIN, deadline) || !readReady(fd, incoming))
                throw std::runtime_error(
                    "uvimserver did not answer the session request");
        }
        return frame;
    }
};

class AttachFailed : public std::runtime_error
{
public:
    using std::runtime_error::runtime_error;
};

AttachResult attach(const Endpoint& endpoint)
{
    SessionConnection connection(endpoint);
    const int fd = connection.fd;
    if(fd < 0)
        return AttachResult::Missing;
    Frame frame{};
    try
    {
        frame = connection.request(Message::Hello, endpoint.token);
    }
    catch(const std::runtime_error& error)
    {
        throw AttachFailed(error.what());
    }
    if(frame.type == Message::Busy)
        throw std::runtime_error("this session already has an attached client");
    if(frame.type != Message::Ready)
        throw std::runtime_error("unexpected session handshake");
    if(!isatty(STDIN_FILENO) || !isatty(STDOUT_FILENO))
        throw std::runtime_error(
            "session clients require an interactive terminal");

    ClientTerminal terminal;
    auto& incoming = connection.incoming;
    std::string outgoing;
    int rows = 0;
    int cols = 0;
    while(!interrupted)
    {
        int newRows = 0;
        int newCols = 0;
        Terminal::getWindowSize(newRows, newCols);
        newRows = std::clamp(newRows, 1, 1000);
        newCols = std::clamp(newCols, 1, 1000);
        if(rows != newRows || cols != newCols)
        {
            rows = newRows;
            cols = newCols;
            std::string dimensions;
            appendNumber(
                dimensions,
                (static_cast<std::uint32_t>(rows) << 16) | cols);
            queue(outgoing, Message::Resize, dimensions);
        }

        while(take(incoming, frame))
        {
            switch(frame.type)
            {
            case Message::Output:
                if(!writeAll(STDOUT_FILENO, frame.payload))
                    return AttachResult::Detached;
                break;
            case Message::Detach:
                return AttachResult::Detached;
            case Message::End:
                return AttachResult::Ended;
            case Message::ClipboardRead:
            {
                if(frame.payload.size() != 4)
                    throw std::runtime_error("invalid clipboard request");
                std::string reply = frame.payload;
#ifdef UVIM_ENABLE_SYSTEM_CLIPBOARD
                auto clipboard = system_clipboard::read();
                if(clipboard.size() <= maxPayload - reply.size())
                    reply += clipboard;
#endif
                queue(outgoing, Message::ClipboardText, reply);
                break;
            }
            case Message::ClipboardWrite:
#ifdef UVIM_ENABLE_SYSTEM_CLIPBOARD
                system_clipboard::write(frame.payload);
#endif
                break;
            default:
                throw std::runtime_error("unexpected message from uvimserver");
            }
        }

        pollfd ready[] =
            {{STDIN_FILENO,
              static_cast<short>(outgoing.size() < maxPayload ? POLLIN : 0),
              0},
             {fd,
              static_cast<short>(POLLIN | (outgoing.empty() ? 0 : POLLOUT)),
              0}};
        const int result = poll(ready, std::size(ready), 50);
        if(result < 0)
        {
            if(errno == EINTR)
                continue;
            fail("poll client terminal");
        }
        if(ready[0].revents & (POLLIN | POLLHUP | POLLERR))
        {
            std::string input;
            if(!readReady(STDIN_FILENO, input))
                break;
            queue(outgoing, Message::Input, input);
        }
        if((ready[1].revents & POLLOUT) && !writeReady(fd, outgoing))
            break;
        if((ready[1].revents & (POLLIN | POLLHUP | POLLERR)) &&
           !readReady(fd, incoming))
            break;
    }
    return AttachResult::Detached;
}

void forgetIfCurrent(
    const SessionRegistry& registry,
    const std::string& name,
    const Endpoint& endpoint)
{
    SessionRecord record(registry, name);
    if(record.load() == endpoint)
        record.remove();
}

void closeSession(const SessionRegistry& registry, const std::string& name)
{
    const auto endpoint = SessionRecord(registry, name).load();
    if(!endpoint)
        throw std::runtime_error("unknown session " + name);

    SessionConnection connection(*endpoint);
    if(connection.fd >= 0)
    {
        const auto reply = connection.request(Message::Close, endpoint->token);
        if(reply.type == Message::Unsaved)
            throw std::runtime_error(
                "session has unsaved changes. Attach to save them or use :qa! "
                "to discard them");
        if(reply.type == Message::Busy)
            throw std::runtime_error(
                "the session is already processing a close request");
        if(reply.type != Message::End)
            throw std::runtime_error("uvimserver did not confirm shutdown");
    }
    forgetIfCurrent(registry, name, *endpoint);
    std::cout << "Closed session " << name << '\n';
}

enum class Maintenance
{
    Check,
    Clear
};
enum class Outcome
{
    Live,
    Missing,
    Closed
};

Outcome maintainLocally(const Endpoint& endpoint, Maintenance action)
{
    SessionConnection connection(endpoint);
    if(connection.fd < 0)
        return Outcome::Missing;
    const auto request =
        action == Maintenance::Clear ? Message::ForceClose : Message::Probe;
    Frame reply{};
    try
    {
        reply = connection.request(
            request,
            endpoint.token,
            action == Maintenance::Check ? 5s : 15s);
    }
    catch(const std::runtime_error&)
    {
        if(action != Maintenance::Check)
            throw;

        // A server started by an older build only understands the attach
        // handshake. The connection is released without sending editor input.
        SessionConnection legacy(endpoint);
        if(legacy.fd < 0)
            return Outcome::Missing;
        reply = legacy.request(Message::Hello, endpoint.token, 5s);
        if(reply.type == Message::Ready || reply.type == Message::Busy)
            return Outcome::Live;
        throw;
    }
    if(reply.type == Message::Missing)
        return Outcome::Missing;
    if(action == Maintenance::Check && reply.type == Message::Ready)
        return Outcome::Live;
    if(action == Maintenance::Clear && reply.type == Message::End)
        return Outcome::Closed;
    if(reply.type == Message::Busy)
        throw std::runtime_error("another close request is in progress");
    throw std::runtime_error(
        "uvimserver did not confirm the requested operation");
}

// Run this helper on the SSH host to distinguish a refused loopback connection
// from a failed SSH connection. The session token goes over stdin.
int maintainOnServer(int argc, char** argv)
{
    if(argc != 4)
        throw std::runtime_error("invalid session maintenance request");
    const std::string_view operation = argv[3];
    if(operation != "check" && operation != "clear")
        throw std::runtime_error("invalid session maintenance operation");

    Endpoint endpoint;
    endpoint.port = portNumber(argv[2]);
    if(!std::getline(std::cin, endpoint.token) || !validToken(endpoint.token))
        throw std::runtime_error("invalid session token");

    const auto action =
        operation == "clear" ? Maintenance::Clear : Maintenance::Check;
    switch(maintainLocally(endpoint, action))
    {
    case Outcome::Live:
        std::cout << "UVIM1 live\n";
        break;
    case Outcome::Missing:
        std::cout << "UVIM1 missing\n";
        break;
    case Outcome::Closed:
        std::cout << "UVIM1 closed\n";
        break;
    }
    return 0;
}

Outcome maintainRemotely(const Endpoint& endpoint, Maintenance action)
{
    const char* operation = action == Maintenance::Clear ? "clear" : "check";
    std::vector<std::string> command =
        {"ssh",
         "-T",
         "-o",
         "ConnectTimeout=5",
         "--",
         endpoint.host,
         "uvimserver --maintain-session " + std::to_string(endpoint.port) +
             " " + operation};
    Child ssh;
    ssh.start(command, true);
    const int fd = ssh.channel.get();
    if(!writeAll(fd, endpoint.token + "\n"))
        throw std::runtime_error("could not send the remote session request");

    std::string response;
    const auto deadline = Clock::now() + 25s;
    while(response.size() < 512 && response.find('\n') == std::string::npos &&
          waitFor(fd, POLLIN, deadline) && readReady(fd, response))
    {
    }

    const auto newline = response.find('\n');
    if(newline != std::string::npos)
    {
        response.resize(newline);
        if(response == "UVIM1 missing")
            return Outcome::Missing;
        if(action == Maintenance::Check && response == "UVIM1 live")
            return Outcome::Live;
        if(action == Maintenance::Clear && response == "UVIM1 closed")
            return Outcome::Closed;
    }
    throw std::runtime_error("could not verify the session on the SSH host");
}

Outcome maintainEndpoint(const Endpoint& endpoint, Maintenance action)
{
    return endpoint.local() ? maintainLocally(endpoint, action)
                            : maintainRemotely(endpoint, action);
}

int maintainSessions(
    const SessionRegistry& registry,
    Maintenance action,
    bool reportChanges)
{
    bool success = true;
    for(const auto& name : sessionNames(registry))
    {
        try
        {
            const auto endpoint = SessionRecord(registry, name).load();
            if(!endpoint)
                continue;
            const auto outcome = maintainEndpoint(*endpoint, action);
            if(outcome != Outcome::Live)
            {
                forgetIfCurrent(registry, name, *endpoint);
                if(reportChanges)
                    std::cout << (outcome == Outcome::Closed
                                      ? "Closed session "
                                      : "Removed stale session ")
                              << name << '\n';
            }
        }
        catch(const std::exception& error)
        {
            std::cerr << "uvim: " << name << ": " << error.what() << '\n';
            success = false;
        }
    }
    return success ? 0 : 1;
}

enum class Action
{
    Create,
    Attach,
    Close
};

int runClient(int argc, char** argv, Action action)
{
    const bool create = action == Action::Create;
    if(argc < 3)
        throw std::runtime_error("a session name is required");
    if(!create && argc != 3)
        throw std::runtime_error(
            std::string(argv[1]) + " accepts only a session name");

    const std::string name = argv[2];
    if(!validName(name))
        throw std::runtime_error("invalid session name");
    if(action == Action::Close)
    {
        closeSession(SessionRegistry(false), name);
        return 0;
    }

    Endpoint endpoint;
    std::vector<std::string> editorArgs;
    bool options = true;
    for(int i = 3; i < argc; ++i)
    {
        const std::string_view arg = argv[i];
        if(options && (arg == "--ip" || arg == "--port"))
        {
            if(++i == argc)
                throw std::runtime_error(
                    std::string(arg) + " requires a value");
            if(arg == "--ip")
                endpoint.host = argv[i];
            else
                endpoint.port = portNumber(argv[i]);
            continue;
        }
        if(arg == "--")
            options = false;
        editorArgs.emplace_back(arg);
    }
    if(!validHost(endpoint.host))
        throw std::runtime_error("invalid session host");
    if(create && (!isatty(STDIN_FILENO) || !isatty(STDOUT_FILENO)))
        throw std::runtime_error(
            "session clients require an interactive terminal");

    const SessionRegistry registry(create);
    {
        SessionRecord record(registry, name, create);
        const auto existing = record.load();
        if(create)
        {
            if(existing && (!existing->local() || connectLocal(existing->port)))
                throw std::runtime_error(
                    "session already exists. Use uvim --attach " + name);
            startSession(endpoint, name, argv[0], editorArgs);
            record.save(endpoint);
        }
        else
        {
            if(existing)
                endpoint = *existing;
        }
    }

    if(endpoint.token.empty())
    {
        maintainSessions(registry, Maintenance::Check, false);
        throw std::runtime_error("unknown session " + name);
    }

    auto result = AttachResult::Detached;
    try
    {
        result = attach(endpoint);
    }
    catch(const AttachFailed&)
    {
        bool missing = false;
        try
        {
            missing = maintainEndpoint(endpoint, Maintenance::Check) ==
                      Outcome::Missing;
        }
        catch(const std::runtime_error&)
        {
            // Keep the mapping when the endpoint could not be verified.
        }
        if(!missing)
            throw;
        result = AttachResult::Missing;
    }
    if(result != AttachResult::Detached)
        forgetIfCurrent(registry, name, endpoint);
    if(result == AttachResult::Missing)
        throw std::runtime_error("session server has stopped: " + name);
    return 0;
}
#endif
} // namespace

std::optional<int> dispatch(int argc, char** argv, EditorMain editorMain)
{
    const std::string_view option = argc > 1 ? argv[1] : "";
    const bool server = fs::path(argv[0]).filename() == "uvimserver";
    const bool create = option == "--newsession" || option == "-ns";
    const bool attachSession = option == "--attach" || option == "--session";
    const bool close = option == "--close";
    const bool list = option == "--sessions" || option == "-s";
    const bool clear = option == "--clearsessions";
    const bool update = option == "--updatesessions";
    if(!server && !create && !attachSession && !close && !list && !clear &&
       !update)
        return std::nullopt;

    try
    {
#ifdef UVIM_ENABLE_SESSIONS
        std::signal(SIGPIPE, SIG_IGN);
        if(server)
        {
            if(option == "--maintain-session")
                return maintainOnServer(argc, argv);
            if(option != "--start-session")
                throw std::runtime_error(
                    "start uvimserver with uvim --newsession <name>");
            return startServer(argc, argv, editorMain);
        }
        if(list || clear || update)
        {
            if(argc != 2)
                throw std::runtime_error(
                    std::string(option) + " accepts no arguments");
            const SessionRegistry registry(false);
            if(list)
            {
                maintainSessions(registry, Maintenance::Check, false);
                return listSessions(registry);
            }
            return maintainSessions(
                registry,
                clear ? Maintenance::Clear : Maintenance::Check,
                true);
        }
        return runClient(
            argc,
            argv,
            create ? Action::Create : (close ? Action::Close : Action::Attach));
#else
        (void)editorMain;
        throw std::runtime_error(
            "named sessions are unavailable in this build");
#endif
    }
    catch(const std::exception& error)
    {
        std::cerr << "uvim: " << error.what() << '\n';
        return 1;
    }
}
} // namespace session
