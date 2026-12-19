|-
    // ===== Clock > Timer: countdown timer =====
    //
    // Input model (rotary encoder):
    //   * Rotate       -> move focus; while editing a field, change its value
    //                     (spinning fast changes it in steps of 5)
    //   * Single press -> activate the focused button, or start/stop editing
    //   * Hold 1 s     -> exit to the clock (handled globally in hardware.yaml)
    //
    // The countdown itself runs in the background (timer.yaml), so leaving
    // this page doesn't stop it. While ringing, a press dismisses (turning
    // the knob is ignored). That includes the press that starts a hold-to-exit.

    if (id(clockos_menu_main).is_active()) {
        return;
    }

    const int screen_w = it.get_width();
    const int screen_h = it.get_height();
    const uint32_t now = millis();

    enum { IDLE = 0, RUNNING = 1, PAUSED = 2, RINGING = 3 };
    int &state = id(clockos_global_timer_state);
    int &duration_s = id(clockos_global_feature_timer_duration_s);

    // Focus order: minutes, seconds, then the three buttons along the bottom
    enum { F_MIN, F_SEC, F_ACTION, F_AUX, F_BACK, F_COUNT };
    static int focus = F_ACTION;
    static bool editing = false;
    static uint32_t last_step_ms = 0;
    static int preset_index = -1;
    static const int presets_min[] = {1, 3, 5, 10, 15, 25, 30, 45, 60};
    static const int presets_count = sizeof(presets_min) / sizeof(presets_min[0]);

    // The time fields can only be edited while the timer is idle
    auto focusable = [&](int f) {
        return (f != F_MIN && f != F_SEC) || state == IDLE;
    };

    // Consume this frame's input
    const int dir = id(clockos_global_knob_direction);
    id(clockos_global_knob_direction) = 0;
    const bool pressed = id(clockos_global_knob_pressed);
    id(clockos_global_knob_pressed) = false;

    if (state == RINGING) {
        if (pressed) {
            id(clockos_script_feature_timer_dismiss).execute();
            focus = F_ACTION;
            editing = false;
        }
    } else {
        if (!focusable(focus)) {
            focus = F_ACTION;
            editing = false;
        }

        if (dir != 0) {
            if (editing) {
                // Fast spins step by 5
                const int step = (now - last_step_ms < 80) ? 5 : 1;
                last_step_ms = now;
                int m = duration_s / 60;
                int s = duration_s % 60;
                if (focus == F_MIN) {
                    m = std::max(0, std::min(99, m + dir * step));
                } else {
                    s = ((s + dir * step) % 60 + 60) % 60;
                }
                duration_s = m * 60 + s;
                preset_index = -1;
            } else {
                // Move focus, skipping items that aren't available right now
                do {
                    focus = (focus + dir + F_COUNT) % F_COUNT;
                } while (!focusable(focus));
            }
        }

        if (pressed) {
            switch (focus) {
                case F_MIN:
                case F_SEC:
                    editing = !editing;
                    last_step_ms = 0;
                    break;
                case F_ACTION:
                    if (state == IDLE && duration_s > 0) {
                        id(clockos_global_timer_end_ms) = now + (uint32_t)duration_s * 1000;
                        state = RUNNING;
                    } else if (state == RUNNING) {
                        int32_t left = (int32_t)(id(clockos_global_timer_end_ms) - now);
                        id(clockos_global_timer_remaining_ms) = left > 0 ? left : 0;
                        state = PAUSED;
                    } else if (state == PAUSED) {
                        id(clockos_global_timer_end_ms) = now + id(clockos_global_timer_remaining_ms);
                        state = RUNNING;
                    }
                    break;
                case F_AUX:
                    if (state == IDLE) {
                        // Preset: cycle through common durations
                        preset_index = (preset_index + 1) % presets_count;
                        duration_s = presets_min[preset_index] * 60;
                    } else {
                        // Reset back to the set duration
                        state = IDLE;
                    }
                    break;
                case F_BACK:
                    focus = F_ACTION;
                    editing = false;
                    id(clockos_script_back_to_menu).execute();
                    return;
            }
        }
    }

    // ---- Time to show ----
    uint32_t remaining_ms = 0;
    if (state == IDLE) {
        remaining_ms = (uint32_t)duration_s * 1000;
    } else if (state == RUNNING) {
        int32_t left = (int32_t)(id(clockos_global_timer_end_ms) - now);
        remaining_ms = left > 0 ? left : 0;
    } else if (state == PAUSED) {
        remaining_ms = id(clockos_global_timer_remaining_ms);
    }
    // Round up, so "00:01" shows until the very end
    const uint32_t total_s = (remaining_ms + 999) / 1000;
    const int minutes = total_s / 60;
    const int seconds = total_s % 60;

    const bool blink_on = (now / 500) % 2 == 0;

    // ---- Ringing: flash the whole screen ----
    if (state == RINGING) {
        const Color bg = blink_on ? COLOR_ON : COLOR_OFF;
        const Color fg = blink_on ? COLOR_OFF : COLOR_ON;
        it.fill(bg);
        it.print(screen_w / 2, 0, id(clockos_font_xl), fg, TextAlign::TOP_CENTER, "00:00");
        it.print(screen_w / 2, screen_h - 16, id(clockos_font_sm), fg, TextAlign::TOP_CENTER, "Done!");
        return;
    }

    it.fill(COLOR_OFF);

    // ---- MM:SS, drawn in two halves around the colon so each can be focused ----
    const int cx = screen_w / 2;
    const int time_y = 0;
    const int box_y = 3;   // highlight box around the digits
    const int box_h = 32;
    char mm[4];
    char ss[4];
    snprintf(mm, sizeof(mm), "%02d", minutes);
    snprintf(ss, sizeof(ss), "%02d", seconds);

    // A paused timer blinks its digits
    const bool show_digits = state != PAUSED || blink_on;

    it.print(cx, time_y, id(clockos_font_xl), TextAlign::TOP_CENTER, ":");

    auto draw_field = [&](const char *text, int x, TextAlign align, int field) {
        int bx, by, bw, bh;
        it.get_text_bounds(x, time_y, text, id(clockos_font_xl), align, &bx, &by, &bw, &bh);
        const bool focused = focus == field && focusable(field);
        if (focused && editing) {
            // Editing: inverted digits
            it.filled_rectangle(bx - 2, box_y, bw + 4, box_h);
            it.print(x, time_y, id(clockos_font_xl), COLOR_OFF, align, text);
            return;
        }
        if (focused) {
            it.rectangle(bx - 2, box_y, bw + 4, box_h);
        }
        if (show_digits) {
            it.print(x, time_y, id(clockos_font_xl), align, text);
        }
    };
    draw_field(mm, cx - 4, TextAlign::TOP_RIGHT, F_MIN);
    draw_field(ss, cx + 4, TextAlign::TOP_LEFT, F_SEC);

    // ---- Progress bar while counting down ----
    if (state != IDLE && duration_s > 0) {
        const int bar_y = 38;
        const int bar_w = screen_w - 2;
        float frac = (float)remaining_ms / ((float)duration_s * 1000.0f);
        if (frac > 1.0f) frac = 1.0f;
        it.rectangle(0, bar_y, screen_w, 5);
        it.filled_rectangle(1, bar_y + 1, (int)(bar_w * frac), 3);
    }

    // ---- Buttons ----
    const char *action_label = state == RUNNING ? "Pause" : (state == PAUSED ? "Resume" : "Start");
    const char *aux_label = state == IDLE ? "Preset" : "Reset";
    const char *labels[3] = {action_label, aux_label, "Back"};
    const int btn_count = 3;
    const int btn_w = screen_w / btn_count;
    const int btn_h = 18;
    for (int i = 0; i < btn_count; i++) {
        const int x = i * btn_w;
        if (focus == F_ACTION + i) {
            it.rectangle(x, screen_h - btn_h, btn_w, btn_h);
        }
        it.print(x + btn_w / 2, screen_h - 16, id(clockos_font_xs), TextAlign::TOP_CENTER, labels[i]);
    }
