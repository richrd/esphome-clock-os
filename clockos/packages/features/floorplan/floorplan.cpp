|-
    // Config
    int screen_w = it.get_width();
    int screen_h = it.get_height();

    // Dim mode tuning
    const int DIM_STEP_PCT = 10;           // brightness change per knob detent
    const uint32_t DIM_SEND_QUIET_MS = 250; // send once the knob rests this long...
    const uint32_t DIM_SEND_MAX_MS = 600;   // ...or at least this often while turning
    const uint32_t DIM_IDLE_EXIT_MS = 5000; // leave dim mode after this long idle

    // State
    static int current_index = -1;

    // Dim mode: a press on a dimmable item opens it, turning steps the
    // brightness relative to whatever it is now (the clock doesn't know the
    // absolute value), and a second press closes it. A second press without
    // any turning toggles the light instead.
    static bool dimming = false;
    static bool dim_turned = false;
    static int dim_pending_pct = 0;  // turned but not yet sent to HA
    static int dim_total_pct = 0;    // change since dim mode opened, for display
    static uint32_t dim_last_input_ms = 0;
    static uint32_t dim_last_turn_ms = 0;
    static uint32_t dim_last_send_ms = 0;
    static uint32_t last_frame_ms = 0;

    struct FloorplanItem {
        int x;
        int y;
        std::string entity_name;
        bool dimmable = false;  // optional 4th field: {x, y, "light.x", true}
    };

    static FloorplanItem floor_plan_items[] = {
        {48, 6, ""}, // Index 0 reserved for back button
        ${clockos_feature_floorplan_items}
    };
    const int item_count = sizeof(floor_plan_items) / sizeof(FloorplanItem);

    const uint32_t now = millis();

    // Pages only draw while shown, so a gap between frames means the page was
    // left (e.g. by the hold-to-exit gesture) and opened again
    if (now - last_frame_ms > 500) {
        dimming = false;
    }
    last_frame_ms = now;

    auto send_dim = [&]() {
        if (dim_pending_pct == 0) return;
        const std::string &entity = floor_plan_items[current_index].entity_name;
        ESP_LOGD("floorplan", "Dimming %s by %+d%%", entity.c_str(), dim_pending_pct);
        id(clockos_script_floorplan_dim_step)->execute(entity, dim_pending_pct);
        dim_pending_pct = 0;
        dim_last_send_ms = now;
    };

    const int knob = id(clockos_global_knob_direction);
    id(clockos_global_knob_direction) = 0;
    const bool pressed = id(clockos_global_knob_pressed);
    id(clockos_global_knob_pressed) = false;

    if (dimming) {
        if (knob != 0) {
            dim_pending_pct = std::max(-100, std::min(100, dim_pending_pct + knob * DIM_STEP_PCT));
            dim_total_pct = std::max(-100, std::min(100, dim_total_pct + knob * DIM_STEP_PCT));
            dim_turned = true;
            dim_last_input_ms = dim_last_turn_ms = now;
        }

        if (pressed) {
            if (dim_turned) {
                send_dim();
            } else {
                const std::string &entity = floor_plan_items[current_index].entity_name;
                ESP_LOGD("floorplan", "Toggling entity: %s", entity.c_str());
                id(clockos_script_toggle_ha_entity)->execute(entity);
            }
            dimming = false;
        } else if (now - dim_last_input_ms > DIM_IDLE_EXIT_MS) {
            send_dim();
            dimming = false;
        } else if (dim_pending_pct != 0 &&
                   (now - dim_last_turn_ms >= DIM_SEND_QUIET_MS ||
                    now - dim_last_send_ms >= DIM_SEND_MAX_MS)) {
            send_dim();
        }
    } else {
        if (knob != 0) {
            current_index = std::max(0, std::min(item_count - 1, current_index + knob));
        }

        if (pressed) {
            if (current_index == 0) {
                // Back button pressed
                current_index = -1;
                id(clockos_script_back_to_menu)->execute();
                return;
            } else if (current_index > 0) {
                const FloorplanItem &item = floor_plan_items[current_index];
                if (item.entity_name != "" && item.dimmable) {
                    dimming = true;
                    dim_turned = false;
                    dim_pending_pct = 0;
                    dim_total_pct = 0;
                    dim_last_input_ms = now;
                    dim_last_send_ms = now;
                } else if (item.entity_name != "") {
                    ESP_LOGD("floorplan", "Toggling entity: %s", item.entity_name.c_str());
                    id(clockos_script_toggle_ha_entity)->execute(item.entity_name);
                }
            }
        }
    }


    it.fill(COLOR_OFF);
    it.image(0, 0, id(image_floorplan));

    for (int i = 0; i < item_count; i++) {
        if (i == 0) {
            // Draw back button
            int x = floor_plan_items[i].x - 5;
            int y = floor_plan_items[i].y - 4;

            it.line(x + 2, y + 4, x + 8, y + 4);
            it.line(x + 2, y + 4, x + 4, y + 2);
            it.line(x + 2, y + 4, x + 4, y + 6);
            if (i == current_index) {
                it.rectangle(x, y, 11, 9);
            }
            continue;
        }
        else if (i == current_index) {
            // Highlight current item
            it.filled_circle(floor_plan_items[i].x, floor_plan_items[i].y, 3);
        } else {
            it.circle(floor_plan_items[i].x, floor_plan_items[i].y, 2);
        }
    }

    if (dimming) {
        // Dim overlay, placed in the half of the screen away from the light
        const int box_w = 64;
        const int box_h = 26;
        const int box_x = (screen_w - box_w) / 2;
        const int box_y = floor_plan_items[current_index].y < screen_h / 2
            ? screen_h - box_h - 2 : 2;
        const int cx = box_x + box_w / 2;

        it.filled_rectangle(box_x, box_y, box_w, box_h, COLOR_OFF);
        it.rectangle(box_x, box_y, box_w, box_h);

        if (!dim_turned) {
            it.print(cx, box_y + 3, id(clockos_font_xxs), TextAlign::TOP_CENTER, "Turn: dim");
            it.print(cx, box_y + 13, id(clockos_font_xxs), TextAlign::TOP_CENTER, "Press: tgl");
        } else {
            it.printf(cx, box_y + 1, id(clockos_font_sm), TextAlign::TOP_CENTER,
                      dim_total_pct == 0 ? "0%%" : "%+d%%", dim_total_pct);

            // Bar growing from the centre: right for brighter, left for dimmer
            const int bar_w = box_w - 8;
            const int bar_x = box_x + 4;
            const int bar_y = box_y + box_h - 7;
            it.rectangle(bar_x, bar_y, bar_w, 4);
            it.line(cx, bar_y - 1, cx, bar_y + 4);
            const int fill = dim_total_pct * (bar_w / 2) / 100;
            if (fill > 0) {
                it.filled_rectangle(cx, bar_y, fill, 4);
            } else if (fill < 0) {
                it.filled_rectangle(cx + fill, bar_y, -fill, 4);
            }
        }
    }
