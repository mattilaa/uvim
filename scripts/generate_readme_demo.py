#!/usr/bin/env python3
"""Record short uVim feature demos as separate animated GIFs."""

import argparse
import json
import os
import random
import shlex
import shutil
from pathlib import Path
import subprocess
import tempfile
import time

import pexpect
from PIL import Image, ImageDraw, ImageFont
import pyte


ROOT = Path(__file__).resolve().parents[1]
COLUMNS, ROWS = 86, 20
BACKGROUND = "#171522"
FOREGROUND = "#e0def4"
ACCENT = "#9ccfd8"
ESCAPE = "\x1b"
ENTER = "\r"
ANSI_COLORS = dict(
    zip(
        (
            "black",
            "red",
            "green",
            "brown",
            "blue",
            "magenta",
            "cyan",
            "white",
            "brightblack",
            "brightred",
            "brightgreen",
            "brightbrown",
            "brightblue",
            "brightmagenta",
            "brightcyan",
            "brightwhite",
        ),
        (
            "#191724",
            "#eb6f92",
            "#9ccfd8",
            "#f6c177",
            "#31748f",
            "#c4a7e7",
            "#ebbcba",
            "#e0def4",
            "#6e6a86",
            "#eb6f92",
            "#9ccfd8",
            "#f6c177",
            "#31748f",
            "#c4a7e7",
            "#ebbcba",
            "#e0def4",
        ),
    )
)

APP = '''"""Format project names for display."""

import re


def normalize_name(value: str) -> str:
    """Turn a label into a project slug."""
    return re.sub(r"\\W+", "-", value.strip().lower()).strip("-")


if __name__ == "__main__":
    print(normalize_name("Release Preview"))
'''
TEST = """from app import normalize_name


def test_normalize_name():
    assert normalize_name("Release Preview") == "release-preview"
"""
DRAFT = "# TODO: export to CSV"
SIGNATURE = b"UVIM\0\x01\x10\x20\x30\x40\x50\x60\0demo-data\x7f\xff\x10\x20"

CPP_FORMAT = """// Zoom policy for the preview pane.

int clamp_zoom(int value,int lower,int upper){
if(value<lower){return lower;}
if(value>upper){return upper;}
return value;
}
"""
CPP_PREVIEW = """#pragma once

struct Preview
{
    /// Draw the current document in the preview pane.
    void render_preview() const;
    void render_outline() const;
    void reset();
};
"""
CPP_MAIN = """#include "preview.hpp"

int main()
{
    Preview preview;
    return 0;
}
"""
CPP_ASSEMBLY = """extern "C" int add_bias(int value)
{
    return value + 7;
}
"""
CPP_LAYOUT = """#include <cstdint>

// Millions of these live in one flat array.
struct Particle
{
    bool active;
    double mass;
    bool visible;
};
"""
ZOOM = """int clamp_zoom(int value)
{
    return value;
}
"""
ZOOM_CLAMPED = ZOOM.replace("return value;", "return value > 400 ? 400 : value;")
ZOOM_FIXED = ZOOM_CLAMPED.replace("value > 400 ? 400", "value > 500 ? 500")
RESET = """int reset_zoom()
{
    return 100;
}
"""
GIT_MESSAGE = "Use the default zoom"
CPP_DEMOS = {"clang-format", "clangd-completion", "fuzzy-buffers"}
GIT_DEMOS = {"git-diff", "git-log", "git-rebase", "git-commit"}


class Terminal:
    """Feed the editor's ANSI output into a terminal screen."""

    def __init__(self, binary, args, project, env):
        self.screen = pyte.Screen(COLUMNS, ROWS)
        self.stream = pyte.Stream(self.screen)
        self.child = pexpect.spawn(
            str(binary),
            args,
            cwd=project,
            env=env,
            encoding="utf-8",
            dimensions=(ROWS, COLUMNS),
        )
        self.child.delaybeforesend = None
        self.exited = False

    def __enter__(self):
        return self

    def __exit__(self, *_):
        self.child.close(force=True)

    def send(self, keys):
        self.child.send(keys)

    def read(self, timeout):
        try:
            self.stream.feed(self.child.read_nonblocking(32768, timeout))
            return True
        except pexpect.TIMEOUT:
            return False
        except pexpect.EOF:
            self.exited = True
            return False

    def settle(self, quiet=0.10):
        deadline = time.monotonic() + 1
        while time.monotonic() < deadline and self.read(quiet):
            pass

    def expect(self, text, count=1):
        deadline = time.monotonic() + 6
        while time.monotonic() < deadline:
            if sum(row.count(text) for row in self.screen.display) >= count:
                self.settle()
                return
            self.read(0.10)
            if self.exited:
                break
        visible = "\n".join(row.rstrip() for row in self.screen.display)
        raise RuntimeError(f"Expected {text!r} in uVim. Current terminal:\n{visible}")

    def expect_exit(self):
        deadline = time.monotonic() + 6
        while not self.exited and time.monotonic() < deadline:
            self.read(0.10)
        if not self.exited:
            raise RuntimeError("The uVim client did not exit")
        self.child.close()
        if self.child.exitstatus != 0:
            raise RuntimeError(
                f"The uVim client exited with status {self.child.exitstatus}"
            )


def load_font(path, size):
    candidates = (
        [path]
        if path
        else [
            "/System/Library/Fonts/Menlo.ttc",
            "/usr/share/fonts/truetype/dejavu/DejaVuSansMono.ttf",
            "DejaVuSansMono.ttf",
        ]
    )
    for candidate in candidates:
        try:
            return ImageFont.truetype(str(candidate), size)
        except OSError:
            continue
    raise RuntimeError("No demo font found. Provide a monospace font with --font.")


def terminal_color(value, default):
    if value == "default":
        return default
    if value in ANSI_COLORS:
        return ANSI_COLORS[value]
    if len(value) == 6 and all(char in "0123456789abcdefABCDEF" for char in value):
        return "#" + value
    return default


class Recording:
    """Render the terminal and retain the timing of each recorded action."""

    def __init__(self, font_path):
        self.font = load_font(font_path, 16)
        self.cell_width = round(self.font.getlength("M"))
        self.cell_height = 20
        self.frames = []
        self.durations = []
        self.typing = random.Random(17)

    def frame(self, terminal, duration):
        left, top = 12, 12
        width = COLUMNS * self.cell_width + 2 * left
        height = ROWS * self.cell_height + 2 * top
        image = Image.new("RGB", (width, height), BACKGROUND)
        draw = ImageDraw.Draw(image)
        for y in range(ROWS):
            for x in range(COLUMNS):
                cell = terminal.screen.buffer[y][x]
                fg = terminal_color(cell.fg, FOREGROUND)
                bg = terminal_color(cell.bg, BACKGROUND)
                if cell.reverse:
                    fg, bg = bg, fg
                px = left + x * self.cell_width
                py = top + y * self.cell_height
                if bg != BACKGROUND:
                    draw.rectangle(
                        (px, py, px + self.cell_width - 1, py + self.cell_height - 1),
                        fill=bg,
                    )
                if cell.data and cell.data != " ":
                    draw.text(
                        (px, py + 15), cell.data, font=self.font, fill=fg, anchor="ls"
                    )
                if cell.underscore:
                    draw.line((px, py + 16, px + self.cell_width - 1, py + 16), fill=fg)

        cursor = terminal.screen.cursor
        if not cursor.hidden and 0 <= cursor.x < COLUMNS and 0 <= cursor.y < ROWS:
            px = left + cursor.x * self.cell_width
            py = top + cursor.y * self.cell_height
            draw.rectangle(
                (px, py + 1, px + self.cell_width - 1, py + 17), outline=ACCENT
            )
        self.frames.append(image)
        self.durations.append(duration)

    def type(self, terminal, keys):
        for key in keys:
            terminal.send(key)
            terminal.settle(quiet=0.04)
            duration = self.typing.randint(3, 7) * 10
            if key == " ":
                duration += 30
            self.frame(terminal, duration)

    def press(self, terminal, keys, expected, hold):
        terminal.send(keys)
        terminal.expect(expected)
        self.frame(terminal, hold)

    def save(self, output):
        # A shared palette keeps the terminal colors constant between frames.
        sample_width, sample_height = (value // 2 for value in self.frames[0].size)
        samples = Image.new("RGB", (sample_width, sample_height * len(self.frames)))
        for index, frame in enumerate(self.frames):
            thumbnail = frame.resize(
                (sample_width, sample_height), Image.Resampling.NEAREST
            )
            samples.paste(thumbnail, (0, sample_height * index))
        palette = samples.quantize(colors=256)
        frames = [
            frame.quantize(palette=palette, dither=Image.Dither.NONE)
            for frame in self.frames
        ]

        output.parent.mkdir(parents=True, exist_ok=True)
        with tempfile.TemporaryDirectory(
            dir=output.parent, prefix=".uvim-demo-"
        ) as directory:
            temporary = Path(directory) / "recording.gif"
            frames[0].save(
                temporary,
                save_all=True,
                append_images=frames[1:],
                duration=self.durations,
                loop=0,
                disposal=1,
            )
            temporary.replace(output)


def struct_layout(demo, terminal):
    demo.frame(terminal, 1500)
    demo.type(terminal, ":loctotal src")
    demo.frame(terminal, 500)
    demo.press(terminal, ENTER, "LOC total", 2600)
    demo.press(terminal, "\x10", "Find File:", 450)
    demo.type(terminal, "particle")
    terminal.expect("particle.cpp")
    demo.frame(terminal, 700)
    demo.press(terminal, ENTER, "struct Particle", 1100)
    terminal.expect("C++ header symbols: ready")
    terminal.send("4G$")
    terminal.settle()
    demo.frame(terminal, 500)
    demo.press(terminal, "gs", "sizeof(Particle) = 24 bytes", 3000)
    demo.press(terminal, "q", "struct Particle", 500)
    # Move the second flag next to the first one.
    for keys in ("8G", "dd", "kk", "p"):
        terminal.send(keys)
        terminal.settle()
        demo.frame(terminal, 450)
    demo.frame(terminal, 700)
    terminal.send("4G$")
    terminal.settle()
    demo.press(terminal, "gs", "sizeof(Particle) = 16 bytes", 3400)
    demo.press(terminal, "q", "struct Particle", 600)


def git_diff(demo, terminal):
    demo.frame(terminal, 700)
    demo.type(terminal, ":git diff")
    demo.frame(terminal, 450)
    demo.press(terminal, ENTER, "GITSHOW | DIFF", 1800)
    demo.press(terminal, "n", "hunk 1/2", 1300)
    demo.press(terminal, "n", "hunk 2/2", 2000)
    demo.press(terminal, "q", " NORMAL ", 500)


def git_log(demo, terminal):
    demo.frame(terminal, 700)
    demo.type(terminal, ":git log")
    demo.frame(terminal, 450)
    demo.press(terminal, ENTER, "GITLOG", 1500)
    demo.press(terminal, "\x0a", "2/4", 450)
    demo.press(terminal, "\x0a", "3/4", 700)
    demo.press(terminal, ENTER, "GITSHOW", 1500)
    for _ in range(6):
        terminal.send("j")
        terminal.settle()
        demo.frame(terminal, 130)
    demo.frame(terminal, 2000)
    demo.press(terminal, "q", "GITLOG", 900)
    demo.press(terminal, "q", " NORMAL ", 400)


def git_rebase(demo, terminal):
    demo.frame(terminal, 700)
    demo.type(terminal, ":git rebase --")
    terminal.expect("Choose the oldest commit")
    demo.frame(terminal, 1300)
    demo.type(terminal, "interactive")
    demo.frame(terminal, 450)
    demo.press(terminal, ENTER, "SELECT BASE", 1700)
    demo.press(terminal, ENTER, "GIT REBASE TODO", 1600)
    # The fixup is already listed below the commit that it corrects.
    terminal.send("j")
    terminal.settle()
    demo.frame(terminal, 2000)
    demo.type(terminal, ":wq")
    demo.frame(terminal, 450)
    demo.press(terminal, ENTER, "1/3", 2600)
    terminal.send("q")
    terminal.settle()


def git_commit(demo, terminal):
    demo.frame(terminal, 700)
    demo.press(terminal, "ga", "Changes not staged for commit", 1500)
    demo.press(terminal, "d", "default_zoom", 1900)
    demo.press(terminal, " ", "Changes to be committed", 1300)
    demo.press(terminal, "q", " NORMAL ", 400)
    demo.type(terminal, ":git commit")
    demo.frame(terminal, 400)
    demo.press(terminal, ENTER, "GIT COMMIT", 1000)
    demo.press(terminal, "i", "INSERT", 200)
    demo.type(terminal, GIT_MESSAGE)
    demo.press(terminal, ESCAPE, "[NORMAL]", 500)
    demo.type(terminal, ":wq")
    demo.frame(terminal, 450)
    demo.press(terminal, ENTER, "nothing to commit", 1200)
    demo.press(terminal, "q", " NORMAL ", 300)
    demo.type(terminal, ":git log")
    demo.frame(terminal, 350)
    demo.press(terminal, ENTER, GIT_MESSAGE, 2400)
    demo.press(terminal, "q", " NORMAL ", 400)


def fuzzy_find(demo, terminal):
    demo.frame(terminal, 650)
    demo.press(terminal, "\x10", "Find File:", 670)
    demo.type(terminal, "tapp")
    terminal.expect("test_app.py")
    demo.frame(terminal, 1700)
    demo.press(terminal, ENTER, "def test_normalize_name", 2000)


def project_grep(demo, terminal):
    demo.frame(terminal, 650)
    demo.press(terminal, "\x01", "Grep:", 570)
    demo.type(terminal, "normalize")
    terminal.expect("app.py:6:")
    terminal.expect("test_app.py:4:")
    demo.frame(terminal, 2100)
    terminal.send("\x0e")
    terminal.settle()
    demo.frame(terminal, 1050)


def command_palette(demo, terminal):
    demo.frame(terminal, 700)
    demo.press(terminal, "  ", "Command Palette", 620)
    demo.type(terminal, "split horizontally")
    terminal.expect("Split horizontally")
    demo.frame(terminal, 1500)
    terminal.send(ENTER)
    terminal.expect("def normalize_name", count=2)
    demo.frame(terminal, 1900)


def hex_view(demo, terminal):
    demo.frame(terminal, 620)
    demo.type(terminal, ":hex signature.bin")
    demo.frame(terminal, 660)
    demo.press(terminal, ENTER, " HEX ", 1700)
    demo.type(terminal, "llllj")
    demo.frame(terminal, 1700)


def clang_format(demo, terminal):
    demo.frame(terminal, 850)
    demo.type(terminal, ":format")
    demo.frame(terminal, 550)
    demo.press(terminal, ENTER, "clang-format: formatted file", 2200)
    terminal.expect("int clamp_zoom(int value, int lower, int upper)")


def clangd_completion(demo, terminal):
    terminal.expect("clangd LSP: ready")
    demo.frame(terminal, 950)
    demo.press(terminal, "gg4jo", " INSERT ", 270)
    demo.type(terminal, "preview.")
    terminal.expect("render_preview")
    demo.frame(terminal, 1200)
    demo.type(terminal, "render_p")
    terminal.expect("render_preview")
    demo.frame(terminal, 1450)
    demo.press(terminal, "\t", "preview.render_preview()", 1900)
    terminal.send(ESCAPE)
    terminal.expect(" NORMAL ")


def fuzzy_buffers(demo, terminal):
    terminal.send(":e preview.hpp" + ENTER)
    terminal.expect("struct Preview")
    terminal.send(":e format.cpp" + ENTER)
    terminal.expect("int clamp_zoom")
    terminal.send(":e completion.cpp" + ENTER)
    terminal.expect("Preview preview;")
    demo.frame(terminal, 740)
    demo.press(terminal, "\x17", "Buffers:", 730)
    demo.type(terminal, "prv.hpp")
    terminal.expect("1 matches")
    terminal.expect("preview.hpp")
    demo.frame(terminal, 1700)
    demo.press(terminal, ENTER, "struct Preview", 2000)


def assembly_view(demo, terminal):
    demo.frame(terminal, 850)
    demo.type(terminal, ":asm . --split -O2")
    demo.frame(terminal, 650)
    demo.press(terminal, ENTER, "Source [active]", 1400)
    demo.press(terminal, "jj", "[source L3]", 1600)
    demo.press(terminal, "i", "Documentation:", 3500)
    demo.press(terminal, "i", "Source [active]", 650)
    demo.press(terminal, "q", " NORMAL ", 850)


EDITORS = {
    "struct-layout": struct_layout,
    "fuzzy-find": fuzzy_find,
    "project-grep": project_grep,
    "command-palette": command_palette,
    "hex-view": hex_view,
    "clang-format": clang_format,
    "clangd-completion": clangd_completion,
    "fuzzy-buffers": fuzzy_buffers,
    "assembly-view": assembly_view,
    "git-diff": git_diff,
    "git-log": git_log,
    "git-rebase": git_rebase,
    "git-commit": git_commit,
}
FEATURES = (*EDITORS, "named-sessions")


def named_sessions(demo, binary, editor_args, project, env):
    args = ["--newsession", "draft", *editor_args]
    with Terminal(binary, args, project, env) as terminal:
        terminal.expect("def normalize_name")
        demo.press(terminal, "ggO", " INSERT ", 220)
        demo.type(terminal, DRAFT)
        demo.press(terminal, ESCAPE, " NORMAL ", 760)
        demo.type(terminal, ":detach")
        terminal.expect("Detach and leave the session running")
        demo.frame(terminal, 1400)
        terminal.send(ENTER)
        terminal.expect_exit()

    # Start a real shell to show the reattach command being typed.
    shell_env = dict(env, PS1="$ ", PATH=f"{binary.parent}{os.pathsep}{env['PATH']}")
    shell_env.pop("ENV", None)
    shell_env.pop("BASH_ENV", None)
    executable = shlex.quote(binary.name)
    with Terminal("/bin/sh", ["-i"], project, shell_env) as terminal:
        terminal.expect("$ ")
        demo.frame(terminal, 710)
        demo.type(terminal, f"{executable} --attach draft")
        demo.frame(terminal, 640)
        demo.press(terminal, ENTER, DRAFT, 2250)
        if (project / "app.py").read_text(encoding="utf-8") != APP:
            raise RuntimeError("The draft should remain unsaved after reattachment")
        terminal.send(":qa!" + ENTER)
        terminal.expect("$ ")
        terminal.send("exit" + ENTER)
        terminal.expect_exit()


def create_git_project(name, project, env):
    """Build a throwaway repository with invented commits."""

    def git(*args):
        subprocess.run(
            ["git", *args], cwd=project, env=env, check=True, capture_output=True
        )

    def commit(message, file, text):
        (project / file).write_text(text, encoding="utf-8")
        git("add", file)
        git("commit", "-m", message)

    git("init", "--initial-branch=main")
    commit("Add preview zoom", "zoom.cpp", ZOOM)
    commit("Clamp the zoom level", "zoom.cpp", ZOOM_CLAMPED)
    commit("Add zoom reset", "reset.cpp", RESET)
    if name == "git-rebase":
        commit("fixup! Clamp the zoom level", "zoom.cpp", ZOOM_FIXED)
    else:
        commit("Document zoom", "README.md", "# Zoom\n")
    if name in ("git-diff", "git-commit"):
        (project / "reset.cpp").write_text(
            RESET.replace("100", "default_zoom"), encoding="utf-8"
        )
    if name == "git-diff":
        (project / "zoom.cpp").write_text(ZOOM_FIXED, encoding="utf-8")


def check_git_project(name, project, env):
    """Confirm that the recorded Git operation changed the demo repository."""
    subjects = subprocess.check_output(
        ["git", "log", "--format=%s"], cwd=project, env=env, text=True
    ).splitlines()
    if name == "git-commit" and subjects[0] != GIT_MESSAGE:
        raise RuntimeError(f"The demo commit is missing: {subjects}")
    if name == "git-rebase":
        text = subprocess.check_output(
            ["git", "show", "HEAD~1:zoom.cpp"], cwd=project, env=env, text=True
        )
        if len(subjects) != 3 or text != ZOOM_FIXED:
            raise RuntimeError(f"The demo rebase did not apply the fixup: {subjects}")


def record_feature(name, demo, binary, root):
    project = root / "project"
    project.mkdir()
    env = dict(
        os.environ,
        HOME=str(root),
        XDG_STATE_HOME=str(root / "state"),
        XDG_CONFIG_HOME=str(root / "config"),
        TERM="xterm-256color",
        GIT_CONFIG_GLOBAL=str(root / "gitconfig"),
        GIT_CONFIG_NOSYSTEM="1",
    )
    env.pop("UVIM_KEYLOG", None)
    env.pop("TMUX", None)
    # Keep Git inside the demo project even when run from a Git hook.
    for variable in ("GIT_DIR", "GIT_WORK_TREE", "GIT_INDEX_FILE"):
        env.pop(variable, None)
    (root / "gitconfig").write_text(
        "[user]\nname = Demo User\nemail = demo@example.com\n", encoding="utf-8"
    )
    if name == "struct-layout":
        # Count only uVim's own C++ sources.
        for source in (ROOT / "src").rglob("*"):
            if source.suffix in {".cpp", ".h"}:
                target = project / source.relative_to(ROOT)
                target.parent.mkdir(parents=True, exist_ok=True)
                shutil.copyfile(source, target)
        (project / "particle.cpp").write_text(CPP_LAYOUT, encoding="utf-8")
    elif name in GIT_DEMOS:
        create_git_project(name, project, env)
    elif name == "assembly-view":
        (project / "bias.cpp").write_text(CPP_ASSEMBLY, encoding="utf-8")
    elif name in CPP_DEMOS:
        (project / "format.cpp").write_text(CPP_FORMAT, encoding="utf-8")
        (project / "preview.hpp").write_text(CPP_PREVIEW, encoding="utf-8")
        (project / "completion.cpp").write_text(CPP_MAIN, encoding="utf-8")
    else:
        (project / "app.py").write_text(APP, encoding="utf-8")
        (project / "test_app.py").write_text(TEST, encoding="utf-8")

    if name == "clang-format":
        shutil.copyfile(ROOT / ".clang-format", project / ".clang-format")
    if name == "clangd-completion":
        source = str(project / "completion.cpp")
        compile_command = {
            "directory": str(project),
            "file": source,
            "arguments": ["clang++", "-std=c++20", "-c", source],
        }
        (project / "compile_commands.json").write_text(
            json.dumps([compile_command]), encoding="utf-8"
        )
    if name == "hex-view":
        (project / "signature.bin").write_bytes(SIGNATURE)
    config = root / "demo.toml"
    config.write_text(
        "[editor]\nautodetectlsps = false\nusesystemclipboard = false\nasmdocsapi = false\n",
        encoding="utf-8",
    )
    args = ["--no-git-index", "--config", str(config)]
    if name in {"struct-layout", "git-rebase"}:
        initial_text = "Getting started:"
    elif name in GIT_DEMOS:
        args.append("zoom.cpp")
        initial_text = "int clamp_zoom"
    elif name == "clang-format":
        args.append("format.cpp")
        initial_text = "int clamp_zoom"
    elif name == "assembly-view":
        args.append("bias.cpp")
        initial_text = "int add_bias"
    elif name in CPP_DEMOS:
        if name == "clangd-completion":
            args.extend(["--clangd", "--clangd-path", shutil.which("clangd")])
        args.append("completion.cpp")
        initial_text = "Preview preview;"
    else:
        args.append("app.py")
        initial_text = "def normalize_name"

    if name == "named-sessions":
        try:
            named_sessions(demo, binary, args, project, env)
        finally:
            # The registry is private to this temporary directory.
            subprocess.run(
                [binary, "--clearsessions"],
                cwd=project,
                env=env,
                check=True,
                timeout=20,
            )
    else:
        with Terminal(binary, args, project, env) as terminal:
            terminal.expect(initial_text)
            EDITORS[name](demo, terminal)
            if name == "project-grep":
                terminal.send(ESCAPE)
                terminal.expect(" NORMAL ")
            terminal.send(":qa!" + ENTER)
            terminal.expect_exit()
        if name in GIT_DEMOS:
            check_git_project(name, project, env)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument(
        "--binary", type=Path, default=ROOT / "build/uvim", help="full uVim build"
    )
    parser.add_argument(
        "--output-dir",
        type=Path,
        default=ROOT / "docs/demos",
        help="directory for the demo GIFs",
    )
    parser.add_argument(
        "--demo", action="append", choices=FEATURES, help="record only this demo"
    )
    parser.add_argument("--font", type=Path, help="override the monospace font")
    args = parser.parse_args()
    binary = args.binary.expanduser().resolve()
    output_dir = args.output_dir.expanduser().resolve()
    try:
        if not os.access(binary, os.X_OK):
            raise RuntimeError(f"uVim executable not found at {binary}")
        help_text = subprocess.check_output([binary, "--help"], text=True, timeout=10)
        if not all(
            flag in help_text for flag in ("--newsession", "--hex", "--no-git-index")
        ):
            raise RuntimeError(
                "Use a full uVim build with named sessions, hex editing, and search"
            )
        names = dict.fromkeys(args.demo or FEATURES)
        if "clang-format" in names and not shutil.which("clang-format"):
            raise RuntimeError("The clang-format demo requires clang-format on PATH")
        if "clangd-completion" in names:
            if "--clangd " not in help_text:
                raise RuntimeError(
                    "The uVim build needs clangd support for the completion demo"
                )
            if not shutil.which("clangd"):
                raise RuntimeError("The completion demo requires clangd on PATH")
        for name in names:
            demo = Recording(args.font)
            # A short path keeps the Git view headers within the recorded width.
            with tempfile.TemporaryDirectory(
                prefix="uvim-demo-", dir="/tmp"
            ) as directory:
                record_feature(name, demo, binary, Path(directory))
            output = output_dir / f"{name}.gif"
            demo.save(output)
            print(f"Wrote {output} ({len(demo.frames)} captured frames)", flush=True)
    except (OSError, RuntimeError, subprocess.SubprocessError) as error:
        parser.exit(1, f"{parser.prog}: {error}\n")


if __name__ == "__main__":
    main()
