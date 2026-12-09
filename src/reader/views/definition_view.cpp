#include "./definition_view.h"

#include "reader/system_styling.h"
#include "reader/text_style.h"
#include "sys/keymap.h"
#include "sys/screen.h"
#include "util/sdl_font_cache.h"
#include "util/sdl_utils.h"
#include "util/utf8.h"
#include "reader/views/menu_draw.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <vector>

DefinitionView::DefinitionView(std::string title, std::string body, SystemStyling &styling)
    : title(std::move(title))
    , body(std::move(body))
    , font_name(styling.get_font_name())
    , styling(styling)
    , styling_sub_id(styling.subscribe_to_changes([this](SystemStyling::ChangeId) {
          _needs_render = true;
          invalidate_layout();
      }))
{
}

DefinitionView::~DefinitionView()
{
    styling.unsubscribe_from_changes(styling_sub_id);
}

namespace
{

std::vector<std::string> wrap_body(TTF_Font *font, const std::string &text, int max_w)
{
    std::vector<std::string> lines;
    std::string line;
    std::string word;
    auto flush_word = [&]() {
        if (word.empty())
        {
            return;
        }
        int w = 0;
        int h = 0;
        TTF_SizeUTF8(font, word.c_str(), &w, &h);
        if (w > max_w)
        {
            // A word wider than a line, such as a long path: break it by letters.
            if (!line.empty())
            {
                lines.push_back(line);
                line.clear();
            }
            std::string piece;
            for (size_t i = 0; i < word.size();)
            {
                const char *next = utf8_step(word.c_str() + i);
                std::string grown = piece + std::string(word.c_str() + i, next);
                TTF_SizeUTF8(font, grown.c_str(), &w, &h);
                if (w > max_w && !piece.empty())
                {
                    lines.push_back(piece);
                    piece.clear();
                    grown = std::string(word.c_str() + i, next);
                }
                piece = std::move(grown);
                i = static_cast<size_t>(next - word.c_str());
            }
            line = piece;
            word.clear();
            return;
        }
        std::string trial = line.empty() ? word : line + " " + word;
        TTF_SizeUTF8(font, trial.c_str(), &w, &h);
        if (w > max_w && !line.empty())
        {
            lines.push_back(line);
            line = word;
        }
        else
        {
            line = std::move(trial);
        }
        word.clear();
    };

    for (size_t i = 0; i < text.size();)
    {
        unsigned char c = static_cast<unsigned char>(text[i]);
        if (c == ' ' || c == '\n')
        {
            flush_word();
            if (c == '\n')
            {
                lines.push_back(line); // an empty line keeps a blank row
                line.clear();
            }
            ++i;
            continue;
        }
        const char *next = utf8_step(text.c_str() + i);
        word.append(text.c_str() + i, next);
        i = static_cast<size_t>(next - text.c_str());
    }
    flush_word();
    if (!line.empty())
    {
        lines.push_back(line);
    }
    if (lines.empty())
    {
        lines.push_back("");
    }
    return lines;
}

std::string upper_ascii(std::string text)
{
    for (char &c : text)
    {
        c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    }
    return text;
}

// A punctuation mark, or a dash or quote, that is not part of the word next to it.
bool is_trim_punct(const std::string &s, size_t at, size_t next)
{
    const size_t len = next - at;
    if (len == 1)
    {
        unsigned char c = static_cast<unsigned char>(s[at]);
        return c < 0x80 && !std::isalnum(c);
    }
    uint32_t cp = 0;
    const unsigned char b0 = static_cast<unsigned char>(s[at]);
    if (len == 2)
    {
        cp = ((b0 & 0x1Fu) << 6) | (static_cast<unsigned char>(s[at + 1]) & 0x3Fu);
    }
    else if (len == 3)
    {
        cp = ((b0 & 0x0Fu) << 12) | ((static_cast<unsigned char>(s[at + 1]) & 0x3Fu) << 6)
            | (static_cast<unsigned char>(s[at + 2]) & 0x3Fu);
    }
    return cp == 0x00AB || cp == 0x00BB || (cp >= 0x2000 && cp <= 0x206F);
}

// Blocks that a word can be picked in: the headword, meanings, small print that names words, plain text.
bool is_pickable(entry_layout::Kind kind)
{
    using entry_layout::Kind;
    return kind == Kind::Headword || kind == Kind::Sense || kind == Kind::Example || kind == Kind::Gloss
        || kind == Kind::Detail || kind == Kind::Plain;
}

} // namespace

void DefinitionView::build_layout()
{
    TTF_Font *font = cached_load_font(font_name, styling.get_font_size());
    const int full_width = SCREEN_WIDTH - 24;
    auto width_of = [font](const std::string &text) {
        int w = 0;
        int h = 0;
        if (!text.empty())
        {
            TTF_SizeUTF8(font, text.c_str(), &w, &h);
        }
        return w;
    };

    rows.clear();
    using entry_layout::Kind;
    for (const entry_layout::Block &block : entry_layout::parse(body, compact))
    {
        if (block.kind == Kind::Blank)
        {
            rows.push_back(Row {std::string(), Kind::Blank, 0, 0});
            continue;
        }
        std::string text = block.text;
        if (block.kind == Kind::Pos || block.kind == Kind::Subhead || block.kind == Kind::Section)
        {
            text = upper_ascii(text);
        }
        // A meaning's later rows line up after its number; examples and bilingual glosses sit under it.
        const int base_indent = (block.kind == Kind::Example || block.kind == Kind::Gloss) ? 18 : 0;
        const int hang = block.kind == Kind::Sense ? width_of(text.substr(0, block.number_end)) : base_indent;
        const std::vector<std::string> wrapped = wrap_body(font, text, full_width - hang);
        for (size_t i = 0; i < wrapped.size(); ++i)
        {
            Row row {wrapped[i], block.kind, 0, i == 0 ? base_indent : hang};
            if (i == 0)
            {
                row.dim_end = block.kind == Kind::Sense ? static_cast<uint32_t>(std::min(block.dim_end, row.text.size())) : 0;
            }
            rows.push_back(std::move(row));
        }
    }
    layout_ready = true;

    words.clear();
    for (uint32_t i = 0; i < rows.size(); ++i)
    {
        const Row &row = rows[i];
        if (!is_pickable(row.kind))
        {
            continue;
        }
        const std::string &line = row.text;
        uint32_t at = row.dim_end;
        while (at < line.size())
        {
            while (at < line.size() && line[at] == ' ')
            {
                ++at;
            }
            uint32_t begin = at;
            while (at < line.size() && line[at] != ' ')
            {
                ++at;
            }
            uint32_t end = at;
            // Trim leading and trailing punctuation so the cursor only highlights the word itself.
            while (begin < end)
            {
                const char *next = utf8_step(line.c_str() + begin);
                size_t next_pos = static_cast<size_t>(next - line.c_str());
                if (next_pos <= begin || next_pos > end || !is_trim_punct(line, begin, next_pos))
                {
                    break;
                }
                begin = static_cast<uint32_t>(next_pos);
            }
            while (end > begin)
            {
                size_t prev = end - 1;
                while (prev > begin && (static_cast<unsigned char>(line[prev]) & 0xC0) == 0x80)
                {
                    --prev;
                }
                if (!is_trim_punct(line, prev, end))
                {
                    break;
                }
                end = static_cast<uint32_t>(prev);
            }
            if (end > begin)
            {
                words.push_back({i, begin, end});
            }
        }
    }
    if (picked >= words.size())
    {
        picked = words.empty() ? 0 : static_cast<uint32_t>(words.size() - 1);
    }
}

int DefinitionView::word_x(uint32_t index) const
{
    if (index >= words.size())
    {
        return 0;
    }
    TTF_Font *font = cached_load_font(font_name, styling.get_font_size());
    const WordPos &word = words[index];
    const Row &row = rows[word.line];
    const std::string before = row.text.substr(0, word.begin);
    int w = 0;
    int h = 0;
    if (!before.empty())
    {
        TTF_SizeUTF8(font, before.c_str(), &w, &h);
    }
    return row.indent + w;
}

void DefinitionView::move_pick(SDLKey key)
{
    if (words.empty())
    {
        return;
    }
    if (key == SW_BTN_LEFT)
    {
        picked = picked > 0 ? picked - 1 : picked;
    }
    else if (key == SW_BTN_RIGHT)
    {
        picked = picked + 1 < words.size() ? picked + 1 : picked;
    }
    else
    {
        // The word on the next or previous line that sits closest across.
        const int direction = key == SW_BTN_UP ? -1 : 1;
        const int target_line = static_cast<int>(words[picked].line) + direction;
        const int x = word_x(picked);
        int best = -1;
        int best_distance = 1 << 30;
        for (uint32_t i = 0; i < words.size(); ++i)
        {
            if (static_cast<int>(words[i].line) != target_line)
            {
                continue;
            }
            const int distance = std::abs(word_x(i) - x);
            if (distance < best_distance)
            {
                best_distance = distance;
                best = static_cast<int>(i);
            }
        }
        if (best >= 0)
        {
            picked = static_cast<uint32_t>(best);
        }
    }
    // Keep the picked word on the screen
    const uint32_t line = words[picked].line;
    if (line < scroll_pos)
    {
        scroll_pos = line;
    }
    else if (line >= scroll_pos + visible_lines)
    {
        scroll_pos = line + 1 - visible_lines;
    }
    _needs_render = true;
}

bool DefinitionView::render(SDL_Surface *dest_surface, bool force_render)
{
    if (!_needs_render && !force_render)
    {
        return false;
    }

    TTF_Font *font = cached_load_font(font_name, styling.get_font_size());
    const auto &theme = styling.get_loaded_color_theme();
    SDL_Rect screen_rect = {0, 0, SCREEN_WIDTH, SCREEN_HEIGHT};
    SDL_FillRect(
        dest_surface,
        &screen_rect,
        SDL_MapRGB(dest_surface->format, theme.background.r, theme.background.g, theme.background.b)
    );

    const int pad = 12;
    int line_h = detect_line_height(font) + 4;
    int y = pad;

    // Draws text at a position, in a colour.
    auto draw_text = [&](const std::string &text, int x, int at_y, SDL_Color color) {
        if (text.empty())
        {
            return;
        }
        SDL_Surface *surface = TTF_RenderUTF8_Shaded(font, text.c_str(), color, theme.background);
        if (surface)
        {
            SDL_Rect dest = {static_cast<Sint16>(x), static_cast<Sint16>(at_y), 0, 0};
            SDL_BlitSurface(surface, nullptr, dest_surface, &dest);
            SDL_FreeSurface(surface);
        }
    };
    auto text_width = [&](const std::string &text) {
        int w = 0;
        int h = 0;
        if (!text.empty())
        {
            TTF_SizeUTF8(font, text.c_str(), &w, &h);
        }
        return w;
    };
    auto fill_rect = [&](int x, int at_y, int w, int h, SDL_Color color) {
        SDL_Rect rect = {static_cast<Sint16>(x), static_cast<Sint16>(at_y), static_cast<Uint16>(std::max(0, w)), static_cast<Uint16>(std::max(0, h))};
        SDL_FillRect(dest_surface, &rect, SDL_MapRGB(dest_surface->format, color.r, color.g, color.b));
    };

    TTF_Font *title_font = cached_load_font(font_name, styling.get_font_size() + 4);
    if (!title_font)
    {
        title_font = font;
    }
    const int title_h = detect_line_height(title_font) + 4;
    if (!title.empty())
    {
        draw_text(title, pad, y, theme.main_text);
    }
    y += title_h + 4;
    fill_rect(pad, y, SCREEN_WIDTH - pad * 2, 1, theme.secondary_text);
    y += line_h / 2;

    if (!layout_ready)
    {
        build_layout();
    }
    const int bottom_reserved = on_lookup || card_next ? line_h : 0;
    visible_lines = static_cast<uint32_t>(std::max(1, (SCREEN_HEIGHT - y - pad - bottom_reserved) / line_h));
    if (scroll_pos > rows.size())
    {
        scroll_pos = 0;
    }
    if (scroll_pos + visible_lines > rows.size() && rows.size() > visible_lines)
    {
        scroll_pos = static_cast<uint32_t>(rows.size() - visible_lines);
    }
    const int first_y = y;
    for (uint32_t i = scroll_pos; i < rows.size() && i < scroll_pos + visible_lines; ++i)
    {
        const Row &row = rows[i];
        const int row_y = first_y + static_cast<int>(i - scroll_pos) * line_h;
        const int x = pad + row.indent;
        using entry_layout::Kind;
        switch (row.kind)
        {
        case Kind::Blank:
            break;
        case Kind::Section:
            // A dictionary's name is a bar in reverse colours, so the entries of several dictionaries are easy to tell apart.
            fill_rect(pad, row_y, SCREEN_WIDTH - pad * 2, line_h - 2, theme.highlight_background);
            draw_text(row.text, pad + 4, row_y + 1, theme.highlight_text);
            break;
        case Kind::Pos:
            draw_text(row.text, x, row_y, theme.main_text);
            fill_rect(pad, row_y + line_h - 3, SCREEN_WIDTH - pad * 2, 1, theme.secondary_text);
            break;
        case Kind::Sense:
            if (row.dim_end > 0 && row.dim_end <= row.text.size())
            {
                const std::string small = row.text.substr(0, row.dim_end);
                draw_text(small, x, row_y, theme.secondary_text);
                draw_text(row.text.substr(row.dim_end), x + text_width(small), row_y, theme.main_text);
            }
            else
            {
                draw_text(row.text, x, row_y, theme.main_text);
            }
            break;
        case Kind::Headword:
        case Kind::Plain:
            draw_text(row.text, x, row_y, theme.main_text);
            break;
        case Kind::Example:
        case Kind::Gloss:
        case Kind::Detail:
        case Kind::Pron:
        case Kind::Subhead:
        case Kind::Note:
            draw_text(row.text, x, row_y, theme.secondary_text);
            break;
        }
    }

    if (picking && picked < words.size() && words[picked].line >= scroll_pos && words[picked].line < scroll_pos + visible_lines)
    {
        const WordPos &word = words[picked];
        const std::string text = rows[word.line].text.substr(word.begin, word.end - word.begin);
        SDL_Surface *surface = TTF_RenderUTF8_Shaded(font, text.c_str(), theme.highlight_text, theme.highlight_background);
        if (surface)
        {
            SDL_Rect dest = {
                static_cast<Sint16>(pad + word_x(picked)),
                static_cast<Sint16>(first_y + static_cast<int>(word.line - scroll_pos) * line_h),
                0,
                0
            };
            SDL_BlitSurface(surface, nullptr, dest_surface, &dest);
            SDL_FreeSurface(surface);
        }
    }
    if (card_next)
    {
        menu_draw::draw_hint_bar(
            dest_surface,
            font,
            theme,
            line_h,
            revealed ? std::vector<std::string> {"A  Knew it", "Y  Again", "B  Stop"}
                     : std::vector<std::string> {"A  Show the meaning", "B  Stop"}
        );
    }
    else if (on_lookup)
    {
        const bool scrollable = rows.size() > visible_lines;
        const std::string mode_hint = compact ? "Y  Full" : "Y  Short";
        menu_draw::draw_hint_bar(
            dest_surface,
            font,
            theme,
            line_h,
            picking ? std::vector<std::string> {"Arrows  Move", "A  Look up", "B  Back"}
                    : (scrollable
                        ? std::vector<std::string> {"L/R  Page", "L1/R1  Sec", mode_hint, "A  Pick", "B  Close"}
                        : std::vector<std::string> {mode_hint, "A  Pick", "B  Close"})
        );
    }

    _needs_render = false;
    return true;
}

bool DefinitionView::is_done()
{
    return _is_done;
}

bool DefinitionView::is_modal()
{
    return false;
}

void DefinitionView::on_keypress(SDLKey key)
{
    if (card_next)
    {
        if (key == SW_BTN_B)
        {
            _is_done = true;
        }
        else if (!revealed && key == SW_BTN_A)
        {
            revealed = true;
            body = card_body;
            invalidate_layout();
            scroll_pos = 0;
            _needs_render = true;
        }
        else if (revealed && (key == SW_BTN_A || key == SW_BTN_Y))
        {
            const auto next = card_next(key == SW_BTN_A);
            if (next)
            {
                title = next->first;
                card_body = next->second;
                body.clear();
                revealed = false;
                invalidate_layout();
                scroll_pos = 0;
                _needs_render = true;
            }
            else
            {
                _is_done = true;
            }
        }
        else if (revealed && key == SW_BTN_UP && scroll_pos > 0)
        {
            --scroll_pos;
            _needs_render = true;
        }
        else if (revealed && key == SW_BTN_DOWN)
        {
            if (scroll_pos + visible_lines < rows.size())
            {
                ++scroll_pos;
                _needs_render = true;
            }
        }
        return;
    }
    if (on_lookup)
    {
        if (!layout_ready)
        {
            build_layout();
        }
        if (picking)
        {
            if (key == SW_BTN_LEFT || key == SW_BTN_RIGHT || key == SW_BTN_UP || key == SW_BTN_DOWN)
            {
                move_pick(key);
            }
            else if (key == SW_BTN_A)
            {
                if (picked < words.size())
                {
                    const WordPos &word = words[picked];
                    std::string text = rows[word.line].text.substr(word.begin, word.end - word.begin);
                    // Marks around the word are not part of it.
                    auto is_mark = [](unsigned char c) { return c < 0x80 && !std::isalnum(c); };
                    while (!text.empty() && is_mark(static_cast<unsigned char>(text.back())) && text.back() != '\'')
                    {
                        text.pop_back();
                    }
                    while (!text.empty() && is_mark(static_cast<unsigned char>(text.front())))
                    {
                        text.erase(0, 1);
                    }
                    if (!text.empty())
                    {
                        on_lookup(lookup_lowercase(text));
                    }
                }
            }
            else
            {
                picking = false;
                _needs_render = true;
            }
            return;
        }
        if (key == SW_BTN_Y)
        {
            compact = !compact;
            invalidate_layout();
            scroll_pos = 0;
            _needs_render = true;
            return;
        }
        if (key == SW_BTN_A && !words.empty())
        {
            picking = true;
            // Start on the first word that is on the screen
            for (uint32_t i = 0; i < words.size(); ++i)
            {
                if (words[i].line >= scroll_pos)
                {
                    picked = i;
                    break;
                }
            }
            _needs_render = true;
            return;
        }
    }
    auto max_scroll = [&]() -> uint32_t {
        return rows.size() > visible_lines ? static_cast<uint32_t>(rows.size() - visible_lines) : 0;
    };
    auto jump_page = [&](int direction) {
        const uint32_t step = visible_lines > 1 ? visible_lines - 1 : 1;
        uint32_t target = scroll_pos;
        if (direction < 0)
        {
            target = scroll_pos > step ? scroll_pos - step : 0;
        }
        else
        {
            target = std::min(max_scroll(), scroll_pos + step);
        }
        if (target != scroll_pos)
        {
            scroll_pos = target;
            _needs_render = true;
        }
    };
    auto jump_section = [&](int direction) {
        using entry_layout::Kind;
        auto is_section = [](Kind k) { return k == Kind::Section || k == Kind::Pos; };
        uint32_t target = scroll_pos;
        if (direction > 0)
        {
            for (uint32_t i = scroll_pos + 1; i < rows.size(); ++i)
            {
                if (is_section(rows[i].kind))
                {
                    target = std::min(i, max_scroll());
                    break;
                }
            }
        }
        else if (scroll_pos > 0)
        {
            target = 0;
            for (uint32_t i = scroll_pos; i > 0; --i)
            {
                if (is_section(rows[i - 1].kind))
                {
                    target = i - 1;
                    break;
                }
            }
        }
        if (target != scroll_pos)
        {
            scroll_pos = target;
            _needs_render = true;
        }
    };

    if (key == SW_BTN_UP)
    {
        if (scroll_pos > 0)
        {
            --scroll_pos;
            _needs_render = true;
        }
        return;
    }
    if (key == SW_BTN_DOWN)
    {
        if (scroll_pos < max_scroll())
        {
            ++scroll_pos;
            _needs_render = true;
        }
        return;
    }
    if (key == SW_BTN_LEFT)
    {
        jump_page(-1);
        return;
    }
    if (key == SW_BTN_RIGHT)
    {
        jump_page(1);
        return;
    }
    if (key == SW_BTN_L1 || key == SW_BTN_L2)
    {
        jump_section(-1);
        return;
    }
    if (key == SW_BTN_R1 || key == SW_BTN_R2)
    {
        jump_section(1);
        return;
    }
    if (key == SW_BTN_B)
    {
        _is_done = true;
    }
}
