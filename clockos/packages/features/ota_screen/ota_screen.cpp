|-
    // ===== OTA progress screen =====
    // Drawn from the OTA callbacks in ota_screen.yaml, about once a second
    // while an upload runs. No input: the main loop is blocked during the
    // upload, and the page leaves by itself on reboot or after a failure.

    enum { IDLE = 0, UPLOADING = 1, DONE = 2, FAILED = 3 };
    const int state = id(clockos_global_feature_ota_state);
    const float progress = std::max(0.0f, std::min(100.0f, id(clockos_global_feature_ota_progress)));

    const int screen_w = it.get_width();
    const int screen_h = it.get_height();
    const int cx = screen_w / 2;

    const char *title;
    switch (state) {
        case DONE:   title = "Rebooting..."; break;
        case FAILED: title = "Update failed"; break;
        default:     title = "Updating"; break;
    }
    it.print(cx, 0, id(clockos_font_sm), TextAlign::TOP_CENTER, title);

    if (state == FAILED) {
        const int err = id(clockos_global_feature_ota_error);
        if (err == 0) {
            it.print(cx, screen_h / 2, id(clockos_font_sm), TextAlign::CENTER, "Aborted");
        } else {
            it.printf(cx, screen_h / 2, id(clockos_font_sm), TextAlign::CENTER, "Error %d", err);
        }
        it.print(cx, screen_h, id(clockos_font_xxs), TextAlign::BOTTOM_CENTER, "Keeping old firmware");
        return;
    }

    // Big percentage in the middle
    it.printf(cx, screen_h / 2, id(clockos_font_lg), TextAlign::CENTER, "%d%%", (int) progress);

    // Progress bar along the bottom
    const int bar_h = 8;
    const int bar_y = screen_h - bar_h - 2;
    const int bar_x = 4;
    const int bar_w = screen_w - 2 * bar_x;
    it.rectangle(bar_x, bar_y, bar_w, bar_h);
    const int fill_w = (int) ((bar_w - 4) * progress / 100.0f);
    if (fill_w > 0) {
        it.filled_rectangle(bar_x + 2, bar_y + 2, fill_w, bar_h - 4);
    }
