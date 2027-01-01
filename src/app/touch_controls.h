#pragma once
// On-screen multi-touch GBA controls for Android with a dynamic floating joystick.
// Touching anywhere in the left movement zone places the joystick base under your thumb and moves
// the knob smoothly as you drag (8-way with deadzone). All buttons sit comfortably in the side
// margins so the 3:2 game view stays unobstructed.
#include <SDL3/SDL.h>
#include <imgui.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <functional>
#include <unordered_map>

#include "app/theme.h"

namespace metrofuse::touch {

// GBA KEYINPUT bit order (1 = pressed).
inline constexpr std::uint16_t kA = 1u << 0;
inline constexpr std::uint16_t kB = 1u << 1;
inline constexpr std::uint16_t kSelect = 1u << 2;
inline constexpr std::uint16_t kStart = 1u << 3;
inline constexpr std::uint16_t kRight = 1u << 4;
inline constexpr std::uint16_t kLeft = 1u << 5;
inline constexpr std::uint16_t kUp = 1u << 6;
inline constexpr std::uint16_t kDown = 1u << 7;
inline constexpr std::uint16_t kR = 1u << 8;
inline constexpr std::uint16_t kL = 1u << 9;

struct Settings {
    float scale = 1.0f;         // 0.70 .. 1.40
    float opacity = 0.35f;      // 0.15 .. 0.85
    bool quick_buttons = true;  // G / C / >>
    bool haptics = true;
};

class Controls {
public:
    void set_settings(const Settings& s) {
        cfg_.scale = std::clamp(s.scale, 0.7f, 1.4f);
        cfg_.opacity = std::clamp(s.opacity, 0.15f, 0.85f);
        cfg_.quick_buttons = s.quick_buttons;
        cfg_.haptics = s.haptics;
    }

    void set_haptic_callback(std::function<void()> cb) { haptic_cb_ = std::move(cb); }

    void clear() {
        fingers_.clear();
        joy_finger_ = 0;
        joy_active_ = false;
        joy_origin_n_ = Point{0.0f, 0.0f};
        joy_knob_n_ = Point{0.0f, 0.0f};
        mask_ = 0;
        menu_held_ = ff_held_ = qs_held_ = ql_held_ = false;
        menu_pressed_ = qs_pressed_ = ql_pressed_ = false;
    }

    bool handle_event(const SDL_Event& e, float view_w, float view_h) {
        if (view_w <= 0.0f || view_h <= 0.0f) return false;
        const Layout L = layout(view_w, view_h, cfg_.scale);

        switch (e.type) {
            case SDL_EVENT_FINGER_DOWN: {
                const SDL_FingerID id = e.tfinger.fingerID;
                const float px = e.tfinger.x * view_w;
                const float py = e.tfinger.y * view_h;
                fingers_[id] = Point{e.tfinger.x, e.tfinger.y};

                // Claim dynamic joystick if this finger hits the left movement zone
                // and didn't land on L, SELECT, MENÚ, or another button.
                const bool on_left_btn = in_pill(px, py, L.btn_l, L.shoulder_half) ||
                                         in_pill(px, py, L.btn_select, L.sys_half) ||
                                         in_pill(px, py, L.btn_menu, L.menu_half);
                if (!joy_active_ && !on_left_btn && px < view_w * 0.44f && py > view_h * 0.24f) {
                    joy_active_ = true;
                    joy_finger_ = id;
                    joy_origin_n_ = Point{e.tfinger.x, e.tfinger.y};
                    joy_knob_n_ = Point{e.tfinger.x, e.tfinger.y};
                }

                const std::uint16_t prev_mask = mask_;
                const bool was_menu = menu_held_, was_ff = ff_held_, was_qs = qs_held_, was_ql = ql_held_;
                recompute(view_w, view_h);
                const bool new_btn = ((mask_ & ~prev_mask) != 0) ||
                                     (menu_held_ && !was_menu) ||
                                     (ff_held_ && !was_ff) ||
                                     (qs_held_ && !was_qs) ||
                                     (ql_held_ && !was_ql);
                if (new_btn && cfg_.haptics && haptic_cb_) haptic_cb_();
                if (menu_held_ && !was_menu) menu_pressed_ = true;
                if (qs_held_ && !was_qs) qs_pressed_ = true;
                if (ql_held_ && !was_ql) ql_pressed_ = true;
                return true;
            }
            case SDL_EVENT_FINGER_MOTION: {
                const SDL_FingerID id = e.tfinger.fingerID;
                fingers_[id] = Point{e.tfinger.x, e.tfinger.y};
                if (joy_active_ && id == joy_finger_) {
                    const float px = e.tfinger.x * view_w;
                    const float py = e.tfinger.y * view_h;
                    const float ox = joy_origin_n_.x * view_w;
                    const float oy = joy_origin_n_.y * view_h;
                    const float dx = px - ox;
                    const float dy = py - oy;
                    const float dist = std::sqrt(dx * dx + dy * dy);
                    const float max_r = L.joy_r;
                    if (dist > max_r && dist > 0.001f) {
                        // Gentle follow when dragged far past the edge so direction changes stay instant.
                        const float k = max_r / dist;
                        joy_knob_n_ = Point{e.tfinger.x, e.tfinger.y};
                        joy_origin_n_ = Point{(px - dx * k) / view_w, (py - dy * k) / view_h};
                    } else {
                        joy_knob_n_ = Point{e.tfinger.x, e.tfinger.y};
                    }
                }
                const std::uint16_t prev_mask = mask_;
                recompute(view_w, view_h);
                if ((mask_ & ~prev_mask) != 0 && cfg_.haptics && haptic_cb_) haptic_cb_();
                return true;
            }
            case SDL_EVENT_FINGER_UP: {
                const SDL_FingerID id = e.tfinger.fingerID;
                fingers_.erase(id);
                if (joy_active_ && id == joy_finger_) {
                    joy_active_ = false;
                    joy_finger_ = 0;
                }
                recompute(view_w, view_h);
                return true;
            }
            default:
                return false;
        }
    }

    std::uint16_t keys() const { return mask_; }
    bool ff_held() const { return ff_held_; }

    bool take_menu_press() {
        const bool p = menu_pressed_;
        menu_pressed_ = false;
        return p;
    }
    bool take_quick_save() {
        const bool p = qs_pressed_;
        qs_pressed_ = false;
        return p;
    }
    bool take_quick_load() {
        const bool p = ql_pressed_;
        ql_pressed_ = false;
        return p;
    }

    void draw(ImVec2 ds) const {
        if (ds.x <= 0.0f || ds.y <= 0.0f) return;
        const auto& c = theme::palette();
        ImDrawList* dl = ImGui::GetForegroundDrawList();
        const Layout L = layout(ds.x, ds.y, cfg_.scale);
        const float base_a = cfg_.opacity;
        const float active_a = std::min(0.85f, base_a + 0.32f);

        auto draw_circle = [&](ImVec2 center, float r, const char* label, bool active) {
            dl->AddCircleFilled(center, r, theme::u32(active ? c.accent : c.card, active ? active_a : base_a * 0.78f), 32);
            dl->AddCircle(center, r, theme::u32(active ? c.accent_hover : c.ink, active ? 0.92f : base_a + 0.14f), 32, 2.0f);
            if (label) {
                ImFont* f = theme::font_button();
                const float fs = r * 0.68f;
                const ImVec2 ts = f ? f->CalcTextSizeA(fs, 1000.0f, 0.0f, label) : ImGui::CalcTextSize(label);
                if (f)
                    dl->AddText(f, fs, ImVec2(center.x - ts.x * 0.5f, center.y - ts.y * 0.5f),
                                theme::u32(active ? c.on_accent : c.ink, active ? 0.95f : std::min(0.92f, base_a + 0.45f)), label);
            }
        };

        auto draw_pill = [&](ImVec2 center, ImVec2 half, const char* label, bool active) {
            const ImVec2 p0(center.x - half.x, center.y - half.y);
            const ImVec2 p1(center.x + half.x, center.y + half.y);
            const float round = half.y;
            dl->AddRectFilled(p0, p1, theme::u32(active ? c.accent : c.card, active ? active_a : base_a * 0.78f), round);
            dl->AddRect(p0, p1, theme::u32(active ? c.accent_hover : c.ink, active ? 0.92f : base_a + 0.14f), round, 0, 2.0f);
            if (label) {
                ImFont* f = theme::font_small();
                const float fs = half.y * 0.95f;
                const ImVec2 ts = f ? f->CalcTextSizeA(fs, 1000.0f, 0.0f, label) : ImGui::CalcTextSize(label);
                if (f)
                    dl->AddText(f, fs, ImVec2(center.x - ts.x * 0.5f, center.y - ts.y * 0.5f),
                                theme::u32(active ? c.on_accent : c.ink, active ? 0.95f : std::min(0.92f, base_a + 0.45f)), label);
            }
        };

        // Dynamic floating joystick (resting subtly in lower-left, snapping to exact finger position).
        const ImVec2 j_base = joy_active_ ? ImVec2(joy_origin_n_.x * ds.x, joy_origin_n_.y * ds.y) : L.joy_rest;
        const ImVec2 j_knob = joy_active_ ? ImVec2(joy_knob_n_.x * ds.x, joy_knob_n_.y * ds.y) : L.joy_rest;
        const float j_alpha = joy_active_ ? std::min(0.85f, base_a + 0.18f) : base_a * 0.65f;
        dl->AddCircleFilled(j_base, L.joy_r, theme::u32(c.card, j_alpha * 0.62f), 40);
        dl->AddCircle(j_base, L.joy_r, theme::u32(joy_active_ ? c.accent : c.ink, j_alpha + 0.12f), 40, 2.0f);
        // Subtle directional tick marks on the ring
        for (int i = 0; i < 4; ++i) {
            const float ang = float(i) * 1.5707963f;
            const ImVec2 a(j_base.x + std::cos(ang) * L.joy_r * 0.72f, j_base.y + std::sin(ang) * L.joy_r * 0.72f);
            const ImVec2 b(j_base.x + std::cos(ang) * L.joy_r * 0.90f, j_base.y + std::sin(ang) * L.joy_r * 0.90f);
            dl->AddLine(a, b, theme::u32(c.ink, j_alpha * 0.8f), 2.0f);
        }
        const float knob_r = L.joy_r * 0.42f;
        dl->AddCircleFilled(j_knob, knob_r, theme::u32(joy_active_ ? c.accent : c.raised, joy_active_ ? active_a : base_a * 0.85f), 32);
        dl->AddCircle(j_knob, knob_r, theme::u32(joy_active_ ? c.accent_hover : c.ink, joy_active_ ? 0.95f : base_a + 0.2f), 32, 2.0f);

        // Ergonomic right-side action buttons (thumb arc)
        draw_circle(L.btn_a, L.btn_radius, "A", (mask_ & kA) != 0);
        draw_circle(L.btn_b, L.btn_radius, "B", (mask_ & kB) != 0);

        // Wide, comfortable shoulder buttons at top corners
        draw_pill(L.btn_l, L.shoulder_half, "L", (mask_ & kL) != 0);
        draw_pill(L.btn_r, L.shoulder_half, "R", (mask_ & kR) != 0);

        // SELECT / START tucked cleanly in the bottom side corners
        draw_pill(L.btn_select, L.sys_half, "SELECT", (mask_ & kSelect) != 0);
        draw_pill(L.btn_start, L.sys_half, "START", (mask_ & kStart) != 0);

        // MENÚ + optional quick actions (G / C / >>) tucked cleanly below shoulders in side margins
        draw_pill(L.btn_menu, L.menu_half, "MENÚ", menu_held_);
        if (cfg_.quick_buttons) {
            draw_pill(L.btn_qs, L.quick_half, "G", qs_held_);
            draw_pill(L.btn_ql, L.quick_half, "C", ql_held_);
            draw_pill(L.btn_ff, L.quick_half, ">>", ff_held_);
        }
    }

private:
    struct Point {
        float x = 0.0f;
        float y = 0.0f;
    };
    struct Layout {
        ImVec2 joy_rest;
        float joy_r;
        ImVec2 btn_a, btn_b;
        float btn_radius;
        ImVec2 btn_l, btn_r, shoulder_half;
        ImVec2 btn_select, btn_start, sys_half;
        ImVec2 btn_menu, menu_half;
        ImVec2 btn_qs, btn_ql, btn_ff, quick_half;
    };

    static Layout layout(float w, float h, float scale) {
        const float unit = std::fmin(w, h);
        const float safe_x = std::fmax(unit * 0.055f, (w > h * 1.9f ? w * 0.036f : 0.0f));
        const float safe_t = unit * 0.06f;
        const float safe_b = unit * 0.055f;

        Layout L{};
        // Shoulders (easy index-finger reach)
        L.shoulder_half = ImVec2(unit * 0.145f * scale, unit * 0.062f * scale);
        L.btn_l = ImVec2(safe_x + L.shoulder_half.x, safe_t + L.shoulder_half.y);
        L.btn_r = ImVec2(w - safe_x - L.shoulder_half.x, safe_t + L.shoulder_half.y);

        // Resting position for the dynamic joystick (closer to left edge, clear of the room door)
        L.joy_r = unit * 0.148f * scale;
        L.joy_rest = ImVec2(safe_x + L.joy_r * 0.92f, h - safe_b - L.joy_r - unit * 0.135f);

        // Comfortable diagonal A / B thumb arc hugged toward the right edge
        L.btn_radius = unit * 0.095f * scale;
        L.btn_a = ImVec2(w - safe_x - L.btn_radius * 0.92f, h - safe_b - L.btn_radius - unit * 0.27f * scale);
        L.btn_b = ImVec2(w - safe_x - L.btn_radius * 2.72f, h - safe_b - L.btn_radius - unit * 0.13f * scale);

        // SELECT / START tucked cleanly in the bottom corners
        L.sys_half = ImVec2(unit * 0.092f, unit * 0.040f);
        L.btn_select = ImVec2(safe_x + L.sys_half.x, h - safe_b - L.sys_half.y);
        L.btn_start = ImVec2(w - safe_x - L.sys_half.x, h - safe_b - L.sys_half.y);

        // MENÚ under L; quick buttons (G / C / >>) tucked tightly under R against the right edge
        L.menu_half = ImVec2(unit * 0.085f, unit * 0.040f);
        L.quick_half = ImVec2(unit * 0.052f, unit * 0.038f);
        const float row2_y = L.btn_l.y + L.shoulder_half.y + L.menu_half.y + unit * 0.025f;
        L.btn_menu = ImVec2(safe_x + L.menu_half.x, row2_y);
        L.btn_qs = ImVec2(w - safe_x - L.quick_half.x, row2_y);
        L.btn_ql = ImVec2(L.btn_qs.x - L.quick_half.x * 2.2f, row2_y);
        L.btn_ff = ImVec2(L.btn_qs.x, row2_y + L.quick_half.y * 2.35f);
        return L;
    }

    static bool in_circle(float px, float py, ImVec2 c, float r) {
        const float dx = px - c.x, dy = py - c.y;
        return dx * dx + dy * dy <= r * r;
    }
    static bool in_pill(float px, float py, ImVec2 c, ImVec2 h) {
        return std::fabs(px - c.x) <= h.x * 1.15f && std::fabs(py - c.y) <= h.y * 1.35f;
    }

    void recompute(float w, float h) {
        const Layout L = layout(w, h, cfg_.scale);
        std::uint16_t m = 0;
        bool menu = false, ff = false, qs = false, ql = false;

        // Dynamic joystick direction (computed in the same normalized space scaled to view)
        if (joy_active_) {
            const float dx = (joy_knob_n_.x - joy_origin_n_.x) * w;
            const float dy = (joy_knob_n_.y - joy_origin_n_.y) * h;
            const float dead = L.joy_r * 0.22f;
            if (dx < -dead) m |= kLeft;
            if (dx > dead) m |= kRight;
            if (dy < -dead) m |= kUp;
            if (dy > dead) m |= kDown;
        }

        // All other fingers map to buttons
        for (const auto& [id, p] : fingers_) {
            if (joy_active_ && id == joy_finger_) continue;
            const float px = p.x * w, py = p.y * h;
            if (in_circle(px, py, L.btn_a, L.btn_radius * 1.28f)) m |= kA;
            if (in_circle(px, py, L.btn_b, L.btn_radius * 1.28f)) m |= kB;
            if (in_pill(px, py, L.btn_l, L.shoulder_half)) m |= kL;
            if (in_pill(px, py, L.btn_r, L.shoulder_half)) m |= kR;
            if (in_pill(px, py, L.btn_select, L.sys_half)) m |= kSelect;
            if (in_pill(px, py, L.btn_start, L.sys_half)) m |= kStart;
            if (in_pill(px, py, L.btn_menu, L.menu_half)) menu = true;
            if (cfg_.quick_buttons) {
                if (in_pill(px, py, L.btn_qs, L.quick_half)) qs = true;
                if (in_pill(px, py, L.btn_ql, L.quick_half)) ql = true;
                if (in_pill(px, py, L.btn_ff, L.quick_half)) ff = true;
            }
        }
        mask_ = m;
        menu_held_ = menu;
        qs_held_ = qs;
        ql_held_ = ql;
        ff_held_ = ff;
    }

    Settings cfg_;
    std::function<void()> haptic_cb_;
    std::unordered_map<SDL_FingerID, Point> fingers_;
    SDL_FingerID joy_finger_ = 0;
    bool joy_active_ = false;
    Point joy_origin_n_{0.0f, 0.0f};
    Point joy_knob_n_{0.0f, 0.0f};
    std::uint16_t mask_ = 0;
    bool menu_held_ = false, ff_held_ = false, qs_held_ = false, ql_held_ = false;
    bool menu_pressed_ = false, qs_pressed_ = false, ql_pressed_ = false;
};

}  // namespace metrofuse::touch
