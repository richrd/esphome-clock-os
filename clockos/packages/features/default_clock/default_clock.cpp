|-
      if (id(clockos_menu_main).is_active()) {
        return;
      }

      // Config
      int screen_w = it.get_width();
      int screen_h = it.get_height();

      it.fill(COLOR_OFF);

      // Functions
      auto draw_sun = [&](int x, int y) {
        int size = 9;
        int half = 5;
        it.filled_circle(x+half,y+half, 4);
        it.line(x+1,y+1,x+size,y+size);
        it.line(x+size,y+1,x+1,y+size);
      };

      // // Optional: convert dBm to percentage
      int quality = 0;
      if (id(clockos_sensor_wifi_rssi).has_state()) {
        float rssi = id(clockos_sensor_wifi_rssi).state;
        if (rssi <= -100) {
          quality = 0;
        } else if (rssi >= -50) {
          quality = 100;
        } else {
          quality = (int)(2 * (rssi + 100));
        }
      }
      
      if(id(clockos_wifi).is_disabled()) {
        quality = 0;
          // Show X icon when wifi is disabled
        int x_start = 106;
        int y_start = 11;
        int x_end = x_start + 7;
        int y_top = y_start - 7;
        int y_bottom = y_start;

        // Draw X from top-left to bottom-right
        it.line(x_start, y_top, x_end, y_bottom);
        for (int offset = -1; offset <= 1; ++offset) {
          it.line(x_start + offset, y_top, x_end + offset, y_bottom);
        }
        // Draw X from top-right to bottom-left with thickness 3
        for (int offset = -1; offset <= 1; ++offset) {
          it.line(x_end + offset, y_top, x_start + offset, y_bottom);
        }
      }


      int bar_x_start = 106;
      int bar_y_start = 28;
      int bar_width = 4;
      // Optional: draw bars (like signal bars)
      for (int i = 0; i < 4; i++) {
        int bar_height = (i + 1) * 6;
        int bar_x = bar_x_start + i * 6;
        int bar_y = bar_y_start - bar_height;
      
        if (quality > i * 25) {
          it.filled_rectangle(bar_x, bar_y, bar_width, bar_height);
        } else {
          it.rectangle(bar_x, bar_y, bar_width, bar_height);
        }
      }

      // Bottom row: Wi-Fi graph, halved to make room for the alarm when it's on
      if (id(clockos_global_feature_alarm_enabled)) {
        it.graph(0, 48, id(clockos_graph_wifi_half));

        char alarm_text[6];
        snprintf(alarm_text, sizeof(alarm_text), "%02d:%02d",
                 id(clockos_global_feature_alarm_hour), id(clockos_global_feature_alarm_minute));
        int tx, ty, tw, th;
        it.get_text_bounds(0, 0, alarm_text, id(clockos_font_sm), TextAlign::TOP_LEFT, &tx, &ty, &tw, &th);
        it.print(screen_w, 50, id(clockos_font_sm), TextAlign::TOP_RIGHT, alarm_text);

        // Bell icon, 9x11, left of the time
        int bx = screen_w - tw - 12;
        int by = 52;
        it.filled_circle(bx + 4, by + 4, 3);
        it.filled_rectangle(bx + 1, by + 4, 7, 4);
        it.line(bx, by + 8, bx + 8, by + 8);
        it.line(bx + 3, by + 10, bx + 5, by + 10);
      } else {
        it.graph(0, 48, id(clockos_graph_wifi));
      }

      // Show current time
      int hour = id(clockos_time_sntp).now().hour;
      int minute = id(clockos_time_sntp).now().minute;

      float current_timestamp = id(clockos_current_timestamp).state;
      // Check if the timestamp is valid (not NAN)
      if (!isnan(current_timestamp)) {
        // 2. Convert the timestamp (float) back to a native ESPTime object
        // The method takes an 'epoch_second' (a 32-bit integer).
        auto current_time_object = ESPTime::from_epoch_local((uint32_t)current_timestamp);
        hour = current_time_object.hour;
        minute = current_time_object.minute;
      }
      it.printf(0, -10, id(clockos_font_xxl), "%02d:%02d", hour, minute);

      int small_text_y = 31;

      // A running/paused/ringing countdown timer takes the sunrise slot
      // (state: 0 idle, 1 running, 2 paused, 3 ringing; see globals.yaml)
      int timer_state = id(clockos_global_timer_state);
      if (timer_state != 0) {
        uint32_t left_ms = 0;
        if (timer_state == 1) {
          int32_t left = (int32_t)(id(clockos_global_timer_end_ms) - millis());
          left_ms = left > 0 ? left : 0;
        } else if (timer_state == 2) {
          left_ms = id(clockos_global_timer_remaining_ms);
        }
        uint32_t left_s = (left_ms + 999) / 1000;

        // Hourglass icon
        int hx = 1;
        int hy = small_text_y + 2;
        it.line(hx, hy, hx + 8, hy);
        it.line(hx, hy + 10, hx + 8, hy + 10);
        it.line(hx + 1, hy + 1, hx + 7, hy + 9);
        it.line(hx + 7, hy + 1, hx + 1, hy + 9);
        it.filled_triangle(hx + 2, hy + 1, hx + 6, hy + 1, hx + 4, hy + 4);

        // Blink while paused
        if (timer_state != 2 || (millis() / 500) % 2 == 0) {
          it.printf(14, small_text_y, id(clockos_font_sm), "%02u:%02u", (unsigned) (left_s / 60), (unsigned) (left_s % 60));
        }
      } else {
        // Show raw sunrise time
        draw_sun(0, small_text_y+2);
        if (id(clockos_sensor_sunrise_time).has_state()) {
          std::string sunrise = id(clockos_sensor_sunrise_time).state.c_str();
          it.printf(14, small_text_y, id(clockos_font_sm), "%s", sunrise.c_str());
        } else {
          it.print(14, small_text_y, id(clockos_font_sm), "--:--");
        }
      }

      // Show temperature & humidity
      it.printf(it.get_width(), small_text_y, id(clockos_font_sm), TextAlign::TOP_RIGHT, "%.1f°C  %.0f%%", id(clockos_ha_temperature).state, id(clockos_ha_humidity).state);