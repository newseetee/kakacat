#pragma once
// KaKaCat Linux: traced.json / skin.json loader + Cairo path helpers.
// The JSON parser is the same minimal parser used by the Windows skin pack.

#include <cairo.h>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <map>
#include <sstream>
#include <string>
#include <vector>
#include <algorithm>
#include <unistd.h>
#include <limits.h>
#include <sys/stat.h>

#include "KeyMap.hpp"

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
        const char* p = start;
        bool neg = false;
        if (*p == '-') { neg = true; ++p; }
        double val = 0.0;
        bool any = false;
        while (*p >= '0' && *p <= '9') { val = val * 10.0 + (double)(*p - '0'); ++p; any = true; }
        if (*p == '.') {
            ++p;
            double f = 0.1;
            while (*p >= '0' && *p <= '9') { val += (double)(*p - '0') * f; f *= 0.1; ++p; any = true; }
        }
        if (*p == 'e' || *p == 'E') {
            const char* ep = p + 1;
            bool eneg = false;
            if (*ep == '+' || *ep == '-') { eneg = (*ep == '-'); ++ep; }
            if (*ep >= '0' && *ep <= '9') {
                int ex = 0;
                while (*ep >= '0' && *ep <= '9') { ex = ex * 10 + (*ep - '0'); ++ep; }
                double mul = 1.0;
                for (int k = 0; k < ex && k < 400; ++k) mul *= 10.0;
                if (eneg) val /= mul; else val *= mul;
                p = ep;
            }
        }
        if (!any) return false;
        i_ += (size_t)(p - start);
        v.type = Value::NUM;
        v.num = neg ? -val : val;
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
                    case '"': out += '"'; break;
                    case '\\': out += '\\'; break;
                    case '/': out += '/'; break;
                    case 'b': out += '\b'; break;
                    case 'f': out += '\f'; break;
                    case 'n': out += '\n'; break;
                    case 'r': out += '\r'; break;
                    case 't': out += '\t'; break;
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
                            if (cp < 0x80) out += (char)cp;
                            else if (cp < 0x800) {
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

// ------------------------------- 数据结构 ---------------------------------

struct RGBA {
    double r = 0, g = 0, b = 0, a = 1;
};

struct TracedContour {
    std::vector<Pt> pts;
};

struct TracedShape {
    std::vector<TracedContour> contours;
    RGBA fill{0, 0, 0, 1};
    RGBA stroke{0, 0, 0, 1};
    float strokeW = 0.0f;
};

struct SkinAnchors {
    Pt seat{180.0f, 237.0f};
    Pt head{180.0f, 140.2f};
    Pt headPivot{180.0f, 188.0f};
    Pt eyeL{154.2f, 149.8f};
    Pt eyeR{205.8f, 150.0f};
    Pt shoulderL{159.0f, 190.0f};
    Pt shoulderR{201.0f, 190.0f};
    Pt tailRoot{216.5f, 203.8f};
    Pt mouse{78.0f, 258.0f};
};

struct SkinZone {
    bool ellipse = true;
    Pt center{0, 0};
    float rx = 1, ry = 1;

    bool contains(Pt p) const {
        if (rx <= 0 || ry <= 0) return false;
        float dx = (p.x - center.x) / rx;
        float dy = (p.y - center.y) / ry;
        return dx * dx + dy * dy <= 1.0f;
    }
};

struct SkinPalette {
    RGBA kbCase{0.106, 0.102, 0.102, 1};
    RGBA kbDeck{0.165, 0.157, 0.157, 1};
    RGBA kbKey{0.918, 0.953, 0.925, 1};
    RGBA kbKeyBorder{0.420, 0.478, 0.431, 0.8};
    RGBA kbAccent{0.310, 0.937, 0.333, 1};
    RGBA kbGlow{0.310, 0.937, 0.333, 1};
    RGBA mouseBody{0.196, 0.188, 0.188, 1};
    RGBA mouseBorder{0.078, 0.078, 0.078, 1};
    RGBA mouseWheel{0.310, 0.937, 0.333, 1};
};

inline void cairoSetSource(cairo_t* cr, const RGBA& c) {
    cairo_set_source_rgba(cr, c.r, c.g, c.b, c.a);
}

class TracedSkin {
public:
    SkinAnchors anchors;
    SkinPalette palette;
    SkinZone headZone;
    SkinZone bodyZone;

    bool load(const std::string& dir) {
        dir_ = dir;
        if (!loadTraced(dir + "/traced.json")) return false;
        loadMeta(dir + "/skin.json");
        fprintf(stderr, "[KaKaCat] skin layers loaded: %d\n", (int)layers_.size());
        return !layers_.empty();
    }

    bool loaded() const { return !layers_.empty(); }
    bool has(const std::string& name) const { return layers_.count(name) != 0; }
    const std::vector<TracedShape>& layer(const std::string& name) const {
        static const std::vector<TracedShape> empty;
        auto it = layers_.find(name);
        return it == layers_.end() ? empty : it->second;
    }
    bool isOverCat(Pt p) const { return headZone.contains(p) || bodyZone.contains(p); }

    // 只填充/描边一层（调用方负责变换与 save/restore）
    void draw(cairo_t* cr, const std::string& name, double alpha = 1.0) const {
        cairo_save(cr);
        cairo_set_fill_rule(cr, CAIRO_FILL_RULE_EVEN_ODD);
        for (const auto& s : layer(name)) {
            cairo_new_path(cr);
            for (const auto& c : s.contours) smoothPath(cr, c.pts);
            RGBA f = s.fill; f.a *= alpha;
            cairoSetSource(cr, f);
            cairo_fill_preserve(cr);
            if (s.strokeW > 0.1f) {
                cairo_save(cr);
                cairo_clip(cr);
                cairo_new_path(cr);
                for (const auto& c : s.contours) smoothPath(cr, c.pts);
                RGBA st = s.stroke; st.a *= alpha;
                cairoSetSource(cr, st);
                cairo_set_line_width(cr, s.strokeW * 2.0);
                cairo_set_line_join(cr, CAIRO_LINE_JOIN_ROUND);
                cairo_stroke(cr);
                cairo_restore(cr);
            }
            cairo_new_path(cr);
        }
        cairo_restore(cr);
    }

    // 身体逐点肚皮/脖子收放 + 整体变换
    void drawShaped(cairo_t* cr, const std::string& name,
                    float dx, float dy, float rotDeg, Pt pivot,
                    float sx, float sy,
                    float bellyGain, float neckGain,
                    float neckY, float bellyY, float centerX) const {
        const float rad = rotDeg * (float)M_PI / 180.0f;
        const float cs = std::cos(rad), sn = std::sin(rad);
        const float span = std::max(1.0f, bellyY - neckY);

        cairo_save(cr);
        cairo_translate(cr, dx, dy);
        cairo_translate(cr, pivot.x, pivot.y);
        cairo_rotate(cr, rad);
        cairo_scale(cr, sx, sy);
        cairo_translate(cr, -pivot.x, -pivot.y);
        cairo_set_fill_rule(cr, CAIRO_FILL_RULE_EVEN_ODD);

        for (const auto& s : layer(name)) {
            cairo_new_path(cr);
            for (const auto& c : s.contours) {
                std::vector<Pt> pts;
                pts.reserve(c.pts.size());
                for (Pt p : c.pts) {
                    float t01 = std::clamp((p.y - neckY) / span, 0.0f, 1.0f);
                    float sc = 1.0f + bellyGain * t01 - neckGain * (1.0f - t01);
                    float x = centerX + (p.x - centerX) * sc;
                    float px = (x - pivot.x) * sx;
                    float py = (p.y - pivot.y) * sy;
                    float rx = px * cs - py * sn;
                    float ry = px * sn + py * cs;
                    pts.push_back({ rx + pivot.x, ry + pivot.y });
                }
                smoothPath(cr, pts);
            }
            cairoSetSource(cr, s.fill);
            cairo_fill_preserve(cr);
            if (s.strokeW > 0.1f) {
                cairo_save(cr);
                cairo_clip(cr);
                cairo_new_path(cr);
                for (const auto& c : s.contours) {
                    std::vector<Pt> pts;
                    for (Pt p : c.pts) {
                        float t01 = std::clamp((p.y - neckY) / span, 0.0f, 1.0f);
                        float sc = 1.0f + bellyGain * t01 - neckGain * (1.0f - t01);
                        float x = centerX + (p.x - centerX) * sc;
                        float px = (x - pivot.x) * sx;
                        float py = (p.y - pivot.y) * sy;
                        pts.push_back({ px * cs - py * sn + pivot.x, px * sn + py * cs + pivot.y });
                    }
                    smoothPath(cr, pts);
                }
                cairoSetSource(cr, s.stroke);
                cairo_set_line_width(cr, s.strokeW * 2.0);
                cairo_stroke(cr);
                cairo_restore(cr);
            }
            cairo_new_path(cr);
        }
        cairo_restore(cr);
    }

    struct SphereWarp {
        Pt center{180.0f, 140.0f};
        float rx = 92.0f, ry = 70.0f;
        float yaw = 0.0f, pitch = 0.0f;
        float depthGain = 0.05f;
    };

    void drawWarped(cairo_t* cr, const std::string& name, const SphereWarp& w,
                    float dx, float dy, double alpha,
                    float rotDeg, Pt pivot,
                    float sx, float sy,
                    float shiftUpperY, float splitY,
                    float spreadPx, float spreadCenterX) const {
        float sumY = 0.0f;
        int count = 0;
        for (const auto& s : layer(name)) {
            for (const auto& c : s.contours) {
                for (Pt p : c.pts) { sumY += p.y; ++count; }
            }
        }
        float avgY = count > 0 ? sumY / (float)count : 0.0f;
        float shapeShift = shiftUpperY != 0.0f
            ? ((avgY < splitY) ? shiftUpperY : shiftUpperY * 0.35f)
            : 0.0f;

        cairo_save(cr);
        cairo_translate(cr, dx, dy);
        cairo_translate(cr, pivot.x, pivot.y);
        cairo_rotate(cr, rotDeg * (float)M_PI / 180.0f);
        cairo_scale(cr, sx, sy);
        cairo_translate(cr, -pivot.x, -pivot.y);
        cairo_set_fill_rule(cr, CAIRO_FILL_RULE_EVEN_ODD);

        for (const auto& s : layer(name)) {
            cairo_new_path(cr);
            for (const auto& c : s.contours) {
                float spread = 0.0f;
                if (spreadPx != 0.0f && !c.pts.empty()) {
                    float cx = 0.0f;
                    for (Pt p : c.pts) cx += p.x;
                    cx /= (float)c.pts.size();
                    float dxc = cx - spreadCenterX;
                    if (std::fabs(dxc) > 12.0f) spread = dxc > 0 ? spreadPx : -spreadPx;
                }
                std::vector<Pt> pts;
                pts.reserve(c.pts.size());
                for (Pt p : c.pts) {
                    Pt q = warpPoint(w, p);
                    q.y += shapeShift;
                    q.x += spread;
                    pts.push_back(q);
                }
                smoothPath(cr, pts);
            }
            RGBA f = s.fill; f.a *= alpha;
            cairoSetSource(cr, f);
            cairo_fill_preserve(cr);
            if (s.strokeW > 0.1f) {
                cairo_save(cr);
                cairo_clip(cr);
                cairo_new_path(cr);
                for (const auto& c : s.contours) {
                    std::vector<Pt> pts;
                    for (Pt p : c.pts) {
                        Pt q = warpPoint(w, p);
                        q.y += shapeShift;
                        pts.push_back(q);
                    }
                    smoothPath(cr, pts);
                }
                RGBA st = s.stroke; st.a *= alpha;
                cairoSetSource(cr, st);
                cairo_set_line_width(cr, s.strokeW * 2.0);
                cairo_stroke(cr);
                cairo_restore(cr);
            }
            cairo_new_path(cr);
        }
        cairo_restore(cr);
    }

    void strokeAll(cairo_t* cr, const std::string& name,
                   RGBA color, double width, double alpha) const {
        cairo_save(cr);
        color.a *= alpha;
        cairoSetSource(cr, color);
        cairo_set_line_width(cr, width);
        cairo_set_line_join(cr, CAIRO_LINE_JOIN_ROUND);
        cairo_set_line_cap(cr, CAIRO_LINE_CAP_ROUND);
        for (const auto& s : layer(name)) {
            cairo_new_path(cr);
            for (const auto& c : s.contours) smoothPath(cr, c.pts);
            cairo_stroke(cr);
        }
        cairo_restore(cr);
    }

    bool farthestPoint(const std::string& name, Pt from, Pt& out, float& dist) const {
        bool found = false;
        float best = 0.0f;
        for (const auto& s : layer(name)) {
            for (const auto& c : s.contours) {
                for (Pt p : c.pts) {
                    float d = std::sqrt((p.x - from.x)*(p.x - from.x) + (p.y - from.y)*(p.y - from.y));
                    if (d > best) { best = d; out = p; found = true; }
                }
            }
        }
        dist = best;
        return found;
    }

    float maxY(const std::string& name) const {
        float best = -1e9f;
        for (const auto& s : layer(name)) {
            for (const auto& c : s.contours) {
                for (Pt p : c.pts) best = std::max(best, p.y);
            }
        }
        return best > -1e8f ? best : 0.0f;
    }

    Pt leftmostPoint(const std::string& name) const {
        Pt best{0, 0};
        float bx = 1e9f;
        for (const auto& s : layer(name)) {
            for (const auto& c : s.contours) {
                for (Pt p : c.pts) {
                    if (p.x < bx) { bx = p.x; best = p; }
                }
            }
        }
        return best;
    }

    RGBA firstFill(const std::string& name) const {
        auto it = layers_.find(name);
        if (it == layers_.end() || it->second.empty()) return {0, 0, 0, 1};
        return it->second.front().fill;
    }

    static RGBA color(const std::string& hex) {
        std::string h = hex;
        if (!h.empty() && h[0] == '#') h.erase(h.begin());
        if (h.size() < 6) return {0, 0, 0, 1};
        auto hex2 = [](char c) -> int {
            if (c >= '0' && c <= '9') return c - '0';
            if (c >= 'a' && c <= 'f') return c - 'a' + 10;
            if (c >= 'A' && c <= 'F') return c - 'A' + 10;
            return 0;
        };
        auto v = [&](int i) { return (double)(hex2(h[(size_t)i]) * 16 + hex2(h[(size_t)i + 1])) / 255.0; };
        return { v(0), v(2), v(4), 1.0 };
    }

    static std::string findSkinDir() {
        std::vector<std::string> cands;
        if (const char* env = std::getenv("KAKACAT_SKIN_DIR")) cands.push_back(env);
        cands.push_back("skins/alien_traced");
        char exe[PATH_MAX] = {};
        ssize_t n = readlink("/proc/self/exe", exe, sizeof(exe) - 1);
        if (n > 0) {
            exe[n] = 0;
            std::string dir(exe);
            auto slash = dir.find_last_of('/');
            if (slash != std::string::npos) {
                dir = dir.substr(0, slash);
                cands.push_back(dir + "/skins/alien_traced");
                cands.push_back(dir + "/../windows/skins/alien_traced");
                cands.push_back(dir + "/../share/kakacat/skins/alien_traced");
            }
        }
        if (const char* home = std::getenv("HOME")) {
            cands.push_back(std::string(home) + "/.local/share/kakacat/skins/alien_traced");
        }
        cands.push_back("/usr/share/kakacat/skins/alien_traced");
        for (const auto& d : cands) {
            std::ifstream f(d + "/traced.json");
            if (f.is_open()) return d;
        }
        return "";
    }

    std::string dir() const { return dir_; }

private:
    std::string dir_;
    std::map<std::string, std::vector<TracedShape>> layers_;

    static bool readFile(const std::string& path, std::string& out) {
        std::ifstream f(path, std::ios::binary);
        if (!f.is_open()) return false;
        std::ostringstream ss;
        ss << f.rdbuf();
        out = ss.str();
        return !out.empty();
    }

    bool loadTraced(const std::string& path) {
        std::string raw;
        if (!readFile(path, raw)) return false;
        skinjson::Parser p(raw);
        skinjson::Value root;
        if (!p.parse(root) || root.type != skinjson::Value::OBJ) return false;
        for (const auto& kv : root.obj) {
            const skinjson::Value& shapes = kv.second;
            if (shapes.type != skinjson::Value::ARR) continue;
            std::vector<TracedShape> out;
            for (size_t si = 0; si < shapes.arr.size(); ++si) {
                const skinjson::Value& s = shapes.arr[si];
                if (s.type != skinjson::Value::OBJ) continue;
                const skinjson::Value* contours = s.get("contours");
                if (!contours || contours->type != skinjson::Value::ARR) continue;
                TracedShape ts;
                for (size_t ci = 0; ci < contours->arr.size(); ++ci) {
                    const skinjson::Value& c = contours->arr[ci];
                    if (c.type != skinjson::Value::ARR) continue;
                    TracedContour tc;
                    for (size_t pi = 0; pi < c.arr.size(); ++pi) {
                        const skinjson::Value& pt = c.arr[pi];
                        if (pt.type != skinjson::Value::ARR || pt.arr.size() < 2) continue;
                        tc.pts.push_back({ (float)pt.arr[0].number(0),
                                           (float)pt.arr[1].number(0) });
                    }
                    if (tc.pts.size() >= 3) ts.contours.push_back(std::move(tc));
                }
                if (ts.contours.empty()) continue;
                if (const skinjson::Value* f = s.get("fill")) ts.fill = color(f->text());
                if (const skinjson::Value* st = s.get("stroke")) ts.stroke = color(st->text());
                if (const skinjson::Value* sw = s.get("strokeW")) ts.strokeW = (float)sw->number(0);
                out.push_back(std::move(ts));
            }
            if (!out.empty()) layers_[kv.first] = std::move(out);
        }
        return !layers_.empty();
    }

    void loadMeta(const std::string& path) {
        std::string raw;
        if (!readFile(path, raw)) return;
        skinjson::Parser p(raw);
        skinjson::Value root;
        if (!p.parse(root) || root.type != skinjson::Value::OBJ) return;

        auto readPt = [](const skinjson::Value* v, Pt& out, Pt def) {
            if (v && v->type == skinjson::Value::ARR && v->arr.size() >= 2) {
                out = { (float)v->arr[0].number(def.x), (float)v->arr[1].number(def.y) };
            }
        };
        if (const skinjson::Value* a = root.get("anchors")) {
            readPt(a->get("seat"), anchors.seat, anchors.seat);
            readPt(a->get("head"), anchors.head, anchors.head);
            readPt(a->get("headPivot"), anchors.headPivot, anchors.headPivot);
            readPt(a->get("eyeL"), anchors.eyeL, anchors.eyeL);
            readPt(a->get("eyeR"), anchors.eyeR, anchors.eyeR);
            readPt(a->get("shoulderL"), anchors.shoulderL, anchors.shoulderL);
            readPt(a->get("shoulderR"), anchors.shoulderR, anchors.shoulderR);
            readPt(a->get("tailRoot"), anchors.tailRoot, anchors.tailRoot);
            readPt(a->get("mouse"), anchors.mouse, anchors.mouse);
        }
        auto readZone = [](const skinjson::Value* z, SkinZone& out) {
            if (!z || z->type != skinjson::Value::OBJ) return;
            const skinjson::Value* c = z->get("c");
            const skinjson::Value* r = z->get("r");
            if (c && c->type == skinjson::Value::ARR && c->arr.size() >= 2 &&
                r && r->type == skinjson::Value::ARR && r->arr.size() >= 2) {
                out.ellipse = true;
                out.center = { (float)c->arr[0].number(0), (float)c->arr[1].number(0) };
                out.rx = (float)r->arr[0].number(1);
                out.ry = (float)r->arr[1].number(1);
            }
        };
        headZone.center = { 180.0f, 140.0f };
        headZone.rx = 66.0f; headZone.ry = 46.0f;
        bodyZone.center = { 180.0f, 196.0f };
        bodyZone.rx = 58.0f; bodyZone.ry = 46.0f;
        if (const skinjson::Value* z = root.get("hitZones")) {
            readZone(z->get("head"), headZone);
            readZone(z->get("body"), bodyZone);
        }
        auto readColor = [](const skinjson::Value* o, const char* k, RGBA& out) {
            if (!o) return;
            if (const skinjson::Value* v = o->get(k)) out = color(v->text());
        };
        if (const skinjson::Value* props = root.get("props")) {
            if (const skinjson::Value* kb = props->get("keyboard")) {
                readColor(kb, "case", palette.kbCase);
                readColor(kb, "deck", palette.kbDeck);
                readColor(kb, "key", palette.kbKey);
                readColor(kb, "keyBorder", palette.kbKeyBorder);
                readColor(kb, "accent", palette.kbAccent);
                readColor(kb, "glow", palette.kbGlow);
            }
            if (const skinjson::Value* ms = props->get("mouse")) {
                readColor(ms, "body", palette.mouseBody);
                readColor(ms, "border", palette.mouseBorder);
                readColor(ms, "wheel", palette.mouseWheel);
            }
        }
    }

    static void smoothPath(cairo_t* cr, const std::vector<Pt>& pts) {
        size_t n = pts.size();
        if (n < 3) return;
        const float t = 0.4f / 3.0f;
        cairo_move_to(cr, pts[0].x, pts[0].y);
        for (size_t i = 0; i < n; ++i) {
            Pt p0 = pts[(i + n - 1) % n];
            Pt p1 = pts[i];
            Pt p2 = pts[(i + 1) % n];
            Pt p3 = pts[(i + 2) % n];
            Pt c1 = { p1.x + (p2.x - p0.x) * t, p1.y + (p2.y - p0.y) * t };
            Pt c2 = { p2.x - (p3.x - p1.x) * t, p2.y - (p3.y - p1.y) * t };
            cairo_curve_to(cr, c1.x, c1.y, c2.x, c2.y, p2.x, p2.y);
        }
        cairo_close_path(cr);
    }

    static Pt warpPoint(const SphereWarp& w, Pt p) {
        float lx = p.x - w.center.x;
        float ly = p.y - w.center.y;
        float nx = lx / std::max(1.0f, w.rx);
        float ny = ly / std::max(1.0f, w.ry);
        float r = std::sqrt(nx * nx + ny * ny);
        float rc = std::min(1.0f, r);
        float nz = std::cos(rc * (float)M_PI / 2.0f);
        float cy = std::cos(w.yaw), sy = std::sin(w.yaw);
        float cp = std::cos(w.pitch), sp = std::sin(w.pitch);
        float x1 = nx * cy + nz * sy;
        float z1 = -nx * sy + nz * cy;
        float y1 = ny * cp - z1 * sp;
        float z2 = ny * sp + z1 * cp;
        float persp = 1.0f + z2 * w.depthGain;
        return { w.center.x + x1 * w.rx * persp,
                 w.center.y + y1 * w.ry * persp };
    }
};
