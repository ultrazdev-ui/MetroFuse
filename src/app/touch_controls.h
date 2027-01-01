#pragma once
// On-screen multi-touch GBA controls for Android.
// Tracks active SDL fingers in normalized [0..1] window coordinates, outputs a GBA KEYINPUT bitmask
// (matching input::Manager / gba::Gba key bits), supports configurable scale/opacity/safe-area,
// optional quick buttons (FF / QS / QL), haptic ticks, and renders via ImGui.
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
    bool quick_buttons = true;  // FF / QS / QL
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
        mask_ = 0;
        menu_held_ = ff_held_ = qs_held_ = ql_held_ = false;
        menu_pressed_ = qs_pressed_ = ql_pressed_ = false;
    }

    bool handle_event(const SDL_Event& e, float view_w, float view_h) {
        if (view_w <= 0.0f || view_h <= 0.0f) return false;
        switch (e.type) {
            case SDL_EVENT_FINGER_DOWN:
            case SDL_EVENT_FINGER_MOTION: {
                const SDL_FingerID id = e.tfinger.fingerID;
                fingers_[id] = Point{e.tfinger.x, e.tfinger.y};
                const std::uint16_t prev_mask = mask_;
                const bool was_menu = menu_held_, was_ff = ff_held_, was_qs = qs_held_, was_ql = ql_held_;
                recompute(view_w, view_h);
                const bool new_btn = ((mask_ & ~prev_mask) != 0) ||
                                     (menu_held_ && !was_menu) ||
                                     (ff_held_ && !was_ff) ||
                                     (qs_held_ && !was_qs) ||
                                     (ql_held_ && !was_ql);
                if (new_btn && cfg_.haptics && haptic_cb_) haptic_cb_();
                if (e.type == SDL_EVENT_FINGER_DOWN) {
                    if (menu_held_ && !was_menu) menu_pressed_ = true;
                    if (qs_held_ && !was_qs) qs_pressed_ = true;
                    if (ql_held_ && !was_ql) ql_pressed_ = true;
                }
                return true;
            }
            case SDL_EVENT_FINGER_UP:
                fingers_.erase(e.tfinger.fingerID);
                recompute(view_w, view_h);
                return true;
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
        const float active_a = std::min(0.85f, base_a + 0.30f);

        auto draw_circle = [&](ImVec2 center, float r, const char* label, bool active) {
            dl->AddCircleFilled(center, r, theme::u32(active ? c.accent : c.card, active ? active_a : base_a * 0.75f), 32);
            dl->AddCircle(center, r, theme::u32(active ? c.accent_hover : c.ink, active ? 0.90f : base_a + 0.12f), 32, 2.0f);
            if (label) {
                ImFont* f = theme::font_button();
                const float fs = r * 0.65f;
                const ImVec2 ts = f ? f->CalcTextSizeA(fs, 1000.0f, 0.0f, label) : ImGui::CalcTextSize(label);
                if (f)
                    dl->AddText(f, fs, ImVec2(center.x - ts.x * 0.5f, center.y - ts.y * 0.5f),
                                theme::u32(active ? c.on_accent : c.ink, active ? 0.95f : std::min(0.9f, base_a + 0.42f)), label);
            }
        };

        auto draw_pill = [&](ImVec2 center, ImVec2 half, const char* label, bool active) {
            const ImVec2 p0(center.x - half.x, center.y - half.y);
            const ImVec2 p1(center.x + half.x, center.y + half.y);
            const float round = half.y;
            dl->AddRectFilled(p0, p1, theme::u32(active ? c.accent : c.card, active ? active_a : base_a * 0.75f), round);
            dl->AddRect(p0, p1, theme::u32(active ? c.accent_hover : c.ink, active ? 0.90f : base_a + 0.12f), round, 0, 2.0f);
            if (label) {
                ImFont* f = theme::font_small();
                const float fs = half.y * 0.92f;
                const ImVec2 ts = f ? f->CalcTextSizeA(fs, 1000.0f, 0.0f, label) : ImGui::CalcTextSize(label);
                if (f)
                    dl->AddText(f, fs, ImVec2(center.x - ts.x * 0.5f, center.y - ts.y * 0.5f),
                                theme::u32(active ? c.on_accent : c.ink, active ? 0.95f : std::min(0.9f, base_a + 0.42f)), label);
            }
        };

        // D-pad base + direction highlights
        dl->AddCircleFilled(L.dpad, L.dpad_r, theme::u32(c.card, base_a * 0.62f), 40);
        dl->AddCircle(L.dpad, L.dpad_r, theme::u32(c.ink, base_a + 0.08f), 40, 2.0f);
        const float off = L.dpad_r * 0.55f;
        const float arm = L.dpad_r * 0.34f;
        draw_circle(ImVec2(L.dpad.x, L.dpad.y - off), arm, nullptr, (mask_ & kUp) != 0);
        draw_circle(ImVec2(L.dpad.x, L.dpad.y + off), arm, nullptr, (mask_ & kDown) != 0);
        draw_circle(ImVec2(L.dpad.x - off, L.dpad.y), arm, nullptr, (mask_ & kLeft) != 0);
        draw_circle(ImVec2(L.dpad.x + off, L.dpad.y), arm, nullptr, (mask_ & kRight) != 0);

        // Action buttons
        draw_circle(L.btn_a, L.btn_radius, "A", (mask_ & kA) != 0);
        draw_circle(L.btn_b, L.btn_radius, "B", (mask_ & kB) != 0);

        // Shoulder buttons
        draw_pill(L.btn_l, L.shoulder_half, "L", (mask_ & kL) != 0);
        draw_pill(L.btn_r, L.shoulder_half, "R", (mask_ & kR) != 0);

        // Select / Start / Menu
        draw_pill(L.btn_select, L.sys_half, "SELECT", (mask_ & kSelect) != 0);
        draw_pill(L.btn_start, L.sys_half, "START", (mask_ & kStart) != 0);
        draw_pill(L.btn_menu, L.menu_half, "MENÚ", menu_held_);

        // Optional quick action buttons (FF / QS / QL)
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
        ImVec2 dpad;
        float dpad_r;
        ImVec2 btn_a, btn_b;
        float btn_radius;
        ImVec2 btn_l, btn_r, shoulder_half;
        ImVec2 btn_select, btn_start, sys_half;
        ImVec2 btn_menu, menu_half;
        ImVec2 btn_qs, btn_ql, btn_ff, quick_half;
    };

    static Layout layout(float w, float h, float scale) {
        const float unit = std::fmin(w, h);
        // Safe-area margins for notches / rounded corners / gesture bar.
        const float safe_x = std::fmax(unit * 0.055f, (w > h * 1.9f ? w * 0.038f : 0.0f));
        const float safe_b = unit * 0.065f;
        const float safe_t = unit * 0.075f;

        Layout L{};
        // Left margin: L shoulder (top), D-pad (middle-bottom), SELECT (bottom corner)
        L.shoulder_half = ImVec2(unit * 0.13f * scale, unit * 0.062f * scale);
        L.btn_l = ImVec2(safe_x + L.shoulder_half.x + unit * 0.01f, safe_t + L.shoulder_half.y);
        L.btn_r = ImVec2(w - safe_x - L.shoulder_half.x - unit * 0.01f, safe_t + L.shoulder_half.y);

        L.dpad_r = unit * 0.185f * scale;
        L.dpad = ImVec2(safe_x + L.dpad_r + unit * 0.02f, h - safe_b - L.dpad_r - unit * 0.12f);

        L.btn_radius = unit * 0.092f * scale;
        L.btn_a = ImVec2(w - safe_x - L.btn_radius - unit * 0.025f, h - safe_b - L.btn_radius - unit * 0.24f * scale);
        L.btn_b = ImVec2(w - safe_x - L.btn_radius * 2.95f - unit * 0.025f, h - safe_b - L.btn_radius - unit * 0.11f * scale);

        // SELECT and START placed cleanly in the left/right side margins (never over the game!).
        L.sys_half = ImVec2(unit * 0.098f, unit * 0.042f);
        L.btn_select = ImVec2(safe_x + L.sys_half.x + unit * 0.04f, h - safe_b - L.sys_half.y);
        L.btn_start = ImVec2(w - safe_x - L.sys_half.x - unit * 0.04f, h - safe_b - L.sys_half.y);

        // MENÚ + quick actions (G / C / >>) neatly below the top shoulders in the side margins.
        L.menu_half = ImVec2(unit * 0.088f, unit * 0.042f);
        L.quick_half = ImVec2(unit * 0.056f, unit * 0.042f);
        const float row2_y = L.btn_l.y + L.shoulder_half.y + L.menu_half.y + unit * 0.032f;
        L.btn_menu = ImVec2(safe_x + L.menu_half.x + unit * 0.01f, row2_y);
        L.btn_qs = ImVec2(L.btn_menu.x + L.menu_half.x + L.quick_half.x + unit * 0.022f, row2_y);
        L.btn_ql = ImVec2(L.btn_r.x - L.quick_half.x * 1.15f - unit * 0.01f, row2_y);
        L.btn_ff = ImVec2(L.btn_ql.x - L.quick_half.x * 2.25f - unit * 0.018f, row2_y);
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
        for (const auto& [id, p] : fingers_) {
            (void)id;
            const float px = p.x * w, py = p.y * h;
            if (in_circle(px, py, L.dpad, L.dpad_r * 1.25f)) {
                const float dx = px - L.dpad.x, dy = py - L.dpad.y;
                const float dead = L.dpad_r * 0.22f;
                if (dx < -dead) m |= kLeft;
                if (dx > dead) m |= kRight;
                if (dy < -dead) m |= kUp;
                if (dy > dead) m |= kDown;
            }
            if (in_circle(px, py, L.btn_a, L.btn_radius * 1.25f)) m |= kA;
            if (in_circle(px, py, L.btn_b, L.btn_radius * 1.25f)) m |= kB;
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
    std::uint16_t mask_ = 0;
    bool menu_held_ = false, ff_held_ = false, qs_held_ = false, ql_held_ = false;
    bool menu_pressed_ = false, qs_pressed_ = false, ql_pressed_ = false;
};

}  // namespace metrofuse::touch
