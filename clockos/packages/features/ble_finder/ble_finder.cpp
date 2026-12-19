|-
    // ===== Tools > BLE Finder: BLE signal-strength meter =====
    //
    // List view: nearby BLE devices, strongest first.
    //   * Rotate       -> move the selection
    //   * Single press -> track the selected device (or go Back)
    // Track view: signal strength of one device; beeps faster when closer.
    //   * Rotate       -> beep on/off
    //   * Single press -> back to the list
    //   * Hold 1 s     -> exit to the clock (handled globally in hardware.yaml)
    //
    // Scanning starts from the menu entry and stops when this page is left
    // (ble_finder.yaml). The device table lives in ble_finder.h.

    if (id(clockos_menu_main).is_active()) {
        return;
    }

    namespace bf = clockos_ble_finder;

    const int screen_w = it.get_width();
    const int screen_h = it.get_height();
    const uint32_t now = millis();

    static bool tracking = false;
    static bool beep_enabled = true;
    static uint32_t last_beep_ms = 0;
    // Rows: 0 = Back, then device addresses. Re-sorted every couple of seconds
    // rather than every frame, so the list doesn't shuffle while scrolling.
    static std::vector<uint64_t> rows;
    static uint32_t last_sort_ms = 0;
    static int sel = 0;            // selected row index
    static uint64_t sel_addr = 0;  // selected row's address, followed across re-sorts
    static int scroll = 0;

    if (id(clockos_global_feature_ble_finder_entered)) {
        id(clockos_global_feature_ble_finder_entered) = false;
        tracking = false;
        rows.clear();
        last_sort_ms = 0;
        sel = 0;
        sel_addr = 0;
        scroll = 0;
    }

    // Consume this frame's input
    const int dir = id(clockos_global_knob_direction);
    id(clockos_global_knob_direction) = 0;
    bool pressed = id(clockos_global_knob_pressed);
    id(clockos_global_knob_pressed) = false;

    bf::prune(now);

    // =========================== Track view ===========================
    if (tracking) {
        if (pressed) {
            tracking = false;
            bf::target() = 0;
            last_sort_ms = 0;  // re-sort right away
            pressed = false;   // this press is used up; don't select a row too
        } else {
            if (dir != 0) {
                beep_enabled = !beep_enabled;
            }

            // You're walking around looking, not touching the knob:
            // keep the screen from timing out
            id(clockos_last_activity_millis) = now;

            const bf::Device *dev = bf::find(bf::target());
            const bool fresh = dev != nullptr && now - dev->last_seen_ms < 3000;
            const float s = dev != nullptr ? bf::strength(dev->rssi) : 0.0f;

            // Beep: 1.2 s apart when faint, down to 80 ms when right next to it,
            // and higher pitched as it gets closer
            if (fresh && beep_enabled && id(clockos_global_sound_enabled)) {
                const uint32_t gap = 1200 - (uint32_t)(s * (1200 - 80));
                if (now - last_beep_ms >= gap) {
                    last_beep_ms = now;
                    static const char *notes[] = {"c6", "g6", "c7", "g7"};
                    const int n = std::min(3, (int)(s * 4));
                    id(clockos_rtttl_player).play(std::string("find:d=32,o=6,b=200:") + notes[n]);
                }
            }

            it.fill(COLOR_OFF);

            // Title: device name or address
            const std::string title = dev != nullptr ? bf::label(*dev) : "Device";
            it.print(screen_w / 2, 0, id(clockos_font_xs), TextAlign::TOP_CENTER, title.c_str());

            // Signal reading
            if (fresh) {
                it.printf(screen_w / 2, 12, id(clockos_font_lg), TextAlign::TOP_CENTER, "%d dBm", (int)roundf(dev->rssi));
            } else {
                const bool blink_on = (now / 500) % 2 == 0;
                if (blink_on) {
                    it.print(screen_w / 2, 16, id(clockos_font_sm), TextAlign::TOP_CENTER, "Searching...");
                }
            }

            // Strength bar
            const int bar_y = 37;
            it.rectangle(0, bar_y, screen_w, 8);
            if (fresh) {
                it.filled_rectangle(1, bar_y + 1, (int)((screen_w - 2) * s), 6);
            }

            // Bottom line: how close, and the beep setting
            const char *proximity = !fresh ? "Lost"
                                  : dev->rssi > -55 ? "Very close"
                                  : dev->rssi > -70 ? "Close"
                                  : dev->rssi > -85 ? "Nearby"
                                  : "Far";
            it.print(0, screen_h - 12, id(clockos_font_xs), TextAlign::TOP_LEFT, proximity);
            it.print(screen_w, screen_h - 12, id(clockos_font_xs), TextAlign::TOP_RIGHT,
                     !id(clockos_global_sound_enabled) ? "Sound off"
                     : beep_enabled ? "Beep on" : "Beep off");
            return;
        }
    }

    // =========================== List view ===========================

    // Rebuild the row order: strongest first
    if (last_sort_ms == 0 || now - last_sort_ms >= 2000) {
        last_sort_ms = now;
        std::vector<const bf::Device *> sorted;
        for (const auto &d : bf::devices()) {
            sorted.push_back(&d);
        }
        std::sort(sorted.begin(), sorted.end(),
                  [](const bf::Device *a, const bf::Device *b) { return a->rssi > b->rssi; });
        rows.assign(1, 0);
        for (const auto *d : sorted) {
            rows.push_back(d->address);
        }
        // Keep the same device selected; if it's gone, stay at the same row
        auto found = std::find(rows.begin(), rows.end(), sel_addr);
        if (found != rows.end()) {
            sel = found - rows.begin();
        }
    }
    if (rows.empty()) {
        rows.assign(1, 0);
    }
    sel = std::max(0, std::min((int)rows.size() - 1, sel + dir));
    sel_addr = rows[sel];

    if (pressed) {
        if (sel_addr == 0) {
            id(clockos_script_back_to_menu).execute();
            return;
        }
        if (bf::find(sel_addr) != nullptr) {
            tracking = true;
            bf::target() = sel_addr;
            last_beep_ms = 0;
            return;
        }
    }

    it.fill(COLOR_OFF);

    // Header
    it.print(0, 0, id(clockos_font_xs), TextAlign::TOP_LEFT, "BLE Finder");
    const int found_count = (int)bf::devices().size();
    if (found_count == 0) {
        const int dots = (now / 400) % 4;
        it.print(screen_w, 0, id(clockos_font_xs), TextAlign::TOP_RIGHT,
                 std::string("Scanning").append(dots, '.').c_str());
    } else {
        it.printf(screen_w, 0, id(clockos_font_xs), TextAlign::TOP_RIGHT, "%d found", found_count);
    }
    it.horizontal_line(0, 11, screen_w);

    // Rows
    const int list_y = 13;
    const int row_h = 10;
    const int visible = (screen_h - list_y) / row_h;
    if (sel < scroll) scroll = sel;
    if (sel >= scroll + visible) scroll = sel - visible + 1;
    scroll = std::max(0, std::min(scroll, std::max(0, (int)rows.size() - visible)));

    for (int i = 0; i < visible && scroll + i < (int)rows.size(); i++) {
        const int r = scroll + i;
        const int y = list_y + i * row_h;
        const bool selected = r == sel;
        const Color fg = selected ? COLOR_OFF : COLOR_ON;
        if (selected) {
            it.filled_rectangle(0, y, screen_w, row_h);
        }
        if (rows[r] == 0) {
            it.print(2, y, id(clockos_font_xxs), fg, TextAlign::TOP_LEFT, "⏴ Back");
            continue;
        }
        const bf::Device *d = bf::find(rows[r]);
        if (d == nullptr) {
            it.print(2, y, id(clockos_font_xxs), fg, TextAlign::TOP_LEFT, "(gone)");
            continue;
        }
        it.print(2, y, id(clockos_font_xxs), fg, TextAlign::TOP_LEFT, bf::label(*d).c_str());
        it.printf(screen_w - 1, y, id(clockos_font_xxs), fg, TextAlign::TOP_RIGHT, "%d", (int)roundf(d->rssi));
    }
