|-
    // Settings > Joystick > Calibrate: guided joystick calibration. The steps
    // and checks live in joystick_calibration.h; this page draws them and
    // feeds them input. Works with only the stick and its push button: steps
    // that need the stick held move on by themselves.
    namespace jc = clockos_joystick;
    namespace jp = clockos_joystick::procedure;
    using jp::Step;

    jp::Procedure &p = jp::current();
    const uint32_t now = millis();
    const int w = it.get_width();

    // A short press acts on release, so holding to exit (1 s, the global
    // back gesture) never triggers the step's press action, e.g. Save.
    static bool press_pending = false;
    static uint32_t press_start_ms = 0;
    static uint32_t saved_at_ms = 0;

    if (id(clockos_global_feature_joystick_calibration_entered)) {
        id(clockos_global_feature_joystick_calibration_entered) = false;
        p.restart();
        press_pending = false;
        saved_at_ms = 0;
        id(clockos_global_knob_pressed) = false;
    }

    // Tilting the stick also produces knob steps; they mean nothing here
    id(clockos_global_knob_direction) = 0;
    // Calibrating means not touching the button for a while
    id(clockos_last_activity_millis) = now;

    if (id(clockos_global_knob_pressed)) {
        id(clockos_global_knob_pressed) = false;
        press_pending = true;
        press_start_ms = now;
    }
    bool pressed = false;
    if (press_pending && !id(clockos_select_button).state) {
        press_pending = false;
        pressed = now - press_start_ms < 1000;
    }

    const float rx = id(clockos_joystick_x).get_raw_state();
    const float ry = id(clockos_joystick_y).get_raw_state();

    // "Saved" confirmation, then back to the clock
    if (saved_at_ms != 0) {
        it.print(w / 2, 20, id(clockos_font_sm), COLOR_ON, TextAlign::TOP_CENTER, "Saved");
        if (now - saved_at_ms > 1200) {
            saved_at_ms = 0;
            id(clockos_script_back_to_main_page)->execute();
        }
        return;
    }

    if (pressed) {
        if (p.step == Step::REVIEW) {
            jc::save(p.result);
            saved_at_ms = now;
            return;
        }
        p.press(now);
    }
    p.sample(rx, ry, now);

    auto font = id(clockos_font_xxs);
    it.print(0, 0, font, COLOR_ON, "Joystick calibration");

    switch (p.step) {
        case Step::INTRO:
            it.print(0, 14, font, COLOR_ON, "Let go of the stick,");
            it.print(0, 24, font, COLOR_ON, "then press.");
            it.print(0, 44, font, COLOR_ON, "Hold to cancel");
            break;

        case Step::CENTER: {
            it.print(0, 14, font, COLOR_ON, "Keep still...");
            const int bar_w = (int) (p.center_progress(now) * (w - 1));
            it.rectangle(0, 28, w, 6);
            it.filled_rectangle(0, 28, bar_w, 6);
            break;
        }

        case Step::PUSH_RIGHT:
        case Step::PUSH_UP: {
            const char *dir = (p.step == Step::PUSH_RIGHT) ? "RIGHT" : "UP";
            if (p.push_done) {
                it.print(0, 14, font, COLOR_ON, "Got it. Let go.");
            } else {
                it.printf(0, 14, font, "Push %s and hold", dir);
                if (p.push_axis != -1) {
                    // Show hold progress once a push is seen
                    const float t = std::min(1.0f, (float) (now - p.push_since_ms) / jp::PUSH_HOLD_MS);
                    it.rectangle(0, 28, w, 6);
                    it.filled_rectangle(0, 28, (int) (t * (w - 1)), 6);
                }
            }
            break;
        }

        case Step::CIRCLE: {
            it.print(0, 12, font, COLOR_ON, "Circle slowly to the");
            it.print(0, 22, font, COLOR_ON, "edges, let go, press.");
            // Range bars: the full ADC scale (0-3.3 V), filled over the range seen
            const float full = 3.3f;
            auto range_bar = [&](int y, const char *label, float lo, float hi) {
                it.print(0, y - 1, font, COLOR_ON, label);
                const int x0 = 10, bw = w - x0;
                it.rectangle(x0, y, bw, 6);
                const int a = x0 + (int) (std::max(0.0f, lo) / full * (bw - 1));
                const int b = x0 + (int) (std::min(full, hi) / full * (bw - 1));
                it.filled_rectangle(a, y, std::max(1, b - a + 1), 6);
            };
            range_bar(38, "X", p.x_lo, p.x_hi);
            range_bar(50, "Y", p.y_lo, p.y_hi);
            break;
        }

        case Step::REVIEW: {
            const jc::Calibration &c = p.result;
            it.printf(0, 12, font, "X %.2f %.2f %.2f%s", c.x.min, c.x.center, c.x.max, c.x.invert ? " i" : "");
            it.printf(0, 22, font, "Y %.2f %.2f %.2f%s", c.y.min, c.y.center, c.y.max, c.y.invert ? " i" : "");
            it.print(0, 40, font, COLOR_ON, "Press: save");
            it.print(0, 50, font, COLOR_ON, "Hold: cancel");
            // Live check with the new values: the dot should follow the stick
            const int box = 28, bx = w - box - 1, by = 34, half = box / 2;
            it.rectangle(bx, by, box, box);
            const float nx = jc::normalize(rx, c.x, jc::deadzone());
            const float ny = jc::normalize(ry, c.y, jc::deadzone());
            it.filled_circle(bx + half + (int) (nx * (half - 3)), by + half - (int) (ny * (half - 3)), 2);
            break;
        }

        case Step::ERROR: {
            const char *msg = "Something went wrong.";
            const char *hint = "";
            const char *hint2 = "";
            const char *hint3 = "";
            switch (p.error) {
                case jp::Error::NOT_STILL:
                    // Also caused by a noisy supply (e.g. some battery
                    // chargers) making the resting reading jitter
                    msg = "The stick moved.";
                    hint = "Let go fully. If it";
                    hint2 = "keeps failing, use a";
                    hint3 = "stable power supply.";
                    break;
                case jp::Error::WRONG_AXIS:
                    msg = "That moved the other";
                    hint = "axis. X/Y pins swapped?";
                    break;
                case jp::Error::RANGE_TOO_SMALL:
                    msg = "Range too small.";
                    hint = "Reach all the edges.";
                    break;
                default:
                    break;
            }
            it.print(0, 14, font, COLOR_ON, msg);
            it.print(0, 24, font, COLOR_ON, hint);
            it.print(0, 34, font, COLOR_ON, hint2);
            it.print(0, 44, font, COLOR_ON, hint3);
            it.print(0, 54, font, COLOR_ON, "Press to try again");
            break;
        }
    }
