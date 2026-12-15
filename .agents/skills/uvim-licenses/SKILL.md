---
name: uvim-licenses
description: Audit and update uVim's third-party licenses and notices. Use when adding, upgrading, or removing a dependency or bundled data, when changing static linking or packaging, or when asked to check licenses.
---

# Keep third-party licenses current

[THIRD_PARTY_NOTICES.md](../../../THIRD_PARTY_NOTICES.md) lists what uVim
includes. Full license texts too long for it are in `licenses/`.

1. Find what is included. Check `third_party/`, every `FetchContent_Declare`,
   `find_package`, and link option in `CMakeLists.txt`, the themes and data
   tables in `src/`, and how `.github/workflows/package-release.yml` builds each
   package. Static builds also contain the compiler and C library runtimes.
   Linux releases use musl (MIT); a static glibc build would add the LGPL.
2. Separate what ships in a release from tools used only to build, test, or
   document uVim. Programs that uVim only runs are not included in it.
3. Take the license text and version from the exact source that is used, such
   as the vendored file header or the `LICENSE` at the pinned tag. Never write a
   license from memory or guess one. Report unknown origins to the maintainer.
4. Update the table and the license section for each change, and remove entries
   for dropped dependencies. Keep copyright lines and license texts unchanged.
5. Flag a license other than MIT, BSD, ISC, Zlib, Apache 2.0, or Unicode to the
   maintainer before adding the dependency. Explain what it requires. This is
   an engineering check and not legal advice.
6. Check that every package includes the notices: `scripts/build_portable.sh`,
   `scripts/build_portable.ps1`, `scripts/build_macos_pkg.sh`, and
   `packaging/windows/uvim.iss`.
7. Run `python3 tests/third_party_notices_test.py`. Extend it when a new kind of
   dependency is added. Commit with the [commit skill](../uvim-commit/SKILL.md).
