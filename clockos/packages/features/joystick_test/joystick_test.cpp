|-
    // Joystick calibration readout. Shows each axis's raw ADC voltage and
    // calibrated output, plus the lowest/highest voltage seen, which are the
    // values for the clockos_joystick_* substitutions in joystick.yaml:
    //   - rest the stick: the raw voltage is the axis's center
    //   - circle the stick to its limits: "seen" gives min - max
    // A dot in the box on the right shows the calibrated position
    // (+X = right, +Y = up); it should follow the stick in both axes.
    // The bottom line says whether a calibration saved on the device
    // (Settings > Joystick > Calibrate) or the substitution defaults are used.
    float raw_x = id(clockos_joystick_x).get_raw_state();
    float raw_y = id(clockos_joystick_y).get_raw_state();
    float out_x = id(clockos_global_joystick_x);
    float out_y = id(clockos_global_joystick_y);

    // Track the range seen; restart it each time the page is opened (detected
    // as a gap of over a second since the last frame drawn).
    static float seen_x_min, seen_x_max, seen_y_min, seen_y_max;
    static uint32_t last_draw_ms = 0;
    uint32_t now = millis();
    if (last_draw_ms == 0 || now - last_draw_ms > 1000) {
        seen_x_min = seen_y_min = 99.0f;
        seen_x_max = seen_y_max = -99.0f;
    }
    last_draw_ms = now;
    if (!std::isnan(raw_x)) {
        seen_x_min = std::min(seen_x_min, raw_x);
        seen_x_max = std::max(seen_x_max, raw_x);
    }
    if (!std::isnan(raw_y)) {
        seen_y_min = std::min(seen_y_min, raw_y);
        seen_y_max = std::max(seen_y_max, raw_y);
    }

    it.print(0, 0, id(clockos_font_xxs), COLOR_ON, "Joystick test");
    it.printf(0, 12, id(clockos_font_xxs), "X %.2fV %+.2f", raw_x, out_x);
    it.printf(0, 22, id(clockos_font_xxs), " %.2f - %.2f", seen_x_min, seen_x_max);
    it.printf(0, 34, id(clockos_font_xxs), "Y %.2fV %+.2f", raw_y, out_y);
    it.printf(0, 44, id(clockos_font_xxs), " %.2f - %.2f", seen_y_min, seen_y_max);
    it.print(0, 54, id(clockos_font_xxs), COLOR_ON,
             clockos_joystick::is_saved() ? "Saved calibration" : "Default calibration");

    // Position box
    const int box = 40;
    const int bx = it.get_width() - box - 1;
    const int by = 14;
    const int half = box / 2;
    it.rectangle(bx, by, box, box);
    it.draw_pixel_at(bx + half, by + half);
    int dot_x = bx + half + (int)(out_x * (half - 3));
    int dot_y = by + half - (int)(out_y * (half - 3));
    it.filled_circle(dot_x, dot_y, 2);
