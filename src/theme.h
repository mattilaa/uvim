#pragma once

#include "token_type.h"
#include <array>
#include <string>
#include <unordered_map>

class Theme
{
public:
    struct Color
    {
        int r = 0;
        int g = 0;
        int b = 0;
        bool set = false;
    };

    struct Pair
    {
        Color fg;
        Color bg;
        bool bold = false;
        bool italic = false;
        bool underline = false;
    };

    static constexpr int kTokenTypeCount = TOKEN_NAMESPACE_4 + 1;

    Theme();

    static Theme defaults();
    static std::string defaultConfigPath();

    bool loadFromFile(const std::string& path, std::string* err = nullptr);

    const std::string& base() const;
    const std::string& baseFg() const;
    const std::string& reset() const;

    const std::string& selection() const;
    const std::string& cursor() const;
    const std::string& searchMatch() const;
    // Subtle background tint; preserves the syntax foreground colors.
    const std::string& sourceMapping() const;
#ifdef UVIM_ENABLE_HEX_EDITOR
    const std::string& hexMatchBackground() const;
#endif
    const std::string& externalSource() const;
    // Persistent source range represented by a filtered assembly view.
    const std::string& assemblySelection() const;
#ifdef UVIM_ENABLE_DEBUGGER
    enum class DebuggerRow
    {
        Source,
        Variables,
        Threads,
        Execution
    };
    const std::string& debuggerRow(DebuggerRow row, bool alternate = false)
        const;
#endif
    const std::string& statusBar() const;
    const std::string& tabBar() const;
    const std::string& panel() const;
    // Progress bar: filled cells (fg) drawn on the track colour (bg).
    const std::string& progressFill() const;
    const std::string& progressTrack() const;

    const std::string& uiDim() const;
    const std::string& uiAccent() const;
    const std::string& uiInfo() const;
    const std::string& uiWarning() const;
    const std::string& uiSuccess() const;
    const std::string& uiError() const;
    const std::string& uiDirectory() const;
    const std::string& uiGutter() const;
    const std::string& uiPrompt() const;

    const std::string& matchHighlight() const;
    const std::string& syntax(TokenType type) const;
    // Levels 1..3 blend the foreground progressively towards the background.
    std::string dimmedSyntax(TokenType type, int level) const;
    std::string dimmedGutter(int level) const;
    // A subdued red foreground/background for unused bytes in storage tables.
    std::string storagePadding() const;

private:
    Color base_fg_;
    Color base_bg_;
#ifdef UVIM_ENABLE_HEX_EDITOR
    Color hex_match_bg_;
#endif

    Color asm_external_bg_;
    Color asm_selection_bg_;
#ifdef UVIM_ENABLE_DEBUGGER
    std::array<Color, 4> debugger_bg_{};
    std::array<std::array<std::string, 2>, 4> debugger_row_seq_{};
#endif
    Color ui_dim_;
    Color ui_accent_;
    Color ui_info_;
    Color ui_warning_;
    Color ui_success_;
    Color ui_error_;
    Color ui_directory_;
    Color ui_gutter_;
    Color ui_prompt_;

    Pair status_bar_;
    Pair tab_bar_;
    Pair selection_;
    Pair cursor_;
    Pair search_;
    Pair panel_;
    Pair progress_; // unset colours derive from ui.success / statusline

    Color syntax_[kTokenTypeCount]{};

    std::string base_seq_;
    std::string base_fg_seq_;
    std::string reset_seq_;
    std::string selection_seq_;
    std::string cursor_seq_;
    std::string search_seq_;
    std::string source_mapping_seq_;
#ifdef UVIM_ENABLE_HEX_EDITOR
    std::string hex_match_bg_seq_;
#endif
    std::string external_source_seq_;
    std::string assembly_selection_seq_;
    std::string status_bar_seq_;
    std::string tab_bar_seq_;
    std::string panel_seq_;
    std::string progress_fill_seq_;
    std::string progress_track_seq_;
    std::string ui_dim_seq_;
    std::string ui_accent_seq_;
    std::string ui_info_seq_;
    std::string ui_warning_seq_;
    std::string ui_success_seq_;
    std::string ui_error_seq_;
    std::string ui_directory_seq_;
    std::string ui_gutter_seq_;
    std::string ui_prompt_seq_;
    std::string match_highlight_seq_;
    std::string syntax_seq_[kTokenTypeCount]{};

    void rebuildSequences();

    std::string dimmedFg(const Color& foreground, int level) const;
    static std::string fgSeq(const Color& c);
    static std::string bgSeq(const Color& c);
    static bool parseHexColor(std::string_view value, Color& out);

    void applyOverrides(
        const std::unordered_map<std::string, std::string>& values);
};
