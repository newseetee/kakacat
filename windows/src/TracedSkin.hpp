#pragma once
// Traced vector skin: shapes extracted from the artwork, drawn with GDI+ paths.
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <gdiplus.h>
#include <cmath>
#include <algorithm>
#include <map>
#include <string>
#include <vector>

struct TracedContour {
    std::vector<Gdiplus::PointF> pts;
};

struct TracedLayer {
    std::string name;
    Gdiplus::Color fill{ 255, 0, 0, 0 };
    Gdiplus::Color stroke{ 255, 0, 0, 0 };
    float strokeW = 0.0f;
    std::vector<TracedContour> contours;
};

class TracedSkin {
public:
    void clear() { layers_.clear(); }
    bool empty() const { return layers_.empty(); }
    size_t count() const { return layers_.size(); }
    std::vector<TracedLayer>& layers() { return layers_; }

    const TracedLayer* find(const std::string& name) const {
        for (size_t i = 0; i < layers_.size(); ++i) {
            if (layers_[i].name == name) return &layers_[i];
        }
        return nullptr;
    }

    static Gdiplus::PointF centroid(const TracedLayer& layer) {
        if (layer.contours.empty() || layer.contours[0].pts.empty()) return Gdiplus::PointF(0.0f, 0.0f);
        const std::vector<Gdiplus::PointF>& p = layer.contours[0].pts;
        float sx = 0.0f, sy = 0.0f;
        for (size_t i = 0; i < p.size(); ++i) { sx += p[i].X; sy += p[i].Y; }
        return Gdiplus::PointF(sx / (float)p.size(), sy / (float)p.size());
    }

    static void drawLayer(Gdiplus::Graphics& g, const TracedLayer& layer,
                          float dx, float dy,
                          float rotA, Gdiplus::PointF pivotA,
                          float rotB, Gdiplus::PointF pivotB,
                          float sx, float sy, float alpha = 1.0f,
                          const Gdiplus::Color* fillOverride = nullptr) {
        using namespace Gdiplus;
        if (layer.contours.empty() || alpha <= 0.01f) return;

        GraphicsState st = g.Save();
        g.TranslateTransform(dx, dy);
        if (rotA != 0.0f || sx != 1.0f || sy != 1.0f) {
            g.TranslateTransform(pivotA.X, pivotA.Y);
            if (rotA != 0.0f) g.RotateTransform(rotA);
            if (sx != 1.0f || sy != 1.0f) g.ScaleTransform(sx, sy);
            g.TranslateTransform(-pivotA.X, -pivotA.Y);
        }
        if (rotB != 0.0f) {
            g.TranslateTransform(pivotB.X, pivotB.Y);
            g.RotateTransform(rotB);
            g.TranslateTransform(-pivotB.X, -pivotB.Y);
        }

        GraphicsPath path;
        path.SetFillMode(FillModeAlternate);
        for (size_t i = 0; i < layer.contours.size(); ++i) {
            const std::vector<PointF>& c = layer.contours[i].pts;
            if (c.size() < 3) continue;
            path.StartFigure();
            path.AddCurve(&c[0], (INT)c.size(), 0.4f);
            path.CloseFigure();
        }

        const BYTE a = (BYTE)(std::max(0.0f, std::min(1.0f, alpha)) * 255.0f + 0.5f);
        const Gdiplus::Color base = fillOverride ? *fillOverride : layer.fill;
        SolidBrush fill(Color(a, base.GetR(), base.GetG(), base.GetB()));
        g.FillPath(&fill, &path);
        if (!fillOverride && layer.strokeW > 0.1f) {
            Pen pen(Color(a, layer.stroke.GetR(), layer.stroke.GetG(), layer.stroke.GetB()), layer.strokeW);
            pen.SetLineJoin(LineJoinRound);
            pen.SetAlignment(PenAlignmentInset);
            g.DrawPath(&pen, &path);
        }
        g.Restore(st);
    }

    // 身体逐点变形：肚皮（靠下）变宽、脖子（靠上）变窄
    void drawShaped(Gdiplus::Graphics& g, const std::string& name,
                    float dx, float dy, float rotDeg, Gdiplus::PointF pivot,
                    float sx, float sy,
                    float bellyGain, float neckGain, float neckY, float bellyY,
                    float centerX) const {
        using namespace Gdiplus;
        const float rad = rotDeg * 0.0174532925f;
        const float cs = std::cos(rad), sn = std::sin(rad);
        for (size_t i = 0; i < layers_.size(); ++i) {
            if (layers_[i].name != name) continue;
            const TracedLayer& layer = layers_[i];
            GraphicsPath path;
            path.SetFillMode(FillModeAlternate);
            std::vector<PointF> pts2;
            for (size_t c = 0; c < layer.contours.size(); ++c) {
                const std::vector<PointF>& src = layer.contours[c].pts;
                if (src.size() < 3) continue;
                pts2.clear();
                pts2.reserve(src.size());
                for (size_t k = 0; k < src.size(); ++k) {
                    float x = src[k].X;
                    const float y = src[k].Y;
                    float t01 = (y - neckY) / std::max(1.0f, bellyY - neckY);
                    t01 = std::max(0.0f, std::min(1.0f, t01));
                    const float sc = 1.0f + bellyGain * t01 - neckGain * (1.0f - t01);
                    x = centerX + (x - centerX) * sc;
                    const float px = (x - pivot.X) * sx;
                    const float py = (y - pivot.Y) * sy;
                    const float rx = px * cs - py * sn;
                    const float ry = px * sn + py * cs;
                    pts2.push_back(PointF(rx + pivot.X + dx, ry + pivot.Y + dy));
                }
                path.StartFigure();
                path.AddCurve(&pts2[0], (INT)pts2.size(), 0.4f);
                path.CloseFigure();
            }
            SolidBrush fill(layer.fill);
            g.FillPath(&fill, &path);
            if (layer.strokeW > 0.1f) {
                Pen pen(layer.stroke, layer.strokeW);
                pen.SetLineJoin(LineJoinRound);
                pen.SetAlignment(PenAlignmentInset);
                g.DrawPath(&pen, &path);
            }
        }
    }

    // 只画描边（不填充），用于给图形加等宽外描边
    void drawOutline(Gdiplus::Graphics& g, const std::string& name,
                     float dx, float dy, float rotDeg, Gdiplus::PointF pivot,
                     float sc, float penWidth, Gdiplus::Color color, float alpha = 1.0f) const {
        using namespace Gdiplus;
        for (size_t i = 0; i < layers_.size(); ++i) {
            if (layers_[i].name != name) continue;
            const TracedLayer& layer = layers_[i];
            GraphicsState st = g.Save();
            g.TranslateTransform(dx, dy);
            g.TranslateTransform(pivot.X, pivot.Y);
            if (rotDeg != 0.0f) g.RotateTransform(rotDeg);
            if (sc != 1.0f) g.ScaleTransform(sc, sc);
            g.TranslateTransform(-pivot.X, -pivot.Y);
            GraphicsPath path;
            path.SetFillMode(FillModeWinding);
            for (size_t c = 0; c < layer.contours.size(); ++c) {
                const std::vector<PointF>& pts = layer.contours[c].pts;
                if (pts.size() < 3) continue;
                path.StartFigure();
                path.AddCurve(&pts[0], (INT)pts.size(), 0.4f);
                path.CloseFigure();
            }
            const BYTE a = (BYTE)(std::max(0.0f, std::min(1.0f, alpha)) * 255.0f + 0.5f);
            Pen pen(Color(a, color.GetR(), color.GetG(), color.GetB()), penWidth);
            pen.SetLineJoin(LineJoinRound);
            pen.SetLineCap(LineCapRound, LineCapRound, DashCapRound);
            g.DrawPath(&pen, &path);
            g.Restore(st);
        }
    }

    void drawAll(Gdiplus::Graphics& g, const std::string& name,
                 float dx, float dy,
                 float rotA, Gdiplus::PointF pivotA,
                 float rotB, Gdiplus::PointF pivotB,
                 float sx, float sy, float alpha = 1.0f,
                 const Gdiplus::Color* fillOverride = nullptr) const {
        for (size_t i = 0; i < layers_.size(); ++i) {
            if (layers_[i].name == name) {
                drawLayer(g, layers_[i], dx, dy, rotA, pivotA, rotB, pivotB, sx, sy, alpha, fillOverride);
            }
        }
    }

    // ---- B1: 真正的逐点球面投影 ----
    // 把头部当成一个椭球，轮廓上每个点按 yaw/pitch 转到球面上再正交投影。
    // 转过去的一侧点会自然压缩、转过来的一侧自然展开，形状是真透视而不是整体缩放。
    struct SphereWarp {
        Gdiplus::PointF center{ 180.0f, 140.0f };
        float rx = 76.0f;
        float ry = 50.0f;
        float yaw = 0.0f;      // 弧度
        float pitch = 0.0f;    // 弧度
        float depthGain = 0.10f; // 近大远小强度
    };

    static Gdiplus::PointF warpPoint(const SphereWarp& w, float px, float py) {
        const float lx = px - w.center.X;
        const float ly = py - w.center.Y;
        const float nx = lx / (w.rx > 1.0f ? w.rx : 1.0f);
        const float ny = ly / (w.ry > 1.0f ? w.ry : 1.0f);
        const float r2 = nx * nx + ny * ny;
        const float r = std::sqrt(r2);
        const float rc = (r < 1.0f) ? r : 1.0f;
        const float nz = std::cos(rc * 1.5707963f);   // 平滑穹顶，边界连续

        const float cy = std::cos(w.yaw), sy = std::sin(w.yaw);
        const float cp = std::cos(w.pitch), sp = std::sin(w.pitch);

        const float x1 = nx * cy + nz * sy;      // 绕 Y 轴（左右转头）
        const float z1 = -nx * sy + nz * cy;
        const float y1 = ny * cp - z1 * sp;     // 绕 X 轴（点头）
        const float z2 = ny * sp + z1 * cp;

        const float persp = 1.0f + z2 * w.depthGain;
        return Gdiplus::PointF(w.center.X + x1 * w.rx * persp,
                               w.center.Y + y1 * w.ry * persp);
    }

    // 用球面投影绘制一个图层（轮廓点逐个变形）
    void drawWarped(Gdiplus::Graphics& g, const std::string& name, const SphereWarp& w,
                    float dx, float dy, float alpha = 1.0f,
                    float rotDeg = 0.0f, Gdiplus::PointF pivot = Gdiplus::PointF(0, 0),
                    float scaleX = 1.0f, float scaleY = 1.0f,
                    float shiftUpperY = 0.0f, float splitY = -1.0e9f,
                    float spreadPx = 0.0f, float spreadCenterX = 0.0f) const {
        using namespace Gdiplus;
        for (size_t i = 0; i < layers_.size(); ++i) {
            if (layers_[i].name != name) continue;
            const TracedLayer& layer = layers_[i];
            if (layer.contours.empty()) continue;

            GraphicsState st = g.Save();
            g.TranslateTransform(dx, dy);
            if (rotDeg != 0.0f || scaleX != 1.0f || scaleY != 1.0f) {
                g.TranslateTransform(pivot.X, pivot.Y);
                if (rotDeg != 0.0f) g.RotateTransform(rotDeg);
                if (scaleX != 1.0f || scaleY != 1.0f) g.ScaleTransform(scaleX, scaleY);
                g.TranslateTransform(-pivot.X, -pivot.Y);
            }

            GraphicsPath path;
            path.SetFillMode(FillModeAlternate);
            // 整层统一计算纵向位移（按图层整体重心），保证同层不同色块永远粘在一起
            float shapeShift = 0.0f;
            if (shiftUpperY != 0.0f && splitY > -1.0e8f) {
                float sumY = 0.0f, cntPts = 0.0f;
                for (size_t cc = 0; cc < layer.contours.size(); ++cc) {
                    const std::vector<PointF>& pp = layer.contours[cc].pts;
                    for (size_t kk = 0; kk < pp.size(); ++kk) { sumY += pp[kk].Y; cntPts += 1.0f; }
                }
                const float avgY = (cntPts > 0.0f) ? (sumY / cntPts) : 0.0f;
                shapeShift = (avgY < splitY) ? shiftUpperY : shiftUpperY * 0.35f;
            }
            std::vector<PointF> warped;
            for (size_t c = 0; c < layer.contours.size(); ++c) {
                const std::vector<PointF>& pts = layer.contours[c].pts;
                if (pts.size() < 3) continue;
                warped.clear();
                warped.reserve(pts.size());
                // 眼间距：只对「大块」（眼睛）按左右方向外移，小块（嘴/高光）不动
                float spread = 0.0f;
                if (spreadPx != 0.0f) {
                    float minY2 = 1.0e9f, maxY2 = -1.0e9f, sumX = 0.0f;
                    for (size_t k = 0; k < pts.size(); ++k) {
                        if (pts[k].Y < minY2) minY2 = pts[k].Y;
                        if (pts[k].Y > maxY2) maxY2 = pts[k].Y;
                        sumX += pts[k].X;
                    }
                    const float cx2 = sumX / (float)pts.size();
                    // 用「离中线多远」判断：同一只眼睛的所有色块（绿环+白块+高光）整体一起移，
                    // 中线附近的嘴（|dx| < 12）不动
                    const float dxc = cx2 - spreadCenterX;
                    if (std::fabs(dxc) > 12.0f) {
                        spread = (dxc > 0.0f) ? spreadPx : -spreadPx;
                    }
                }
                for (size_t k = 0; k < pts.size(); ++k) {
                    PointF p = warpPoint(w, pts[k].X, pts[k].Y);
                    p.Y += shapeShift;
                    p.X += spread;
                    warped.push_back(p);
                }
                path.StartFigure();
                path.AddCurve(&warped[0], (INT)warped.size(), 0.4f);
                path.CloseFigure();
            }

            const BYTE a = (BYTE)(std::max(0.0f, std::min(1.0f, alpha)) * 255.0f + 0.5f);
            SolidBrush fill(Color(a, layer.fill.GetR(), layer.fill.GetG(), layer.fill.GetB()));
            g.FillPath(&fill, &path);
            if (layer.strokeW > 0.1f) {
                Pen pen(Color(a, layer.stroke.GetR(), layer.stroke.GetG(), layer.stroke.GetB()), layer.strokeW);
                pen.SetLineJoin(LineJoinRound);
                pen.SetAlignment(PenAlignmentInset);
                g.DrawPath(&pen, &path);
            }
            g.Restore(st);
        }
    }

    // Draw a layer with per-shape spherical projection (face features parallax).
    // headCenter: head centre in canvas space; depth: how far in front of the head sphere
    void drawProjected(Gdiplus::Graphics& g, const std::string& name,
                       Gdiplus::PointF headCenter, float yawRad, float pitchRad, float depth,
                       float dx, float dy, float rot, Gdiplus::PointF pivot,
                       float sx, float sy) const {
        using namespace Gdiplus;
        for (size_t i = 0; i < layers_.size(); ++i) {
            if (layers_[i].name != name) continue;
            const PointF c = centroid(layers_[i]);
            const float lx = c.X - headCenter.X;
            const float ly = c.Y - headCenter.Y;

            const float cy = std::cos(yawRad), sy2 = std::sin(yawRad);
            const float x1 = lx * cy + depth * sy2;
            const float z1 = -lx * sy2 + depth * cy;
            const float cp = std::cos(pitchRad), sp = std::sin(pitchRad);
            const float px = x1;
            const float py = ly * cp + z1 * sp;

            // 投影位移：钳制在 ±12px（更明显的视差），并做近大远小的透视缩放
            float ddx = px - lx;
            float ddy = py - ly;
            ddx = std::max(-12.0f, std::min(12.0f, ddx));
            ddy = std::max(-9.0f, std::min(9.0f, ddy));

            // 转头时远离视线的那个色块按 cos 缩小（球面透视），近侧略微放大
            const float away = (lx * yawRad < 0.0f) ? 1.0f : -1.0f;
            const float depthScale = 1.0f - 0.22f * std::fabs(yawRad) * away;
            const float fsx = sx * std::max(0.72f, std::min(1.12f, depthScale));
            const float fsy = sy * std::max(0.80f, std::min(1.10f, depthScale));

            drawLayer(g, layers_[i], dx + ddx, dy + ddy, rot, pivot, 0.0f, PointF(0, 0), fsx, fsy, 1.0f);
        }
    }

    void drawAllFaded(Gdiplus::Graphics& g, const std::string& nameA, float alphaA,
                      const std::string& nameB, float alphaB,
                      float rotB, Gdiplus::PointF pivotB) const {
        drawAll(g, nameA, 0, 0, 0, Gdiplus::PointF(0, 0), rotB, pivotB, 1, 1, alphaA);
        drawAll(g, nameB, 0, 0, 0, Gdiplus::PointF(0, 0), rotB, pivotB, 1, 1, alphaB);
    }

private:
    std::vector<TracedLayer> layers_;
};
