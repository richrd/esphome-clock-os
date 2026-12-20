|-
    // ===== Tools > Colmi Ring: battery, live heart rate and SpO2 =====
    //
    // Bottom row picks Heart / SpO2 / Back:
    //   * Rotate       -> move the selection
    //   * Single press -> start a measurement (press again to stop), or go Back
    //   * Hold 1 s     -> exit to the clock (handled globally in hardware.yaml)
    //
    // Connecting and disconnecting are handled in colmi_ring.yaml; protocol and
    // state live in colmi_ring.h.

    if (id(clockos_menu_main).is_active()) {
        return;
    }

    namespace cr = clockos_colmi_ring;
    using esphome::esp32_ble_tracker::ClientState;

    const int screen_w = it.get_width();
    const int screen_h = it.get_height();
    const uint32_t now = millis();
    const cr::State &s = cr::state();

    // 0 = Heart, 1 = SpO2, 2 = Back
    static int sel = 0;

    if (id(clockos_global_feature_colmi_ring_entered)) {
        id(clockos_global_feature_colmi_ring_entered) = false;
        sel = 0;
    }

    // Consume this frame's input
    const int dir = id(clockos_global_knob_direction);
    id(clockos_global_knob_direction) = 0;
    const bool pressed = id(clockos_global_knob_pressed);
    id(clockos_global_knob_pressed) = false;

    const ClientState link = id(clockos_colmi_ring_client).state();
    const bool connected = link == ClientState::ESTABLISHED;

    sel = std::max(0, std::min(2, sel + dir));

    if (pressed) {
        if (sel == 2) {
            id(clockos_script_back_to_menu).execute();
            return;
        }
        if (connected) {
            if (s.measuring != 0) {
                id(clockos_script_colmi_ring_stop).execute();
            } else {
                id(clockos_script_colmi_ring_measure).execute(sel == 0 ? cr::TYPE_HEART_RATE : cr::TYPE_SPO2);
            }
        }
    }

    // A measurement takes a while with hands off the knob: keep the screen on
    if (s.measuring != 0) {
        id(clockos_last_activity_millis) = now;
    }

    it.fill(COLOR_OFF);

    // Header: title and battery
    it.print(0, 0, id(clockos_font_xs), TextAlign::TOP_LEFT, "Colmi Ring");
    if (connected && s.battery >= 0) {
        it.printf(screen_w, 0, id(clockos_font_xs), TextAlign::TOP_RIGHT, s.charging ? "Chg %d%%" : "%d%%", s.battery);
    }
    it.horizontal_line(0, 11, screen_w);

    const int body_y = 14;
    const int bottom_y = screen_h - 11;
    const int dots = (now / 400) % 4;

    if (!connected) {
        // Still finding or connecting to the ring
        const char *status = id(clockos_colmi_ring_client).get_address() == 0 ? "Looking for ring"
                           : link == ClientState::IDLE ? "Searching"
                           : "Connecting";
        it.print(screen_w / 2, body_y + 2, id(clockos_font_sm), TextAlign::TOP_CENTER,
                 std::string(status).append(dots, '.').c_str());
        it.print(screen_w / 2, body_y + 20, id(clockos_font_xxs), TextAlign::TOP_CENTER, "Close the phone app");
    } else if (sel == 2) {
        // Back selected: summary of the last readings
        it.printf(screen_w / 2, body_y + 2, id(clockos_font_sm), TextAlign::TOP_CENTER,
                  s.heart_rate > 0 ? "Heart %d bpm" : "Heart --", s.heart_rate);
        it.printf(screen_w / 2, body_y + 18, id(clockos_font_sm), TextAlign::TOP_CENTER,
                  s.spo2 > 0 ? "SpO2 %d%%" : "SpO2 --", s.spo2);
    } else {
        // Reading for the selected measurement
        const uint8_t type = sel == 0 ? cr::TYPE_HEART_RATE : cr::TYPE_SPO2;
        const int value = sel == 0 ? s.heart_rate : s.spo2;
        const bool this_running = s.measuring == type;

        if (value > 0) {
            it.printf(screen_w / 2, body_y - 2, id(clockos_font_lg), TextAlign::TOP_CENTER,
                      sel == 0 ? "%d bpm" : "%d%%", value);
        } else {
            it.print(screen_w / 2, body_y - 2, id(clockos_font_lg), TextAlign::TOP_CENTER, "--");
        }

        std::string hint;
        if (this_running) {
            if (s.samples == 0) {
                hint = std::string("Warming up").append(dots, '.');
            } else {
                char buf[24];
                snprintf(buf, sizeof(buf), "Measuring %d/%d", s.samples, cr::SAMPLES_WANTED);
                hint = buf;
            }
        } else if (s.measuring != 0) {
            hint = "Press to stop other";
        } else if (s.error != 0) {
            char buf[24];
            snprintf(buf, sizeof(buf), "Error %d: wear ring", s.error);
            hint = buf;
        } else {
            hint = "Press to measure";
        }
        it.print(screen_w / 2, body_y + 22, id(clockos_font_xxs), TextAlign::TOP_CENTER, hint.c_str());
    }

    // Bottom row: Heart / SpO2 / Back
    static const char *labels[] = {"Heart", "SpO2", "Back"};
    const int cell_w = screen_w / 3;
    it.horizontal_line(0, bottom_y - 1, screen_w);
    for (int i = 0; i < 3; i++) {
        const int x = i * cell_w;
        const bool selected = i == sel;
        if (selected) {
            it.filled_rectangle(x, bottom_y, i == 2 ? screen_w - x : cell_w, screen_h - bottom_y);
        }
        it.print(x + cell_w / 2, bottom_y + 1, id(clockos_font_xxs), selected ? COLOR_OFF : COLOR_ON,
                 TextAlign::TOP_CENTER, labels[i]);
    }
