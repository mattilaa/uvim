#!/usr/bin/env node
"use strict";

const { spawnSync } = require("node:child_process");
const path = require("node:path");

const supported = ["darwin-arm64", "linux-arm64", "linux-x64", "win32-x64"];

const target = `${process.platform}-${process.arch}`;
if (!supported.includes(target)) {
  console.error(
    `uvim: no binary for ${process.platform} ${process.arch}. ` +
      "Supported: macOS arm64, Linux arm64 and x64, Windows x64."
  );
  process.exit(1);
}

// Each binary is in its own optional dependency, so npm installs only the one
// for this system.
const platformPackage = `${require("../package.json").name}-${target}`;
let directory;
try {
  directory = path.dirname(require.resolve(`${platformPackage}/package.json`));
} catch {
  console.error(
    `uvim: ${platformPackage} is not installed. ` +
      "Reinstall uVim without omitting optional dependencies."
  );
  process.exit(1);
}

const binary = path.join(
  directory,
  process.platform === "win32" ? "uvim.exe" : "uvim"
);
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
