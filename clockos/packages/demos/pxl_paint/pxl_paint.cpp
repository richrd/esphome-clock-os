|-
    // ===== pxl_paint: encoder-friendly pixel painter =====
    //
    // Input model (rotary-encoder devices):
    //   * Rotate       -> acts on the current context
    //   * Single press -> flips between CANVAS and TOOLBAR contexts / selects
    //   * Hold 1 s     -> exit to clock (handled globally in hardware.yaml)
    //
    // A right-edge toolbar lists the tools; the selected one is highlighted.
    // It scrolls when there are more tools than fit, keeping the selection in
    // view (small marks on the divider show hidden tools above/below).
    //   TOOLBAR context: rotate scrolls tools, press selects a drawing tool
    //       (enter CANVAS) or fires an instant action (Life/Sand/Clear/Invert).
    //   CANVAS context:  rotate performs the selected tool, press returns to
    //       the toolbar.
    //
    // Extra inputs, used when the device has them (both always safe to leave in):
    //   * A/B buttons -> A draws, B erases at the cursor while held.
    //   * Joystick    -> free 2D movement in the canvas.
    //
    // All active code reads only globals that exist on every build (knob
    // direction/press, A/B buttons, and the joystick x/y globals, which stay
    // 0.0 when no joystick is fitted). The host-keyboard path further down
    // stays a comment block because clockos_key_* exist only on the SDL host
    // build and would break a device build.

    // ---- Config ----
    const int screen_w  = 128;
    const int screen_h  = 64;
    const int toolbar_w = 10;                    // right-edge tool strip
    const int canvas_w  = screen_w - toolbar_w;  // drawable width (118)
    const int toolbar_row_h  = 9;                        // readable tool-row height
    const int toolbar_visible = screen_h / toolbar_row_h;  // tool rows that fit (7)

    // ---- Tools ----
    enum Tool {
        TOOL_MOVE_X = 0,  // rotate: move cursor left/right
        TOOL_MOVE_Y,      // rotate: move cursor up/down
        TOOL_PEN,         // rotate: move along last axis, drawing pixels
        TOOL_ERASE,       // rotate: move along last axis, erasing pixels
        TOOL_LIFE,        // press: toggle Game of Life
        TOOL_SAND,        // press: toggle falling sand
        TOOL_CLEAR,       // press: clear the canvas
        TOOL_INVERT,      // press: invert the whole canvas
        TOOL_COUNT
    };
    const int LAST_CONTINUOUS_TOOL = TOOL_ERASE;  // tools <= this enter CANVAS
    static const char tool_labels[TOOL_COUNT] = { 'X', 'Y', 'P', 'E', 'L', 'S', 'C', 'I' };
    static const char *tool_names[TOOL_COUNT] = {
        "Move X", "Move Y", "Pen", "Erase", "Life", "Sand", "Clear", "Invert"
    };

    // ---- Persistent state ----
    static int  cursor_x = canvas_w / 2;
    static int  cursor_y = screen_h / 2;
    static int  selected_tool = TOOL_PEN;
    static int  last_move_axis = 0;        // 0 = X, 1 = Y (used by Pen/Erase)
    static bool in_toolbar = true;         // start by choosing a tool
    static bool sim_life_enabled = false;
    static bool sim_sand_enabled = false;
    static int  toolbar_scroll   = 0;      // first tool shown in the strip

    static bool pixels[screen_w * screen_h] = {};
    static bool next_pixels[screen_w * screen_h] = {};

    // rotation acceleration
    static uint32_t last_rot_ms = 0;
    static int rot_streak = 0;

    // Tooltip: shows the selected tool's name when it changes, then hides
    // ~2s after the last interaction.
    static uint32_t tooltip_deadline_ms = 0;
    const uint32_t TOOLTIP_MS = 2000;

    // ---- Helpers ----
    auto paint_at = [&](int px, int py, bool on) {
        if (px < 0 || px >= canvas_w || py < 0 || py >= screen_h) return;
        pixels[py * screen_w + px] = on;
    };

    auto draw_pixels = [&]() {
        for (int py = 0; py < screen_h; ++py) {
            for (int px = 0; px < canvas_w; ++px) {
                if (pixels[py * screen_w + px]) it.draw_pixel_at(px, py, COLOR_ON);
            }
        }
    };

    auto draw_cursor = [&]() {
        const int x = cursor_x, y = cursor_y;
        // Edge indicators (projected onto the canvas borders)
        it.line(0, y, 1, y, COLOR_ON);
        it.line(canvas_w - 2, y, canvas_w - 1, y, COLOR_ON);
        it.line(x, 0, x, 1, COLOR_ON);
        it.line(x, screen_h - 2, x, screen_h - 1, COLOR_ON);
        // Crosshair
        const int off = 3, len = 2;
        it.line(x, y - off, x, y - (off + len), COLOR_ON);
        it.line(x, y + off, x, y + (off + len), COLOR_ON);
        it.line(x - off, y, x - (off + len), y, COLOR_ON);
        it.line(x + off, y, x + (off + len), y, COLOR_ON);
    };

    auto draw_toolbar = [&]() {
        it.line(canvas_w, 0, canvas_w, screen_h - 1, COLOR_ON);  // divider
        const int row_h = toolbar_row_h;
        int last = toolbar_scroll + toolbar_visible;
        if (last > TOOL_COUNT) last = TOOL_COUNT;
        for (int t = toolbar_scroll; t < last; ++t) {
            const int ty = (t - toolbar_scroll) * row_h;        // row's screen position
            const bool sel = (t == selected_tool);
            if (sel) {
                // Filled highlight when the toolbar has focus, outline when the
                // canvas has focus - so you can always tell which context you're in.
                if (in_toolbar) it.filled_rectangle(canvas_w + 1, ty, toolbar_w - 1, row_h, COLOR_ON);
                else            it.rectangle(canvas_w + 1, ty, toolbar_w - 1, row_h, COLOR_ON);
            }
            auto col = (sel && in_toolbar) ? COLOR_OFF : COLOR_ON;
            it.printf(canvas_w + 3, ty - 2, id(clockos_font_xs), col, "%c", tool_labels[t]);
            // Small marker showing an enabled simulation
            if ((t == TOOL_LIFE && sim_life_enabled) || (t == TOOL_SAND && sim_sand_enabled)) {
                it.filled_rectangle(canvas_w + 1, ty + 1, 2, 2, col);
            }
        }
        // Marks on the divider when tools are hidden above / below the window
        if (toolbar_scroll > 0) it.filled_rectangle(canvas_w, 0, 2, 2, COLOR_ON);
        if (last < TOOL_COUNT)  it.filled_rectangle(canvas_w, screen_h - 2, 2, 2, COLOR_ON);
    };

    auto move_cursor_axis = [&](int axis, int amount, int paint_mode) {
        // paint_mode: 0 = none, 1 = draw, 2 = erase. Paints every pixel crossed
        // so fast moves don't leave gaps.
        const int n = (amount < 0) ? -amount : amount;
        const int d = (amount < 0) ? -1 : 1;
        for (int s = 0; s < n; ++s) {
            if (axis == 0) {
                cursor_x += d;
                if (cursor_x < 0) cursor_x = 0;
                if (cursor_x > canvas_w - 1) cursor_x = canvas_w - 1;
            } else {
                cursor_y += d;
                if (cursor_y < 0) cursor_y = 0;
                if (cursor_y > screen_h - 1) cursor_y = screen_h - 1;
            }
            if (paint_mode == 1) paint_at(cursor_x, cursor_y, true);
            else if (paint_mode == 2) paint_at(cursor_x, cursor_y, false);
        }
    };

    auto simulate_game_of_life_step = [&]() {
        for (int y = 0; y < screen_h; ++y) {
            for (int x = 0; x < canvas_w; ++x) {
                int live = 0;
                for (int dy = -1; dy <= 1; ++dy) {
                    for (int dx = -1; dx <= 1; ++dx) {
                        if (dx == 0 && dy == 0) continue;
                        int nx = (x + dx + canvas_w) % canvas_w;
                        int ny = (y + dy + screen_h) % screen_h;
                        if (pixels[ny * screen_w + nx]) live++;
                    }
                }
                int idx = y * screen_w + x;
                next_pixels[idx] = pixels[idx] ? (live == 2 || live == 3) : (live == 3);
            }
        }
        memcpy(pixels, next_pixels, sizeof(pixels));
    };

    auto simulate_falling_sand_step = [&]() {
        memset(next_pixels, 0, sizeof(next_pixels));
        for (int y = 0; y < screen_h; ++y) {
            for (int x = 0; x < canvas_w; ++x) {
                int idx = y * screen_w + x;
                if (!pixels[idx]) continue;
                if (y == screen_h - 1) { next_pixels[idx] = true; continue; }  // rest on floor
                int below = (y + 1) * screen_w + x;
                if (!pixels[below]) {
                    next_pixels[below] = true;
                } else {
                    int dl = (y + 1) * screen_w + ((x - 1 + canvas_w) % canvas_w);
                    int dr = (y + 1) * screen_w + ((x + 1) % canvas_w);
                    if (!pixels[dl])      next_pixels[dl] = true;
                    else if (!pixels[dr]) next_pixels[dr] = true;
                    else                  next_pixels[idx] = true;  // settle in place
                }
            }
        }
        memcpy(pixels, next_pixels, sizeof(pixels));
    };

    // ---- Read inputs (one-shot flags, consume them) ----
    int dir = id(clockos_global_knob_direction);
    id(clockos_global_knob_direction) = 0;

    bool pressed = id(clockos_global_knob_pressed);
    if (pressed) id(clockos_global_knob_pressed) = false;

    uint32_t now = millis();
    int tool_before = selected_tool;

    // A/B buttons (ab_buttons devices only; these globals exist on every build
    // and stay false otherwise, so this is always safe). A = draw while held,
    // B = erase while held - position with the encoder/joystick and paint with
    // the buttons, no need to switch to the Pen/Erase tools.
    if (id(clockos_global_button_a_pressed)) paint_at(cursor_x, cursor_y, true);
    if (id(clockos_global_button_b_pressed)) paint_at(cursor_x, cursor_y, false);

    // ---- Optional: host-keyboard free movement (SDL build only) ----
    // clockos_key_* exist only in main_host.yaml. Uncomment when running the
    // host harness to drive the cursor directly with WASD + i/o/p.
    /*
    if (id(clockos_key_up).state)         cursor_y = std::max(0, cursor_y - 1);
    else if (id(clockos_key_down).state)  cursor_y = std::min(screen_h - 1, cursor_y + 1);
    if (id(clockos_key_left).state)       cursor_x = std::max(0, cursor_x - 1);
    else if (id(clockos_key_right).state) cursor_x = std::min(canvas_w - 1, cursor_x + 1);
    if (id(clockos_key_a).state) paint_at(cursor_x, cursor_y, true);
    if (id(clockos_key_b).state) paint_at(cursor_x, cursor_y, false);
    if (id(clockos_key_c).state) sim_sand_enabled = !sim_sand_enabled;
    */

    // ---- Joystick free 2D movement ----
    // Reads the always-present clockos_global_joystick_* globals (0.0 when no
    // joystick is fitted, so this is safe on every build). joystick.yaml
    // publishes normalized [-1, 1] values and also maps Y-tilt to toolbar
    // scrolling, so we only move the cursor while in the canvas and then clear
    // `dir` (only when actually tilted) so the same tilt doesn't also drive the
    // encoder tool. Flip the jx/jy signs or tweak jspeed/deadzone per hardware.
    if (!in_toolbar) {
        const float deadzone = 0.25f;
        const float jspeed   = 4.0f;
        float jx = id(clockos_global_joystick_x);
        float jy = id(clockos_global_joystick_y);
        float ax = (jx < 0) ? -jx : jx;
        float ay = (jy < 0) ? -jy : jy;
        if (ax > deadzone || ay > deadzone) {
            int pm = (selected_tool == TOOL_PEN) ? 1 : (selected_tool == TOOL_ERASE) ? 2 : 0;
            if (ax > deadzone) move_cursor_axis(0, (int)(-jx * jspeed), pm);
            if (ay > deadzone) move_cursor_axis(1, (int)(-jy * jspeed), pm);
            dir = 0;  // joystick handled movement; don't double-move via knob_direction
        }
    }

    // ---- Rotation acceleration (cursor movement only, not menu nav) ----
    int step = 1;
    if (dir != 0) {
        if (now - last_rot_ms < 150) { if (rot_streak < 15) rot_streak++; }
        else rot_streak = 0;
        last_rot_ms = now;
        step = 1 + rot_streak / 3;
        if (step > 6) step = 6;
    }
    const int sdir = (dir > 0) ? 1 : -1;

    // ---- Encoder interaction ----
    if (in_toolbar) {
        if (dir != 0) {
            selected_tool += sdir;
            if (selected_tool < 0) selected_tool = TOOL_COUNT - 1;
            if (selected_tool >= TOOL_COUNT) selected_tool = 0;
        }
        if (pressed) {
            if (selected_tool <= LAST_CONTINUOUS_TOOL) {
                in_toolbar = false;  // enter the canvas to use this tool
                if (selected_tool == TOOL_PEN)   paint_at(cursor_x, cursor_y, true);
                if (selected_tool == TOOL_ERASE) paint_at(cursor_x, cursor_y, false);
            } else if (selected_tool == TOOL_LIFE) {
                sim_life_enabled = !sim_life_enabled;
            } else if (selected_tool == TOOL_SAND) {
                sim_sand_enabled = !sim_sand_enabled;
            } else if (selected_tool == TOOL_CLEAR) {
                memset(pixels, 0, sizeof(pixels));
                memset(next_pixels, 0, sizeof(next_pixels));
            } else if (selected_tool == TOOL_INVERT) {
                for (int py = 0; py < screen_h; ++py)
                    for (int px = 0; px < canvas_w; ++px) {
                        int idx = py * screen_w + px;
                        pixels[idx] = !pixels[idx];
                    }
            }
        }
    } else {  // CANVAS context
        if (pressed) {
            in_toolbar = true;  // back to the toolbar
        } else if (dir != 0) {
            switch (selected_tool) {
                case TOOL_MOVE_X: move_cursor_axis(0, step * sdir, 0); last_move_axis = 0; break;
                case TOOL_MOVE_Y: move_cursor_axis(1, step * sdir, 0); last_move_axis = 1; break;
                case TOOL_PEN:    move_cursor_axis(last_move_axis, step * sdir, 1); break;
                case TOOL_ERASE:  move_cursor_axis(last_move_axis, step * sdir, 2); break;
            }
        }
    }

    // ---- Tooltip timer ----
    // Show the tool name when the selection changes, and keep it up until ~2s
    // after the last interaction.
    bool interacted = (dir != 0) || pressed;
    if (selected_tool != tool_before) {
        tooltip_deadline_ms = now + TOOLTIP_MS;
    } else if (interacted && now < tooltip_deadline_ms) {
        tooltip_deadline_ms = now + TOOLTIP_MS;
    }
    bool show_tooltip = (now < tooltip_deadline_ms);

    // ---- Toolbar scrolling ----
    // Keep the selected tool in view; the strip scrolls only when there are
    // more tools than fit at a readable row height.
    if (TOOL_COUNT <= toolbar_visible) {
        toolbar_scroll = 0;
    } else {
        if (selected_tool < toolbar_scroll)
            toolbar_scroll = selected_tool;
        else if (selected_tool >= toolbar_scroll + toolbar_visible)
            toolbar_scroll = selected_tool - toolbar_visible + 1;
        if (toolbar_scroll < 0) toolbar_scroll = 0;
        if (toolbar_scroll > TOOL_COUNT - toolbar_visible)
            toolbar_scroll = TOOL_COUNT - toolbar_visible;
    }

    // ---- Simulations ----
    if (sim_sand_enabled) simulate_falling_sand_step();
    if (sim_life_enabled) simulate_game_of_life_step();

    // ---- Render ----
    draw_pixels();
    draw_cursor();
    draw_toolbar();

    if (show_tooltip) {
        const char *name = tool_names[selected_tool];
        const int th = 11;
        int tw = (int) strlen(name) * 6 + 5;
        int bx = canvas_w - tw;                         // right edge meets the divider
        int by = (selected_tool - toolbar_scroll) * toolbar_row_h;
        if (by + th > screen_h) by = screen_h - th;
        if (bx < 0) bx = 0;
        it.filled_rectangle(bx, by, tw, th, COLOR_OFF); // clear behind the label
        it.rectangle(bx, by, tw, th, COLOR_ON);         // border
        it.printf(bx + 3, by - 1, id(clockos_font_xs), COLOR_ON, "%s", name);
    }
