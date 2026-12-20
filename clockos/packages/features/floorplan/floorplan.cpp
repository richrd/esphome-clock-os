|-
    // Config
    int screen_w = it.get_width();
    int screen_h = it.get_height();

    // Adjust overlay tuning
    const int DIM_STEP_PCT = 10;           // brightness change per knob detent
    const uint32_t DIM_SEND_QUIET_MS = 250; // send once the knob rests this long...
    const uint32_t DIM_SEND_MAX_MS = 600;   // ...or at least this often while turning
    const uint32_t DIM_IDLE_EXIT_MS = 5000; // leave the overlay after this long idle

    // What an item can do, as its optional 4th field. `true` still means
    // FLOORPLAN_DIM, so older item lists keep working.
    const int FLOORPLAN_DIM = 1;    // {x, y, "light.x", FLOORPLAN_DIM}
    const int FLOORPLAN_COLOR = 2;  // {x, y, "light.x", FLOORPLAN_COLOR}: dim + color

    // Color stops: White, then 12 hues 30 degrees apart. The knob wraps round.
    static const char *const COLOR_NAMES[] = {
        "White", "Red", "Orange", "Yellow", "Lime", "Green", "Spring",
        "Cyan", "Azure", "Blue", "Violet", "Magenta", "Rose",
    };
    const int COLOR_STOPS = sizeof(COLOR_NAMES) / sizeof(COLOR_NAMES[0]);

    // State
    static int current_index = -1;

    // Adjust overlay: a press on a dimmable item opens it on the Brightness
    // page. Turning steps the brightness relative to whatever it is now (the
    // clock doesn't know the absolute value).
    // - Dim-only items: a second press closes it, or toggles the light if the
    //   knob wasn't turned.
    // - Color items: a second press moves to the Color page, a third closes.
    //   No toggle; turning the brightness down to 0% switches the light off.
    enum AdjustPage { PAGE_BRIGHTNESS, PAGE_COLOR };
    static bool dimming = false;
    static AdjustPage page = PAGE_BRIGHTNESS;
    static bool dim_turned = false;
    static int dim_pending_pct = 0;  // turned but not yet sent to HA
    static int dim_total_pct = 0;    // change since the overlay opened, for display
    static bool color_pending = false;
    static uint32_t dim_last_input_ms = 0;
    static uint32_t dim_last_turn_ms = 0;
    static uint32_t dim_last_send_ms = 0;
    static uint32_t last_frame_ms = 0;

    struct FloorplanItem {
        int x;
        int y;
        std::string entity_name;
        int features = 0;  // optional 4th field, see FLOORPLAN_DIM / FLOORPLAN_COLOR
    };

    static FloorplanItem floor_plan_items[] = {
        {48, 6, ""}, // Index 0 reserved for back button
        ${clockos_feature_floorplan_items}
    };
    const int item_count = sizeof(floor_plan_items) / sizeof(FloorplanItem);

    // Last color stop sent to each item. HA has no relative color step and the
    // clock can't read the current color, so start from the last one sent
    // (White until then) to keep the first turn from jumping somewhere random.
    static int color_stop[sizeof(floor_plan_items) / sizeof(FloorplanItem)] = {};

    const uint32_t now = millis();

    // Pages only draw while shown, so a gap between frames means the page was
    // left (e.g. by the hold-to-exit gesture) and opened again
    if (now - last_frame_ms > 500) {
        dimming = false;
    }
    last_frame_ms = now;

    auto send_pending = [&]() {
        const std::string &entity = floor_plan_items[current_index].entity_name;
        if (dim_pending_pct != 0) {
            ESP_LOGD("floorplan", "Dimming %s by %+d%%", entity.c_str(), dim_pending_pct);
            id(clockos_script_floorplan_dim_step)->execute(entity, dim_pending_pct);
            dim_pending_pct = 0;
            dim_last_send_ms = now;
        }
        if (color_pending) {
            const int stop = color_stop[current_index];
            // White is hue 0 at saturation 0
            const int hue = stop == 0 ? 0 : (stop - 1) * 30;
            const int saturation = stop == 0 ? 0 : 100;
            ESP_LOGD("floorplan", "Coloring %s %s (hue %d, sat %d)", entity.c_str(),
                     COLOR_NAMES[stop], hue, saturation);
            id(clockos_script_floorplan_set_color)->execute(entity, hue, saturation);
            color_pending = false;
            dim_last_send_ms = now;
        }
    };

    const int knob = id(clockos_global_knob_direction);
    id(clockos_global_knob_direction) = 0;
    const bool pressed = id(clockos_global_knob_pressed);
    id(clockos_global_knob_pressed) = false;

    if (dimming) {
        const FloorplanItem &item = floor_plan_items[current_index];
        const bool has_color = item.features >= FLOORPLAN_COLOR;

        if (knob != 0) {
            if (page == PAGE_BRIGHTNESS) {
                dim_pending_pct = std::max(-100, std::min(100, dim_pending_pct + knob * DIM_STEP_PCT));
                dim_total_pct = std::max(-100, std::min(100, dim_total_pct + knob * DIM_STEP_PCT));
            } else {
                int &stop = color_stop[current_index];
                stop = ((stop + knob) % COLOR_STOPS + COLOR_STOPS) % COLOR_STOPS;
                color_pending = true;
            }
            dim_turned = true;
            dim_last_input_ms = dim_last_turn_ms = now;
        }

        if (pressed) {
            dim_last_input_ms = now;
            if (page == PAGE_BRIGHTNESS && has_color) {
                send_pending();
                page = PAGE_COLOR;
            } else if (page == PAGE_BRIGHTNESS && !dim_turned) {
                ESP_LOGD("floorplan", "Toggling entity: %s", item.entity_name.c_str());
                id(clockos_script_toggle_ha_entity)->execute(item.entity_name);
                dimming = false;
            } else {
                send_pending();
                dimming = false;
            }
        } else if (now - dim_last_input_ms > DIM_IDLE_EXIT_MS) {
            send_pending();
            dimming = false;
        } else if ((dim_pending_pct != 0 || color_pending) &&
                   (now - dim_last_turn_ms >= DIM_SEND_QUIET_MS ||
                    now - dim_last_send_ms >= DIM_SEND_MAX_MS)) {
            send_pending();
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
                if (item.entity_name != "" && item.features >= FLOORPLAN_DIM) {
                    dimming = true;
                    page = PAGE_BRIGHTNESS;
                    dim_turned = false;
                    dim_pending_pct = 0;
                    dim_total_pct = 0;
                    color_pending = false;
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
        // Overlay, placed in the half of the screen away from the light
        const bool has_color = floor_plan_items[current_index].features >= FLOORPLAN_COLOR;
        const int box_w = 64;
        const int box_h = 26;
        const int box_x = (screen_w - box_w) / 2;
        const int box_y = floor_plan_items[current_index].y < screen_h / 2
            ? screen_h - box_h - 2 : 2;
        const int cx = box_x + box_w / 2;
        const int bar_w = box_w - 8;
        const int bar_x = box_x + 4;
        const int bar_y = box_y + box_h - 7;

        it.filled_rectangle(box_x, box_y, box_w, box_h, COLOR_OFF);
        it.rectangle(box_x, box_y, box_w, box_h);

        if (page == PAGE_COLOR) {
            const int stop = color_stop[current_index];
            it.print(cx, box_y + 1, id(clockos_font_sm), TextAlign::TOP_CENTER, COLOR_NAMES[stop]);

            // Hue strip: a tick per stop, White first (taller tick), and a
            // filled marker under the current one
            const int spacing = bar_w / (COLOR_STOPS - 1);
            const int strip_x = cx - spacing * (COLOR_STOPS - 1) / 2;
            it.line(strip_x, bar_y + 2, strip_x + spacing * (COLOR_STOPS - 1), bar_y + 2);
            for (int s = 0; s < COLOR_STOPS; s++) {
                const int tx = strip_x + s * spacing;
                it.line(tx, s == 0 ? bar_y - 1 : bar_y + 1, tx, bar_y + 3);
            }
            const int mx = strip_x + stop * spacing;
            it.filled_rectangle(mx - 1, bar_y, 3, 5);
        } else if (!dim_turned) {
            it.print(cx, box_y + 3, id(clockos_font_xxs), TextAlign::TOP_CENTER, "Turn: dim");
            it.print(cx, box_y + 13, id(clockos_font_xxs), TextAlign::TOP_CENTER,
                     has_color ? "Press: color" : "Press: tgl");
        } else {
            it.printf(cx, box_y + 1, id(clockos_font_sm), TextAlign::TOP_CENTER,
                      dim_total_pct == 0 ? "0%%" : "%+d%%", dim_total_pct);

            // Bar growing from the centre: right for brighter, left for dimmer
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
