#pragma once
// ---------------------------------------------------------------------------
// KaKaCat 贴图皮肤（Image Skin）运行时 —— Windows / GDI+
//
//  v2 变更：
//   1. 性能：只绘制图层有效像素区域（content rect），采样从 Bicubic 降到
//      HighQualityBilinear —— 逐帧开销降到原来的 1/5 左右
//   2. 表情：面部层叠加视差位移 + 横向/纵向压缩，做出 2.5D 转头透视
//   3. 尾巴：帧之间交叉淡入 + 连续摆动，不再是硬切
//   4. 耳朵：先跟随头部旋转（绕脖子轴），再绕耳根自转，位置不再错位
//   5. Q 弹：把 bodySquash 的形变放大 2.4 倍，头随身体一起下沉
//   6. armMode=swap：press 图本身是按下姿态时，只换图不旋转
// ---------------------------------------------------------------------------
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <objidl.h>
#include <gdiplus.h>
#include <string>
#include <vector>
#include <map>
#include <fstream>
#include <sstream>
#include <cstdio>
#include <cstdlib>
#include <cmath>
#include <algorithm>
#include <cstdint>

#include "CatPhysics.hpp"
#include "VectorSkin.hpp"
#include "TracedSkin.hpp"

// ------------------------------- 迷你 JSON --------------------------------
namespace skinjson {

struct Value {
    enum Type { NUL, BOOL, NUM, STR, ARR, OBJ } type = NUL;
    bool b = false;
    double num = 0.0;
    std::string str;
    std::vector<Value> arr;
    std::vector<std::pair<std::string, Value> > obj;

    const Value* get(const char* k) const {
        if (type != OBJ) return nullptr;
        for (size_t i = 0; i < obj.size(); ++i) {
            if (obj[i].first == k) return &obj[i].second;
        }
        return nullptr;
    }
    const Value* at(size_t i) const {
        return (type == ARR && i < arr.size()) ? &arr[i] : nullptr;
    }
    double number(double def) const { return type == NUM ? num : def; }
    std::string text() const { return type == STR ? str : std::string(); }
};

class Parser {
public:
    explicit Parser(const std::string& src) : s_(src), i_(0) {}

    bool parse(Value& out) {
        skipWs();
        if (!parseValue(out)) return false;
        skipWs();
        return true;

    }

private:
    const std::string& s_;
    size_t i_;

    void skipWs() {
        while (i_ < s_.size()) {
            char c = s_[i_];
            if (c == ' ' || c == '\t' || c == '\n' || c == '\r') ++i_;
            else break;
        }
    }
    bool eat(char c) {
        skipWs();
        if (i_ < s_.size() && s_[i_] == c) { ++i_; return true; }
        return false;
    }
    bool parseValue(Value& v) {
        skipWs();
        if (i_ >= s_.size()) return false;
        char c = s_[i_];
        if (c == '{') return parseObject(v);
        if (c == '[') return parseArray(v);
        if (c == '"') { v.type = Value::STR; return parseString(v.str); }
        if (c == 't') {
            if (s_.compare(i_, 4, "true") == 0) { i_ += 4; v.type = Value::BOOL; v.b = true; return true; }
            return false;
        }
        if (c == 'f') {
            if (s_.compare(i_, 5, "false") == 0) { i_ += 5; v.type = Value::BOOL; v.b = false; return true; }
            return false;
        }
        if (c == 'n') {
            if (s_.compare(i_, 4, "null") == 0) { i_ += 4; v.type = Value::NUL; return true; }
            return false;
        }
        return parseNumber(v);
    }
    bool parseNumber(Value& v) {
        skipWs();
        const char* start = s_.c_str() + i_;
        char* end = nullptr;
        double d = std::strtod(start, &end);
        if (end == start) return false;
        i_ += (size_t)(end - start);
        v.type = Value::NUM;
        v.num = d;
        return true;
    }
    bool parseString(std::string& out) {
        if (!eat('"')) return false;
        out.clear();
        while (i_ < s_.size()) {
            char c = s_[i_++];
            if (c == '"') return true;
            if (c == '\\' && i_ < s_.size()) {
                char e = s_[i_++];
                switch (e) {
                    case '"':  out += '"';  break;
                    case '\\': out += '\\'; break;
                    case '/':  out += '/';  break;
                    case 'b':  out += '\b'; break;
                    case 'f':  out += '\f'; break;
                    case 'n':  out += '\n'; break;
                    case 'r':  out += '\r'; break;
                    case 't':  out += '\t'; break;
                    case 'u': {
                        if (i_ + 4 <= s_.size()) {
                            unsigned int cp = 0;
                            for (int k = 0; k < 4; ++k) {
                                char h = s_[i_ + k];
                                cp <<= 4;
                                if (h >= '0' && h <= '9') cp |= (unsigned)(h - '0');
                                else if (h >= 'a' && h <= 'f') cp |= (unsigned)(h - 'a' + 10);
                                else if (h >= 'A' && h <= 'F') cp |= (unsigned)(h - 'A' + 10);
                            }
                            i_ += 4;
                            if (cp < 0x80) {
                                out += (char)cp;
                            } else if (cp < 0x800) {
                                out += (char)(0xC0 | (cp >> 6));
                                out += (char)(0x80 | (cp & 0x3F));
                            } else {
                                out += (char)(0xE0 | (cp >> 12));
                                out += (char)(0x80 | ((cp >> 6) & 0x3F));
                                out += (char)(0x80 | (cp & 0x3F));
                            }
                        }
                        break;
                    }
                    default: out += e; break;
                }
            } else {
                out += c;
            }
        }
        return false;
    }
    bool parseArray(Value& v) {
        if (!eat('[')) return false;
        v.type = Value::ARR;
        skipWs();
        if (eat(']')) return true;
        for (;;) {
            Value item;
            if (!parseValue(item)) return false;
            v.arr.push_back(item);
            skipWs();
            if (eat(',')) continue;
            if (eat(']')) return true;
            return false;
        }
    }
    bool parseObject(Value& v) {
        if (!eat('{')) return false;
        v.type = Value::OBJ;
        skipWs();
        if (eat('}')) return true;
        for (;;) {
            std::string key;
            skipWs();
            if (!parseString(key)) return false;
            if (!eat(':')) return false;
            Value item;
            if (!parseValue(item)) return false;
            v.obj.push_back(std::make_pair(key, item));
            skipWs();
            if (eat(',')) continue;
            if (eat('}')) return true;
            return false;
        }
    }
};

} // namespace skinjson

// ---------------------------- 道具配色 -------------------------------------
struct PropPalette {
    bool enabled = false;
    Gdiplus::Color mouseBody{ 255, 244, 242, 236 };
    Gdiplus::Color mouseBorder{ 255, 36, 36, 41 };
    Gdiplus::Color mouseWheel{ 255, 245, 176, 41 };
    Gdiplus::Color kbCase{ 255, 26, 26, 31 };
    Gdiplus::Color kbDeck{ 255, 36, 36, 41 };
    Gdiplus::Color kbKey{ 255, 247, 246, 240 };
    Gdiplus::Color kbKeyBorder{ 190, 199, 196, 189 };
    Gdiplus::Color kbAccent{ 255, 247, 179, 41 };
    Gdiplus::Color kbGlow{ 255, 215, 255, 57 };
};

// ------------------------------ 贴图皮肤 -----------------------------------
class ImageSkin {
public:
    static ImageSkin& instance() {
        static ImageSkin inst;
        return inst;
    }

    bool active() const { return active_; }
    bool hasLayer(const std::string& key) const { return layers_.find(key) != layers_.end(); }
    const PropPalette& palette() const { return palette_; }
    const std::wstring& directory() const { return dir_; }
    const std::wstring& title() const { return title_; }

    void unload() {
        for (std::map<std::string, Gdiplus::Bitmap*>::iterator it = layers_.begin(); it != layers_.end(); ++it) {
            delete it->second;
        }
        layers_.clear();
        for (std::map<std::string, Gdiplus::Bitmap*>::iterator si = scaled_.begin(); si != scaled_.end(); ++si) {
            delete si->second;
        }
        scaled_.clear();
        scaledW_ = 0;
        scaledH_ = 0;
        content_.clear();
        tailFrames_.clear();
        active_ = false;
        dir_.clear();
        title_.clear();
        palette_ = PropPalette();
        armSwapOnly_ = false;
    }

    bool load(const std::wstring& dir) {
        unload();
        std::string raw;
        if (!readFileUtf8(joinPath(dir, L"skin.json"), raw)) return false;

        skinjson::Parser parser(raw);
        skinjson::Value root;
        if (!parser.parse(root) || root.type != skinjson::Value::OBJ) return false;

        canvasW_ = 360.0f;
        canvasH_ = 320.0f;
        if (const skinjson::Value* cv = root.get("canvas")) {
            if (const skinjson::Value* w = cv->at(0)) canvasW_ = (float)w->number(360.0);
            if (const skinjson::Value* h = cv->at(1)) canvasH_ = (float)h->number(320.0);
        }
        if (canvasW_ < 2.0f || canvasH_ < 2.0f) { canvasW_ = 360.0f; canvasH_ = 320.0f; }

        title_ = utf8ToWide(root.get("name") ? root.get("name")->text() : std::string("Skin"));

        armSwapOnly_ = false;
        if (const skinjson::Value* am = root.get("armMode")) {
            if (am->text() == "swap") armSwapOnly_ = true;
        }

        // 默认锚点（原版猫），skin.json 里写了就覆盖
        seat_      = Pt{ 184.0f, 226.0f };
        head_      = Pt{ 184.0f, 126.0f };
        headPivot_ = Pt{ 184.0f, 150.0f };
        eyeL_      = Pt{ 166.8f, 124.0f };
        eyeR_      = Pt{ 201.2f, 124.0f };
        earL_      = Pt{ 175.0f, 110.0f };
        earR_      = Pt{ 193.0f, 110.0f };
        shoulderL_ = Pt{ 164.0f, 183.0f };
        shoulderR_ = Pt{ 204.0f, 183.0f };
        pawL_      = Pt{ 164.0f, 235.0f };
        pawR_      = Pt{ 204.0f, 235.0f };
        hindFoot_  = Pt{ 214.0f, 234.0f };
        tailRoot_  = Pt{ 218.0f, 220.0f };
        mouse_     = Pt{  78.0f, 258.0f };
        zoneHead_  = makeEllipse(184.0f, 124.0f, 44.0f, 38.0f);
        zoneBody_  = makeEllipse(184.0f, 196.0f, 58.0f, 56.0f);
        zoneBoard_ = makeRect(58.0f, 232.0f, 236.0f, 64.0f);

        if (const skinjson::Value* a = root.get("anchors")) {
            readPt(a, "seat", seat_);
            readPt(a, "head", head_);
            readPt(a, "headPivot", headPivot_);
            readPt(a, "eyeL", eyeL_);
            readPt(a, "eyeR", eyeR_);
            readPt(a, "earL", earL_);
            readPt(a, "earR", earR_);
            readPt(a, "shoulderL", shoulderL_);
            readPt(a, "shoulderR", shoulderR_);
            readPt(a, "pawL", pawL_);
            readPt(a, "pawR", pawR_);
            readPt(a, "hindFoot", hindFoot_);
            readPt(a, "tailRoot", tailRoot_);
            readPt(a, "mouse", mouse_);
        }
        if (const skinjson::Value* z = root.get("hitZones")) {
            readZone(z, "head", zoneHead_);
            readZone(z, "body", zoneBody_);
            readZone(z, "board", zoneBoard_);
        }

        vectorMode_ = false;
        if (const skinjson::Value* r = root.get("renderer")) {
            vectorMode_ = (r->text() == "vector");
            tracedMode_ = (r->text() == "traced");
        }
        if (const skinjson::Value* v = root.get("vector")) {
            readColorField(v, "bodyColor", vp_.body);
            readColorField(v, "outlineColor", vp_.outline);
            readColorField(v, "eyeColor", vp_.eye);
            readColorField(v, "mouthColor", vp_.mouth);
            readColorField(v, "tailColor", vp_.tail);
            readFloatField(v, "headX", vp_.headX);
            readFloatField(v, "headY", vp_.headY);
            readFloatField(v, "headW", vp_.headW);
            readFloatField(v, "headH", vp_.headH);
            readFloatField(v, "earH", vp_.earH);
            readFloatField(v, "eyeSpacing", vp_.eyeSpacing);
            readFloatField(v, "eyeY", vp_.eyeY);
            readFloatField(v, "eyeRx", vp_.eyeRx);
            readFloatField(v, "eyeRy", vp_.eyeRy);
            readFloatField(v, "eyeDepth", vp_.eyeDepth);
            readFloatField(v, "mouthY", vp_.mouthY);
            readFloatField(v, "mouthW", vp_.mouthW);
            readFloatField(v, "bodyX", vp_.bodyX);
            readFloatField(v, "bodyY", vp_.bodyY);
            readFloatField(v, "bodyW", vp_.bodyW);
            readFloatField(v, "bodyH", vp_.bodyH);
            readFloatField(v, "shoulderLX", vp_.shoulderLX);
            readFloatField(v, "shoulderLY", vp_.shoulderLY);
            readFloatField(v, "shoulderRX", vp_.shoulderRX);
            readFloatField(v, "shoulderRY", vp_.shoulderRY);
            readFloatField(v, "tailX", vp_.tailRootX);
            readFloatField(v, "tailY", vp_.tailRootY);
            readFloatField(v, "tailLen", vp_.tailLen);
            readFloatField(v, "tailW", vp_.tailW);
            readFloatField(v, "outlineW", vp_.outlineW);
        }

        palette_ = PropPalette();
        if (const skinjson::Value* props = root.get("props")) {
            palette_.enabled = true;
            readColor(props, "mouse", "body", palette_.mouseBody);
            readColor(props, "mouse", "border", palette_.mouseBorder);
            readColor(props, "mouse", "wheel", palette_.mouseWheel);
            readColor(props, "keyboard", "case", palette_.kbCase);
            readColor(props, "keyboard", "deck", palette_.kbDeck);
            readColor(props, "keyboard", "key", palette_.kbKey);
            readColor(props, "keyboard", "keyBorder", palette_.kbKeyBorder);
            readColor(props, "keyboard", "accent", palette_.kbAccent);
            readColor(props, "keyboard", "glow", palette_.kbGlow);
        }

        const skinjson::Value* layers = root.get("layers");
        if (!layers || layers->type != skinjson::Value::OBJ) {
            if (vectorMode_) { dir_ = dir; active_ = true; return true; }
            if (tracedMode_) {
                if (!loadTraced(dir)) return false;
                dir_ = dir; active_ = true; return true;
            }
            return false;
        }
        if (!vectorMode_ && !bindFrom(layers, "body", "body", dir)) { unload(); return false; }
        if (vectorMode_) { dir_ = dir; active_ = true; return true; }
        bindFrom(layers, "head", "head", dir);
        bindFrom(layers, "keyboard", "keyboard", dir);
        bindFrom(layers, "mouse", "mouseProp", dir);
        bindFrom(layers, "leg_hind", "leg_hind", dir);
        bindFrom(layers, "pill", "pill", dir);

        if (const skinjson::Value* eyes = layers->get("eyes")) {
            bindNested(eyes, "open", "eyes.open", dir);
            bindNested(eyes, "closed", "eyes.closed", dir);
            bindNested(eyes, "happy", "eyes.happy", dir);
            bindNested(eyes, "hunt", "eyes.special", dir);
            bindNested(eyes, "special", "eyes.special", dir);
        }
        if (const skinjson::Value* e = layers->get("ear_left")) {
            bindNested(e, "alert", "ear_left.alert", dir);
            bindNested(e, "fold", "ear_left.fold", dir);
        }
        if (const skinjson::Value* e = layers->get("ear_right")) {
            bindNested(e, "alert", "ear_right.alert", dir);
            bindNested(e, "fold", "ear_right.fold", dir);
        }
        if (const skinjson::Value* a = layers->get("arm_left")) {
            bindNested(a, "idle", "arm_left.idle", dir);
            bindNested(a, "press", "arm_left.press", dir);
        }
        if (const skinjson::Value* a = layers->get("arm_right")) {
            bindNested(a, "idle", "arm_right.idle", dir);
            bindNested(a, "press", "arm_right.press", dir);
        }
        if (const skinjson::Value* a = layers->get("arm")) {
            bindNested(a, "idle", "arm.idle", dir);
            bindNested(a, "press", "arm.press", dir);
        }
        if (const skinjson::Value* tail = layers->get("tail")) {
            if (tail->type == skinjson::Value::ARR) {
                for (size_t i = 0; i < tail->arr.size(); ++i) {
                    std::string key = std::string("tail.") + toStr((int)i);
                    if (bindFile(tail->arr[i].text(), key, dir)) tailFrames_.push_back(key);
                }
            } else if (tail->type == skinjson::Value::STR) {
                if (bindFile(tail->text(), "tail.0", dir)) tailFrames_.push_back("tail.0");
            }
        }

        dir_ = dir;
        active_ = true;
        return true;
    }

    int hitZoneAt(Pt p, const CatPhysics& physics) const {
        if (!active_) return 0;

        Pt headCenter = headWithMotion(physics);
        Zone headZone = zoneHead_;
        headZone.a += headCenter.x - head_.x;
        headZone.b += headCenter.y - head_.y;

        if (headZone.type == Zone::Ellipse) {
            float dx = (p.x - headZone.a) / std::max(1.0f, headZone.c);
            float dy = (p.y - headZone.b) / std::max(1.0f, headZone.d);
            if (dx * dx + dy * dy <= 1.0f) return 1;
        } else if (containsRect(headZone, p)) {
            return 1;
        }
        if (zoneBody_.type == Zone::Ellipse) {
            float dx = (p.x - zoneBody_.a) / std::max(1.0f, zoneBody_.c);
            float dy = (p.y - zoneBody_.b) / std::max(1.0f, zoneBody_.d);
            if (dx * dx + dy * dy <= 1.0f) return 2;
        } else if (containsRect(zoneBody_, p)) {
            return 2;
        }
        if (containsRect(zoneBoard_, p)) return 2;
        return 0;
    }

    void drawLayers(Gdiplus::Graphics& g, const CatPhysics& physics) {
        using namespace Gdiplus;
        if (!active_) return;
        if (vectorMode_) { vectorskin::draw(g, vp_, physics); return; }
        if (tracedMode_) { drawTraced(g, physics); return; }

        // 目标像素尺寸 = 逻辑画布 × 当前窗口缩放；一次性高质量缩放，之后每帧 1:1 贴图
        {
            Matrix m;
            if (g.GetTransform(&m) == Ok) {
                REAL elems[6] = { 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f };
                m.GetElements(elems);
                const REAL sx = elems[0];
                if (sx > 0.05f && sx < 20.0f) ensureScaled(sx);
            }
        }

        const float tau = 6.2831853f;
        const float breath = std::sin(physics.time * 2.1f) * 1.6f;
        const float yaw = physics.headYaw.value;
        const float pitch = physics.headPitch.value;
        const float tiltDeg = physics.headTilt.value * 57.2957795f;
        // 上下分别处理：向上窄（-0.30）向下宽（0.92），各自归一化；向下的分离位移更大
        // 向下 = PASS-11 的原始数据；向上 = PASS-13 的归一化数据（两版各取所需）
        const bool lookingDown = (pitch >= 0.0f);
        float pitchFaceShift, pitchSplitShift, pitchHeadSy;
        if (lookingDown) {
            pitchFaceShift  = pitch * 9.0f;      // PASS-11
            pitchSplitShift = pitch * 13.0f;     // PASS-11
            pitchHeadSy     = 1.02f - pitch * 0.07f;
        } else {
            const float a = -std::min(1.0f, -pitch / 0.30f);
            pitchFaceShift  = a * 12.0f;         // PASS-13
            pitchSplitShift = a * 16.0f;         // PASS-13
            pitchHeadSy     = 1.02f - a * 0.08f;
        }

        Pt headCenter = headWithMotion(physics);
        float hdx = headCenter.x - head_.x;
        float hdy = headCenter.y - head_.y;

        // Q 弹：把弹簧形变放大，读起来才有弹性
        const float squash = physics.bodySquash.value;
        const float sqY = 1.0f + (squash - 1.0f) * 0.70f;
        const float sqX = 1.0f - (squash - 1.0f) * 0.75f;
        const float breathWave = std::sin(physics.time * 2.1f);
        // 受惊：先压扁蓄力，再弹起（双击触发）
        const float sqYb = sqY * (1.0f + breathWave * 0.038f);
        const float sqXb = sqX * (1.0f - breathWave * 0.024f);
        const float sqHead = (1.0f - sqYb) * 24.0f;   // 身体压扁时头跟着下沉

        g.SetInterpolationMode(InterpolationModeHighQualityBilinear);
        g.SetPixelOffsetMode(PixelOffsetModeHighQuality);

        auto draw = [&](const std::string& key, float dx = 0.0f, float dy = 0.0f,
                        float rotA = 0.0f, Pt pivotA = Pt{ 0.0f, 0.0f },
                        float rotB = 0.0f, Pt pivotB = Pt{ 0.0f, 0.0f },
                        float sx = 1.0f, float sy = 1.0f, float alpha = 1.0f) {
            std::map<std::string, Bitmap*>::iterator it = layers_.find(key);
            if (it == layers_.end() || !it->second) return;
            if (alpha <= 0.004f) return;
            Bitmap* bmp = it->second;
            std::map<std::string, Bitmap*>::iterator si = scaled_.find(key);
            if (si != scaled_.end() && si->second) bmp = si->second;

            GraphicsState st = g.Save();
            g.TranslateTransform(dx, dy);

            const bool hasA = (rotA != 0.0f || sx != 1.0f || sy != 1.0f);
            if (hasA) {
                g.TranslateTransform(pivotA.x, pivotA.y);
                if (rotA != 0.0f) g.RotateTransform(rotA);
                if (sx != 1.0f || sy != 1.0f) g.ScaleTransform(sx, sy);
                g.TranslateTransform(-pivotA.x, -pivotA.y);
            }
            if (rotB != 0.0f) {
                g.TranslateTransform(pivotB.x, pivotB.y);
                g.RotateTransform(rotB);
                g.TranslateTransform(-pivotB.x, -pivotB.y);
            }

            // 只绘制有效像素区域，透明部分不参与采样
            RectF src = contentRect(key);
            if (si != scaled_.end() && si->second) {
                std::map<std::string, Bitmap*>::iterator oi = layers_.find(key);
                if (oi != layers_.end() && oi->second) {
                    const float sc = (float)bmp->GetWidth() / (float)oi->second->GetWidth();
                    src = RectF(src.X * sc, src.Y * sc, src.Width * sc, src.Height * sc);
                }
            }
            const float k = canvasW_ / (float)bmp->GetWidth();
            RectF dst(src.X * k, src.Y * k, src.Width * k, src.Height * k);
            if (alpha >= 0.999f) {
                g.DrawImage(bmp, dst, src.X, src.Y, src.Width, src.Height, UnitPixel);
            } else {
                ImageAttributes ia;
                ColorMatrix cm = {};
                cm.m[0][0] = cm.m[1][1] = cm.m[2][2] = 1.0f;
                cm.m[3][3] = std::min(1.0f, std::max(0.0f, alpha));
                cm.m[4][4] = 1.0f;
                ia.SetColorMatrix(&cm);
                g.DrawImage(bmp, dst, src.X, src.Y, src.Width, src.Height, UnitPixel, &ia);
            }
            g.Restore(st);
        };

        // 1 鼠标道具
        {
            float press = std::max(physics.mousePressLeft.value, physics.mousePressRight.value) * 1.6f;
            draw("mouseProp", physics.mouseOffset.point().x, physics.mouseOffset.point().y + press);
        }
        // 2 键盘
        draw("keyboard");

        // 3 尾巴：帧间交叉淡入 + 连续摆动（3 帧也不生硬）
        if (!tailFrames_.empty()) {
            float phase = std::fmod(physics.tailPhase, tau);
            if (phase < 0.0f) phase += tau;
            const float fpos = phase / tau * (float)tailFrames_.size();
            const size_t i0 = (size_t)fpos % tailFrames_.size();
            const size_t i1 = (i0 + 1) % tailFrames_.size();
            const float frac = fpos - std::floor(fpos);
            const float wob = std::sin(physics.tailPhase) * 5.0f
                            + physics.huntIntensity.value * std::sin(physics.tailPhase * 2.3f) * 3.0f;
            if (tailFrames_.size() == 1 || frac < 0.02f) {
                draw(tailFrames_[i0], 0, 0, 0, Pt{0,0}, wob, tailRoot_);
            } else {
                draw(tailFrames_[i0], 0, 0, 0, Pt{0,0}, wob, tailRoot_, 1, 1, 1.0f - frac);
                draw(tailFrames_[i1], 0, 0, 0, Pt{0,0}, wob, tailRoot_, 1, 1, frac);
            }
        }

        // 4 后脚彩蛋
        if (physics.hindFootActive.value > 0.03f) {
            Pt target = physics.hindFoot.point();
            draw("leg_hind", (target.x - hindFoot_.x) * 0.9f, (target.y - hindFoot_.y) * 0.9f,
                 0.0f, hindFoot_, 0.0f, Pt{0,0}, 1.0f, 1.0f,
                 std::min(1.0f, physics.hindFootActive.value * 2.0f));
        }

        // 5 身体（呼吸 / 倾斜 / Q 弹挤压）
        draw("body", physics.bodyShiftX.value, breath * 0.35f,
             physics.bodyTilt.value * 57.2957795f, seat_, 0.0f, Pt{0,0}, sqX, sqY);

        // 6 耳朵：先跟头转（绕脖子轴），再绕耳根自转 —— 位置不再错位
        {
            const bool fold = physics.isHappyClosedEyes();
            const float twitch = -physics.earTwitch.value * 2.2f;
            const std::string lk = fold ? std::string("ear_left.fold") : std::string("ear_left.alert");
            const std::string rk = fold ? std::string("ear_right.fold") : std::string("ear_right.alert");
            draw(layers_.count(lk) ? lk : std::string("ear_left.alert"),
                 hdx, hdy + sqHead, tiltDeg, headPivot_, fold ? 0.0f : twitch, earL_);
            draw(layers_.count(rk) ? rk : std::string("ear_right.alert"),
                 hdx, hdy + sqHead, tiltDeg, headPivot_, fold ? 0.0f : -twitch, earR_);
        }

        // 7 头：转头时轻微侧转 + 横向压缩，和面部表情一起构成 2.5D
        {
            const float headRot = tiltDeg + yaw * 3.2f;
            const float headSx = 1.0f - std::fabs(yaw) * 0.06f;
            draw("head", hdx, hdy + sqHead, headRot, headPivot_, 0.0f, Pt{0,0}, headSx, 1.0f);
        }

        // 8 面部表情：额外的视差位移 + 透视压缩（眼睛/嘴会"转到侧面"）
        {
            std::string eyeKey = "eyes.open";
            if (physics.isHappyClosedEyes()) eyeKey = "eyes.happy";
            else if (physics.effectiveEyeClosure() > 0.55f) eyeKey = "eyes.closed";
            else if (physics.huntIntensity.value > 0.35f) eyeKey = "eyes.special";
            if (!layers_.count(eyeKey)) eyeKey = "eyes.open";
            if (!layers_.count(eyeKey)) eyeKey = "eyes.closed";
            if (layers_.count(eyeKey)) {
                Pt gaze = physics.eyeGaze.point();
                const float faceDx = hdx + yaw * 6.0f + gaze.x * 2.0f;
                const float faceDy = hdy + sqHead + pitch * 3.6f + gaze.y * 1.6f;
                const float faceRot = tiltDeg + yaw * 4.5f;
                const float faceSx = 1.0f - std::fabs(yaw) * 0.17f;
                const float faceSy = 1.0f - std::fabs(pitch) * 0.10f;
                draw(eyeKey, faceDx, faceDy, faceRot, headPivot_, 0.0f, Pt{0,0}, faceSx, faceSy);
            }
        }

        // 9 前爪
        {
            drawArm(draw, "arm_left", shoulderL_, physics.leftPaw.point(),
                    physics.leftPawTyping || physics.leftPawOnMouse, pawL_);
            drawArm(draw, "arm_right", shoulderR_, physics.rightPaw.point(),
                    physics.rightPawTyping, pawR_);
            if (layers_.count("arm.idle") || layers_.count("arm.press")) {
                const bool press = physics.leftPawTyping || physics.rightPawTyping;
                draw(press && layers_.count("arm.press") ? std::string("arm.press") : std::string("arm.idle"));
            }
        }
    }

private:
    struct Zone {
        enum Kind { Ellipse, Rect } type = Ellipse;
        float a = 0.0f, b = 0.0f, c = 0.0f, d = 0.0f;
    };

    ImageSkin() {}

    static Zone makeEllipse(float cx, float cy, float rx, float ry) {
        Zone z; z.type = Zone::Ellipse; z.a = cx; z.b = cy; z.c = rx; z.d = ry; return z;
    }
    static Zone makeRect(float x, float y, float w, float h) {
        Zone z; z.type = Zone::Rect; z.a = x; z.b = y; z.c = w; z.d = h; return z;
    }
    static bool containsRect(const Zone& z, Pt p) {
        return p.x >= z.a && p.x <= z.a + z.c && p.y >= z.b && p.y <= z.b + z.d;
    }

    Pt headWithMotion(const CatPhysics& physics) const {
        const float breath = std::sin(physics.time * 2.1f) * 1.6f;
        Pt c;
        c.x = head_.x + physics.bodyShiftX.value + physics.bodyTilt.value * 36.0f + physics.headYaw.value * 7.5f;
        c.y = head_.y + physics.headOffsetY.value + physics.headPitch.value * 4.8f + breath * 1.1f;
        return c;
    }

    void ensureScaled(float targetScale) {
        int w = (int)std::lround((double)canvasW_ * targetScale);
        int h = (int)std::lround((double)canvasH_ * targetScale);
        if (w < 32) w = 32;
        if (h < 32) h = 32;
        if (w == scaledW_ && h == scaledH_ && !scaled_.empty()) return;

        for (std::map<std::string, Gdiplus::Bitmap*>::iterator si = scaled_.begin(); si != scaled_.end(); ++si) {
            delete si->second;
        }
        scaled_.clear();

        for (std::map<std::string, Gdiplus::Bitmap*>::iterator it = layers_.begin(); it != layers_.end(); ++it) {
            Gdiplus::Bitmap* src = it->second;
            if (!src) continue;
            Gdiplus::Bitmap* dst = new Gdiplus::Bitmap(w, h, PixelFormat32bppPARGB);
            if (!dst || dst->GetLastStatus() != Gdiplus::Ok) { delete dst; continue; }
            {
                Gdiplus::Graphics gs(dst);
                gs.SetCompositingMode(Gdiplus::CompositingModeSourceCopy);
                gs.SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBicubic);
                gs.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHighQuality);
                gs.DrawImage(src, Gdiplus::RectF(0.0f, 0.0f, (float)w, (float)h),
                             0.0f, 0.0f, (float)src->GetWidth(), (float)src->GetHeight(), Gdiplus::UnitPixel);
            }
            scaled_[it->first] = dst;
        }
        scaledW_ = w;
        scaledH_ = h;
    }


    // ---------------- traced (vector contou) rendering ----------------
    bool readTracedShape(const skinjson::Value& v, TracedLayer& layer) {
        if (const skinjson::Value* f = v.get("fill")) parseHexColor(f->text(), layer.fill);
        if (const skinjson::Value* st = v.get("stroke")) parseHexColor(st->text(), layer.stroke);
        if (const skinjson::Value* w = v.get("strokeW")) layer.strokeW = (float)w->number(6.0);
        if (const skinjson::Value* cs = v.get("contours")) {
            for (size_t k = 0; k < cs->arr.size(); ++k) {
                TracedContour c;
                const skinjson::Value& arr = cs->arr[k];
                for (size_t m = 0; m < arr.arr.size(); ++m) {
                    const skinjson::Value& pt = arr.arr[m];
                    if (pt.arr.size() >= 2) {
                        c.pts.push_back(Gdiplus::PointF((float)pt.arr[0].number(0.0),
                                                        (float)pt.arr[1].number(0.0)));
                    }
                }
                if (c.pts.size() >= 3) layer.contours.push_back(c);
            }
        }
        return !layer.contours.empty();
    }

    bool loadTraced(const std::wstring& dir) {
        std::string raw;
        if (!readFileUtf8(joinPath(dir, L"traced.json"), raw)) return false;
        skinjson::Parser parser(raw);
        skinjson::Value root;
        if (!parser.parse(root) || root.type != skinjson::Value::OBJ) return false;
        traced_.clear();
        tailNames_.clear();
        for (size_t i = 0; i < root.obj.size(); ++i) {
            const std::string& name = root.obj[i].first;
            const skinjson::Value& v = root.obj[i].second;
            // 支持两种格式：单个 shape 对象，或 shape 数组（每块独立配色）
            if (v.type == skinjson::Value::ARR) {
                for (size_t s = 0; s < v.arr.size(); ++s) {
                    TracedLayer layer;
                    layer.name = name;
                    if (readTracedShape(v.arr[s], layer)) traced_.layers().push_back(layer);
                }
            } else if (v.type == skinjson::Value::OBJ) {
                TracedLayer layer;
                layer.name = name;
                if (readTracedShape(v, layer)) traced_.layers().push_back(layer);
            }
            if (name.rfind("tail_", 0) == 0) tailNames_.push_back(name);
        }
        std::sort(tailNames_.begin(), tailNames_.end());
        return !traced_.empty();
    }

    void drawTracedArm(Gdiplus::Graphics& g, const CatPhysics& physics, bool left) {
        using namespace Gdiplus;
        const std::string idleName = left ? "arm_left_idle" : "arm_right_idle";
        const std::string pressName = left ? "arm_left_press" : "arm_right_press";

        Pt p = left ? physics.leftPaw.point() : physics.rightPaw.point();
        Pt rest = left ? CatPhysics::LeftPawRest : CatPhysics::RightPawRest;
        const bool typing = left ? physics.leftPawTyping : physics.rightPawTyping;
        static const bool forceMouse = [](){ const char* s = getenv("KC_FORCEMOUSE"); return s && s[0]=='1'; }();
        const bool onMouse = left ? (physics.leftPawOnMouse || forceMouse) : false;
        const float bodyFollowX = physics.bodyShiftX.value * 0.35f;
        const float bodyFollowY = (1.0f - (1.0f + (physics.bodySquash.value - 1.0f) * 0.70f)) * 24.0f;

        // 肩点：先按身体变换算出屏幕坐标（身体伸缩/移动时肩点跟着走）
        const float shLX = left ? shoulderL_.x : shoulderR_.x;
        const float shLY = left ? shoulderL_.y : shoulderR_.y;
        float shX = shLX, shY = shLY;
        {
            const float rad0 = bodyDrawRot_ * 0.0174532925f;
            const float c0 = std::cos(rad0), s0 = std::sin(rad0);
            const float px0 = (shLX - bodyDrawPivotX_) * bodyDrawSx_;
            const float py0 = (shLY - bodyDrawPivotY_) * bodyDrawSy_;
            shX = bodyDrawPivotX_ + px0 * c0 - py0 * s0 + bodyDrawDx_;
            shY = bodyDrawPivotY_ + px0 * s0 + py0 * c0;
        }
        if (onMouse) {
            static float mOff = -1.0f;
            if (mOff < 0.0f) { const char* s = getenv("KC_MSHOULDER"); mOff = s ? (float)atof(s) : 3.0f; }
            shX += (left ? -mOff : mOff);
            shY += 3.0f;
        }

        if (typing || onMouse) {
            if (onMouse) { Pt m{78.0f, 258.0f}; if (forceMouse) { p = m; } }

            // 爪尖的局部坐标（离肩最远的点）
            float tipLX = 0.0f, tipLY = 12.0f, restD = 12.0f;
            if (const TracedLayer* armL = traced_.find(pressName)) {
                float best = 0.0f;
                for (size_t c = 0; c < armL->contours.size(); ++c) {
                    const std::vector<PointF>& pts = armL->contours[c].pts;
                    for (size_t k = 0; k < pts.size(); ++k) {
                        const float dx0 = pts[k].X - shLX, dy0 = pts[k].Y - shLY;
                        const float d = std::sqrt(dx0 * dx0 + dy0 * dy0);
                        if (d > best) { best = d; tipLX = dx0; tipLY = dy0; }
                    }
                }
                if (best > 3.0f) restD = best;
            }

            const float ddx = p.x - shX;
            const float ddy = p.y - shY;
            const float dist = std::sqrt(ddx * ddx + ddy * ddy);
            const float stretch = std::max(0.90f, std::min(5.0f, dist / std::max(10.0f, restD)));

            // 根固定：把「拉伸后的爪尖向量」旋转到目标方向 -> 爪尖落在目标上，根不动
            const float vx = tipLX;
            const float vy = tipLY * stretch;
            float angDeg = (std::atan2(ddy, ddx) - std::atan2(vy, vx)) * 57.2957795f;
            while (angDeg > 180.0f) angDeg -= 360.0f;
            while (angDeg < -180.0f) angDeg += 360.0f;

            // 只在「拉很长」时轻微加宽，把尖端收圆一点；日常长度不受影响
            const float over = std::max(0.0f, stretch - 1.15f);
            const float widthMul = std::min(1.45f, 1.0f + over * 0.18f);

            traced_.drawAll(g, pressName, shX - shLX, shY - shLY, angDeg,
                            PointF(shLX, shLY), 0.0f, PointF(0, 0), widthMul, stretch);
        } else {
            // 待机：用与身体完全相同的变换（绕脚底线缩放/旋转），所以呼吸压缩时手臂跟着一起沉
            traced_.drawAll(g, idleName, shX - shLX, shY - shLY,
                            bodyDrawRot_, PointF(shLX, shLY),
                            0.0f, PointF(0, 0), bodyDrawSx_, bodyDrawSy_);
        }
    }



    // ---- 雪人式缝合：在身体顶边与头部底边之间实时生成填充带 ----
    struct EdgePt { float x, y; };

    static void transformPt(float& x, float& y, float dx, float dy,
                            float rotDeg, Gdiplus::PointF pivot, float sx, float sy) {
        // 与 drawLayer 同序：先按 pivot 缩放、再旋转、最后平移
        float px = (x - pivot.X) * sx;
        float py = (y - pivot.Y) * sy;
        const float rad = rotDeg * 0.0174532925f;
        const float cs = std::cos(rad), sn = std::sin(rad);
        const float rx = px * cs - py * sn;
        const float ry = px * sn + py * cs;
        x = rx + pivot.X + dx;
        y = ry + pivot.Y + dy;
    }

    // 取某图层里 y 最小（topEdge=true）或 y 最大（false）附近的一排点，按 x 分成 n 段各取代表点
    static std::vector<EdgePt> edgeSamples(const TracedLayer& layer, bool topEdge, float band, int n) {
        float minY = 1.0e9f, maxY = -1.0e9f, minX = 1.0e9f, maxX = -1.0e9f;
        for (size_t c = 0; c < layer.contours.size(); ++c) {
            const std::vector<Gdiplus::PointF>& p = layer.contours[c].pts;
            for (size_t i = 0; i < p.size(); ++i) {
                if (p[i].Y < minY) minY = p[i].Y;
                if (p[i].Y > maxY) maxY = p[i].Y;
                if (p[i].X < minX) minX = p[i].X;
                if (p[i].X > maxX) maxX = p[i].X;
            }
        }
        std::vector<EdgePt> out;
        if (minX > maxX) return out;
        const float limit = topEdge ? (minY + band) : (maxY - band);
        for (int k = 0; k < n; ++k) {
            const float x0 = minX + (maxX - minX) * (float)k / (float)n;
            const float x1 = minX + (maxX - minX) * (float)(k + 1) / (float)n;
            float best = topEdge ? 1.0e9f : -1.0e9f, bx = 0.0f;
            bool found = false;
            for (size_t c = 0; c < layer.contours.size(); ++c) {
                const std::vector<Gdiplus::PointF>& p = layer.contours[c].pts;
                for (size_t i = 0; i < p.size(); ++i) {
                    if (p[i].X < x0 || p[i].X > x1) continue;
                    const bool inBand = topEdge ? (p[i].Y <= limit) : (p[i].Y >= limit);
                    if (!inBand) continue;
                    if ((topEdge && p[i].Y < best) || (!topEdge && p[i].Y > best)) {
                        best = p[i].Y; bx = p[i].X; found = true;
                    }
                }
            }
            if (found) out.push_back({ bx, best });
        }
        return out;
    }

    static float bodyBellyGain() {
        static float v = -1.0f;
        if (v < 0.0f) { const char* s = getenv("KC_BELLY"); v = s ? (float)atof(s) : 0.13f; }
        return v;
    }
    static float bodyNeckGain() {
        static float v = -1.0f;
        if (v < 0.0f) { const char* s = getenv("KC_NECK"); v = s ? (float)atof(s) : 0.22f; }
        return v;
    }


    // 受惊的「红色感叹号」：白色描边 + 红色主体
    static void drawExclaim(Gdiplus::Graphics& g, float cx, float cy, float s, float a,
                            float rotDeg) {
        using namespace Gdiplus;
        if (s <= 0.01f || a <= 0.01f) return;
        GraphicsState st = g.Save();
        g.TranslateTransform(cx, cy);
        if (rotDeg != 0.0f) g.RotateTransform(rotDeg);

        GraphicsPath path;
        path.SetFillMode(FillModeWinding);
        path.StartFigure();
        path.AddRectangle(RectF(-2.3f * s, -10.0f * s, 4.6f * s, 12.0f * s));
        path.StartFigure();
        path.AddEllipse(-2.5f * s, 4.0f * s, 5.0f * s, 5.0f * s);

        const BYTE alpha = (BYTE)(std::max(0.0f, std::min(1.0f, a)) * 255.0f);
        SolidBrush whiteFill(Color(alpha, 255, 255, 255));
        Pen whitePen(Color(alpha, 255, 255, 255), 3.4f * s);
        whitePen.SetLineJoin(LineJoinRound);
        g.FillPath(&whiteFill, &path);
        g.DrawPath(&whitePen, &path);

        SolidBrush redFill(Color(alpha, 232, 46, 40));
        Pen redPen(Color(alpha, 232, 46, 40), 1.2f * s);
        redPen.SetLineJoin(LineJoinRound);
        g.FillPath(&redFill, &path);
        g.DrawPath(&redPen, &path);
        g.Restore(st);
    }

    void drawTraced(Gdiplus::Graphics& g, const CatPhysics& physics) {
        using namespace Gdiplus;
        // ---- 弹簧：头部 Q 弹 + 身体滞后 ----
        static float jello = 0.0f, jelloVel = 0.0f, prevHdx = 0.0f;
        static float sway = 0.0f, swayVel = 0.0f;
        {
            const Pt hc = headWithMotion(physics);
            const float nowHdx = hc.x - head_.x;
            const float dv = nowHdx - prevHdx;
            prevHdx = nowHdx;
            jelloVel += -jello * 55.0f - jelloVel * 6.0f + dv * 18.0f;
            jello += jelloVel * 0.016f;
            if (jello > 0.13f) jello = 0.13f;
            if (jello < -0.13f) jello = -0.13f;
            swayVel += -sway * 40.0f - swayVel * 6.5f + dv * 3.0f;
            sway += swayVel * 0.016f;
            if (sway > 0.10f) sway = 0.10f;
            if (sway < -0.10f) sway = -0.10f;
        }

        // 打字过快 -> 怒气等级（0~1，平滑上升）
        static float angryLevel = 0.0f;
        {
            const float kpm = physics.kpmValue;
            const float ta = std::max(0.0f, std::min(1.0f, (kpm - 60.0f) / 160.0f));
            angryLevel += (ta - angryLevel) * 0.25f;
        }
        const float yaw = physics.headYaw.value;
        const float pitch = physics.headPitch.value;
        const float tiltDeg = physics.headTilt.value * 57.2957795f;
        // 上下分别处理：向上窄（-0.30）向下宽（0.92），各自归一化；向下的分离位移更大
        // 向下 = PASS-11 的原始数据；向上 = PASS-13 的归一化数据（两版各取所需）
        const bool lookingDown = (pitch >= 0.0f);
        float pitchFaceShift, pitchSplitShift, pitchHeadSy;
        if (lookingDown) {
            pitchFaceShift  = pitch * 9.0f;      // PASS-11
            pitchSplitShift = pitch * 13.0f;     // PASS-11
            pitchHeadSy     = 1.02f - pitch * 0.07f;
        } else {
            const float a = -std::min(1.0f, -pitch / 0.30f);
            pitchFaceShift  = a * 12.0f;         // PASS-13
            pitchSplitShift = a * 16.0f;         // PASS-13
            pitchHeadSy     = 1.02f - a * 0.08f;
        }

        const float squash = physics.bodySquash.value;
        const float sqY = 1.0f + (squash - 1.0f) * 0.70f;
        const float sqX = 1.0f - (squash - 1.0f) * 0.75f;
        const float breathWave = std::sin(physics.time * 2.1f);
        const float stP = physics.startleProgress();
        float stJump = 0.0f, stSquash = 0.0f, stPuff = 0.0f;
        if (stP >= 0.0f) {
            const float rise = std::sin(std::min(1.0f, stP / 0.52f) * 3.14159265f);
            stJump = -rise * 20.0f;                                                 // 跳跃高度
            const float crouch = -std::sin(std::min(1.0f, stP / 0.16f) * 3.14159265f) * 0.10f;  // 起跳前蓄力压扁
            const float land = (stP > 0.50f)
                ? -std::sin(std::min(1.0f, (stP - 0.50f) / 0.34f) * 3.14159265f) * 0.085f          // 落地回弹压扁
                : 0.0f;
            stSquash = crouch + land;                                               // Q 弹：起跳压 + 落地压
            stPuff = rise * 0.06f;                                                  // 惊吓时整体鼓一下（炸毛感）
        }
        const float sqYb = sqY * (1.0f + breathWave * 0.038f) * (1.0f + stSquash * 1.6f);
        const float sqXb = sqX * (1.0f - breathWave * 0.024f) * (1.0f - stSquash * 1.2f);
        const float sqHead = (1.0f - sqYb) * 24.0f;

        Pt headCenter = headWithMotion(physics);
        const float hdx = (headCenter.x - head_.x) * 0.35f;   // 转头平移大幅收敛，避免头身分离
        const float hdy = headCenter.y - head_.y + sqHead + stJump;

        g.SetSmoothingMode(SmoothingModeAntiAlias);
        g.SetPixelOffsetMode(PixelOffsetModeHighQuality);

        // 1 tail：固定一帧 + 呼吸式轻摆（不再帧切换，避免生硬/跳动）
        if (!tailNames_.empty()) {
            // 用中间那帧作为唯一形状
            const std::string tailKey = tailNames_[tailNames_.size() / 2];
            if (const TracedLayer* tailL = traced_.find(tailKey)) {
                // 尾根 = 形状最靠身体的那个点，绕它转，根部不动
                float rootX = 1.0e9f, rootY = 0.0f;
                for (size_t ci2 = 0; ci2 < tailL->contours.size(); ++ci2) {
                    const std::vector<PointF>& pts2 = tailL->contours[ci2].pts;
                    for (size_t pi = 0; pi < pts2.size(); ++pi) {
                        if (pts2[pi].X < rootX) { rootX = pts2[pi].X; rootY = pts2[pi].Y; }
                    }
                }
                if (rootX > 1.0e8f) { rootX = tailRoot_.x; rootY = tailRoot_.y; }

                // 兴奋度 = 捕猎 / 快速打字(怒气) / 被摸开心 三者取最大
                float excite = std::max(physics.huntIntensity.value, angryLevel * 1.15f);
                excite = std::max(excite, physics.petHeadIntensity * 0.9f);
                excite = std::min(1.0f, excite);

                float wag = 0.0f;
                float wagScale = 1.0f;
                if (excite > 0.15f) {
                    // 兴奋：快速摆动
                    const float k = (excite - 0.15f) / 0.85f;
                    wag = std::sin(physics.time * 9.0f) * 9.0f * k;
                    wagScale = 1.0f + std::sin(physics.time * 9.0f + 1.2f) * 0.035f * k;
                } else {
                    // 平时：跟着身体呼吸，幅度很小
                    const float bt = physics.time * 2.1f;
                    wag = std::sin(bt) * 1.9f;
                    wagScale = 1.0f + std::sin(bt + 0.5f) * 0.018f;
                }

                traced_.drawAll(g, tailKey, 0.0f, 0.0f, 0.0f, PointF(0.0f, 0.0f),
                                wag, PointF(rootX, rootY),
                                1.0f, wagScale);
            }
        }

        // 2 body：绕「脚底线」刚体缩放（脚不动），无位移、无球面变形
        {
            float bodyBottom = seat_.y + 24.0f;
            if (const TracedLayer* bl = traced_.find("body_base")) {
                float maxY = -1.0e9f;
                for (size_t ci2 = 0; ci2 < bl->contours.size(); ++ci2) {
                    const std::vector<PointF>& pts2 = bl->contours[ci2].pts;
                    for (size_t pi = 0; pi < pts2.size(); ++pi) {
                        if (pts2[pi].Y > maxY) maxY = pts2[pi].Y;
                    }
                }
                if (maxY > -1.0e8f) bodyBottom = maxY;
            }
            const float bodyDx = physics.bodyShiftX.value * 0.35f + physics.headYaw.value * 2.8f;   // 并跟随头部左右
            bodyDrawDx_ = bodyDx;
            bodyDrawRot_ = physics.bodyTilt.value * 57.2957795f + physics.headYaw.value * 1.6f;   // 身体随头微倾
            bodyDrawPivotX_ = seat_.x;
            bodyDrawPivotY_ = bodyBottom;
            bodyDrawSx_ = sqXb;
            bodyDrawSy_ = sqYb;
            traced_.drawShaped(g, "body_base", bodyDx, stJump,
                            bodyDrawRot_, PointF(bodyDrawPivotX_, bodyDrawPivotY_),
                            sqXb, sqYb,
                            bodyBellyGain(), bodyNeckGain(),
                            150.0f, 215.0f,    // 脖子线 / 肚皮线
                            180.0f);

            // 焊接点：把「身体上的脖子点」按同一套变换算出来（与 drawLayer 的顺序一致：先缩放再旋转）
            const float rad = bodyDrawRot_ * 0.0174532925f;
            const float cs = std::cos(rad), sn = std::sin(rad);
            float nx0 = (headPivot_.x - bodyDrawPivotX_) * sqX;
            float ny0 = (headPivot_.y - bodyDrawPivotY_) * sqY;
            wnechX_ = bodyDrawPivotX_ + nx0 * cs - ny0 * sn + bodyDx;
            wnechY_ = bodyDrawPivotY_ + nx0 * sn + ny0 * cs;
        }

        // 2.5 脖子补丁：头身之间填一块身体色，转头/点头时露出的缝被它填住
        if (const TracedLayer* bodyL = traced_.find("body_base")) {
            const float nx = head_.x + hdx * 0.35f;
            const float ny = head_.y + hdy + sqHead;
            SolidBrush neckBrush(bodyL->fill);
            GraphicsPath neck;
            neck.AddRectangle(RectF(nx - 34.0f, ny - 26.0f, 68.0f, 52.0f));
            g.FillPath(&neckBrush, &neck);
        }

        // 摸鼠标的左臂：画在身体之后、头之前 -> 手臂在头后面，不会挡脸
        if (physics.leftPawOnMouse) drawTracedArm(g, physics, true);

        // 3 头（含耳/触角，一条轮廓）：刚体旋转，不做逐点变形
        {
            const bool fold = physics.isHappyClosedEyes();
            const std::string headKey = fold ? "head_all_fold" : "head_all_alert";
            const char* use = traced_.find(headKey) ? headKey.c_str() : "head_base";
            const float headRot = tiltDeg + yaw * 2.6f;
            const float headSx = (1.0f - std::fabs(yaw) * 0.05f) * (1.0f - stSquash * 0.9f);
            const float headSy = pitchHeadSy * (1.0f + stSquash * 1.2f);   // 落地时头也一起压
            // 头与身体共享同一份位移，再叠加自己的偏航/倾斜 -> 两者幅度一致，不会拉开
            const float headDx = physics.bodyShiftX.value * 0.35f
                               + physics.headYaw.value * 2.6f
                               + physics.bodyTilt.value * 12.6f;
            traced_.drawAll(g, use, headDx, hdy + sqHead - 2.0f,
                            headRot, PointF(headPivot_.x, headPivot_.y),
                            0.0f, PointF(0.0f, 0.0f), headSx, headSy);

            // 雪人缝合：身体顶边 -> 头部底边 之间填一条带子
            const TracedLayer* bodyL = traced_.find("body_base");
            const TracedLayer* headL = traced_.find(use);
            if (bodyL && headL && bodyL->contours.size() > 0 && headL->contours.size() > 0) {
                std::vector<EdgePt> bodyTop = edgeSamples(*bodyL, true, 26.0f, 14);
                std::vector<EdgePt> headBot = edgeSamples(*headL, false, 16.0f, 14);
                if (bodyTop.size() >= 3 && headBot.size() >= 3) {
                    for (size_t i = 0; i < bodyTop.size(); ++i) {
                        transformPt(bodyTop[i].x, bodyTop[i].y, physics.bodyShiftX.value * 0.35f, 0.0f, bodyDrawRot_,
                                    PointF(bodyDrawPivotX_, bodyDrawPivotY_), sqX, sqY);
                    }
                    for (size_t i = 0; i < headBot.size(); ++i) {
                        transformPt(headBot[i].x, headBot[i].y, headDx, hdy + sqHead - 2.0f,
                                    headRot, PointF(headPivot_.x, headPivot_.y), headSx, headSy);
                    }
                    std::vector<PointF> poly;
                    for (size_t i = 0; i < bodyTop.size(); ++i) poly.push_back(PointF(bodyTop[i].x, bodyTop[i].y));
                    for (size_t i = headBot.size(); i-- > 0;) poly.push_back(PointF(headBot[i].x, headBot[i].y));
                    SolidBrush bandBrush(bodyL->fill);
                    g.FillPolygon(&bandBrush, &poly[0], (INT)poly.size());
                }
            }
        }

        // 怒气符号：完全静止，悬浮在头顶上方（不跟头走、不做透视变形）
        // 怒气符号：锚定在头部的一个固定点，随头部变换一起移动；白色外描边 + 红色主体
        if (angryLevel > 0.08f && !physics.isHappyClosedEyes() && traced_.find("anger_mark")) {
            const float headDxM = physics.bodyShiftX.value * 0.35f
                                + physics.headYaw.value * 2.6f
                                + physics.bodyTilt.value * 12.6f;
            const float headDyM = hdy + sqHead - 2.0f;
            const float headRotM = tiltDeg + yaw * 2.6f;
            const float headSxM = 1.0f - std::fabs(yaw) * 0.05f;
            const float headSyM = pitchHeadSy;

            // 头部局部锚点（左耳上方），用头的变换算到屏幕坐标
            const float axL = head_.x - 52.0f;
            const float ayL = head_.y - 44.0f;
            const float radM = headRotM * 0.0174532925f;
            const float csM = std::cos(radM), snM = std::sin(radM);
            const float qx = (axL - headPivot_.x) * headSxM;
            const float qy = (ayL - headPivot_.y) * headSyM;
            const float markX = headPivot_.x + qx * csM - qy * snM + headDxM;
            const float markY = headPivot_.y + qx * snM + qy * csM + headDyM;

            const float markRot = physics.headYaw.value * 5.0f;
            const float sc = 0.098f + angryLevel * 0.060f + std::sin(physics.time * 14.0f) * 0.006f;
            const float alphaA = std::min(1.0f, angryLevel * 1.8f);

            // 白色外描边：同一形状放大一点、纯白填充
            const Color whiteEdge(255, 255, 255, 255);
            // 等宽白描边（不再用放大法，所以粗细均匀）
            traced_.drawOutline(g, "anger_mark", markX - 128.0f, markY - 128.0f, markRot,
                                PointF(128.0f, 128.0f), sc, 34.0f, whiteEdge, alphaA);
            // 红色主体
            traced_.drawAll(g, "anger_mark", markX - 128.0f, markY - 128.0f, markRot,
                            PointF(128.0f, 128.0f), 0.0f, PointF(0.0f, 0.0f), sc, sc, alphaA);
        }

        // 5 face：眨眼改为两层交叉淡化（不再是瞬间切图）
        {
            const float closure = physics.effectiveEyeClosure();
            std::string special;
            // 优先级：受惊 > 开心 > 眯眼 > 捕猎/生气
            if (stP >= 0.0f && stP < 0.86f) special = "eyes_special";        // 双击受惊，最高优先
            else if (physics.isHappyClosedEyes()) special = "eyes_happy";     // 滑 3 趟以上
            else if (physics.isPetSquint()) special = "eyes_closed";          // 悬停/轻摸
            else if (physics.huntIntensity.value > 0.35f || angryLevel > 0.55f) special = "eyes_special";
            if (!special.empty() && !traced_.find(special)) special.clear();

            Pt gaze = physics.eyeGaze.point();
            auto drawEyes = [&](const std::string& name, float alpha) {
                if (alpha <= 0.01f || !traced_.find(name)) return;
#ifdef C_ONLY
                traced_.drawAll(g, name,
                                yaw * 1.0f + gaze.x * 1.8f,
                                hdy + sqHead - 2.0f + gaze.y * 1.4f + stJump,
                                tiltDeg + yaw * 2.6f, PointF(headPivot_.x, headPivot_.y),
                                0.0f, PointF(0.0f, 0.0f), 1.0f, 1.0f, alpha);
#else
                TracedSkin::SphereWarp fw;
                fw.center = PointF(head_.x, head_.y);
                fw.rx = 92.0f;
                fw.ry = 70.0f;
                fw.yaw = yaw * 0.30f;
                fw.pitch = 0.0f;
                fw.depthGain = 0.05f;
                const float happyScale = 0.90f;   // 开心眼整体缩到 90%
                const float happySpread = 4.0f;    // 开心眼左右各外移 4px
                const float hs = (name == "eyes_happy") ? happyScale : 1.0f;
                const float sp = (name == "eyes_happy") ? happySpread : 0.0f;
                traced_.drawWarped(g, name, fw,
                                   yaw * 1.0f + gaze.x * 1.8f,
                                   (wnechY_ - headPivot_.y) + gaze.y * 1.4f + pitchFaceShift + stJump,
                                   alpha,
                                   tiltDeg + yaw * 2.6f, PointF(headPivot_.x, headPivot_.y),
                                   hs * (1.0f + std::fabs(pitch) * 0.07f),
                                   hs * (1.0f - std::fabs(pitch) * 0.17f),
                                   pitchSplitShift, head_.y - 8.0f,
                                   sp, head_.x);
#endif
            };

            if (!special.empty()) {
                drawEyes(special, 1.0f);
            } else {
                // 只有「正在眨眼」才做淡化；摸头/犯困等持续状态直接切近态，避免半透明虚影
                const float bp = physics.blinkProgressValue();
                if (bp > 0.04f && bp < 0.96f) {
                    drawEyes("eyes_open", 1.0f - bp);
                    drawEyes("eyes_closed", bp);
                } else {
                    drawEyes(closure >= 0.5f ? "eyes_closed" : "eyes_open", 1.0f);
                }
            }
        }

        // 6 arms（头之后，爪子限位防止压脸）
        // 受惊：头两侧弹出红色感叹号
        if (stP >= 0.0f) {
            const float pop = std::min(1.0f, stP / 0.10f);
            const float fade = (stP > 0.58f) ? std::max(0.0f, (0.86f - stP) / 0.28f) : 1.0f;
            const float s = (1.25f + pop * 0.45f);
            // 左侧两个、右侧一个，整体抬高
            drawExclaim(g, head_.x - 64.0f, head_.y - 58.0f, s * 1.15f, fade, -16.0f);
            drawExclaim(g, head_.x - 84.0f, head_.y - 28.0f, s * 0.80f, fade, -26.0f);
            drawExclaim(g, head_.x + 70.0f, head_.y - 46.0f, s * 1.05f, fade, 14.0f);
        }

        if (!physics.leftPawOnMouse) drawTracedArm(g, physics, true);
        drawTracedArm(g, physics, false);
    }

    Gdiplus::RectF contentRect(const std::string& key) const {
        std::map<std::string, Gdiplus::RectF>::const_iterator it = content_.find(key);
        if (it != content_.end()) return it->second;
        std::map<std::string, Gdiplus::Bitmap*>::const_iterator lb = layers_.find(key);
        if (lb != layers_.end() && lb->second) {
            return Gdiplus::RectF(0.0f, 0.0f, (float)lb->second->GetWidth(), (float)lb->second->GetHeight());
        }
        return Gdiplus::RectF(0.0f, 0.0f, 0.0f, 0.0f);
    }

    template <typename DrawFn>
    void drawArm(DrawFn& draw, const std::string& side, Pt shoulder, Pt target, bool pressing, Pt restPaw) {
        const std::string idleKey = side + ".idle";
        const std::string pressKey = side + ".press";
        const bool hasIdle = layers_.count(idleKey) != 0;
        const bool hasPress = layers_.count(pressKey) != 0;
        if (!hasIdle && !hasPress) return;

        // press 图本身已是按下姿态时，只换图不旋转
        if (armSwapOnly_) {
            const std::string key = (pressing && hasPress) ? pressKey : (hasIdle ? idleKey : pressKey);
            draw(key);
            return;
        }

        float dx = target.x - shoulder.x;
        float dy = target.y - shoulder.y;
        float dist = std::sqrt(dx * dx + dy * dy);
        float rest = std::sqrt((restPaw.x - shoulder.x) * (restPaw.x - shoulder.x) +
                               (restPaw.y - shoulder.y) * (restPaw.y - shoulder.y));
        if (rest < 8.0f) rest = 52.0f;

        float angle = 0.0f;
        float stretch = 1.0f;
        if (pressing && dist > 8.0f) {
            angle = std::atan2(dx, dy) * 57.2957795f;
            angle = std::max(-38.0f, std::min(38.0f, angle));
            stretch = std::max(0.82f, std::min(1.35f, dist / rest));
        }
        const std::string key = (pressing && hasPress) ? pressKey : (hasIdle ? idleKey : pressKey);
        draw(key, 0.0f, 0.0f, angle, shoulder, 0.0f, Pt{0,0}, 1.0f, stretch);
    }

    // ---- 载入辅助 ----
    static std::wstring joinPath(const std::wstring& dir, const std::wstring& file) {
        if (dir.empty()) return file;
        wchar_t last = dir[dir.size() - 1];
        if (last == L'\\' || last == L'/') return dir + file;
        return dir + L"\\" + file;
    }
    static std::wstring utf8ToWide(const std::string& s) {
        if (s.empty()) return std::wstring();
        int len = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), (int)s.size(), nullptr, 0);
        if (len <= 0) return std::wstring();
        std::wstring out((size_t)len, L'\0');
        MultiByteToWideChar(CP_UTF8, 0, s.c_str(), (int)s.size(), &out[0], len);
        return out;
    }
    static std::string toStr(int v) {
        char buf[16];
        std::snprintf(buf, sizeof(buf), "%d", v);
        return std::string(buf);
    }
    static bool readFileUtf8(const std::wstring& path, std::string& out) {
        std::ifstream f(path.c_str(), std::ios::binary);
        if (!f) return false;
        std::ostringstream ss;
        ss << f.rdbuf();
        out = ss.str();
        if (out.size() >= 3 && (unsigned char)out[0] == 0xEF && (unsigned char)out[1] == 0xBB && (unsigned char)out[2] == 0xBF) {
            out.erase(0, 3);
        }
        return !out.empty();
    }

    // 扫描 alpha，得到有效像素包围盒（每 2px 采样一次，够用且快）
    static Gdiplus::RectF computeContentRect(Gdiplus::Bitmap* bmp) {
        const int w = (int)bmp->GetWidth();
        const int h = (int)bmp->GetHeight();
        const Gdiplus::RectF full(0.0f, 0.0f, (float)w, (float)h);
        Gdiplus::BitmapData bd;
        Gdiplus::Rect rc(0, 0, w, h);
        if (bmp->LockBits(&rc, Gdiplus::ImageLockModeRead, PixelFormat32bppARGB, &bd) != Gdiplus::Ok) return full;
        int minX = w, minY = h, maxX = -1, maxY = -1;
        BYTE* base = (BYTE*)bd.Scan0;
        for (int y = 0; y < h; y += 2) {
            BYTE* row = base + (size_t)y * bd.Stride;
            for (int x = 0; x < w; x += 2) {
                if (row[(size_t)x * 4 + 3] > 6) {
                    if (x < minX) minX = x;
                    if (x > maxX) maxX = x;
                    if (y < minY) minY = y;
                    if (y > maxY) maxY = y;
                }
            }
        }
        bmp->UnlockBits(&bd);
        if (maxX < 0) return full;
        return Gdiplus::RectF((float)minX, (float)minY, (float)(maxX - minX + 2), (float)(maxY - minY + 2));
    }

    bool bindFile(const std::string& fileName, const std::string& key, const std::wstring& dir) {
        if (fileName.empty()) return false;
        std::wstring path = joinPath(dir, utf8ToWide(fileName));
        Gdiplus::Bitmap* bmp = Gdiplus::Bitmap::FromFile(path.c_str(), FALSE);
        if (!bmp) return false;
        if (bmp->GetLastStatus() != Gdiplus::Ok) { delete bmp; return false; }
        content_[key] = computeContentRect(bmp);
        std::map<std::string, Gdiplus::Bitmap*>::iterator old = layers_.find(key);
        if (old != layers_.end()) { delete old->second; old->second = bmp; }
        else layers_[key] = bmp;
        return true;
    }
    bool bindFrom(const skinjson::Value* parent, const char* field, const std::string& key, const std::wstring& dir) {
        if (!parent) return false;
        const skinjson::Value* v = parent->get(field);
        if (!v || v->type != skinjson::Value::STR) return false;
        return bindFile(v->text(), key, dir);
    }
    bool bindNested(const skinjson::Value* parent, const char* field, const std::string& key, const std::wstring& dir) {
        return bindFrom(parent, field, key, dir);
    }
    static bool parseHexColor(const std::string& s, Gdiplus::Color& out) {
        std::string t;
        for (size_t i = 0; i < s.size(); ++i) {
            char c = s[i];
            if (c != '#' && c != ' ') t += c;
        }
        if (t.size() != 6 && t.size() != 8) return false;
        unsigned int v = 0;
        for (size_t i = 0; i < t.size(); ++i) {
            char c = t[i];
            v <<= 4;
            if (c >= '0' && c <= '9') v |= (unsigned)(c - '0');
            else if (c >= 'a' && c <= 'f') v |= (unsigned)(c - 'a' + 10);
            else if (c >= 'A' && c <= 'F') v |= (unsigned)(c - 'A' + 10);
            else return false;
        }
        if (t.size() == 6) {
            out = Gdiplus::Color(255, (BYTE)((v >> 16) & 0xFF), (BYTE)((v >> 8) & 0xFF), (BYTE)(v & 0xFF));
        } else {
            out = Gdiplus::Color((BYTE)((v >> 24) & 0xFF), (BYTE)((v >> 16) & 0xFF),
                                 (BYTE)((v >> 8) & 0xFF), (BYTE)(v & 0xFF));
        }
        return true;
    }
    static void readFloatField(const skinjson::Value* parent, const char* field, float& out) {
        if (!parent) return;
        const skinjson::Value* v = parent->get(field);
        if (v && v->type == skinjson::Value::NUM) out = (float)v->num;
    }
    static void readColorField(const skinjson::Value* parent, const char* field, Gdiplus::Color& out) {
        if (!parent) return;
        const skinjson::Value* v = parent->get(field);
        if (v && v->type == skinjson::Value::STR) parseHexColor(v->text(), out);
    }
    static void readColor(const skinjson::Value* parent, const char* group, const char* field, Gdiplus::Color& out) {
        if (!parent) return;
        const skinjson::Value* g = parent->get(group);
        if (!g) return;
        const skinjson::Value* v = g->get(field);
        if (!v || v->type != skinjson::Value::STR) return;
        parseHexColor(v->text(), out);
    }
    static void readPt(const skinjson::Value* parent, const char* field, Pt& out) {
        if (!parent) return;
        const skinjson::Value* v = parent->get(field);
        if (!v || v->type != skinjson::Value::ARR) return;
        if (const skinjson::Value* x = v->at(0)) out.x = (float)x->number(out.x);
        if (const skinjson::Value* y = v->at(1)) out.y = (float)y->number(out.y);
    }
    static void readZone(const skinjson::Value* parent, const char* field, Zone& zone) {
        if (!parent) return;
        const skinjson::Value* v = parent->get(field);
        if (!v) return;
        const skinjson::Value* type = v->get("type");
        const bool isRect = type && type->text() == "rect";
        if (isRect) {
            zone.type = Zone::Rect;
            if (const skinjson::Value* x = v->get("x")) zone.a = (float)x->number(zone.a);
            if (const skinjson::Value* y = v->get("y")) zone.b = (float)y->number(zone.b);
            if (const skinjson::Value* w = v->get("w")) zone.c = (float)w->number(zone.c);
            if (const skinjson::Value* h = v->get("h")) zone.d = (float)h->number(zone.d);
        } else {
            zone.type = Zone::Ellipse;
            if (const skinjson::Value* c = v->get("c")) {
                if (const skinjson::Value* x = c->at(0)) zone.a = (float)x->number(zone.a);
                if (const skinjson::Value* y = c->at(1)) zone.b = (float)y->number(zone.b);
            }
            if (const skinjson::Value* r = v->get("r")) {
                if (const skinjson::Value* x = r->at(0)) zone.c = (float)x->number(zone.c);
                if (const skinjson::Value* y = r->at(1)) zone.d = (float)y->number(zone.d);
            }
        }
    }

    bool active_ = false;
    bool armSwapOnly_ = false;
    bool vectorMode_ = false;
    bool tracedMode_ = false;
    TracedSkin traced_;
    // 身体绘制时使用的变换，手臂要跟着一起动，避免"滑出身体"
    float wnechX_ = 180.0f;
    float wnechY_ = 188.0f;
    float bodyDrawDx_ = 0.0f;
    float bodyDrawRot_ = 0.0f;
    float bodyDrawPivotX_ = 180.0f;
    float bodyDrawPivotY_ = 210.0f;
    float bodyDrawSx_ = 1.0f;
    float bodyDrawSy_ = 1.0f;

    std::vector<std::string> tailNames_;
    VectorParams vp_;
    float canvasW_ = 360.0f;
    float canvasH_ = 320.0f;
    std::wstring dir_;
    std::wstring title_;
    std::map<std::string, Gdiplus::Bitmap*> layers_;
    std::map<std::string, Gdiplus::Bitmap*> scaled_;
    std::map<std::string, Gdiplus::RectF> content_;
    int scaledW_ = 0;
    int scaledH_ = 0;
    std::vector<std::string> tailFrames_;
    PropPalette palette_;

    Pt seat_{ 184.0f, 226.0f };
    Pt head_{ 184.0f, 126.0f };
    Pt headPivot_{ 184.0f, 150.0f };
    Pt eyeL_{ 166.8f, 124.0f };
    Pt eyeR_{ 201.2f, 124.0f };
    Pt earL_{ 175.0f, 110.0f };
    Pt earR_{ 193.0f, 110.0f };
    Pt shoulderL_{ 164.0f, 183.0f };
    Pt shoulderR_{ 204.0f, 183.0f };
    Pt pawL_{ 164.0f, 235.0f };
    Pt pawR_{ 204.0f, 235.0f };
    Pt hindFoot_{ 214.0f, 234.0f };
    Pt tailRoot_{ 218.0f, 220.0f };
    Pt mouse_{ 78.0f, 258.0f };
    Zone zoneHead_;
    Zone zoneBody_;
    Zone zoneBoard_;
};
