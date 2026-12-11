#include "./status_view.h"

#include "./menu_draw.h"
#include "reader/system_styling.h"
#include "sys/keymap.h"
#include "sys/screen.h"
#include "util/sdl_font_cache.h"
#include "util/sdl_utils.h"

#include <algorithm>
#include <ctime>

using namespace menu_draw;

StatusView::StatusView(SystemStyling &styling, std::function<std::vector<Row>()> load_rows)
    : styling(styling)
    , styling_sub_id(styling.subscribe_to_changes([this](SystemStyling::ChangeId) {
          _needs_render = true;
      }))
    , load_rows(std::move(load_rows))
{
    refresh_rows();
}

StatusView::~StatusView()
{
    styling.unsubscribe_from_changes(styling_sub_id);
}

void StatusView::refresh_rows()
{
    rows = load_rows ? load_rows() : std::vector<Row>{};
    shown_minute = static_cast<long long>(std::time(nullptr)) / 60;
}

bool StatusView::render(SDL_Surface *dest, bool force_render)
{
    if (!_needs_render && !force_render)
    {
        return false;
    }
    _needs_render = false;

    TTF_Font *font = styling.get_loaded_font();
    const ColorTheme &theme = styling.get_loaded_color_theme();
    const SDL_Color quiet = quiet_text(theme);
    line_h = detect_line_height(font) + 6;
    const int width = static_cast<int>(SCREEN_WIDTH);
    const int height = static_cast<int>(SCREEN_HEIGHT);
    const int pad = 14;
    const int top = line_h + 6;
    view_h = height - top - line_h;

    SDL_Rect all = {0, 0, static_cast<Uint16>(width), static_cast<Uint16>(height)};
    SDL_FillRect(dest, &all, SDL_MapRGB(dest->format, theme.background.r, theme.background.g, theme.background.b));

    // Measure content: section header, then label / value rows with a gap after each group.
    content_h = 0;
    bool first_section = true;
    for (const Row &row : rows)
    {
        if (row.kind == Row::Kind::Section)
        {
            if (!first_section)
            {
                content_h += line_h / 2;
            }
            first_section = false;
            content_h += line_h;
        }
        else
        {
            content_h += line_h;
        }
    }
    scroll_px = std::clamp(scroll_px, 0, std::max(0, content_h - view_h));

    SDL_Rect clip = {0, static_cast<Sint16>(top), static_cast<Uint16>(width), static_cast<Uint16>(view_h)};
    SDL_SetClipRect(dest, &clip);

    // Label column only as wide as the longest label, so titles get the leftover space.
    const int gap = 12;
    const int max_label_w = (width - pad * 2) * 40 / 100;
    int label_w = 0;
    for (const Row &row : rows)
    {
        if (row.kind != Row::Kind::Fact)
        {
            continue;
        }
        label_w = std::max(label_w, std::min(max_label_w, text_width(font, row.label)));
    }
    const int value_x = pad + label_w + gap;
    const int value_w = std::max(0, width - value_x - pad);

    int y = top - scroll_px;
    first_section = true;
    for (const Row &row : rows)
    {
        if (row.kind == Row::Kind::Section)
        {
            if (!first_section)
            {
                y += line_h / 2;
            }
            first_section = false;
            if (y + line_h >= top && y <= top + view_h)
            {
                auto heading = shade(font, row.label, theme.secondary_text, theme.background);
                if (heading)
                {
                    blit_crop(heading.get(), dest, pad, y + std::max(0, (line_h - heading->h) / 2), width - pad * 2);
                }
                // A hairline under the section name.
                const int rule_y = y + line_h - 3;
                if (rule_y >= top && rule_y < top + view_h)
                {
                    SDL_Rect rule = {
                        static_cast<Sint16>(pad),
                        static_cast<Sint16>(rule_y),
                        static_cast<Uint16>(width - pad * 2),
                        1
                    };
                    SDL_FillRect(
                        dest,
                        &rule,
                        SDL_MapRGB(dest->format, theme.secondary_text.r, theme.secondary_text.g, theme.secondary_text.b)
                    );
                }
            }
            y += line_h;
            continue;
        }

        if (y + line_h >= top && y <= top + view_h)
        {
            const int text_y = y + std::max(0, (line_h - detect_line_height(font)) / 2);
            auto label = shade(font, ellipsize(font, row.label, label_w), quiet, theme.background);
            if (label)
            {
                blit_crop(label.get(), dest, pad, text_y, label_w);
            }
            const bool missing = row.value.empty() || row.value == "-";
            const std::string shown = missing ? "-" : row.value;
            auto value = shade(
                font,
                ellipsize(font, shown, value_w),
                missing ? quiet : theme.main_text,
                theme.background
            );
            if (value)
            {
                // Short values hug the right; long titles start after the label and use the rest.
                const int x = value->w < value_w
                    ? value_x + (value_w - value->w)
                    : value_x;
                blit_crop(value.get(), dest, x, text_y, value_w);
            }
        }
        y += line_h;
    }
    SDL_SetClipRect(dest, nullptr);

    draw_title_bar(dest, font, theme, line_h, "Status", "");
    draw_hint_bar(dest, font, theme, line_h, {"Up/Down  Scroll", "B  Close"});
    return true;
}

bool StatusView::is_done()
{
    return _is_done;
}

bool StatusView::is_modal()
{
    return false;
}

void StatusView::on_keypress(SDLKey key)
{
    const int step = std::max(1, line_h);
    if (key == SW_BTN_UP || key == SW_BTN_DOWN || key == SW_BTN_LEFT || key == SW_BTN_RIGHT
        || key == SW_BTN_L1 || key == SW_BTN_R1 || key == SW_BTN_L2 || key == SW_BTN_R2)
    {
        int delta = 0;
        if (key == SW_BTN_UP) delta = -step;
        else if (key == SW_BTN_DOWN) delta = step;
        else if (key == SW_BTN_LEFT || key == SW_BTN_L1 || key == SW_BTN_L2) delta = -view_h;
        else delta = view_h;
        const int next = std::clamp(scroll_px + delta, 0, std::max(0, content_h - view_h));
        if (next != scroll_px)
        {
            scroll_px = next;
            _needs_render = true;
        }
        return;
    }
    if (key == SW_BTN_B || key == SW_BTN_A || key == SW_BTN_SELECT)
    {
        _is_done = true;
    }
}

void StatusView::on_keyheld(SDLKey key, uint32_t)
{
    if (key == SW_BTN_UP || key == SW_BTN_DOWN)
    {
        on_keypress(key);
    }
}

bool StatusView::tick(uint32_t dt_ms)
{
    since_check_ms += dt_ms;
    if (since_check_ms < 500)
    {
        return false;
    }
    since_check_ms = 0;

    // Time flips each minute; battery can move any time. Re-read both often while open.
    const auto next = load_rows ? load_rows() : std::vector<Row>{};
    const long long minute = static_cast<long long>(std::time(nullptr)) / 60;
    if (next == rows && minute == shown_minute)
    {
        return false;
    }
    rows = std::move(next);
    shown_minute = minute;
    _needs_render = true;
    return true;
}
