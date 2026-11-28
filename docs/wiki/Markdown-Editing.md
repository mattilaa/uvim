# Markdown editing

Run `:help markdown` to open the in-editor guide. The `full` build preset
includes and enables rendered Markdown by default. For a custom build with
terminal colors, select `--enable markdown-render` in `uvim-config` or use
`-DUVIM_ENABLE_MARKDOWN_RENDER=ON` with CMake.

Press Space, then uppercase `M` in Normal mode to switch between rendered
Markdown and source. `:set markdownrender` enables rendering,
`:set nomarkdownrender` turns it off, and `:set markdownrender?` shows the
current setting. The rendered view keeps the Markdown source editable.

Headings are bold, from white for `#` to deeper blue for `######`. The view
hides heading markers and the delimiters around `**bold**` and `__bold__`.
It displays `*italic*` and `_italic_` in italics, and `***both***` in bold
italic. Code spans keep their literal content. Fenced blocks are indented
and highlighted according to supported language tags. Untagged blocks and
unknown tags use plain code styling.

````markdown
- **Release checks:** Review the notes before publishing.

  ```sh
  scripts/release.sh --check-notes  # Use the version in version.txt
  scripts/release.sh --check-notes 0.3.3
  ```
````

| Key | Behavior in a rendered Markdown list |
| --- | --- |
| Enter | Continue the list at the same level, including from a wrapped line. An empty item ends the list and leaves a blank line. |
| Tab | Nest the new empty item under the previous item. |
| Shift+Tab | Outdent an item one level in Insert or Normal mode. Wrapped lines and children move with it. |
| `o` / `O` | In Normal mode, open a new item below or above the whole current item, including its wrapped text. |

Enter advances numbered items and starts new task items unchecked.
