|-
    // ===== Tools > Calc: a small expression calculator =====
    //
    // Input model (rotary encoder):
    //   * Rotate       -> cycle focus across the input field and the buttons
    //   * Single press -> activate the focused button, or focus the input field
    //   * Double-click -> exit to the clock (handled globally in hardware.yaml)
    //
    // When the input field is focused, rotate moves the text caret and a press
    // leaves the field. "=" evaluates the expression and replaces the input
    // with the result, so the answer can feed the next calculation.
    //
    // Supported input: digits 0-9, '.', operators + - * /, and parentheses.

    if (id(clockos_menu_main).is_active()) {
        return;
    }

    // ---- Layout ----
    const int screen_w = it.get_width();
    const int screen_h = it.get_height();
    const int box_h     = 15;                // input row height
    const int grid_top  = box_h + 1;         // grid starts just below the row
    const int GRID_COLS = 5;
    const int BTN_COUNT = 20;
    const int GRID_ROWS = BTN_COUNT / GRID_COLS;
    const int cell_w = screen_w / GRID_COLS;              // 25
    const int cell_h = (screen_h - grid_top) / GRID_ROWS; // 12
    const int char_w = 7;                    // fixed cell width for the input grid

    static const char *buttons[BTN_COUNT] = {
        "7", "8", "9", "/", "C",
        "4", "5", "6", "*", "(",
        "1", "2", "3", "-", ")",
        "0", ".", "=", "+", "<",
    };

    // ---- State ----
    static char expr[64] = "";
    static int  expr_len = 0;
    static int  cursor   = 0;      // caret position within expr (0..expr_len)
    static int  focus    = 1;      // 0 = input field, 1..BTN_COUNT = buttons
    static bool editing  = false;  // input field focused (caret-move mode)
    static bool is_error = false;  // last '=' failed
    static int  hscroll  = 0;      // horizontal scroll of the input, in chars

    // ---- Tiny recursive-descent evaluator (+ - * /, parens, unary +/-) ----
    struct Eval {
        const char *s;
        bool err = false;
        void skip() { while (*s == ' ') s++; }
        double expression() {
            double v = term();
            skip();
            while (*s == '+' || *s == '-') {
                char op = *s++;
                double r = term();
                if (op == '+') v += r; else v -= r;
                skip();
            }
            return v;
        }
        double term() {
            double v = factor();
            skip();
            while (*s == '*' || *s == '/') {
                char op = *s++;
                double r = factor();
                if (op == '*') { v *= r; }
                else { if (r == 0) { err = true; return 0; } v /= r; }
                skip();
            }
            return v;
        }
        double factor() {
            skip();
            if (*s == '+') { s++; return factor(); }
            if (*s == '-') { s++; return -factor(); }
            if (*s == '(') {
                s++;
                double v = expression();
                skip();
                if (*s == ')') s++; else err = true;
                return v;
            }
            if ((*s >= '0' && *s <= '9') || *s == '.') {
                char *end;
                double v = strtod(s, &end);
                if (end == s) { err = true; return 0; }
                s = end;
                return v;
            }
            err = true;
            return 0;
        }
    };

    // ---- Edit helpers ----
    auto insert_char = [&](char c) {
        if (expr_len >= (int)sizeof(expr) - 1) return;
        memmove(&expr[cursor + 1], &expr[cursor], expr_len - cursor + 1);
        expr[cursor] = c;
        expr_len++;
        cursor++;
    };
    auto backspace = [&]() {
        if (cursor <= 0) return;
        memmove(&expr[cursor - 1], &expr[cursor], expr_len - cursor + 1);
        expr_len--;
        cursor--;
    };
    auto clear_all = [&]() { expr_len = 0; cursor = 0; expr[0] = '\0'; };
    auto evaluate = [&]() {
        Eval ev;
        ev.s = expr;
        double r = ev.expression();
        ev.skip();
        if (ev.err || *ev.s != '\0' || !std::isfinite(r)) {
            is_error = true;
            return;
        }
        snprintf(expr, sizeof(expr), "%.10g", r);
        expr_len = (int)strlen(expr);
        cursor = expr_len;
    };

    // ---- Input ----
    int dir = id(clockos_global_knob_direction);
    id(clockos_global_knob_direction) = 0;
    bool pressed = id(clockos_global_knob_pressed);
    if (pressed) id(clockos_global_knob_pressed) = false;

    const int step = (dir > 0) ? 1 : -1;

    if (editing) {
        if (dir != 0) {
            cursor += step;
            if (cursor < 0) cursor = 0;
            if (cursor > expr_len) cursor = expr_len;
        }
        if (pressed) editing = false;          // leave the field
    } else {
        if (dir != 0) {
            focus += step;
            const int targets = BTN_COUNT + 1; // input field + buttons
            if (focus < 0) focus = targets - 1;
            if (focus >= targets) focus = 0;
        }
        if (pressed) {
            if (focus == 0) {
                editing = true;                // focus the input field
            } else {
                is_error = false;              // any button clears a stale error
                const char *lbl = buttons[focus - 1];
                if (lbl[0] == 'C')      clear_all();
                else if (lbl[0] == '<') backspace();
                else if (lbl[0] == '=') evaluate();
                else                    insert_char(lbl[0]);
            }
        }
    }

    // ---- Render ----
    it.fill(COLOR_OFF);

    // Input row
    const int pad = 3;
    const int vis_chars = (screen_w - 2 * pad) / char_w;
    if (cursor < hscroll) hscroll = cursor;
    if (cursor >= hscroll + vis_chars) hscroll = cursor - vis_chars + 1;
    if (hscroll < 0) hscroll = 0;

    it.rectangle(0, 0, screen_w, box_h);

    // Draw each glyph on a fixed char_w grid so the caret always lines up with
    // the text, rather than trusting the font's natural advance.
    for (int i = hscroll; i < expr_len && i < hscroll + vis_chars; ++i) {
        char ch[2] = { expr[i], '\0' };
        it.print(pad + (i - hscroll) * char_w, 2, id(clockos_font_xxs), ch);
    }

    if (editing || focus == 0) {
        it.rectangle(1, 1, screen_w - 2, box_h - 2);   // input field has focus
    }
    // Caret: always visible so the insertion point is clear.
    int cx = pad + (cursor - hscroll) * char_w;
    it.line(cx, 2, cx, box_h - 3);
    if (is_error) {
        it.print(screen_w - char_w - 1, 2, id(clockos_font_xxs), "!");
    }

    // Button grid
    for (int i = 0; i < BTN_COUNT; ++i) {
        int r = i / GRID_COLS;
        int c = i % GRID_COLS;
        int x = c * cell_w;
        int y = grid_top + r * cell_h;
        bool sel = (!editing && focus == i + 1);
        if (sel) it.filled_rectangle(x, y, cell_w, cell_h, COLOR_ON);
        auto tc = sel ? COLOR_OFF : COLOR_ON;
        int tx = x + (cell_w - char_w) / 2;
        int ty = y - 1;
        it.printf(tx, ty, id(clockos_font_xxs), tc, "%s", buttons[i]);
    }
