|-
    if (id(clockos_menu_main).is_active())
    {
        return;
    }

    // Config
    int screen_w = it.get_width();
    int screen_h = it.get_height();
    int line_height = 10;
    int scroll_amount_x = 15;
    int scroll_amount_y = 5;

    // State
    static int scroll_x = 0;
    static int scroll_y = 0;
    static bool scroll_vertically = true;


    const auto &lines = id(clockos_global_system_log_lines);
    const int total_height = static_cast<int>(lines.size()) * line_height;

    // Maximum pixels the user can scroll up before hitting the top of the oldest line
    const int max_scroll_y = std::max(0, total_height - screen_h);


    if (id(clockos_global_knob_pressed)) {
        scroll_vertically = !scroll_vertically;
        id(clockos_global_knob_pressed) = false;
    }

    // Handle knob input for scrolling
    // This is defined in globals.yaml and updated by the knob events
    // When a update cycle is completed the value is reset to 0
    int knob_direction = id(clockos_global_knob_direction);
    if (knob_direction == -1) {
        if (scroll_vertically) {
            scroll_y += scroll_amount_y; // Scroll up into history
        } else {
            scroll_x += scroll_amount_x;
        }
    } else if (knob_direction == 1) {
        if (scroll_vertically) {
            scroll_y -= scroll_amount_y; // Scroll back down toward newest
        } else {
            scroll_x -= scroll_amount_x;
        }
    }
    id(clockos_global_knob_direction) = 0;

    // Clamp scroll_x
    if (scroll_x < 0) scroll_x = 0;
    // Clamp scroll_y so you can't scroll past the newest or oldest line
    if (scroll_y < 0) scroll_y = 0;
    if (scroll_y > max_scroll_y) scroll_y = max_scroll_y;

    // Calculate starting Y for the first (oldest) line:
    // When scroll_y == 0, the bottom of the last line sits right at screen_h
    int y = screen_h - total_height + scroll_y;

    // Draw
    it.fill(COLOR_OFF);
    for (const auto &line : lines) {
        // it.print(0, y, id(clockos_font_xs), line.c_str());
        if (y + line_height > 0 && y < screen_h) {
            it.print(scroll_x*-1, y, id(clockos_font_xs), line.c_str());
        }
        y += line_height; // Line height in pixels
    }

