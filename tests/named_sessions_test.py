"""Exercise the same terminal entry points used by an interactive session."""

import errno
import fcntl
import os
from pathlib import Path
import pty
import select
import socket
import struct
import subprocess
import sys
import tempfile
import termios
import time
from contextlib import contextmanager


UVIM = Path(sys.argv[1]).resolve()
CLIPBOARD = len(sys.argv) > 2 and sys.argv[2] == "1"


class Terminal:
    def __init__(self, arguments, directory, environment):
        self.master, slave = pty.openpty()
        try:
            self.resize(24, 80)
            self.process = subprocess.Popen(
                [str(UVIM), *arguments],
                cwd=directory,
                env=environment,
                stdin=slave,
                stdout=slave,
                stderr=slave,
            )
        finally:
            os.close(slave)
        self.output = bytearray()

    def resize(self, rows, columns):
        fcntl.ioctl(self.master, termios.TIOCSWINSZ, struct.pack("HHHH", rows, columns, 0, 0))

    def send(self, keys):
        os.write(self.master, keys)

    def read(self, timeout):
        if not select.select([self.master], [], [], timeout)[0]:
            return
        try:
            self.output.extend(os.read(self.master, 65536))
        except OSError as error:
            if error.errno != errno.EIO:
                raise

    def expect(self, expected):
        deadline = time.monotonic() + 8
        while expected not in self.output and time.monotonic() < deadline:
            self.read(0.1)
            if self.process.poll() is not None and expected not in self.output:
                break
        assert expected in self.output, bytes(self.output[-2400:])
        self.output.clear()

    def exited(self, status=0):
        deadline = time.monotonic() + 8
        while self.process.poll() is None and time.monotonic() < deadline:
            self.read(0.1)
        assert self.process.poll() == status, bytes(self.output[-2400:])

    def close(self):
        if self.process.poll() is None:
            self.process.kill()
            self.process.wait()
        os.close(self.master)


@contextmanager
def client(directory, environment, *arguments):
    terminal = Terminal(arguments, directory, environment)
    try:
        yield terminal
    finally:
        terminal.close()


def command(directory, environment, *arguments, status=0):
    result = subprocess.run(
        [str(UVIM), *arguments], cwd=directory, env=environment,
        stdin=subprocess.DEVNULL, capture_output=True, text=True, timeout=10,
    )
    assert result.returncode == status, (result.stdout, result.stderr)
    return result


def record(environment, name):
    return Path(environment["XDG_STATE_HOME"]) / "uvim" / "sessions" / (name + ".session")


def write_record(environment, name, contents):
    path = record(environment, name)
    path.write_text(contents, encoding="utf-8")
    path.chmod(0o600)


def check_local(directory, environment):
    legacy = record(environment, "legacy-empty")
    legacy.parent.mkdir(mode=0o700, parents=True)
    write_record(environment, "legacy-empty", "")
    assert command(directory, environment, "--sessions").stdout == "No saved sessions.\n"
    assert not legacy.exists()

    first_file = directory / "first.txt"
    first_file.write_text("first-buffer\n", encoding="utf-8")
    second_file = directory / "second.txt"
    second_file.write_text("second-buffer\n", encoding="utf-8")

    with client(directory, environment, "--newsession", "one", first_file.name) as first:
        first.expect(b"first-buffer")
        with client(directory, environment, "--newsession", "two", second_file.name) as second:
            second.expect(b"second-buffer")
            first_port = record(environment, "one").read_text().split()[1]
            second_port = record(environment, "two").read_text().split()[1]
            assert first_port != second_port
            expected_sessions = f"one\t127.0.0.1:{first_port}\ntwo\t127.0.0.1:{second_port}\n"
            assert command(directory, environment, "--sessions").stdout == expected_sessions
            assert command(directory, environment, "-s").stdout == expected_sessions

            with client(directory, environment, "--attach", "one") as busy:
                busy.expect(b"already has an attached client")
                busy.exited(1)

            with client(directory, environment, "--newsession", "one") as duplicate:
                duplicate.expect(b"session already exists")
                duplicate.exited(1)

            first.send(b"iunsaved-\x1b")
            first.expect(b"unsaved-first-buffer")
            first.process.kill()
            first.process.wait()

            second.send(b":detach\r")
            second.exited()

    result = command(directory, environment, "--close", "one", status=1)
    assert "unsaved changes" in result.stderr
    assert record(environment, "one").read_text().split()[1] == first_port

    with client(directory, environment, "--attach", "one") as first:
        first.expect(b"unsaved-first-buffer")
        assert first_file.read_text() == "first-buffer\n"
        first.resize(31, 100)
        first.expect(b"\x1b[r\x1b[H\x1b[2J")
        first.expect(b"unsaved-first-buffer")
        first.send(b":wqa\r")
        first.exited()
        assert first_file.read_text() == "unsaved-first-buffer\n"
        assert not record(environment, "one").exists()

    with client(directory, environment, "--session", "two") as second:
        second.expect(b"second-buffer")
        second.send(b"f")
        time.sleep(0.2)  # Let the server enter the blocking character-search prompt.
        assert command(directory, environment, "--close", "two").stdout == "Closed session two\n"
        second.exited()
        assert not record(environment, "two").exists()
        assert command(directory, environment, "--sessions").stdout == "No saved sessions.\n"

    with client(directory, environment, "--newsession", "two", second_file.name) as second:
        second.expect(b"second-buffer")
        assert record(environment, "two").exists()
        command(directory, environment, "--close", "two")
        second.exited()
        assert not record(environment, "two").exists()


def check_remote(directory, environment):
    # Substitute only SSH itself. The remote launch, the loopback TCP
    # connection, and both uVim processes still use the real session code.
    remote = directory / "remote"
    remote.mkdir()
    filename = "remote editor's file.txt"
    (remote / filename).write_text("remote-buffer\n", encoding="utf-8")
    other_remote = directory / "other-remote"
    other_remote.mkdir()
    (other_remote / filename).write_text("other-host-buffer\n", encoding="utf-8")
    ssh = directory / "ssh"
    ssh.write_text(
        f"#!{sys.executable}\n"
        """import os, select, socket, sys
args = sys.argv[1:]
if args[0] == "-nT":
    assert args[1] == "--"
    os.chdir(os.environ[{"test-host": "UVIM_TEST_REMOTE",
                        "other-host": "UVIM_TEST_OTHER_REMOTE"}[args[2]]])
    os.environ["UVIM_TEST_CLIPBOARD"] = os.path.join(os.getcwd(), "clipboard")
    os.execl("/bin/sh", "sh", "-c", args[3])
if args[:4] == ["-T", "-o", "ConnectTimeout=5", "--"]:
    if args[4] == "offline":
        sys.exit(255)
    assert args[4] in ("test-host", "other-host")
    os.execl("/bin/sh", "sh", "-c", args[5])
assert args[:2] == ["-T", "-W"] and args[3] == "--"
assert args[4] in ("test-host", "other-host")
host, port = args[2].rsplit(":", 1)
with socket.create_connection((host, int(port))) as connection:
    while True:
        ready, _, _ = select.select([0, connection], [], [])
        if 0 in ready:
            data = os.read(0, 65536)
            if not data:
                break
            connection.sendall(data)
        if connection in ready:
            data = connection.recv(65536)
            if not data:
                break
            os.write(1, data)
""",
        encoding="utf-8",
    )
    ssh.chmod(0o700)
    clipboard = directory / "clipboard"
    if CLIPBOARD:
        for tool in ("pbcopy", "pbpaste", "xclip"):
            helper = directory / tool
            helper.write_text(
                f"#!{sys.executable}\n"
                """import os, sys
from pathlib import Path
target = Path(os.environ["UVIM_TEST_CLIPBOARD"])
if Path(sys.argv[0]).name == "pbpaste" or "-o" in sys.argv:
    sys.stdout.buffer.write(target.read_bytes())
else:
    target.write_bytes(sys.stdin.buffer.read())
""",
                encoding="utf-8",
            )
            helper.chmod(0o700)

    env = {
        **environment,
        "PATH": os.pathsep.join([str(directory), str(UVIM.parent), environment["PATH"]]),
        "UVIM_TEST_REMOTE": str(remote),
        "UVIM_TEST_OTHER_REMOTE": str(other_remote),
        "UVIM_TEST_CLIPBOARD": str(clipboard),
    }
    with socket.socket() as available:
        available.bind(("127.0.0.1", 0))
        port = str(available.getsockname()[1])

    with client(directory, env, "--newsession", "remote", "--ip", "test-host",
                "--port", port, filename) as first:
        first.expect(b"remote-buffer")
        assert record(env, "remote").read_text().split()[:2] == ["test-host", port]
        if CLIPBOARD:
            first.send(b"yy")
            first.expect(b"copied to clipboard")
            assert clipboard.read_bytes() == b"remote-buffer\n"
            assert not (remote / "clipboard").exists()
            clipboard.write_bytes(b"client-clipboard\n")
            first.send(b"p")
            first.expect(b"client-clipboard")
        first.send(b":detach\r")
        first.exited()

    with client(directory, env, "--newsession", "remote-two", "--ip", "other-host",
                filename) as other:
        other.expect(b"other-host-buffer")
        other_port = record(env, "remote-two").read_text().split()[1]
        assert other_port != port
        assert command(directory, env, "-s").stdout == (
            f"remote\ttest-host:{port}\nremote-two\tother-host:{other_port}\n"
        )
        other.send(b":detach\r")
        other.exited()

    checked = command(directory, env, "--updatesessions")
    assert not checked.stdout
    remote_record = record(env, "remote").read_text()
    with client(directory, env, "--attach", "remote") as second:
        second.expect(b"remote-buffer")
        second.send(b"ggiworking-\x1b:w\r")
        expected = "working-remote-buffer\n"
        if CLIPBOARD:
            expected += "client-clipboard\n"
        deadline = time.monotonic() + 8
        while (remote / filename).read_text() != expected and time.monotonic() < deadline:
            second.read(0.1)
        assert (remote / filename).read_text() == expected
        command(directory, env, "--close", "remote")
        second.exited()

    # A failed remote reattach removes the dead endpoint using the SSH host's
    # loopback result. Then restore the entry to exercise explicit refresh.
    write_record(env, "remote", remote_record)
    failed = command(directory, env, "--session", "remote", status=1)
    assert "session server has stopped" in failed.stderr
    assert not record(env, "remote").exists()
    write_record(env, "remote", remote_record)
    offline = record(env, "offline")
    offline.write_text(remote_record.replace("test-host ", "offline ", 1))
    offline.chmod(0o600)
    stale_token = record(env, "wrong-token")
    stale_token.write_text(f"other-host {other_port} {'0' * 64}\n")
    stale_token.chmod(0o600)
    refreshed = command(directory, env, "--updatesessions", status=1)
    assert "Removed stale session remote" in refreshed.stdout
    assert "Removed stale session wrong-token" in refreshed.stdout
    assert "offline:" in refreshed.stderr
    assert not record(env, "wrong-token").exists()
    assert command(directory, env, "--sessions").stdout == (
        f"offline\toffline:{port}\nremote-two\tother-host:{other_port}\n"
    )

    with client(directory, env, "--attach", "remote-two") as other:
        other.expect(b"other-host-buffer")
        other.send(b"iunsaved-\x1b")
        other.expect(b"unsaved-other-host-buffer")
        cleared = command(directory, env, "--clearsessions", status=1)
        assert "Closed session remote-two" in cleared.stdout
        assert "offline:" in cleared.stderr
        assert not record(env, "remote-two").exists()
        other.exited()
        assert (other_remote / filename).read_text() == "other-host-buffer\n"

    write_record(env, "remote", remote_record)
    listed = command(directory, env, "--sessions")
    assert listed.stdout == f"offline\toffline:{port}\n"
    assert "offline:" in listed.stderr
    assert not record(env, "remote").exists()


def end_remaining_sessions(environment):
    for path in record(environment, "").parent.glob("*.session"):
        fields = path.read_text().split()
        if len(fields) != 3:
            continue
        _, port, token = fields
        try:
            with socket.create_connection(("127.0.0.1", int(port)), timeout=1) as session:
                for kind, body in [(b"H", token.encode()), (b"I", b"\x1b:qa!\r")]:
                    session.sendall(kind + struct.pack("!I", len(body)) + body)
                while session.recv(65536):
                    pass
        except OSError:
            pass


with tempfile.TemporaryDirectory(prefix="uvim-sessions-") as temp:
    directory = Path(temp)
    environment = {
        **os.environ,
        "HOME": temp,
        "XDG_STATE_HOME": str(directory / "state"),
        "TERM": "xterm-256color",
    }
    try:
        help_text = command(directory, environment, "--help").stdout
        for option in ("--attach", "--close", "--sessions", "-s"):
            assert option in help_text
        assert command(directory, environment, "--sessions").stdout == "No saved sessions.\n"
        check_local(directory, environment)
        check_remote(directory, environment)
    finally:
        end_remaining_sessions(environment)
