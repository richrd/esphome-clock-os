|-
    // ===== Tools > Colmi Ring: battery, live heart rate, SpO2, today's history and sleep =====
    //
    // Bottom row picks HR / SpO2 / Today / Sleep / Back:
    //   * Rotate       -> move the selection
    //   * Single press -> HR, SpO2: start a measurement (press again to stop)
    //                     Today, Sleep: read today's history and sleep from the ring
    //                     Back: back to the menu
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

    // Bottom row tabs
    enum { TAB_HEART, TAB_SPO2, TAB_TODAY, TAB_SLEEP, TAB_BACK, TAB_COUNT };
    static int sel = TAB_HEART;

    if (id(clockos_global_feature_colmi_ring_entered)) {
        id(clockos_global_feature_colmi_ring_entered) = false;
        sel = TAB_HEART;
    }

    // Consume this frame's input
    const int dir = id(clockos_global_knob_direction);
    id(clockos_global_knob_direction) = 0;
    const bool pressed = id(clockos_global_knob_pressed);
    id(clockos_global_knob_pressed) = false;

    const ClientState link = id(clockos_colmi_ring_client).state();
    const bool connected = link == ClientState::ESTABLISHED;

    sel = std::max(0, std::min(TAB_COUNT - 1, sel + dir));

    if (pressed) {
        if (sel == TAB_BACK) {
            id(clockos_script_back_to_menu).execute();
            return;
        }
        if (connected) {
            if (s.measuring != 0) {
                id(clockos_script_colmi_ring_stop).execute();
            } else if (sel == TAB_TODAY || sel == TAB_SLEEP) {
                if (!cr::syncing()) {
                    id(clockos_script_colmi_ring_sync).execute();
                }
            } else {
                id(clockos_script_colmi_ring_measure).execute(sel == TAB_HEART ? cr::TYPE_HEART_RATE : cr::TYPE_SPO2);
            }
        }
    }

    // Measuring and syncing take a while with hands off the knob: keep the screen on
    if (s.measuring != 0 || cr::syncing()) {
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
    } else if ((sel == TAB_TODAY || sel == TAB_SLEEP) && cr::syncing()) {
        // Sync running: which part
        const char *part = s.sync == cr::Sync::ACTIVITY ? "Steps" : s.sync == cr::Sync::HR_LOG ? "Heart rate" : "Sleep";
        it.print(screen_w / 2, body_y + 2, id(clockos_font_sm), TextAlign::TOP_CENTER,
                 std::string(part).append(dots, '.').c_str());
        it.print(screen_w / 2, body_y + 20, id(clockos_font_xxs), TextAlign::TOP_CENTER, "Syncing");
    } else if (sel == TAB_SLEEP) {
        // The most recent night: times and stage totals, then a hypnogram
        const cr::Night &n = s.night;
        if (s.measuring != 0) {
            it.print(screen_w / 2, body_y + 10, id(clockos_font_xxs), TextAlign::TOP_CENTER, "Press to stop measuring");
        } else if (!s.sleep_synced) {
            it.print(screen_w / 2, body_y + 2, id(clockos_font_sm), TextAlign::TOP_CENTER,
                     s.sync == cr::Sync::FAILED ? "Sync failed" : "Not synced");
            it.print(screen_w / 2, body_y + 20, id(clockos_font_xxs), TextAlign::TOP_CENTER, "Press to sync");
        } else if (!n.valid) {
            it.print(screen_w / 2, body_y + 2, id(clockos_font_sm), TextAlign::TOP_CENTER, "No sleep");
            it.print(screen_w / 2, body_y + 20, id(clockos_font_xxs), TextAlign::TOP_CENTER, "Wear the ring overnight");
        } else {
            // Top line: bed and wake time (and which night, if not last night), time asleep
            const int start = (n.start_min + 1440) % 1440;
            char line[32];
            if (n.days_ago == 0) {
                snprintf(line, sizeof(line), "%02d:%02d-%02d:%02d", start / 60, start % 60,
                         n.end_min / 60 % 24, n.end_min % 60);
            } else {
                snprintf(line, sizeof(line), "%02d:%02d-%02d:%02d %dd ago", start / 60, start % 60,
                         n.end_min / 60 % 24, n.end_min % 60, n.days_ago);
            }
            it.print(0, body_y - 1, id(clockos_font_xxs), TextAlign::TOP_LEFT, line);
            it.printf(screen_w, body_y - 1, id(clockos_font_xxs), TextAlign::TOP_RIGHT, "%dh%02d",
                      n.asleep() / 60, n.asleep() % 60);

            // Second line: deep, light, REM and awake, in h:mm
            snprintf(line, sizeof(line), "D%d:%02d L%d:%02d R%d:%02d A%d:%02d", n.deep / 60, n.deep % 60,
                     n.light / 60, n.light % 60, n.rem / 60, n.rem % 60, n.awake / 60, n.awake % 60);
            it.print(screen_w / 2, body_y + 8, id(clockos_font_xxs), TextAlign::TOP_CENTER, line);

            // Hypnogram across the night: awake on top, then REM, light, deep at the bottom
            const int chart_top = body_y + 19;
            const int chart_bottom = screen_h - 14;
            const int level_h = std::max(2, (chart_bottom - chart_top) / 4);
            int total = 0;
            for (size_t i = 0; i < n.stage_count; i++) total += n.stages[i].minutes;
            if (total > 0) {
                int elapsed = 0;
                int prev_y = -1;
                for (size_t i = 0; i < n.stage_count; i++) {
                    const cr::SleepStage &st = n.stages[i];
                    const int level = st.stage == cr::STAGE_AWAKE ? 0
                                    : st.stage == cr::STAGE_REM ? 1
                                    : st.stage == cr::STAGE_LIGHT ? 2
                                    : 3;
                    const int y = chart_top + level * level_h;
                    const int x0 = elapsed * screen_w / total;
                    elapsed += st.minutes;
                    const int x1 = std::max(x0 + 1, elapsed * screen_w / total);
                    it.filled_rectangle(x0, y, x1 - x0, level_h - 1);
                    // Connect to the previous stage
                    if (prev_y >= 0 && prev_y != y) {
                        it.vertical_line(x0, std::min(prev_y, y), std::abs(prev_y - y) + 1);
                    }
                    prev_y = y;
                }
            }
        }
    } else if (sel == TAB_TODAY) {
        // Today's history: totals, then the heart-rate log as a chart
        if (s.measuring != 0) {
            it.print(screen_w / 2, body_y + 10, id(clockos_font_xxs), TextAlign::TOP_CENTER, "Press to stop measuring");
        } else if (!s.synced) {
            it.print(screen_w / 2, body_y + 2, id(clockos_font_sm), TextAlign::TOP_CENTER,
                     s.sync == cr::Sync::FAILED ? "Sync failed" : "Not synced");
            it.print(screen_w / 2, body_y + 20, id(clockos_font_xxs), TextAlign::TOP_CENTER, "Press to sync");
        } else {
            it.printf(0, body_y - 1, id(clockos_font_xxs), TextAlign::TOP_LEFT, "%u steps", (unsigned) s.steps);
            it.printf(screen_w, body_y - 1, id(clockos_font_xxs), TextAlign::TOP_RIGHT, "%.1f km",
                      s.distance_m / 1000.0f);
            const cr::HrSummary hr = cr::hr_summary();
            it.printf(0, body_y + 8, id(clockos_font_xxs), TextAlign::TOP_LEFT, "%u kcal",
                      (unsigned) ((s.calories + 500) / 1000));
            if (hr.max > 0) {
                it.printf(screen_w, body_y + 8, id(clockos_font_xxs), TextAlign::TOP_RIGHT, "HR %d-%d", hr.min, hr.max);
            } else {
                it.print(screen_w, body_y + 8, id(clockos_font_xxs), TextAlign::TOP_RIGHT, "No HR log");
            }

            // Chart: one column per few 5-minute slots (highest reading in each),
            // scaled between today's lowest and highest
            const int chart_top = body_y + 18;
            const int chart_bottom = screen_h - 14;
            const int chart_h = chart_bottom - chart_top;
            if (hr.max > 0 && chart_h > 2) {
                const int lo = hr.min - 5;
                const int span = std::max(1, hr.max - lo);
                for (int x = 0; x < screen_w; x++) {
                    const int from = x * cr::HR_LOG_SLOTS / screen_w;
                    const int to = std::max(from + 1, (x + 1) * cr::HR_LOG_SLOTS / screen_w);
                    int peak = 0;
                    for (int i = from; i < to; i++) {
                        peak = std::max(peak, (int) s.hr_log[i]);
                    }
                    if (peak == 0) continue;
                    const int h = std::max(1, (peak - lo) * chart_h / span);
                    it.vertical_line(x, chart_bottom - h, h);
                }
                // Dotted baseline, with ticks every 6 hours
                for (int x = 0; x < screen_w; x += 2) {
                    it.draw_pixel_at(x, chart_bottom);
                }
                for (int hour = 6; hour < 24; hour += 6) {
                    it.vertical_line(hour * screen_w / 24, chart_bottom - 1, 3);
                }
            }
        }
    } else if (sel == TAB_BACK) {
        // Back selected: summary of the last readings
        it.printf(screen_w / 2, body_y + 2, id(clockos_font_sm), TextAlign::TOP_CENTER,
                  s.heart_rate > 0 ? "Heart %d bpm" : "Heart --", s.heart_rate);
        it.printf(screen_w / 2, body_y + 18, id(clockos_font_sm), TextAlign::TOP_CENTER,
                  s.spo2 > 0 ? "SpO2 %d%%" : "SpO2 --", s.spo2);
    } else {
        // Reading for the selected measurement
        const uint8_t type = sel == TAB_HEART ? cr::TYPE_HEART_RATE : cr::TYPE_SPO2;
        const int value = sel == TAB_HEART ? s.heart_rate : s.spo2;
        const bool this_running = s.measuring == type;

        if (value > 0) {
            it.printf(screen_w / 2, body_y - 2, id(clockos_font_lg), TextAlign::TOP_CENTER,
                      sel == TAB_HEART ? "%d bpm" : "%d%%", value);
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

    // Bottom row: HR / SpO2 / Today / Sleep / Back
    static const char *labels[] = {"HR", "SpO2", "Today", "Sleep", "Back"};
    const int cell_w = screen_w / TAB_COUNT;
    it.horizontal_line(0, bottom_y - 1, screen_w);
    for (int i = 0; i < TAB_COUNT; i++) {
        const int x = i * cell_w;
        const bool selected = i == sel;
        if (selected) {
            it.filled_rectangle(x, bottom_y, i == TAB_COUNT - 1 ? screen_w - x : cell_w, screen_h - bottom_y);
        }
        it.print(x + cell_w / 2, bottom_y + 1, id(clockos_font_xxs), selected ? COLOR_OFF : COLOR_ON,
                 TextAlign::TOP_CENTER, labels[i]);
    }
