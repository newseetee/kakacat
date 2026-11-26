#pragma once
// ---------------------------------------------------------------------------
// KaKaCat vector skin renderer (GDI+ paths)
//   - redraws the IP with shapes instead of PNG layers
//   - true 2.5D spherical projection for face features
//   - arms are limbs from shoulder to target (can reach mouse / key)
//   - squash & stretch and tail swing are parametric, no texture sampling
// Geometry / colors come from skin.json "vector" section.
// ---------------------------------------------------------------------------
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <gdiplus.h>
#include <cmath>
#include <algorithm>
#include <string>

struct VectorParams {
    Gdiplus::Color body{ 255, 44, 42, 42 };
    Gdiplus::Color outline{ 255, 79, 239, 85 };
    Gdiplus::Color eye{ 255, 79, 239, 85 };
    Gdiplus::Color mouth{ 255, 79, 239, 85 };
    Gdiplus::Color tail{ 255, 224, 75, 75 };

    float headX = 180.0f, headY = 140.0f;
    float headW = 150.0f, headH = 96.0f;
    float earH = 40.0f, earW = 38.0f;
    float eyeSpacing = 52.0f, eyeY = 10.0f, eyeRx = 17.0f, eyeRy = 17.0f;
    float eyeDepth = 58.0f;
    float mouthY = 36.0f, mouthW = 24.0f;

    float bodyX = 180.0f, bodyY = 196.0f, bodyW = 116.0f, bodyH = 92.0f;

    float shoulderLX = 151.0f, shoulderLY = 179.0f;
    float shoulderRX = 209.0f, shoulderRY = 179.0f;
    float pawLX = 152.0f, pawLY = 205.0f;
    float pawRX = 208.0f, pawRY = 205.0f;
    float armW = 15.0f, pawR = 11.0f;

    float tailRootX = 216.0f, tailRootY = 204.0f;
    float tailLen = 44.0f, tailW = 13.0f;

    float outlineW = 6.0f;
};

namespace vectorskin {

using namespace Gdiplus;

// project a point on the head sphere (yaw around Y, then pitch around X)
inline void projectPoint(float x, float y, float z, float yawRad, float pitchRad,
                         float& ox, float& oy) {
    const float cy = std::cos(yawRad), sy = std::sin(yawRad);
    const float x1 = x * cy + z * sy;
    const float z1 = -x * sy + z * cy;
    const float cp = std::cos(pitchRad), sp = std::sin(pitchRad);
    ox = x1;
    oy = y * cp + z1 * sp;
}

inline void drawBody(Graphics& g, const VectorParams& vp, float squashX, float squashY) {
    GraphicsState st = g.Save();
    g.TranslateTransform(vp.bodyX, vp.bodyY + (1.0f - squashY) * vp.bodyH * 0.5f);
    g.ScaleTransform(squashX, squashY);

    const float hw = vp.bodyW * 0.5f;
    const float hh = vp.bodyH * 0.5f;
    PointF pts[10] = {
        PointF(-hw * 0.62f, -hh),        PointF(hw * 0.62f, -hh),
        PointF(hw * 0.96f, -hh * 0.45f), PointF(hw, hh * 0.30f),
        PointF(hw * 0.70f, hh * 0.92f),  PointF(hw * 0.26f, hh),
        PointF(-hw * 0.26f, hh),         PointF(-hw * 0.70f, hh * 0.92f),
        PointF(-hw, hh * 0.30f),         PointF(-hw * 0.96f, -hh * 0.45f)
    };
    GraphicsPath path;
    path.AddClosedCurve(pts, 10, 0.55f);

    SolidBrush fill(vp.body);
    Pen outline(vp.outline, vp.outlineW);
    outline.SetLineJoin(LineJoinRound);
    g.FillPath(&fill, &path);
    g.DrawPath(&outline, &path);
    g.Restore(st);
}

inline void drawTail(Graphics& g, const VectorParams& vp, float phase, float hunt) {
    const float a = std::sin(phase);
    const float b = std::cos(phase * 1.3f);
    const float drop = hunt * 10.0f;

    const PointF root(vp.tailRootX, vp.tailRootY);
    const PointF c1(vp.tailRootX + vp.tailLen * 0.45f, vp.tailRootY + 4.0f + a * 3.0f + drop);
    const PointF c2(vp.tailRootX + vp.tailLen * 0.85f, vp.tailRootY - 6.0f + a * 6.0f + drop);
    const PointF tip(vp.tailRootX + vp.tailLen * 1.05f, vp.tailRootY - 14.0f + a * 7.0f + b * 3.0f + drop);

    Pen pen(vp.tail, vp.tailW);
    pen.SetStartCap(LineCapRound);
    pen.SetEndCap(LineCapRound);
    g.DrawBezier(&pen, root, c1, c2, tip);
}

inline void drawArm(Graphics& g, const VectorParams& vp, PointF shoulder, PointF target, bool reaching) {
    const float dx = target.X - shoulder.X;
    const float dy = target.Y - shoulder.Y;
    const float dist = std::sqrt(dx * dx + dy * dy);
    PointF end = target;
    if (dist < 12.0f && !reaching) {
        end = PointF(shoulder.X + dx, shoulder.Y + 26.0f);
    }

    Pen outlinePen(vp.outline, vp.armW + vp.outlineW * 1.2f);
    outlinePen.SetStartCap(LineCapRound);
    outlinePen.SetEndCap(LineCapRound);
    Pen innerPen(vp.body, vp.armW);
    innerPen.SetStartCap(LineCapRound);
    innerPen.SetEndCap(LineCapRound);

    const PointF mid((shoulder.X + end.X) * 0.5f - 3.0f, (shoulder.Y + end.Y) * 0.5f);
    GraphicsPath path;
    path.AddBezier(shoulder, mid, mid, end);
    g.DrawPath(&outlinePen, &path);
    g.DrawPath(&innerPen, &path);

    SolidBrush pawFill(vp.body);
    Pen pawOutline(vp.outline, vp.outlineW);
    g.FillEllipse(&pawFill, end.X - vp.pawR, end.Y - vp.pawR, vp.pawR * 2.0f, vp.pawR * 2.0f);
    g.DrawEllipse(&pawOutline, end.X - vp.pawR, end.Y - vp.pawR, vp.pawR * 2.0f, vp.pawR * 2.0f);
}

inline void drawHead(Graphics& g, const VectorParams& vp, float yaw, float pitch, float tiltDeg,
                     float hdx, float hdy, bool foldEars, float earTwitch) {
    const float yawRad = yaw * 0.50f;
    const float pitchRad = pitch * 0.36f;

    GraphicsState hs = g.Save();
    g.TranslateTransform(vp.headX + hdx, vp.headY + hdy);
    g.RotateTransform(tiltDeg);

    const float hw = vp.headW * 0.5f;
    const float hh = vp.headH * 0.5f;
    const float lift = foldEars ? vp.earH * 0.45f : 0.0f;
    const float earShift = yaw * 5.0f;

    PointF head[12] = {
        PointF(-hw, hh * 0.15f),
        PointF(-hw * 0.92f, -hh * 0.55f),
        PointF(-hw * 0.70f + earShift, -hh - vp.earH + lift + earTwitch * 0.4f),
        PointF(-hw * 0.42f + earShift, -hh * 0.86f),
        PointF(0.0f, -hh * 0.92f),
        PointF(hw * 0.42f + earShift, -hh * 0.86f),
        PointF(hw * 0.70f + earShift, -hh - vp.earH + lift - earTwitch * 0.4f),
        PointF(hw * 0.92f, -hh * 0.55f),
        PointF(hw, hh * 0.15f),
        PointF(hw * 0.66f, hh * 0.92f),
        PointF(0.0f, hh),
        PointF(-hw * 0.66f, hh * 0.92f)
    };
    GraphicsPath headPath;
    headPath.AddClosedCurve(head, 12, 0.5f);

    SolidBrush headFill(vp.body);
    Pen headOutline(vp.outline, vp.outlineW);
    headOutline.SetLineJoin(LineJoinRound);
    g.FillPath(&headFill, &headPath);
    g.DrawPath(&headOutline, &headPath);

    // antennae
    {
        Pen ant(vp.outline, 5.0f);
        ant.SetStartCap(LineCapRound);
        ant.SetEndCap(LineCapRound);
        const float roots[3][3] = {
            { -22.0f, -hh * 0.92f, -70.0f },
            {   0.0f, -hh * 0.98f, -82.0f },
            {  22.0f, -hh * 0.92f, -70.0f }
        };
        for (int i = 0; i < 3; ++i) {
            float rx, ry, tx, ty;
            projectPoint(roots[i][0], roots[i][1], 0.0f, yawRad * 0.6f, pitchRad * 0.5f, rx, ry);
            projectPoint(roots[i][0] * 1.15f, roots[i][2], 0.0f, yawRad * 0.6f, pitchRad * 0.5f, tx, ty);
            g.DrawLine(&ant, rx, ry, tx, ty);
            SolidBrush tip(vp.outline);
            g.FillEllipse(&tip, tx - 3.5f, ty - 3.5f, 7.0f, 7.0f);
        }
    }

    // eyes with spherical projection
    {
        for (int i = 0; i < 2; ++i) {
            const float sign = (i == 0) ? -1.0f : 1.0f;
            float ex, ey;
            projectPoint(sign * vp.eyeSpacing * 0.5f, vp.eyeY, vp.eyeDepth, yawRad, pitchRad, ex, ey);
            const float foreshorten = std::max(0.62f, std::cos(yawRad + sign * 0.34f) / std::cos(0.34f));
            const float ry = vp.eyeRy * std::max(0.80f, std::cos(pitchRad * 0.85f));
            const float rx = vp.eyeRx * foreshorten;
            SolidBrush eyeBrush(vp.eye);
            g.FillEllipse(&eyeBrush, ex - rx, ey - ry, rx * 2.0f, ry * 2.0f);
        }
    }

    // mouth (omega)
    {
        float mx, my;
        projectPoint(0.0f, vp.mouthY, vp.eyeDepth - 1.0f, yawRad, pitchRad, mx, my);
        const float w = vp.mouthW * 0.5f * std::max(0.7f, std::cos(yawRad * 0.8f));
        Pen mouthPen(vp.mouth, 4.0f);
        mouthPen.SetStartCap(LineCapRound);
        mouthPen.SetEndCap(LineCapRound);
        GraphicsPath mouthPath;
        mouthPath.AddBezier(PointF(mx - w, my - 2.0f), PointF(mx - w * 0.4f, my + 6.0f),
                            PointF(mx - 1.0f, my + 6.0f), PointF(mx, my + 1.0f));
        mouthPath.AddBezier(PointF(mx, my + 1.0f), PointF(mx + 1.0f, my + 6.0f),
                            PointF(mx + w * 0.4f, my + 6.0f), PointF(mx + w, my - 2.0f));
        g.DrawPath(&mouthPen, &mouthPath);
    }

    g.Restore(hs);
}

// main entry: draw one frame of the vector skin
inline void draw(Graphics& g, const VectorParams& vp, const CatPhysics& physics) {
    const float yaw = physics.headYaw.value;
    const float pitch = physics.headPitch.value;
    const float tiltDeg = physics.headTilt.value * 57.2957795f;

    const float squash = physics.bodySquash.value;
    const float sqY = 1.0f + (squash - 1.0f) * 2.4f;
    const float sqX = 1.0f - (squash - 1.0f) * 1.6f;
    const float sqHead = (1.0f - sqY) * 46.0f;

    const float hdx = physics.bodyShiftX.value + physics.bodyTilt.value * 36.0f + yaw * 7.5f;
    const float hdy = physics.headOffsetY.value + pitch * 4.8f + sqHead
                    + std::sin(physics.time * 2.1f) * 1.6f * 1.1f;

    g.SetSmoothingMode(SmoothingModeAntiAlias);
    g.SetPixelOffsetMode(PixelOffsetModeHighQuality);

    drawTail(g, vp, physics.tailPhase, physics.huntIntensity.value);
    drawBody(g, vp, sqX, sqY);

    {
        const Pt lp = physics.leftPaw.point();
        const Pt rp = physics.rightPaw.point();
        // physics springs rest at CatPhysics::LeftPawRest; remap the delta onto this skin's own rest paws
        const float lx = vp.pawLX + (lp.x - CatPhysics::LeftPawRest.x);
        const float ly = vp.pawLY + (lp.y - CatPhysics::LeftPawRest.y);
        const float rx = vp.pawRX + (rp.x - CatPhysics::RightPawRest.x);
        const float ry = vp.pawRY + (rp.y - CatPhysics::RightPawRest.y);
        const bool lReach = physics.leftPawOnMouse || physics.leftPawTyping;
        const bool rReach = physics.rightPawTyping;
        drawArm(g, vp, PointF(vp.shoulderLX, vp.shoulderLY), PointF(lx, ly), lReach);
        drawArm(g, vp, PointF(vp.shoulderRX, vp.shoulderRY), PointF(rx, ry), rReach);
    }

    const bool fold = physics.isHappyClosedEyes();
    drawHead(g, vp, yaw, pitch, tiltDeg, hdx, hdy, fold, -physics.earTwitch.value * 1.5f);

    // closed eyes: overlay two lid strokes
    if (physics.effectiveEyeClosure() > 0.55f && !fold) {
        const float yawRad = yaw * 0.50f;
        const float pitchRad = pitch * 0.36f;
        GraphicsState lidState = g.Save();
        g.TranslateTransform(vp.headX + hdx, vp.headY + hdy);
        g.RotateTransform(tiltDeg);
        Pen lid(vp.eye, 5.0f);
        lid.SetStartCap(LineCapRound);
        lid.SetEndCap(LineCapRound);
        for (int i = 0; i < 2; ++i) {
            const float sign = (i == 0) ? -1.0f : 1.0f;
            float ex, ey;
            projectPoint(sign * vp.eyeSpacing * 0.5f, vp.eyeY, vp.eyeDepth, yawRad, pitchRad, ex, ey);
            g.DrawLine(&lid, ex - vp.eyeRx * 0.85f, ey + 3.0f, ex + vp.eyeRx * 0.85f, ey + 3.0f);
        }
        g.Restore(lidState);
    }
}

} // namespace vectorskin
