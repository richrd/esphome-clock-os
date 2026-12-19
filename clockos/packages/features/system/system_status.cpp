|-
    // ===== System > Status =====
    // One row per data point. When the rows don't all fit, turning the knob
    // scrolls the list (holding the knob for 1 s exits to the clock, handled globally).

    if (id(clockos_menu_main).is_active())
    {
        return;
    }

    // Config
    int screen_h = it.get_height();
    const int line_height = 10;

    // ---- Build the rows into stack buffers (no per-frame heap allocation) ----
    // Only drawn while the user is on this page, so rebuilding every frame is
    // fine. Order: identity, network, time/uptime, memory & thermal.
    char rows[20][56];
    int n = 0;

    // --- Identity ---
    snprintf(rows[n++], sizeof(rows[0]), "Name: %s", App.get_name().c_str());
    snprintf(rows[n++], sizeof(rows[0]), "FW: %s", id(clockos_esphome_version).state.c_str());
    snprintf(rows[n++], sizeof(rows[0]), "Build: %s %s", __DATE__, __TIME__);

    const char *reset_str;
    switch (esp_reset_reason()) {
        case ESP_RST_POWERON:   reset_str = "power-on";   break;
        case ESP_RST_SW:        reset_str = "software";   break;
        case ESP_RST_PANIC:     reset_str = "panic";      break;
        case ESP_RST_INT_WDT:   reset_str = "int wdt";    break;
        case ESP_RST_TASK_WDT:  reset_str = "task wdt";   break;
        case ESP_RST_WDT:       reset_str = "other wdt";  break;
        case ESP_RST_BROWNOUT:  reset_str = "brownout";   break;
        case ESP_RST_DEEPSLEEP: reset_str = "deep sleep"; break;
        case ESP_RST_EXT:       reset_str = "external";   break;
        default:                reset_str = "unknown";    break;
    }
    snprintf(rows[n++], sizeof(rows[0]), "Reset: %s", reset_str);

    // --- Network ---
    snprintf(rows[n++], sizeof(rows[0]), "IP: %s", id(clockos_ip_address).state.c_str());
    if (id(clockos_wifi_ssid).has_state())
        snprintf(rows[n++], sizeof(rows[0]), "SSID: %s", id(clockos_wifi_ssid).state.c_str());
    if (id(clockos_wifi_bssid).has_state())
        snprintf(rows[n++], sizeof(rows[0]), "BSSID: %s", id(clockos_wifi_bssid).state.c_str());
    if (id(clockos_sensor_wifi_rssi).has_state()) {
        float rssi = id(clockos_sensor_wifi_rssi).state;
        int quality = (rssi <= -100) ? 0 : (rssi >= -50) ? 100 : (int)(2 * (rssi + 100));
        snprintf(rows[n++], sizeof(rows[0]), "WiFi: %.0f dBm (%d%%)", rssi, quality);
    }
    if (id(clockos_wifi_mac).has_state())
        snprintf(rows[n++], sizeof(rows[0]), "MAC: %s", id(clockos_wifi_mac).state.c_str());

    // --- Time & uptime ---
    snprintf(rows[n++], sizeof(rows[0]), "Time: %s",
             id(clockos_time_sntp).now().is_valid() ? "synced" : "waiting");
    if (id(clockos_sensor_uptime).has_state()) {
        uint32_t secs = (uint32_t)id(clockos_sensor_uptime).state;
        snprintf(rows[n++], sizeof(rows[0]), "Uptime: %dh %02dm",
                 (int)(secs / 3600), (int)((secs % 3600) / 60));
    }

    // --- Memory & thermal ---
    if (id(clockos_sensor_free_memory).has_state())
        snprintf(rows[n++], sizeof(rows[0]), "Free Mem: %d B",
                 (int)id(clockos_sensor_free_memory).state);
    snprintf(rows[n++], sizeof(rows[0]), "Min Mem: %u B",
             (unsigned)heap_caps_get_minimum_free_size(MALLOC_CAP_8BIT));
    snprintf(rows[n++], sizeof(rows[0]), "Max Blk: %u B",
             (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_8BIT));
    size_t psram_free = heap_caps_get_free_size(MALLOC_CAP_SPIRAM);
    if (psram_free > 0)  // only present on chips with PSRAM
        snprintf(rows[n++], sizeof(rows[0]), "PSRAM: %u KB free", (unsigned)(psram_free / 1024));
    if (id(clockos_sensor_internal_temp).has_state())
        snprintf(rows[n++], sizeof(rows[0]), "Temp: %.1f C", id(clockos_sensor_internal_temp).state);

    // ---- Knob scrolling ----
    // clockos_global_knob_direction is +/-1 per update cycle (set by the knob
    // events, consumed here). One detent moves the list by one row.
    const int total_height = n * line_height;
    const int max_scroll_y = std::max(0, total_height - screen_h);

    static int scroll_y = 0;
    int knob_direction = id(clockos_global_knob_direction);
    if (knob_direction > 0)      scroll_y += line_height;  // turn down the list
    else if (knob_direction < 0) scroll_y -= line_height;  // turn back up
    id(clockos_global_knob_direction) = 0;

    if (scroll_y < 0) scroll_y = 0;
    if (scroll_y > max_scroll_y) scroll_y = max_scroll_y;

    // ---- Draw ----
    it.fill(COLOR_OFF);
    int y = -scroll_y;
    for (int i = 0; i < n; ++i) {
        if (y + line_height > 0 && y < screen_h) {
            it.print(0, y, id(clockos_font_xs), rows[i]);
        }
        y += line_height;
    }
