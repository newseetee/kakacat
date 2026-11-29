#pragma once
// KaKaCat Linux renderer: traced skin + Cairo port of the macOS/Windows renderer.

#include <cairo.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

#include "CatPhysics.hpp"
#include "KeyMap.hpp"
#include "TracedSkin.hpp"

enum class CatHitZone {
    None,
    Head,
    Body
};

class KaKaCatRenderer {
public:
    static TracedSkin& skin() {
        static TracedSkin s;
        return s;
    }

    static bool loadSkin() {
        if (skin().loaded()) return true;
        std::string dir = TracedSkin::findSkinDir();
        if (dir.empty()) {
            fprintf(stderr, "[KaKaCat] 找不到 skins/alien_traced/traced.json\n");
            return false;
        }
        if (!skin().load(dir)) {
            fprintf(stderr, "[KaKaCat] 皮肤加载失败: %s\n", dir.c_str());
            return false;
        }
        return true;
    }

    static CatHitZone hitTest(Pt p, const CatPhysics&, CatCoatTheme coat = CatCoatTheme::ClassicBlack) {
        (void)coat;
        if (!skin().loaded()) return CatHitZone::None;
        if (skin().headZone.contains(p)) return CatHitZone::Head;
        if (skin().bodyZone.contains(p)) return CatHitZone::Body;
        return CatHitZone::None;
    }

    static void draw(cairo_t* cr, const CatPhysics& ph, const CatSettings& settings) {
        if (!skin().loaded()) return;
        cairo_set_antialias(cr, CAIRO_ANTIALIAS_BEST);
        drawMouseProp(cr, ph);
        drawKeyboard(cr, ph, settings);
        drawCat(cr, ph, settings);
        drawFloatingKeycaps(cr, ph);
        drawParticles(cr, ph);
    }

private:
    static constexpr double PI = 3.14159265358979323846;

    // ----------------------------- 颜色 / 几何 -----------------------------

    static RGBA blend(RGBA a, RGBA b, double t) {
        t = std::clamp(t, 0.0, 1.0);
        return { a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t,
                 a.b + (b.b - a.b) * t, a.a + (b.a - a.a) * t };
    }

    static RGBA withA(RGBA c, double a) { c.a = a; return c; }

    static void setColor(cairo_t* cr, RGBA c) { cairoSetSource(cr, c); }

    static void quadPath(cairo_t* cr, Pt tl, Pt tr, Pt br, Pt bl) {
        cairo_new_path(cr);
        cairo_move_to(cr, tl.x, tl.y);
        cairo_line_to(cr, tr.x, tr.y);
        cairo_line_to(cr, br.x, br.y);
        cairo_line_to(cr, bl.x, bl.y);
        cairo_close_path(cr);
    }

    static void roundedRect(cairo_t* cr, double x, double y, double w, double h, double r) {
        r = std::min(r, std::min(w, h) * 0.5);
        cairo_new_sub_path(cr);
        cairo_arc(cr, x + w - r, y + r, r, -PI / 2, 0);
        cairo_arc(cr, x + w - r, y + h - r, r, 0, PI / 2);
        cairo_arc(cr, x + r, y + h - r, r, PI / 2, PI);
        cairo_arc(cr, x + r, y + r, r, PI, 3 * PI / 2);
        cairo_close_path(cr);
    }

    static void ellipse(cairo_t* cr, double cx, double cy, double rx, double ry) {
        cairo_save(cr);
        cairo_translate(cr, cx, cy);
        cairo_scale(cr, rx, ry);
        cairo_arc(cr, 0, 0, 1, 0, 2 * PI);
        cairo_restore(cr);
    }

    static void glow(cairo_t* cr, Pt c, double radius, RGBA color) {
        cairo_pattern_t* pat = cairo_pattern_create_radial(c.x, c.y, 0, c.x, c.y, radius);
        cairo_pattern_add_color_stop_rgba(pat, 0.0, color.r, color.g, color.b, color.a);
        cairo_pattern_add_color_stop_rgba(pat, 1.0, color.r, color.g, color.b, 0.0);
        cairo_set_source(cr, pat);
        cairo_arc(cr, c.x, c.y, radius, 0, 2 * PI);
        cairo_fill(cr);
        cairo_pattern_destroy(pat);
    }

    static void textCenter(cairo_t* cr, const std::string& text, double cx, double cy,
                           double size, RGBA color, double rot, bool bold = true) {
        if (text.empty()) return;
        cairo_save(cr);
        cairo_translate(cr, cx, cy);
        cairo_rotate(cr, rot);
        cairo_select_font_face(cr, "Sans", CAIRO_FONT_SLANT_NORMAL,
                               bold ? CAIRO_FONT_WEIGHT_BOLD : CAIRO_FONT_WEIGHT_NORMAL);
        cairo_set_font_size(cr, size);
        cairo_text_extents_t ext;
        cairo_text_extents(cr, text.c_str(), &ext);
        setColor(cr, color);
        cairo_move_to(cr, -ext.width * 0.5 - ext.x_bearing,
                      -ext.y_bearing - ext.height * 0.5);
        cairo_show_text(cr, text.c_str());
        cairo_restore(cr);
    }

    static std::string legendFor(PhysicalKey k) {
        switch (k) {
            case PhysicalKey::Escape: return "ESC";
            case PhysicalKey::Tab: return "⇥";
            case PhysicalKey::CapsLock: return "⇪";
            case PhysicalKey::LeftShift:
            case PhysicalKey::RightShift: return "⇧";
            case PhysicalKey::LeftControl:
            case PhysicalKey::RightControl: return "Ctrl";
            case PhysicalKey::LeftOption:
            case PhysicalKey::RightOption: return "Alt";
            case PhysicalKey::LeftCommand:
            case PhysicalKey::RightCommand: return "Win";
            case PhysicalKey::Backspace: return "⌫";
            case PhysicalKey::Enter: return "↵";
            case PhysicalKey::Space: return "space";
            default: return keyBadgeLabel(k);
        }
    }

    // ----------------------------- 键盘 -----------------------------

    static void drawKeycap(cairo_t* cr, const CatPhysics& ph, const VisualKeycap& cap) {
        const SkinPalette& pal = skin().palette;
        const double padU = 0.0028;
        const double padV = 0.014;
        double su0 = (1.0 - (cap.xUnits + cap.widthUnits)) + padU;
        double su1 = (1.0 - cap.xUnits) - padU;
        double sv0 = (1.0 - (double)(cap.row + 1) / 5.0) + padV;
        double sv1 = (1.0 - (double)cap.row / 5.0) - padV;

        float glowV = 0.0f;
        auto it = ph.keyGlow.find(cap.key);
        if (it != ph.keyGlow.end()) glowV = it->second;

        double pressDy = glowV * 1.9;
        Pt tl = KeyboardLayout::screenQuadPoint((float)su0, (float)sv0);
        Pt tr = KeyboardLayout::screenQuadPoint((float)su1, (float)sv0);
        Pt br = KeyboardLayout::screenQuadPoint((float)su1, (float)sv1);
        Pt bl = KeyboardLayout::screenQuadPoint((float)su0, (float)sv1);
        tl.y += pressDy; tr.y += pressDy; br.y += pressDy; bl.y += pressDy;

        RGBA fill = cap.isAmberAccent ? pal.kbAccent : pal.kbKey;
        if (glowV > 0.02f) fill = blend(fill, pal.kbGlow, glowV * 0.55);
        setColor(cr, fill);
        quadPath(cr, tl, tr, br, bl);
        cairo_fill(cr);

        setColor(cr, pal.kbKeyBorder);
        cairo_set_line_width(cr, 0.65);
        quadPath(cr, tl, tr, br, bl);
        cairo_stroke(cr);
    }

    static void drawKeyboard(cairo_t* cr, const CatPhysics& ph, const CatSettings& settings) {
        const SkinPalette& pal = skin().palette;
        Pt tl = KeyboardLayout::screenQuadPoint(-0.012f, -0.04f);
        Pt tr = KeyboardLayout::screenQuadPoint(1.012f, -0.04f);
        Pt bl = KeyboardLayout::screenQuadPoint(-0.016f, 1.04f);
        Pt br = KeyboardLayout::screenQuadPoint(1.016f, 1.04f);
        const double depth = 4.5;

        RGBA shadow{0, 0, 0, 0.22};
        setColor(cr, shadow);
        quadPath(cr,
                 {tl.x, (float)(tl.y + depth + 2)}, {tr.x, (float)(tr.y + depth + 2)},
                 {br.x, (float)(br.y + depth + 3)}, {bl.x, (float)(bl.y + depth + 3)});
        cairo_fill(cr);

        setColor(cr, pal.kbCase);
        quadPath(cr,
                 {tl.x, (float)(tl.y + depth)}, {tr.x, (float)(tr.y + depth)},
                 {br.x, (float)(br.y + depth)}, {bl.x, (float)(bl.y + depth)});
        cairo_fill(cr);

        setColor(cr, pal.kbDeck);
        quadPath(cr, tl, tr, br, bl);
        cairo_fill(cr);

        for (const auto& cap : KeyboardLayout::keycaps()) drawKeycap(cr, ph, cap);

        if (settings.showKeyLegends) {
            for (const auto& cap : KeyboardLayout::keycaps()) {
                std::string label = legendFor(cap.key);
                if (label.empty()) continue;
                double su0 = (1.0 - (cap.xUnits + cap.widthUnits)) + 0.0028;
                double su1 = (1.0 - cap.xUnits) - 0.0028;
                double sv0 = (1.0 - (double)(cap.row + 1) / 5.0) + 0.014;
                double sv1 = (1.0 - (double)cap.row / 5.0) - 0.014;
                Pt a = KeyboardLayout::screenQuadPoint((float)su0, (float)sv0);
                Pt b = KeyboardLayout::screenQuadPoint((float)su1, (float)sv0);
                Pt c = KeyboardLayout::screenQuadPoint((float)su1, (float)sv1);
                Pt d = KeyboardLayout::screenQuadPoint((float)su0, (float)sv1);
                double cx = (a.x + b.x + c.x + d.x) * 0.25;
                double cy = (a.y + b.y + c.y + d.y) * 0.25;
                if (cap.key == PhysicalKey::Space) {
                    cx = (a.x + b.x) * 0.5 + 12;
                    cy = (a.y + d.y) * 0.5;
                }
                double rot = settings.legendFacingUser ? 0.0 : (PI + 0.052);
                double fs = label.size() <= 1 ? 5.2 : 4.0;
                textCenter(cr, label, cx, cy, fs, {36.0 / 255, 36.0 / 255, 41.0 / 255, 0.82}, rot);
            }
        }

        for (const auto& cap : KeyboardLayout::keycaps()) {
            auto it = ph.keyGlow.find(cap.key);
            if (it == ph.keyGlow.end() || it->second <= 0.05f) continue;
            Pt center = KeyboardLayout::canvasPointForKey(cap.key);
            glow(cr, center, 17.0 + it->second * 6.0,
                 withA(pal.kbGlow, 0.36 * it->second));
        }
    }

    // ----------------------------- 鼠标 -----------------------------

    static void drawMouseProp(cairo_t* cr, const CatPhysics& ph) {
        const SkinPalette& pal = skin().palette;
        Pt center = { CatPhysics::MouseBaseCenter.x + ph.mouseOffset.point().x,
                      CatPhysics::MouseBaseCenter.y + ph.mouseOffset.point().y };
        double press = std::max(ph.mousePressLeft.value, ph.mousePressRight.value);
        double pressShift = press * 1.6;

        cairo_save(cr);
        cairo_translate(cr, center.x, center.y + pressShift);
        cairo_rotate(cr, 0.22 * PI / 180.0);

        setColor(cr, {0, 0, 0, 60.0 / 255.0});
        ellipse(cr, 0, 1.0, 13.5, 11.5);
        cairo_fill(cr);

        setColor(cr, pal.mouseBody);
        ellipse(cr, 0, 0, 13.5, 16.5);
        cairo_fill(cr);

        if (press > 0.05) {
            cairo_save(cr);
            ellipse(cr, 0, 0, 13.5, 16.5);
            cairo_clip(cr);
            setColor(cr, {60.0 / 255, 243.0 / 255, 96.0 / 255, 110.0 / 255 * press});
            if (ph.mousePressLeft.value > 0.05) cairo_rectangle(cr, 0, -17, 14, 17);
            if (ph.mousePressRight.value > 0.05) cairo_rectangle(cr, -14, -17, 14, 17);
            cairo_fill(cr);
            cairo_restore(cr);
        }

        setColor(cr, withA(pal.mouseBorder, 82.0 / 255.0));
        cairo_set_line_width(cr, 1.05);
        cairo_move_to(cr, 0, -16);
        cairo_line_to(cr, 0, -1.5);
        cairo_stroke(cr);

        setColor(cr, pal.mouseWheel);
        roundedRect(cr, -1.9, -11.0, 3.8, 8.5, 1.9);
        cairo_fill(cr);

        setColor(cr, pal.mouseBorder);
        cairo_set_line_width(cr, 1.7);
        ellipse(cr, 0, 0, 13.5, 16.5);
        cairo_stroke(cr);
        cairo_restore(cr);
    }

    // ----------------------------- 猫 -----------------------------

    struct BodyTransform {
        double dx = 0, rotDeg = 0;
        Pt pivot{0, 0};
        double sx = 1, sy = 1;
    };

    static void drawCat(cairo_t* cr, const CatPhysics& ph, const CatSettings&) {
        TracedSkin& sk = skin();
        const double yaw = ph.headYaw.value;
        const double pitch = ph.headPitch.value;
        const double tiltDeg = ph.headTilt.value * 180.0 / PI;
        const double breath = std::sin(ph.time * 2.1f);

        double stP = ph.startleProgress();
        double stJump = 0, stSquash = 0;
        if (stP >= 0) {
            double rise = std::sin(std::min(1.0, stP / 0.52) * PI);
            stJump = -rise * 20.0;
            double crouch = -std::sin(std::min(1.0, stP / 0.16) * PI) * 0.10;
            double land = (stP > 0.50)
                ? -std::sin(std::min(1.0, (stP - 0.50) / 0.34) * PI) * 0.085 : 0.0;
            stSquash = crouch + land;
        }

        double squash = ph.bodySquash.value;
        double sqY = 1 + (squash - 1) * 0.70;
        double sqX = 1 - (squash - 1) * 0.75;
        double sqYb = sqY * (1 + breath * 0.038) * (1 + stSquash * 1.6);
        double sqXb = sqX * (1 - breath * 0.024) * (1 - stSquash * 1.2);
        double sqHead = (1 - sqYb) * 24;

        double pitchFaceShift = 0, pitchSplitShift = 0, pitchHeadSy = 1;
        if (pitch >= 0) {
            pitchFaceShift = pitch * 9;
            pitchSplitShift = pitch * 13;
            pitchHeadSy = 1.02 - pitch * 0.07;
        } else {
            double a = -std::min(1.0, -pitch / 0.30);
            pitchFaceShift = a * 12;
            pitchSplitShift = a * 16;
            pitchHeadSy = 1.02 - a * 0.08;
        }

        const Pt& seat = sk.anchors.seat;
        const Pt& headAnchor = sk.anchors.head;
        const Pt& headPivot = sk.anchors.headPivot;
        double bodyBottom = sk.maxY("body_base");
        double bodyDx = ph.bodyShiftX.value * 0.35 + yaw * 2.8;
        double bodyRot = ph.bodyTilt.value * 180.0 / PI + yaw * 1.6;
        Pt bodyPivot = { seat.x, (float)bodyBottom };

        double headDx = ph.bodyShiftX.value * 0.35 + yaw * 2.6 + ph.bodyTilt.value * 12.6;
        double headDy = pitch * 4.8 + breath * 1.1 + ph.headOffsetY.value + sqHead + stJump;
        double headRot = tiltDeg + yaw * 2.6;
        double headSx = (1 - std::fabs(yaw) * 0.05) * (1 - stSquash * 0.9);
        double headSy = pitchHeadSy * (1 + stSquash * 1.2);

        // 脖子补丁的屏幕位置（画眼睛时要用）
        double radB = bodyRot * PI / 180.0;
        double nx0 = (headPivot.x - bodyPivot.x) * sqX;
        double ny0 = (headPivot.y - bodyPivot.y) * sqY;
        double wneckY = bodyPivot.y + nx0 * std::sin(radB) + ny0 * std::cos(radB);

        // 1. 尾巴
        drawTail(cr, ph);

        // 2. 身体
        cairo_save(cr);
        cairo_translate(cr, bodyDx, stJump);
        cairo_translate(cr, bodyPivot.x, bodyPivot.y);
        cairo_rotate(cr, bodyRot * PI / 180.0);
        cairo_scale(cr, sqXb, sqYb);
        cairo_translate(cr, -bodyPivot.x, -bodyPivot.y);
        sk.draw(cr, "body_base");
        cairo_restore(cr);

        // 3. 脖子补丁
        RGBA bodyFill = sk.firstFill("body_base");
        double neckX = headAnchor.x + headDx * 0.35;
        double neckY = headAnchor.y + headDy + sqHead;
        setColor(cr, bodyFill);
        cairo_rectangle(cr, neckX - 34, neckY - 26, 68, 52);
        cairo_fill(cr);

        BodyTransform body{bodyDx, bodyRot, bodyPivot, sqXb, sqYb};

        // 4. 左臂搭在鼠标上时画在头后面
        if (ph.leftPawOnMouse) drawArm(cr, ph, true, body);

        // 5. 头
        std::string headKey = (ph.isHappyClosedEyes() && sk.has("head_all_fold"))
            ? "head_all_fold" : "head_all_alert";
        if (!sk.has(headKey)) headKey = "head_base";
        if (sk.has(headKey)) {
            cairo_save(cr);
            cairo_translate(cr, headDx, headDy + sqHead - 2);
            cairo_translate(cr, headPivot.x, headPivot.y);
            cairo_rotate(cr, headRot * PI / 180.0);
            cairo_scale(cr, headSx, headSy);
            cairo_translate(cr, -headPivot.x, -headPivot.y);
            sk.draw(cr, headKey);
            cairo_restore(cr);
        }

        // 6. 怒气符号
        drawAnger(cr, ph, headDx, headDy + sqHead - 2, headRot,
                  1 - std::fabs(yaw) * 0.05, pitchHeadSy, yaw);

        // 7. 眼睛
        double eyeDX = yaw * 1.0 + ph.eyeGaze.point().x * 1.8;
        double eyeDY = (wneckY - headPivot.y) + ph.eyeGaze.point().y * 1.4
            + pitchFaceShift + stJump;
        drawFace(cr, ph, eyeDX, eyeDY, tiltDeg + yaw * 2.6,
                 1 + std::fabs(pitch) * 0.07, 1 - std::fabs(pitch) * 0.17,
                 yaw * 0.30, pitchSplitShift);

        // 8. 受惊感叹号
        if (stP >= 0) drawExclaims(cr, ph, stP);

        // 9. 手爪
        if (!ph.leftPawOnMouse) drawArm(cr, ph, true, body);
        drawArm(cr, ph, false, body);
    }

    static void drawTail(cairo_t* cr, const CatPhysics& ph) {
        TracedSkin& sk = skin();
        if (!sk.has("tail_02")) return;
        Pt root = sk.leftmostPoint("tail_02");
        double excite = std::max((double)ph.huntIntensity.value,
            std::max((double)ph.angryLevel * 1.15, (double)ph.petHeadIntensity * 0.9));
        double bt = ph.time * 2.1;
        double wag, wagScale;
        if (excite > 0.15) {
            double k = (excite - 0.15) / 0.85;
            wag = std::sin(ph.time * 9) * 9 * k;
            wagScale = 1 + std::sin(ph.time * 9 + 1.2) * 0.035 * k;
        } else {
            wag = std::sin(bt) * 1.9;
            wagScale = 1 + std::sin(bt + 0.5) * 0.018;
        }
        cairo_save(cr);
        cairo_translate(cr, root.x, root.y);
        cairo_rotate(cr, wag * PI / 180.0);
        cairo_scale(cr, 1, wagScale);
        cairo_translate(cr, -root.x, -root.y);
        sk.draw(cr, "tail_02");
        cairo_restore(cr);
    }

    static void drawArm(cairo_t* cr, const CatPhysics& ph, bool left, const BodyTransform& body) {
        TracedSkin& sk = skin();
        const std::string idleName = left ? "arm_left_idle" : "arm_right_idle";
        const std::string pressName = left ? "arm_left_press" : "arm_right_press";
        if (!sk.has(idleName)) return;

        double shLX = left ? sk.anchors.shoulderL.x : sk.anchors.shoulderR.x;
        double shLY = left ? sk.anchors.shoulderL.y : sk.anchors.shoulderR.y;
        double rad0 = body.rotDeg * PI / 180.0;
        double cs0 = std::cos(rad0), sn0 = std::sin(rad0);
        double px0 = (shLX - body.pivot.x) * body.sx;
        double py0 = (shLY - body.pivot.y) * body.sy;
        double shX = body.pivot.x + px0 * cs0 - py0 * sn0 + body.dx;
        double shY = body.pivot.y + px0 * sn0 + py0 * cs0;

        bool typing = left ? ph.leftPawTyping : ph.rightPawTyping;
        bool onMouse = left ? ph.leftPawOnMouse : false;
        if (onMouse) { shX -= 3; shY += 3; }

        if ((typing || onMouse) && sk.has(pressName)) {
            Pt tip;
            float restD = 0;
            if (sk.farthestPoint(pressName, { (float)shLX, (float)shLY }, tip, restD)) {
                Pt p = left ? ph.leftPaw.point() : ph.rightPaw.point();
                double tipLX = tip.x - shLX;
                double tipLY = tip.y - shLY;
                restD = std::max(10.0f, restD);
                double ddx = p.x - shX;
                double ddy = p.y - shY;
                double dist = std::sqrt((ddx)*(ddx) + (ddy)*(ddy));
                double stretch = std::max(0.90, std::min(5.0, dist / restD));
                double vy = tipLY * stretch;
                double ang = (std::atan2(ddy, ddx) - std::atan2(vy, tipLX)) * 180.0 / PI;
                while (ang > 180) ang -= 360;
                while (ang < -180) ang += 360;
                double over = std::max(0.0, stretch - 1.15);
                double widthMul = std::min(1.45, 1 + over * 0.18);

                cairo_save(cr);
                cairo_translate(cr, shX - shLX, shY - shLY);
                cairo_translate(cr, shLX, shLY);
                cairo_rotate(cr, ang * PI / 180.0);
                cairo_scale(cr, widthMul, stretch);
                cairo_translate(cr, -shLX, -shLY);
                sk.draw(cr, pressName);
                cairo_restore(cr);
                return;
            }
        }

        cairo_save(cr);
        cairo_translate(cr, shX - shLX, shY - shLY);
        cairo_translate(cr, shLX, shLY);
        cairo_rotate(cr, rad0);
        cairo_scale(cr, body.sx, body.sy);
        cairo_translate(cr, -shLX, -shLY);
        sk.draw(cr, idleName);
        cairo_restore(cr);
    }

    static void drawFace(cairo_t* cr, const CatPhysics& ph,
                         double dx, double dy, double rot,
                         double sx, double sy, double warpYaw, double pitchSplit) {
        TracedSkin& sk = skin();
        const double startle = ph.startleProgress();
        const bool happy = ph.isHappyClosedEyes();
        const bool squint = ph.petHeadIntensity > 0.42f;

        std::string special;
        if (startle >= 0 && startle < 0.86) special = "eyes_special";
        else if (happy) special = "eyes_happy";
        else if (squint) special = "eyes_closed";
        else if (ph.huntIntensity.value > 0.35f || ph.angryLevel > 0.55f) special = "eyes_special";

        TracedSkin::SphereWarp warp;
        warp.center = sk.anchors.head;
        warp.rx = 92;
        warp.ry = 70;
        warp.yaw = (float)warpYaw;
        warp.pitch = 0;
        warp.depthGain = 0.05f;

        auto drawEyes = [&](const std::string& name, double alpha) {
            if (alpha <= 0.01 || !sk.has(name)) return;
            bool isHappy = (name == "eyes_happy");
            sk.drawWarped(cr, name, warp, dx, dy, alpha, rot, sk.anchors.headPivot,
                          sx * (isHappy ? 0.90 : 1.0), sy * (isHappy ? 0.90 : 1.0),
                          (float)pitchSplit, (float)(sk.anchors.head.y - 8),
                          isHappy ? 4.0f : 0.0f, sk.anchors.head.x);
        };

        if (!special.empty()) {
            drawEyes(special, 1.0);
        } else {
            double bp = ph.blinkProgress();
            if (bp > 0.04 && bp < 0.96) {
                drawEyes("eyes_open", 1 - bp);
                drawEyes("eyes_closed", bp);
            } else {
                drawEyes(ph.effectiveEyeClosure() >= 0.5 ? "eyes_closed" : "eyes_open", 1.0);
            }
        }
    }

    static void drawAnger(cairo_t* cr, const CatPhysics& ph,
                          double headDx, double headDy, double headRot,
                          double headSx, double headSy, double yaw) {
        TracedSkin& sk = skin();
        if (!ph.isAngryVisible() || !sk.has("anger_mark")) return;
        const Pt& head = sk.anchors.head;
        const Pt& pivot = sk.anchors.headPivot;
        double axL = head.x - 52;
        double ayL = head.y - 44;
        double rad = headRot * PI / 180.0;
        double cs = std::cos(rad), sn = std::sin(rad);
        double qx = (axL - pivot.x) * headSx;
        double qy = (ayL - pivot.y) * headSy;
        double markX = pivot.x + qx * cs - qy * sn + headDx;
        double markY = pivot.y + qx * sn + qy * cs + headDy;

        double markRot = yaw * 5.0;
        double sc = 0.098 + ph.angryLevel * 0.060 + std::sin(ph.time * 14.0) * 0.006;
        double alpha = std::min(1.0, (double)ph.angryLevel * 1.8);

        cairo_save(cr);
        cairo_translate(cr, markX - 128, markY - 128);
        cairo_translate(cr, 128, 128);
        cairo_rotate(cr, markRot * PI / 180.0);
        cairo_scale(cr, sc, sc);
        cairo_translate(cr, -128, -128);
        sk.strokeAll(cr, "anger_mark", {1, 1, 1, 1}, 40, alpha);
        sk.draw(cr, "anger_mark", alpha);
        cairo_restore(cr);
    }

    static void drawExclaim(cairo_t* cr, Pt c, double s, double a, double rotDeg) {
        cairo_save(cr);
        cairo_translate(cr, c.x, c.y);
        cairo_rotate(cr, rotDeg * PI / 180.0);

        double bw = 4.6 * s, bh = 12 * s;
        double bx = -bw * 0.5, by = -10 * s;
        roundedRect(cr, bx, by, bw, bh, 2.2 * s);
        roundedRect(cr, -2.5 * s, 4 * s, 5 * s, 5 * s, 2.5 * s);

        RGBA white{1, 1, 1, a};
        setColor(cr, white);
        cairo_fill_preserve(cr);
        cairo_set_line_width(cr, 3.4 * s);
        cairo_set_line_join(cr, CAIRO_LINE_JOIN_ROUND);
        cairo_stroke_preserve(cr);
        setColor(cr, {232.0 / 255, 46.0 / 255, 40.0 / 255, a});
        cairo_fill(cr);
        cairo_restore(cr);
    }

    static void drawExclaims(cairo_t* cr, const CatPhysics& ph, double stP) {
        double pop = std::min(1.0, stP / 0.10);
        double fade = stP > 0.58 ? std::max(0.0, (0.86 - stP) / 0.28) : 1.0;
        double s = 1.25 + pop * 0.45;
        Pt hc = skin().anchors.head;
        drawExclaim(cr, { hc.x - 64, hc.y - 58 }, s * 1.15, fade, -16);
        drawExclaim(cr, { hc.x - 84, hc.y - 28 }, s * 0.80, fade, -26);
        drawExclaim(cr, { hc.x + 70, hc.y - 46 }, s * 1.05, fade, 14);
        (void)ph;
    }

    // ----------------------------- 气泡 / 粒子 -----------------------------

    static void drawFloatingKeycaps(cairo_t* cr, const CatPhysics& ph) {
        for (const auto& cap : ph.floatingKeycaps) {
            double prog = cap.age / std::max(0.01f, cap.lifetime);
            double scale = 1.0;
            if (cap.age < 0.09f) scale = 0.72 + 0.38 * std::sin((cap.age / 0.09f) * PI * 0.65);
            else if (cap.age < 0.18f) scale = 1.10 - 0.10 * ((cap.age - 0.09f) / 0.09f);
            double alphaF = prog < 0.62 ? 1.0 : std::max(0.0, 1.0 - (prog - 0.62) / 0.38);
            if (alphaF < 0.02) continue;

            bool wide = false;
            for (unsigned char ch : cap.label) if (ch >= 0x80) { wide = true; break; }
            double w = cap.label.size() <= 1 ? 23 : (cap.label.size() == 2 ? (wide ? 34 : 30) : 38);
            double h = 22;

            cairo_save(cr);
            cairo_translate(cr, cap.position.x, cap.position.y);
            cairo_rotate(cr, cap.rotation);
            cairo_scale(cr, scale, scale);
            cairo_set_source_rgba(cr, 38.0 / 255, 38.0 / 255, 43.0 / 255, 0.95 * alphaF);
            roundedRect(cr, -w * 0.5, -h * 0.5 + 2.5, w, h, 5.5);
            cairo_fill(cr);

            setColor(cr, {249.0 / 255, 248.0 / 255, 243.0 / 255, alphaF});
            roundedRect(cr, -w * 0.5, -h * 0.5, w, h, 5.2);
            cairo_fill_preserve(cr);
            setColor(cr, {41.0 / 255, 41.0 / 255, 46.0 / 255, alphaF});
            cairo_set_line_width(cr, 1.45);
            cairo_stroke(cr);

            double fs = cap.label.size() <= 1 ? 11 : 9.2;
            textCenter(cr, cap.label, 0, 0, fs,
                       {31.0 / 255, 31.0 / 255, 36.0 / 255, alphaF}, 0);
            cairo_restore(cr);
        }
    }

    static void drawSleepZ(cairo_t* cr, Pt c, double scale, double alpha) {
        cairo_save(cr);
        cairo_translate(cr, c.x, c.y);
        cairo_set_line_cap(cr, CAIRO_LINE_CAP_ROUND);
        cairo_set_line_join(cr, CAIRO_LINE_JOIN_ROUND);
        double w = 4.6 * scale, h = 5.4 * scale;
        cairo_new_path(cr);
        cairo_move_to(cr, -w, -h);
        cairo_line_to(cr, w, -h);
        cairo_line_to(cr, -w, h);
        cairo_line_to(cr, w, h);
        setColor(cr, {1, 1, 1, alpha * 0.55});
        cairo_set_line_width(cr, 3.4 * scale + 3.2);
        cairo_stroke_preserve(cr);
        setColor(cr, {28.0 / 255, 78.0 / 255, 168.0 / 255, alpha});
        cairo_set_line_width(cr, 3.4 * scale);
        cairo_stroke(cr);
        cairo_restore(cr);
    }

    static void drawParticles(cairo_t* cr, const CatPhysics& ph) {
        for (const auto& p : ph.sparkles) {
            double t = std::min(1.0, (double)p.age / std::max(0.01f, p.lifetime));
            double a = std::sin(t * PI);
            if (a < 0.02) continue;
            if (ph.isAngryVisible() && !p.isSleepZ) continue;

            if (p.isSleepZ) {
                drawSleepZ(cr, p.position, 0.9 + t * 0.6, a);
                continue;
            }

            double r = (6.5 + t * 4.0) * 1.7;
            cairo_save(cr);
            cairo_translate(cr, p.position.x, p.position.y);
            cairo_set_source_rgba(cr, 0, 0, 0, 0);
            if (p.variant == 1) {
                double rf = r * 0.82;
                setColor(cr, {1.0, 158.0 / 255, 198.0 / 255, a});
                for (int i = 0; i < 5; ++i) {
                    cairo_save(cr);
                    cairo_rotate(cr, i * 72 * PI / 180);
                    cairo_translate(cr, rf * 0.78, 0);
                    ellipse(cr, 0, 0, rf * 0.36, rf * 0.30);
                    cairo_fill(cr);
                    cairo_restore(cr);
                }
                setColor(cr, {1.0, 226.0 / 255, 120.0 / 255, a});
                ellipse(cr, 0, 0, rf * 0.24, rf * 0.24);
                cairo_fill(cr);
            } else {
                setColor(cr, {1.0, 214.0 / 255, 74.0 / 255, a});
                double inner = r * 0.28;
                cairo_new_path(cr);
                cairo_move_to(cr, 0, -r);
                cairo_curve_to(cr, inner, -inner, inner, -inner, r, 0);
                cairo_curve_to(cr, inner, inner, inner, inner, 0, r);
                cairo_curve_to(cr, -inner, inner, -inner, inner, -r, 0);
                cairo_curve_to(cr, -inner, -inner, -inner, -inner, 0, -r);
                cairo_close_path(cr);
                cairo_fill(cr);
            }
            cairo_restore(cr);
        }
    }
};
