|-
    if (id(clockos_menu_main).is_active())
    {
        return;
    }

    static int frame_count = 0;

    it.fill(COLOR_OFF);

    // Config
    int screen_w = it.get_width();
    int screen_h = it.get_height();

    int line_height = 10;
    int y = 0;

    // Alternate code paths every ~10 seconds (assuming static frame time)
    const int frames_per_period = 300; // e.g., 10 seconds if frame time is ~33ms

    bool first_path = (frame_count / frames_per_period) % 2 == 0;

    frame_count++;

    if (first_path) {
        y += line_height;
        it.print(0, y, id(clockos_font_xs), "ClockOS");
        y += line_height;
        it.print(0, y, id(clockos_font_xs), "A minimal ESPHome OS");
        y += line_height;
        it.print(0, y, id(clockos_font_xs), "for ESP32 devices");
        y += line_height;
        it.print(0, y, id(clockos_font_xs), "Code available at:");
        y += line_height;

        // Horizontal scrolling for the URL line with pause at direction change
        static int scroll_offset = 0;
        static int scroll_direction = 1;
        static int pause_counter = 0;
        const int pause_frames = 30; // Adjust for desired pause duration
        const char *url = "github.com/richrd/esphome-clock-os";
        int url_width = 200;
        int max_offset = url_width > screen_w ? url_width - screen_w : 0;

        it.print(-scroll_offset, y, id(clockos_font_xs), url);

        if (max_offset > 0) {
            if (pause_counter > 0) {
                pause_counter--;
            } else {
                scroll_offset += scroll_direction;
                if (scroll_offset >= max_offset || scroll_offset <= 0) {
                    scroll_direction *= -1;
                    pause_counter = pause_frames;
                }
            }
        }
    } else {
        // Draw the QR-code in the center of the screen with white color and a 2x scale
        auto size = id(clockos_qr_project_page).get_size() * 2; // Multiply by scale
        auto x = (it.get_width() / 2) - (size / 2);
        auto y = (it.get_height() / 2) - (size / 2);
        it.qr_code(x, y, id(clockos_qr_project_page), Color(255,255,255), 2);
    }