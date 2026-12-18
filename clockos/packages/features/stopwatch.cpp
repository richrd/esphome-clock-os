|-
    // Config
    int screen_w = it.get_width();
    int screen_h = it.get_height();

    // Timing is kept in unsigned milliseconds: uint32_t holds millis() values
    // exactly even after days of uptime, and unsigned subtraction stays correct
    // across a single millis() rollover (~49 days). running is the single
    // source of truth for whether a segment is active; start_ms is meaningful
    // only while running.
    static uint32_t accumulated_ms = 0;
    static uint32_t start_ms = 0;
    static bool running = false;

    static const char* options[] = {
        "Start",
        "Stop",
        "Reset",
        "Back"
    };
    static const int options_count = sizeof(options) / sizeof(options[0]);
    static int selected_option = -1;

    if (id(clockos_global_knob_direction) != 0) {
        selected_option += id(clockos_global_knob_direction);
        if( selected_option < 0 ) {
            selected_option = options_count - 1;
        } else if( selected_option >= options_count ) {
            selected_option = 0;
        }

        // Reset knob direction to avoid continuous changes
        id(clockos_global_knob_direction) = 0;
    }

    if (id(clockos_global_knob_pressed)) {
        if (selected_option == 0) {
            // Start / resume: only open a new segment if one isn't already
            // running, so a second Start press can't restart the current one.
            if (!running) {
                start_ms = millis();
                running = true;
            }
        } else if (selected_option == 1) {
            // Stop / pause: bank the elapsed segment. Unsigned subtraction is
            // correct even if millis() has rolled over since start.
            if (running) {
                accumulated_ms += millis() - start_ms;
                running = false;
            }
        } else if (selected_option == 2) {
            // Reset
            accumulated_ms = 0;
            running = false;
        } else if (selected_option == 3) {
            // Back
            selected_option = -1;
            id(clockos_script_back_to_menu)->execute();
            return;
        }
        id(clockos_global_knob_pressed) = false;
    }

    it.fill(COLOR_OFF);
    // Print time in format MM:SS.ss or if an hour or more has passed HH:MM:SS
    uint32_t total_ms = accumulated_ms;
    if (running) {
        total_ms += millis() - start_ms;
    }
    int hours = (total_ms / 3600000);
    int minutes = (total_ms / 60000) % 60;
    int seconds = (total_ms / 1000) % 60;
    int milliseconds = total_ms % 1000;
    if (hours == 0) {
        it.printf(0, 0, id(clockos_font_xl), TextAlign::TOP_LEFT, "%02d:%02d.%02d", minutes, seconds, milliseconds / 10);
    } else {
        it.printf(0, 0, id(clockos_font_xl), TextAlign::TOP_LEFT, "%02d:%02d:%02d", hours, minutes, seconds);
    }

    for (int i = 0; i < options_count; i++) {
        int x = i * (screen_w/options_count);
        if (i == selected_option) {
            it.rectangle(x, screen_h-18, (screen_w/options_count), 18);
        }
        it.printf(x+1, screen_h-16, id(clockos_font_xs), "  %s", options[i]);
    }

