#ifndef STATUS_VIEW_H_
#define STATUS_VIEW_H_

#include "reader/view.h"

#include <functional>
#include <string>
#include <vector>

struct SystemStyling;

// Progress and device figures: quiet labels, strong values, live time and battery.
class StatusView: public View
{
public:
    struct Row
    {
        enum class Kind { Section, Fact };
        Kind kind = Kind::Fact;
        std::string label;
        std::string value;

        bool operator==(const Row &other) const
        {
            return kind == other.kind && label == other.label && value == other.value;
        }
    };

private:
    bool _is_done = false;
    bool _needs_render = true;
    SystemStyling &styling;
    uint32_t styling_sub_id;
    std::function<std::vector<Row>()> load_rows;

    std::vector<Row> rows;
    int scroll_px = 0;
    int content_h = 0;
    int view_h = 0;
    int line_h = 0;
    long long shown_minute = -1;
    uint32_t since_check_ms = 0;

    void refresh_rows();

public:
    StatusView(SystemStyling &styling, std::function<std::vector<Row>()> load_rows);
    virtual ~StatusView();

    bool render(SDL_Surface *dest_surface, bool force_render) override;
    bool is_done() override;
    bool is_modal() override;
    void on_keypress(SDLKey key) override;
    void on_keyheld(SDLKey key, uint32_t held_time_ms) override;
    bool tick(uint32_t dt_ms) override;
};

#endif
