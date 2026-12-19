#pragma once
// Joystick calibration: the active calibration, its flash storage, the
// normalization used by joystick.yaml, and the on-device calibration
// procedure (Settings > Joystick > Calibrate, page joystick_calibration.cpp).
//
// The clockos_joystick_* substitutions are the defaults. A calibration saved
// on the device replaces them until it is reset.

#include <algorithm>
#include <cmath>
#include <cstdint>

#ifndef CLOCKOS_JOYSTICK_CAL_NO_ESPHOME
#include "esphome/core/preferences.h"
#endif

namespace clockos_joystick {

struct Axis {
    float min;
    float center;
    float max;
    bool invert;
};

struct Calibration {
    Axis x;
    Axis y;
};

// ----------------------------------------------------------------------------
// Normalization: raw voltage -> [-1, 1]. Each side of center is scaled
// separately (sticks are rarely symmetric), then clamped, then the dead zone
// is applied and the remaining range rescaled, then the direction fixed.
inline float normalize(float raw, const Axis &a, float deadzone) {
    if (std::isnan(raw) || a.center <= a.min || a.max <= a.center) {
        return 0.0f;
    }
    float v = (raw < a.center) ? (raw - a.center) / (a.center - a.min)
                               : (raw - a.center) / (a.max - a.center);
    v = std::max(-1.0f, std::min(1.0f, v));
    const float mag = std::fabs(v);
    v = (mag <= deadzone) ? 0.0f : std::copysign((mag - deadzone) / (1.0f - deadzone), v);
    return a.invert ? -v : v;
}

// ----------------------------------------------------------------------------
// Active calibration and storage
struct State {
    Calibration defaults{};
    Calibration active{};
    float deadzone = 0.05f;
    bool initialized = false;
    bool saved = false;  // true when active comes from a saved calibration
};

inline State &state() {
    static State s;
    return s;
}

inline const Calibration &active() { return state().active; }
inline float deadzone() { return state().deadzone; }
inline bool is_saved() { return state().saved; }

inline float normalize_x(float raw) {
    return state().initialized ? normalize(raw, state().active.x, state().deadzone) : 0.0f;
}
inline float normalize_y(float raw) {
    return state().initialized ? normalize(raw, state().active.y, state().deadzone) : 0.0f;
}

#ifndef CLOCKOS_JOYSTICK_CAL_NO_ESPHOME
// Flash record. Bump the version if Calibration's layout changes, so an old
// record is ignored rather than misread.
struct Stored {
    uint32_t version;
    Calibration cal;
};
static const uint32_t STORED_VERSION = 1;
static const uint32_t PREFERENCE_KEY = 0x4A535443;  // "JSTC"

inline esphome::ESPPreferenceObject &preference() {
    static esphome::ESPPreferenceObject pref =
        esphome::global_preferences->make_preference<Stored>(PREFERENCE_KEY, true);
    return pref;
}

// Called once at boot (joystick.yaml on_boot) with the substitution values.
inline void init(const Calibration &defaults, float deadzone) {
    State &s = state();
    s.defaults = defaults;
    s.deadzone = deadzone;
    Stored stored{};
    if (preference().load(&stored) && stored.version == STORED_VERSION) {
        s.active = stored.cal;
        s.saved = true;
    } else {
        s.active = defaults;
        s.saved = false;
    }
    s.initialized = true;
}

// Save to flash right away (not at the next periodic flash write), so
// powering off just after calibrating doesn't lose it.
inline void save(const Calibration &cal) {
    Stored stored{STORED_VERSION, cal};
    preference().save(&stored);
    esphome::global_preferences->sync();
    state().active = cal;
    state().saved = true;
}

// Forget the saved calibration and go back to the substitution defaults.
inline void reset() {
    Stored stored{0, state().defaults};
    preference().save(&stored);
    esphome::global_preferences->sync();
    state().active = state().defaults;
    state().saved = false;
}
#endif

// ----------------------------------------------------------------------------
// Calibration procedure. Pure logic, fed one sample per frame, so it can be
// tested off-device. The page draws from it and handles input.
namespace procedure {

// Readings above this are the ADC saturating (it reports a bogus high value,
// e.g. 5 V, once the input passes its ~3.1 V range); no real reading can
// exceed the 3.3 V supply.
static const float SATURATED_V = 3.35f;
static const uint32_t CENTER_SAMPLE_MS = 1500;
static const float CENTER_MAX_SPREAD_V = 0.10f;
static const float PUSH_MIN_V = 0.5f;    // how far a push must move from center
static const uint32_t PUSH_HOLD_MS = 500;
static const float RELEASED_V = 0.25f;   // back within this of center = released
static const float MIN_SIDE_V = 0.3f;    // each side of center must span this
static const float EDGE_MARGIN_V = 0.05f;  // pulled in from the extremes seen

enum class Step {
    INTRO,       // let go, press to start
    CENTER,      // sampling the resting position
    PUSH_RIGHT,  // waiting for a held push right
    PUSH_UP,     // waiting for a held push up
    CIRCLE,      // recording the range, press to finish
    REVIEW,      // press to save
    ERROR,       // press to start again
};

enum class Error {
    NONE,
    NOT_STILL,     // the stick moved while sampling the center
    WRONG_AXIS,    // the push moved the other axis: X/Y swapped?
    RANGE_TOO_SMALL,
};

struct Procedure {
    Step step = Step::INTRO;
    Error error = Error::NONE;
    Calibration result{};

    // Center sampling
    uint32_t center_start_ms = 0;
    float cx_sum = 0, cy_sum = 0;
    int c_count = 0;
    float cx_lo = 0, cx_hi = 0, cy_lo = 0, cy_hi = 0;

    // Push detection
    int push_axis = -1;  // 0 = X, 1 = Y, -1 = none
    int push_sign = 0;
    uint32_t push_since_ms = 0;
    bool push_done = false;  // push recorded, waiting for release

    // Range
    float x_lo = 0, x_hi = 0, y_lo = 0, y_hi = 0;

    void restart() { *this = Procedure(); }

    void fail(Error e) {
        error = e;
        step = Step::ERROR;
    }

    void start_center(uint32_t now) {
        step = Step::CENTER;
        center_start_ms = now;
        cx_sum = cy_sum = 0;
        c_count = 0;
    }

    float center_progress(uint32_t now) const {
        return std::min(1.0f, (float) (now - center_start_ms) / CENTER_SAMPLE_MS);
    }

    // Short press (released before the hold-to-exit time)
    void press(uint32_t now) {
        switch (step) {
            case Step::INTRO:
            case Step::ERROR:
                restart();
                start_center(now);
                break;
            case Step::CIRCLE:
                finish_range();
                break;
            default:
                break;  // CENTER/PUSH_* advance on their own; REVIEW saves (page)
        }
    }

    // One reading per frame. NaN readings are skipped.
    void sample(float rx, float ry, uint32_t now) {
        if (std::isnan(rx) || std::isnan(ry)) {
            return;
        }
        switch (step) {
            case Step::CENTER:
                sample_center(rx, ry, now);
                break;
            case Step::PUSH_RIGHT:
            case Step::PUSH_UP:
                sample_push(rx, ry, now);
                break;
            case Step::CIRCLE:
                if (rx <= SATURATED_V) {
                    x_lo = std::min(x_lo, rx);
                    x_hi = std::max(x_hi, rx);
                }
                if (ry <= SATURATED_V) {
                    y_lo = std::min(y_lo, ry);
                    y_hi = std::max(y_hi, ry);
                }
                break;
            default:
                break;
        }
    }

    void sample_center(float rx, float ry, uint32_t now) {
        if (c_count == 0) {
            cx_lo = cx_hi = rx;
            cy_lo = cy_hi = ry;
        }
        cx_lo = std::min(cx_lo, rx);
        cx_hi = std::max(cx_hi, rx);
        cy_lo = std::min(cy_lo, ry);
        cy_hi = std::max(cy_hi, ry);
        cx_sum += rx;
        cy_sum += ry;
        c_count++;
        if (cx_hi - cx_lo > CENTER_MAX_SPREAD_V || cy_hi - cy_lo > CENTER_MAX_SPREAD_V) {
            fail(Error::NOT_STILL);
            return;
        }
        if (now - center_start_ms >= CENTER_SAMPLE_MS) {
            result.x.center = cx_sum / c_count;
            result.y.center = cy_sum / c_count;
            x_lo = x_hi = result.x.center;
            y_lo = y_hi = result.y.center;
            step = Step::PUSH_RIGHT;
            push_axis = -1;
            push_done = false;
        }
    }

    void sample_push(float rx, float ry, uint32_t now) {
        const float dx = rx - result.x.center;
        const float dy = ry - result.y.center;
        // Saturated readings still show the direction, so they count here.
        if (push_done) {
            if (std::fabs(dx) < RELEASED_V && std::fabs(dy) < RELEASED_V) {
                push_done = false;
                push_axis = -1;
                if (step == Step::PUSH_RIGHT) {
                    step = Step::PUSH_UP;
                } else {
                    step = Step::CIRCLE;
                }
            }
            return;
        }
        int axis = -1;
        int sign = 0;
        if (std::fabs(dx) >= PUSH_MIN_V && std::fabs(dx) > 2 * std::fabs(dy)) {
            axis = 0;
            sign = dx > 0 ? 1 : -1;
        } else if (std::fabs(dy) >= PUSH_MIN_V && std::fabs(dy) > 2 * std::fabs(dx)) {
            axis = 1;
            sign = dy > 0 ? 1 : -1;
        }
        if (axis != push_axis || sign != push_sign) {
            push_axis = axis;
            push_sign = sign;
            push_since_ms = now;
            return;
        }
        if (axis == -1 || now - push_since_ms < PUSH_HOLD_MS) {
            return;
        }
        const int expected = (step == Step::PUSH_RIGHT) ? 0 : 1;
        if (axis != expected) {
            fail(Error::WRONG_AXIS);
            return;
        }
        // Right and up must come out positive; normalize() maps readings
        // above center to positive, so a falling voltage means inverted.
        if (axis == 0) {
            result.x.invert = sign < 0;
        } else {
            result.y.invert = sign < 0;
        }
        push_done = true;
    }

    void finish_range() {
        result.x.min = x_lo + EDGE_MARGIN_V;
        result.x.max = x_hi - EDGE_MARGIN_V;
        result.y.min = y_lo + EDGE_MARGIN_V;
        result.y.max = y_hi - EDGE_MARGIN_V;
        const Axis *axes[] = {&result.x, &result.y};
        for (const Axis *a : axes) {
            if (a->center - a->min < MIN_SIDE_V || a->max - a->center < MIN_SIDE_V) {
                fail(Error::RANGE_TOO_SMALL);
                return;
            }
        }
        step = Step::REVIEW;
    }
};

inline Procedure &current() {
    static Procedure p;
    return p;
}

}  // namespace procedure
}  // namespace clockos_joystick
