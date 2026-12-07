#include "session_server.h"
#include "process_launch.h"
#include "session_io.h"
#include "terminal.h"

#include <algorithm>
#include <atomic>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <iostream>
#include <mutex>
#include <netinet/in.h>
#include <pthread.h>
#include <sys/ioctl.h>
#include <termios.h>
#include <thread>
#include <vector>

namespace session
{
namespace
{
using namespace io;

std::string makeToken()
{
    Fd random(open("/dev/urandom", O_RDONLY | O_CLOEXEC));
    if(!random)
        fail("open /dev/urandom");

    constexpr std::string_view hex = "0123456789abcdef";
    std::string token;
    while(token.size() < 64)
    {
        unsigned char byte;
        if(read(random.get(), &byte, 1) != 1)
            fail("read /dev/urandom");
        token += hex[byte >> 4];
        token += hex[byte & 15];
    }
    return token;
}

struct Peer
{
    Fd fd;
    Clock::time_point deadline;
    std::string incoming;
    std::string outgoing;
};

class Relay
{
    enum class CloseState
    {
        Idle,
        Requested,
        ForceRequested,
        Checking,
        Rejected
    };

    std::mutex& launchMutex = processLaunchMutex();
    Fd listener;
    Fd terminal;
    Fd control;
    std::string token;
    pthread_t editorThread = pthread_self();
    std::thread worker;
    std::atomic<bool> stopping{false};
    std::atomic<CloseState> closeState{CloseState::Idle};
    Peer pending;
    Peer client;
    Peer closer;
    std::string terminalInput;
    std::string controlInput;
    std::string controlOutput;
    std::string clipboardRequest;
    bool sessionEnded = false;

    void disconnect()
    {
        client = {};
        terminalInput.clear();
        // Keep the editor's clipboard read from waiting on a departed client.
        if(!clipboardRequest.empty())
            queue(controlOutput, Message::ClipboardText, clipboardRequest);
        clipboardRequest.clear();
    }

    void acceptPeer()
    {
        // Close-on-exec must be set before an editor tool can fork.
        std::lock_guard lock(launchMutex);
        Fd accepted(accept(listener.get(), nullptr, nullptr));
        if(!accepted)
            return;
        closeOnExec(accepted.get());
        nonblocking(accepted.get());
        pending.fd = std::move(accepted);
        pending.deadline = Clock::now() + 5s;
    }

    void authenticate(short events)
    {
        if(Clock::now() >= pending.deadline)
        {
            pending = {};
            return;
        }
        if(!events)
            return;
        if(!readReady(pending.fd.get(), pending.incoming))
        {
            pending = {};
            return;
        }
        Frame hello{};
        if(!take(pending.incoming, hello))
            return;
        const bool forceClose = hello.type == Message::ForceClose;
        const bool close = hello.type == Message::Close || forceClose;
        const bool probe = hello.type == Message::Probe;
        if(hello.payload == token)
        {
            if(close && !closer.fd)
            {
                closer = std::move(pending);
                closeState = forceClose ? CloseState::ForceRequested
                                        : CloseState::Requested;
            }
            else if(hello.type == Message::Hello && !client.fd)
            {
                client = std::move(pending);
                queue(client.outgoing, Message::Ready);
            }
            else if(probe || hello.type == Message::Hello || close)
            {
                queue(pending.outgoing, probe ? Message::Ready : Message::Busy);
                writeReady(pending.fd.get(), pending.outgoing);
            }
        }
        else if((probe || forceClose) && validToken(hello.payload))
        {
            queue(pending.outgoing, Message::Missing);
            writeReady(pending.fd.get(), pending.outgoing);
        }
        pending = {};
    }

    void resize(std::string_view payload)
    {
        if(payload.size() != 4)
            throw std::runtime_error("invalid terminal size");
        winsize size{};
        size.ws_row = static_cast<unsigned short>(number(payload.substr(0, 2)));
        size.ws_col = static_cast<unsigned short>(number(payload.substr(2, 2)));
        if(size.ws_row == 0 || size.ws_row > 1000 || size.ws_col == 0 ||
           size.ws_col > 1000)
            throw std::runtime_error("terminal size out of range");
        if(ioctl(terminal.get(), TIOCSWINSZ, &size) == 0)
            pthread_kill(editorThread, SIGWINCH);
    }

    void fromClient(short events)
    {
        if((events & (POLLIN | POLLHUP | POLLERR)) &&
           !readReady(client.fd.get(), client.incoming))
        {
            disconnect();
            return;
        }
        Frame frame{};
        while(take(client.incoming, frame))
        {
            switch(frame.type)
            {
            case Message::Input:
                if(terminalInput.size() + frame.payload.size() > maxQueue)
                    throw std::runtime_error("too much terminal input");
                terminalInput += frame.payload;
                break;
            case Message::Resize:
                resize(frame.payload);
                break;
            case Message::ClipboardText:
                if(frame.payload.size() >= 4 &&
                   frame.payload.compare(0, 4, clipboardRequest) == 0 &&
                   !clipboardRequest.empty())
                {
                    queue(controlOutput, Message::ClipboardText, frame.payload);
                    clipboardRequest.clear();
                }
                break;
            default:
                throw std::runtime_error("unexpected session message");
            }
        }
        if((events & POLLOUT) && !writeReady(client.fd.get(), client.outgoing))
            disconnect();
    }

    void fromEditor()
    {
        if(!readReady(control.get(), controlInput))
            return;
        Frame frame{};
        while(take(controlInput, frame))
        {
            if(frame.type == Message::ClipboardRead)
            {
                if(client.fd)
                {
                    clipboardRequest = frame.payload;
                    queue(client.outgoing, frame.type, frame.payload);
                }
                else
                    queue(controlOutput, Message::ClipboardText, frame.payload);
            }
            else if(client.fd)
            {
                queue(client.outgoing, frame.type, frame.payload);
            }
        }
    }

    void run()
    {
        auto exitDeadline = Clock::time_point::max();
        for(;;)
        {
            if(stopping && exitDeadline == Clock::time_point::max())
            {
                exitDeadline = Clock::now() + 500ms;
                listener.reset();
                pending = {};
            }
            if(Clock::now() >= exitDeadline ||
               (sessionEnded && client.outgoing.empty() &&
                closer.outgoing.empty()))
                return;

            if(closeState == CloseState::Rejected)
            {
                queue(closer.outgoing, Message::Unsaved);
                closeState = CloseState::Idle;
            }

            pollfd ready[] =
                {{pending.fd ? -1 : listener.get(), POLLIN, 0},
                 {pending.fd.get(), POLLIN, 0},
                 {client.fd.get(),
                  static_cast<short>(
                      POLLIN | (client.outgoing.empty() ? 0 : POLLOUT)),
                  0},
                 {terminal.get(),
                  static_cast<short>(
                      POLLIN | (terminalInput.empty() ? 0 : POLLOUT)),
                  0},
                 {control.get(),
                  static_cast<short>(
                      POLLIN | (controlOutput.empty() ? 0 : POLLOUT)),
                  0},
                 {closer.outgoing.empty() ? -1 : closer.fd.get(), POLLOUT, 0}};
            const int result = poll(ready, std::size(ready), 25);
            if(result < 0 && errno != EINTR)
                fail("poll session");

            if(ready[5].revents &&
               (!writeReady(closer.fd.get(), closer.outgoing) ||
                closer.outgoing.empty()))
                closer = {};

            try
            {
                if(client.fd)
                    fromClient(ready[2].revents);
                if(ready[4].revents & POLLIN)
                    fromEditor();
                if(ready[4].revents & POLLOUT)
                    writeReady(control.get(), controlOutput);

                if(!sessionEnded && ((ready[3].revents & POLLIN) || stopping))
                {
                    std::string output;
                    readReady(terminal.get(), output);
                    if(client.fd && !output.empty())
                        queue(client.outgoing, Message::Output, output);
                    if(stopping && output.empty())
                    {
                        if(client.fd)
                            queue(client.outgoing, Message::End);
                        if(closer.fd && closer.outgoing.empty())
                            queue(closer.outgoing, Message::End);
                        sessionEnded = true;
                    }
                }
                if(ready[3].revents & POLLOUT)
                    writeReady(terminal.get(), terminalInput);
            }
            catch(const std::runtime_error&)
            {
                disconnect();
            }
            if(stopping)
                continue;

            if(pending.fd)
            {
                try
                {
                    authenticate(ready[1].revents);
                }
                catch(const std::runtime_error&)
                {
                    pending = {};
                }
            }
            if(ready[0].revents & POLLIN)
                acceptPeer();
        }
    }

public:
    Relay(Fd socket, Fd pty, Fd channel, std::string secret)
        : listener(std::move(socket)), terminal(std::move(pty)),
          control(std::move(channel)), token(std::move(secret))
    {
        nonblocking(terminal.get());
        nonblocking(control.get());
        worker = std::thread(
            [this]
            {
                try
                {
                    run();
                }
                catch(...)
                {
                    std::_Exit(1);
                }
            });
    }

    ~Relay()
    {
        stop();
    }

    bool closePending() const
    {
        const auto state = closeState.load();
        return state == CloseState::Requested ||
               state == CloseState::ForceRequested;
    }

    CloseRequest takeClose()
    {
        auto state = closeState.load();
        if((state == CloseState::Requested ||
            state == CloseState::ForceRequested) &&
           closeState.compare_exchange_strong(state, CloseState::Checking))
            return state == CloseState::ForceRequested
                       ? CloseRequest::Force
                       : CloseRequest::SaveChecked;
        return CloseRequest::None;
    }

    void rejectClose()
    {
        closeState = CloseState::Rejected;
    }

    void stop()
    {
        stopping = true;
        if(worker.joinable())
            worker.join();
    }
};

Relay* runningRelay = nullptr;

class RelayRegistration
{
public:
    explicit RelayRegistration(Relay& relay)
    {
        runningRelay = &relay;
        std::atexit(
            []
            {
                if(runningRelay)
                    runningRelay->stop();
            });
    }

    ~RelayRegistration()
    {
        runningRelay = nullptr;
    }
};

int editorControl = -1;
std::uint32_t clipboardSequence = 0;
std::string clipboardReplies;

void sendControl(Message type, std::string_view payload = {})
{
    std::string message;
    queue(message, type, payload);
    writeAll(editorControl, message);
}

std::string readClientClipboard()
{
    std::string request;
    appendNumber(request, ++clipboardSequence);
    sendControl(Message::ClipboardRead, request);
    const auto deadline = Clock::now() + 2s;
    Frame reply{};
    for(;;)
    {
        while(take(clipboardReplies, reply))
        {
            if(reply.type == Message::ClipboardText &&
               reply.payload.compare(0, 4, request) == 0)
                return reply.payload.substr(4);
        }
        if(!waitFor(editorControl, POLLIN, deadline) ||
           !readReady(editorControl, clipboardReplies))
            return {};
    }
}

Fd listenOn(sockaddr_in& address)
{
    Fd listener(socket(AF_INET, SOCK_STREAM, 0));
    if(!listener)
        fail("open session socket");
    closeOnExec(listener.get());
    const int reuse = 1;
    if(setsockopt(
           listener.get(),
           SOL_SOCKET,
           SO_REUSEADDR,
           &reuse,
           sizeof(reuse)) < 0)
        fail("configure session socket");
    if(bind(
           listener.get(),
           reinterpret_cast<sockaddr*>(&address),
           sizeof(address)) < 0)
        fail("bind session port");
    if(listen(listener.get(), 8) < 0)
        fail("listen for session clients");
    socklen_t size = sizeof(address);
    if(getsockname(
           listener.get(),
           reinterpret_cast<sockaddr*>(&address),
           &size) < 0)
        fail("get session port");
    nonblocking(listener.get());
    return listener;
}

std::array<Fd, 2> openTerminal()
{
    Fd master(posix_openpt(O_RDWR | O_NOCTTY | O_CLOEXEC));
    if(!master || grantpt(master.get()) < 0 || unlockpt(master.get()) < 0)
        fail("allocate session terminal");
    const char* name = ptsname(master.get());
    if(!name)
        fail("locate session terminal");
    Fd slave(open(name, O_RDWR | O_NOCTTY | O_CLOEXEC));
    if(!slave)
        fail("open session terminal");
    winsize size{};
    size.ws_row = 24;
    size.ws_col = 80;
    if(ioctl(slave.get(), TIOCSWINSZ, &size) < 0)
        fail("size session terminal");
    return {std::move(master), std::move(slave)};
}
} // namespace

int startServer(int argc, char** argv, EditorMain editorMain)
{
    if(argc < 5)
        throw std::runtime_error(
            "usage: uvimserver --start-session <name> <port> <term> [editor "
            "arguments]");
    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    address.sin_port = htons(portNumber(argv[3], true));
    auto listener = listenOn(address);
    auto terminal = openTerminal();
    auto control = socketPair();
    auto token = makeToken();
    const auto response =
        "UVIM1 " + std::to_string(ntohs(address.sin_port)) + " " + token + "\n";
    std::vector<char*> editorArgs{argv[0]};
    for(int index = 5; index < argc; ++index)
        editorArgs.push_back(argv[index]);
    editorArgs.push_back(nullptr);
    if(setenv("TERM", argv[4], 1) < 0)
        fail("set session TERM");

    Fd startup(dup(STDOUT_FILENO));
    if(!startup)
        fail("duplicate session start channel");
    closeOnExec(startup.get());
    // An immediate attach may resize the PTY before Editor installs its
    // handler.
    std::signal(SIGWINCH, SIG_IGN);
    std::signal(SIGHUP, SIG_IGN);
    const auto child = fork();
    if(child < 0)
        fail("start uvimserver");
    if(child > 0)
        return 0;

    if(setsid() < 0)
        fail("detach uvimserver");
    for(int fd : {STDIN_FILENO, STDOUT_FILENO, STDERR_FILENO})
        if(dup2(terminal[1].get(), fd) < 0)
            fail("redirect session terminal");
    terminal[1].reset();
    hosted = true;
    Terminal::enableRawMode();

    Relay relay(
        std::move(listener),
        std::move(terminal[0]),
        std::move(control[0]),
        std::move(token));
    const RelayRegistration registration(relay);
    editorControl = control[1].get();
    detachClient = [] { sendControl(Message::Detach); };
    closePending = [] { return runningRelay->closePending(); };
    takeCloseRequest = [] { return runningRelay->takeClose(); };
    rejectCloseRequest = [] { runningRelay->rejectClose(); };
    readClipboard = readClientClipboard;
    writeClipboard = [](const std::string& value)
    {
        if(value.size() <= maxPayload)
            sendControl(Message::ClipboardWrite, value);
    };
    if(!writeAll(startup.get(), response))
        return 1;
    startup.reset();
    return editorMain(
        static_cast<int>(editorArgs.size() - 1),
        editorArgs.data());
}
} // namespace session
