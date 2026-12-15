#pragma once
// Point-in-polygon and distance-to-fence on a local flat projection. Pure C++, no Meshtastic dependency.

#include "ClotureProtocol.h"
#include <cmath>
#include <cstddef>
#include <cstdint>

namespace cloture
{

struct Evaluation {
    bool inside = false;
    float distanceM = 0; // distance to the nearest edge, always >= 0
};

// Equirectangular projection around the first vertex: accurate to well under a metre over a few kilometres.
class FencePolygon
{
  public:
    bool set(const int32_t *latI, const int32_t *lonI, size_t n)
    {
        count = 0;
        if (n < 3 || n > MAX_POINTS)
            return false;
        lat0 = latI[0];
        lon0 = lonI[0];
        constexpr double EARTH_R = 6371008.8;
        constexpr double DEG = 3.14159265358979323846 / 180.0;
        ky = EARTH_R * DEG * 1e-7;
        kx = ky * std::cos(lat0 * 1e-7 * DEG);
        for (size_t i = 0; i < n; i++)
            project(latI[i], lonI[i], xs[i], ys[i]);
        count = n;
        if (std::fabs(signedArea()) < 1.0f) { // degenerate (all points aligned or identical)
            count = 0;
            return false;
        }
        return true;
    }

    bool valid() const { return count >= 3; }
    size_t size() const { return count; }

    float areaM2() const { return std::fabs(signedArea()); }

    float perimeterM() const
    {
        float p = 0;
        for (size_t i = 0, j = count - 1; i < count; j = i++)
            p += std::hypot(xs[i] - xs[j], ys[i] - ys[j]);
        return p;
    }

    Evaluation evaluate(int32_t latI, int32_t lonI) const
    {
        Evaluation e;
        if (!valid())
            return e;
        float px, py;
        project(latI, lonI, px, py);
        bool in = false;
        float best = INFINITY;
        for (size_t i = 0, j = count - 1; i < count; j = i++) {
            const float xi = xs[i], yi = ys[i], xj = xs[j], yj = ys[j];
            if ((yi > py) != (yj > py) && px < (xj - xi) * (py - yi) / (yj - yi) + xi)
                in = !in;
            float d = segmentDistance(px, py, xj, yj, xi, yi);
            if (d < best)
                best = d;
        }
        e.inside = in;
        e.distanceM = best;
        return e;
    }

  private:
    void project(int32_t latI, int32_t lonI, float &x, float &y) const
    {
        // Subtract in 64-bit first: a polygon straddling the antimeridian is out of scope.
        x = (float)((double)((int64_t)lonI - lon0) * kx);
        y = (float)((double)((int64_t)latI - lat0) * ky);
    }

    static float segmentDistance(float px, float py, float ax, float ay, float bx, float by)
    {
        const float dx = bx - ax, dy = by - ay;
        const float len2 = dx * dx + dy * dy;
        float t = len2 > 0 ? ((px - ax) * dx + (py - ay) * dy) / len2 : 0;
        if (t < 0)
            t = 0;
        else if (t > 1)
            t = 1;
        return std::hypot(px - (ax + t * dx), py - (ay + t * dy));
    }

    float signedArea() const
    {
        double a = 0;
        for (size_t i = 0, j = count - 1; i < count; j = i++)
            a += (double)xs[j] * ys[i] - (double)xs[i] * ys[j];
        return (float)(a / 2);
    }

    int32_t lat0 = 0, lon0 = 0;
    double kx = 0, ky = 0;
    float xs[MAX_POINTS];
    float ys[MAX_POINTS];
    size_t count = 0;
};

constexpr float BORDER_HYSTERESIS_M = 3.0f;

// INSIDE/BORDER boundary has hysteresis so GNSS jitter at the threshold does not toggle the zone every fix.
inline Zone classify(const Evaluation &e, float borderM, Zone previous)
{
    if (!e.inside)
        return Zone::OUTSIDE;
    if (e.distanceM < borderM)
        return Zone::BORDER;
    if (previous == Zone::BORDER && e.distanceM < borderM + BORDER_HYSTERESIS_M)
        return Zone::BORDER;
    return Zone::INSIDE;
}

inline int16_t signedDistance(const Evaluation &e)
{
    float d = e.inside ? e.distanceM : -e.distanceM;
    if (d > 32767)
        d = 32767;
    if (d < -32767)
        d = -32767;
    return (int16_t)std::lround(d);
}

} // namespace cloture
