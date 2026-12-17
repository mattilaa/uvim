#!/usr/bin/env node
"use strict";

const { spawnSync } = require("node:child_process");
const path = require("node:path");

const targets = {
  "darwin-arm64": "macos-arm64/uvim",
  "linux-arm64": "linux-arm64/uvim",
  "linux-x64": "linux-x86_64/uvim",
  "win32-x64": "windows-x86_64/uvim.exe",
};

const target = targets[`${process.platform}-${process.arch}`];
if (!target) {
  console.error(
    `uvim: no binary for ${process.platform} ${process.arch}. ` +
      "Supported: macOS arm64, Linux arm64 and x64, Windows x64."
  );
  process.exit(1);
}

const binary = path.join(__dirname, "..", "vendor", target);
const args = process.argv.slice(2);

// Replace Node with the editor where possible, so uVim owns the terminal and
// its signals directly. Older Node versions and Windows run it as a child.
if (process.platform !== "win32" && typeof process.execve === "function") {
  process.execve(binary, [binary, ...args], process.env);
}

const result = spawnSync(binary, args, { stdio: "inherit" });
if (result.error) {
  console.error(`uvim: ${result.error.message}`);
  process.exit(1);
}
if (result.signal) {
  process.kill(process.pid, result.signal);
} else {
  process.exit(result.status);
}
