#include "Glyphs.h"
#include <map>

namespace vl::ui
{
namespace
{
double mn (double a, double b)              { return a < b ? a : b; }
double mn (double a, double b, double c)    { return mn (a, mn (b, c)); }
double mx (double a, double b)              { return a > b ? a : b; }

double curveX (double w, double h)          { return mn (w / 2, h * 0.82); }                 // straight sides when tall, straight top when flat
double curveY (double w, double h)          { return mn (h / 2, curveX (w, h) * 1.14); }
double across (double run, double h, double X, double Y) { return 0.97 * std::hypot (X, Y * run / h); }      // how wide a slanted stroke is, measured level

// A contour is [x, y, kind...]. kind 0: a corner. Otherwise part of a curve, and its size, with changing sign: the teeth sit there.
struct Pen
{
    std::vector<std::vector<double>> out;

    void z()                                { out.emplace_back(); }
    void p (double x, double y)             { auto& c = out.back(); c.insert (c.end(), { x, y, 0.0 }); }
    void r (double cx, double cy, double x, double y)        // leaves toward a corner point and arrives from it
    {
        auto& c = out.back();
        const auto x0 = c[c.size() - 3], y0 = c[c.size() - 2], size = std::hypot (x - x0, y - y0), k = 0.62;
        if (size < 0.02) return;
        const int n = size > 90 ? 18 : size > 14 ? 12 : 6;
        for (int i = 1; i <= n; ++i)
        {
            const auto t = (double) i / n, u = 1 - t, a = u * u * u + 3 * u * u * t * (1 - k), b = 3 * u * u * t * k + 3 * u * t * t * k, e = 3 * u * t * t * (1 - k) + t * t * t;
            c.insert (c.end(), { a * x0 + b * cx + e * x, a * y0 + b * cy + e * y, i == n ? 1e-6 : (i & 1) != 0 ? size : -size });
        }
    }
    void slab (double x0, double y0, double x1, double y1)   { z(); p (x0, y0); p (x1, y0); p (x1, y1); p (x0, y1); }
    void ring (double x0, double y0, double x1, double y1, double rx, double ry)
    {
        z(); p (x0 + rx, y0); p (x1 - rx, y0); r (x1, y0, x1, y0 + ry); p (x1, y1 - ry); r (x1, y1, x1 - rx, y1);
        p (x0 + rx, y1); r (x0, y1, x0, y1 - ry); p (x0, y0 + ry); r (x0, y0, x0 + rx, y0);
    }
    void hole (double x0, double y0, double x1, double y1, double rx, double ry, bool left = true)
    {
        if (x1 - x0 < 1 || y1 - y0 < 0.4) return;
        rx = mn (mx (rx, 1), (x1 - x0) / (left ? 2 : 1.05));
        ry = mn (mx (ry, 0.2), (y1 - y0) / 2);
        if (left) return ring (x0, y0, x1, y1, rx, ry);
        z(); p (x0, y0); p (x1 - rx, y0); r (x1, y0, x1, y0 + ry); p (x1, y1 - ry); r (x1, y1, x1 - rx, y1); p (x0, y1);
    }

    void g_A (double w, double h, [[maybe_unused]] double X, [[maybe_unused]] double Y)
    {
       double s = X, a = 0; for (int i = 0; i < 3; ++i) { a = (w - s * 1.14) / 2; s = across(a, h, X, Y); } const auto L = [&] (double y) { return a * (1 - y / h) + s; }; double m = h * mx (.02, 1 - (w / 2 - s) / a), b = h * .815, t = b - Y * .82;
       z(); p(0, h); p(a, 0); p(w - a, 0); p(w, h); p(w - s, h); p(w - L(b), b); p(L(b), b); p(s, h); if (t - m > .6) { z(); p(w / 2, m); p(w - L(t), t); p(L(t), t); };
    }
    void g_B (double w, double h, [[maybe_unused]] double X, [[maybe_unused]] double Y)
    {
       double m = h * .485, e = w * .965, q = Y * .5, a = mn (e / 2, h * .5), b = mn (w / 2, h * .5), n = mn (X * .34, w * .12), v = mn (n * 1.5, h * .15), Z = X * 1.03;
       z(); p(0, 0); p(e - a, 0); r(e, 0, e, m * .46); p(e, m - v); r(e, m - v * .12, w - n, m); r(w, m + v * .12, w, m + v); p(w, m + (h - m) * .5); r(w, h, w - b, h); p(0, h); hole(X, Y, e - Z, m - q, a - Z, m * .3, false); hole(X, m + q, w - Z, h - Y, b - Z, h * .16, false);
    }
    void g_C (double w, double h, [[maybe_unused]] double X, [[maybe_unused]] double Y)
    {
       double Z = X * 1.03, rx = curveX(w, h), a = h * .355, b = h * .645, ry = mn (curveY(w, h), a * .98), ix = mn (mx (rx - Z, 1), (w - 2 * Z) / 2), iy = mx (.2, mn (ry - Y, a - Y));
       z(); p(w - Z, a); p(w, a); p(w, ry); r(w, 0, w - rx, 0); p(rx, 0); r(0, 0, 0, ry); p(0, h - ry); r(0, h, rx, h); p(w - rx, h); r(w, h, w, h - ry); p(w, b); p(w - Z, b); p(w - Z, h - Y - iy); r(w - Z, h - Y, w - Z - ix, h - Y); p(Z + ix, h - Y); r(Z, h - Y, Z, h - Y - iy); p(Z, Y + iy); r(Z, Y, Z + ix, Y); p(w - Z - ix, Y); r(w - Z, Y, w - Z, Y + iy);
    }
    void g_D (double w, double h, [[maybe_unused]] double X, [[maybe_unused]] double Y)
    {
       double Z = X * 1.03, rx = mn (w * .56, h * .9), ry = mn (h / 2, rx * 1.14); z(); p(0, 0); p(w - rx, 0); r(w, 0, w, ry); p(w, h - ry); r(w, h, w - rx, h); p(0, h); hole(X, Y, w - Z, h - Y, rx - Z, ry - Y, false);
    }
    void g_E (double w, double h, [[maybe_unused]] double X, [[maybe_unused]] double Y)
    {
       double m = h * .487, q = Y * .47; z(); p(0, 0); p(w, 0); p(w, Y); p(X, Y); p(X, m - q); p(w * .94, m - q); p(w * .94, m + q); p(X, m + q); p(X, h - Y); p(w, h - Y); p(w, h); p(0, h);
    }
    void g_F (double w, double h, [[maybe_unused]] double X, [[maybe_unused]] double Y)
    {
       double m = h * .5, q = Y * .47; z(); p(0, 0); p(w, 0); p(w, Y); p(X, Y); p(X, m - q); p(w * .92, m - q); p(w * .92, m + q); p(X, m + q); p(X, h); p(0, h);
    }
    void g_G (double w, double h, [[maybe_unused]] double X, [[maybe_unused]] double Y)
    {
       double Z = X * 1.03, rx = curveX(w, h), a = h * .345, g = h * .475, ry = mn (curveY(w, h), a * .98), ix = mn (mx (rx - Z, 1), (w - 2 * Z) / 2), iy = mx (.2, mn (ry - Y, a - Y)), e = w * .53;
       z(); p(w - Z, a); p(w, a); p(w, ry); r(w, 0, w - rx, 0); p(rx, 0); r(0, 0, 0, ry); p(0, h - ry); r(0, h, rx, h); p(w - rx, h); r(w, h, w, h - ry); p(w, g); p(e, g); p(e, g + Y * .8); p(w - Z, g + Y * .8); p(w - Z, h - Y - iy * .6); r(w - Z, h - Y, w - Z - ix, h - Y); p(Z + ix, h - Y); r(Z, h - Y, Z, h - Y - iy); p(Z, Y + iy); r(Z, Y, Z + ix, Y); p(w - Z - ix, Y); r(w - Z, Y, w - Z, Y + iy);
    }
    void g_H (double w, double h, [[maybe_unused]] double X, [[maybe_unused]] double Y)
    {
       double m = h * .487, q = Y * .5; z(); p(0, 0); p(X, 0); p(X, m - q); p(w - X, m - q); p(w - X, 0); p(w, 0); p(w, h); p(w - X, h); p(w - X, m + q); p(X, m + q); p(X, h); p(0, h);
    }
    void g_I (double w, double h, [[maybe_unused]] double X, [[maybe_unused]] double Y)
    {
       slab(0, 0, w, h);
    }
    void g_K (double w, double h, [[maybe_unused]] double X, [[maybe_unused]] double Y)
    {
       double s = across(w * .55, h * .55, X, Y), m = h * .56, e = w * .985; z(); p(0, 0); p(X, 0); p(X, h * .4); p(e - s, 0); p(e, 0); double j = X + (w - X) * .36; p(j + s * .42, h * .43); p(w, h); p(w - s, h); p(j - s * .12, m + Y * .28); p(X, m + Y * .62); p(X, h); p(0, h);
    }
    void g_L (double w, double h, [[maybe_unused]] double X, [[maybe_unused]] double Y)
    {
       z(); p(0, 0); p(X, 0); p(X, h - Y); p(w, h - Y); p(w, h); p(0, h);
    }
    void g_M (double w, double h, [[maybe_unused]] double X, [[maybe_unused]] double Y)
    {
       double s = X, a = 0; for (int i = 0; i < 3; ++i) { a = (w - s * .62) / 2; s = across(a, h, X * .92, Y); } z(); p(0, 0); p(s, 0); p(w / 2, h * (w / 2 - s) / a); p(w - s, 0); p(w, 0); p(w, h); p(w - X, h); p(w - X, mn (h, h * X / a)); p(mn (w - a, w - X), h); p(mx (a, X), h); p(X, mn (h, h * X / a)); p(X, h); p(0, h);
    }
    void g_N (double w, double h, [[maybe_unused]] double X, [[maybe_unused]] double Y)
    {
       double s = X; for (int i = 0; i < 3; i++) s = across(w - s, h, X * .98, Y); double a = w - s; z(); p(0, 0); p(s, 0); p(w - X, h * (a - X) / a); p(w - X, 0); p(w, 0); p(w, h); p(a, h); p(X, h * X / a); p(X, h); p(0, h);
    }
    void g_O (double w, double h, [[maybe_unused]] double X, [[maybe_unused]] double Y)
    {
       double Z = X * 1.03, rx = curveX(w, h), ry = curveY(w, h); ring(0, 0, w, h, rx, ry); hole(Z, Y, w - Z, h - Y, rx - Z, ry - Y);
    }
    void g_P (double w, double h, [[maybe_unused]] double X, [[maybe_unused]] double Y)
    {
       double b = h * .6, Z = X * 1.03, rx = mn (w * .5, h * .5), ry = b / 2; z(); p(0, 0); p(w - rx, 0); r(w, 0, w, ry); r(w, b, w - rx, b); p(X, b); p(X, h); p(0, h); hole(X, Y, w - Z, b - Y, rx - Z, ry - Y, false);
    }
    void g_R (double w, double h, [[maybe_unused]] double X, [[maybe_unused]] double Y)
    {
       double m = h * .535, q = Y * .5, Z = X * 1.02, a = mn (w * .5, h * .5), n = mn (X * .36, w * .13), v = mn (n * 1.5, h * .15), e = w * .985, t = h - m - q, c = mx (0, mn (X * .5, t * .7, (w - 2 * X) * .94));
       z(); p(0, 0); p(e - a, 0); r(e, 0, e, m * .46); p(e, m - v); r(e, m - v * .1, e - n, m); r(w, m + v * .1, w, m + v * 1.25); p(w, h); p(w - X, h); p(w - X, m + q + c); r(w - X, m + q, w - X - c, m + q); p(X, m + q); p(X, h); p(0, h); hole(X, Y, e - Z, m - q, a - Z, m * .3, false);
    }
    void g_S (double w, double h, [[maybe_unused]] double X, [[maybe_unused]] double Y)
    {
       double Z = X * 1.02, c = w / 2, q = Y * .55, n = mn (.42, .2 * h / w); const auto lo = [&] (double x) { return h / 2 + q + n * (x - c); }; const auto up = [&] (double x) { return h / 2 - q + n * (x - c); }; double rx = curveX(w, h), t = mn (h * .335, up(w - Z / 2) - h * .055), u = h * .285, ix = mn ((w - 2 * Z) / 2, mx (1, rx - Z)), y = (lo(w - Z) + h - Y) / 2, f = mn (t * .98, u), i = Y + (t - Y) * .9;
       z(); p(w - Z, t); p(w, t); p(w, f); r(w, 0, w - rx, 0); p(rx, 0); r(0, 0, 0, u); r(0, lo(0), rx, lo(rx)); p(w - Z - ix, lo(w - Z - ix)); r(w - Z, lo(w - Z), w - Z, y); r(w - Z, h - Y, w - Z - ix, h - Y); p(Z + ix, h - Y); r(Z, h - Y, Z, h - i); p(Z, h - t); p(0, h - t); p(0, h - f); r(0, h, rx, h); p(w - rx, h); r(w, h, w, h - u); r(w, up(w), w - rx, up(w - rx)); p(Z + ix, up(Z + ix)); r(Z, up(Z), Z, h - y); r(Z, Y, Z + ix, Y); p(w - Z - ix, Y); r(w - Z, Y, w - Z, i);
    }
    void g_T (double w, double h, [[maybe_unused]] double X, [[maybe_unused]] double Y)
    {
       double a = (w - X) / 2; z(); p(0, 0); p(w, 0); p(w, Y); p(a + X, Y); p(a + X, h); p(a, h); p(a, Y); p(0, Y);
    }
    void g_U (double w, double h, [[maybe_unused]] double X, [[maybe_unused]] double Y)
    {
       double rx = curveX(w, h), ry = curveY(w, h), ix = mn ((w - 2 * X) / 2, mx (1, rx - X)), iy = mx (.2, ry - Y); z(); p(0, 0); p(X, 0); p(X, h - Y - iy); r(X, h - Y, X + ix, h - Y); p(w - X - ix, h - Y); r(w - X, h - Y, w - X, h - Y - iy); p(w - X, 0); p(w, 0); p(w, h - ry); r(w, h, w - rx, h); p(rx, h); r(0, h, 0, h - ry);
    }
    void g_V (double w, double h, [[maybe_unused]] double X, [[maybe_unused]] double Y)
    {
       double s = X, a = 0; for (int i = 0; i < 3; ++i) { a = (w - s * 1.1) / 2; s = across(a, h, X, Y); } z(); p(0, 0); p(s, 0); p(w / 2, h * mn (.97, (w / 2 - s) / a)); p(w - s, 0); p(w, 0); p(w - a, h); p(a, h);
    }
    void g_W (double w, double h, [[maybe_unused]] double X, [[maybe_unused]] double Y)
    {
       double s = X, a = 0; double f = .92; for (int i = 0; i < 3; ++i) { a = (w / 2 + s / 2 - s * 1.12) / 2; s = across(a, h, X * f, Y); } double b = s * 1.12, v = h * (w / 2 - 1.5 * s) / (2 * a); z(); p(0, 0); p(s, 0); p(s + a * v / h, v); p(w / 2 - s / 2, 0); p(w / 2 + s / 2, 0); p(w - s - a * v / h, v); p(w - s, 0); p(w, 0); p(w - a, h); p(w - a - b, h); p(w / 2, h * s / (2 * a)); p(a + b, h); p(a, h);
    }
    void g_Y (double w, double h, [[maybe_unused]] double X, [[maybe_unused]] double Y)
    {
       double m = h * .6, a = (w - X) / 2, s = across(a, m, X, Y) * 1.02; z(); p(0, 0); p(s, 0); p(w / 2, m * (w / 2 - s) / a); p(w - s, 0); p(w, 0); p(a + X, m); p(a + X, h); p(a, h); p(a, m);
    }
    void g_J (double w, double h, double X, double Y)
    {
        const double rx = curveX (w, h), ry = curveY (w, h), ix = mn ((w - 2 * X) / 2, mx (1, rx - X)), iy = mx (.2, ry - Y), t = mn (h * .62, h - ry);
        z(); p (w - X, 0); p (w, 0); p (w, h - ry); r (w, h, w - rx, h); p (rx, h); r (0, h, 0, h - ry); p (0, t); p (X, t); p (X, h - Y - iy); r (X, h - Y, X + ix, h - Y); p (w - X - ix, h - Y); r (w - X, h - Y, w - X, h - Y - iy);
    }
    void g_Q (double w, double h, double X, double Y)       // an O with a foot: the lower right corner is full, and the hole is cut there
    {
        const double Z = X * 1.03, rx = curveX (w, h), ry = curveY (w, h), ix = mn (mx (rx - Z, 1), (w - 2 * Z) / 2), iy = mn (mx (ry - Y, .2), (h - 2 * Y) / 2), cx = (w - 2 * Z) * .62, cy = mn (h * .2, (h - 2 * Y) / 2);
        z(); p (rx, 0); p (w - rx, 0); r (w, 0, w, ry); p (w, h); p (rx, h); r (0, h, 0, h - ry); p (0, ry); r (0, 0, rx, 0);
        if (w - 2 * Z < 1 || h - 2 * Y < .4) return;
        z(); p (Z + ix, Y); p (w - Z - ix, Y); r (w - Z, Y, w - Z, Y + iy); p (w - Z, h - Y - cy); p (w - Z - cx, h - Y); p (Z + mn (ix, w - 2 * Z - cx), h - Y); r (Z, h - Y, Z, h - Y - iy); p (Z, Y + iy); r (Z, Y, Z + ix, Y);
    }
    void g_X (double w, double h, double X, double Y)
    {
        double s = X; for (int i = 0; i < 3; ++i) s = across (w - s, h, X, Y);
        s = mn (s, w * .46);
        const double v = h * (w - 2 * s) / (2 * (w - s));
        z(); p (0, 0); p (s, 0); p (w / 2, v); p (w - s, 0); p (w, 0); p ((w + s) / 2, h / 2); p (w, h); p (w - s, h); p (w / 2, h - v); p (s, h); p (0, h); p ((w - s) / 2, h / 2);
    }
    void g_Z (double w, double h, double X, double Y)
    {
        double s = X; for (int i = 0; i < 3; ++i) s = across (w - s, h - 2 * Y, X, Y);
        s = mn (s, w * .6);
        z(); p (0, 0); p (w, 0); p (w, Y * .95); p (s, h - Y); p (w, h - Y); p (w, h); p (0, h); p (0, h - Y * .95); p (w - s, Y); p (0, Y);
    }
    void g_hyphen (double w, double h, [[maybe_unused]] double X, [[maybe_unused]] double Y)
    {
       slab(0, h * .5 - Y * .52, w, h * .5 + Y * .52);
    }
    void g_minus (double w, double h, [[maybe_unused]] double X, [[maybe_unused]] double Y)
    {
       slab(0, h * .5 - Y * .5, w, h * .5 + Y * .5);
    }
    void g_plus (double w, double h, [[maybe_unused]] double X, [[maybe_unused]] double Y)
    {
       double a = (w - X * .9) / 2, b = a + X * .9, t = (h - w) / 2, u = (h - Y) / 2; z(); p(a, t); p(b, t); p(b, u); p(w, u); p(w, u + Y); p(b, u + Y); p(b, h - t); p(a, h - t); p(a, u + Y); p(0, u + Y); p(0, u); p(a, u);
    }
    void g_dot (double w, double h, [[maybe_unused]] double X, [[maybe_unused]] double Y)
    {
       slab(0, h - Y * 1.12, w, h);
    }
    void g_slash (double w, double h, [[maybe_unused]] double X, [[maybe_unused]] double Y)
    {
       z(); p(w - X * .8, 0); p(w, 0); p(X * .8, h); p(0, h);
    }
    void g_1 (double w, double h, [[maybe_unused]] double X, [[maybe_unused]] double Y)
    {
       double s = (w - X) / 2 + X * .22, f = h * .15; z(); p(s + X, 0); p(s + X, h); p(s, h); p(s, f + Y); p(w * .04, f + Y); p(w * .04, f + Y * .1); r(s, f + Y * .1, s + X * .12, 0);
    }
    void g_2 (double w, double h, [[maybe_unused]] double X, [[maybe_unused]] double Y)
    {
       double c = w / 2, t = h * .345, u = h * .29, s = across(w * .6, h * .4, X, Y) * .96; z(); p(X, t); p(0, t); p(0, t * .9); r(0, 0, c, 0); r(w, 0, w, u); r(w, h * .47, w * .72, h * .605); p(s * .98, h - Y); p(w, h - Y); p(w, h); p(0, h); p(0, h - Y * .82); p(w * .72 - s * .72, h * .53); r(w - X, h * .42, w - X, u); r(w - X, Y, c, Y); r(X, Y, X, t * .94);
    }
    void g_3 (double w, double h, [[maybe_unused]] double X, [[maybe_unused]] double Y)
    {
       double c = w / 2, t = h * .33, m = h * .485, q = Y * .5, e = w * .97, n = X * .34, v = mn (n * 1.5, h * .15), a = w * .34; z(); p(X, t); p(0, t); p(0, t * .9); r(0, 0, c, 0); r(e, 0, e, m * .46); p(e, m - v); r(e, m - v * .12, w - n, m); r(w, m + v * .12, w, m + v); p(w, m + (h - m) * .5); r(w, h, c, h); r(0, h, 0, h - t * .9); p(0, h - t); p(X, h - t); p(X, h - t * .95); r(X, h - Y, c, h - Y); r(w - X, h - Y, w - X, (m + q + h - Y) / 2); r(w - X, m + q, c + X * .1, m + q); p(a, m + q); p(a, m - q); p(c, m - q); r(e - X, m - q, e - X, (Y + m - q) / 2); r(e - X, Y, c, Y); r(X, Y, X, t * .95);
    }
    void g_4 (double w, double h, [[maybe_unused]] double X, [[maybe_unused]] double Y)
    {
       double s = w * .9 - X, b = h * .6, d = across(s * .8, b, X, Y) * .92, t = b * d / s; z(); p(s - X * .1, 0); p(s + X, 0); p(s + X, b); p(w, b); p(w, b + Y); p(s + X, b + Y); p(s + X, h); p(s, h); p(s, b + Y); p(0, b + Y); p(0, b - Y * .1); if (b - t > 2) { z(); p(s, t); p(s, b); p(d, b); };
    }
    void g_5 (double w, double h, [[maybe_unused]] double X, [[maybe_unused]] double Y)
    {
       double c = w / 2, m = h * .385, t = h * .33, e = w * .95; z(); p(0, 0); p(e, 0); p(e, Y); p(X * .96, Y); p(X * .96, m); r(X * 1.1, m - Y * .14, c * 1.04, m - Y * .14); r(w, m - Y * .14, w, m + (h - m) * .46); r(w, h, c, h); r(0, h, 0, h - t * .9); p(0, h - t); p(X, h - t); p(X, h - t * .95); r(X, h - Y, c, h - Y); r(w - X, h - Y, w - X, (m + h) / 2); r(w - X, m + Y * .8, c, m + Y * .8); r(X, m + Y * .8, X, m + Y * 1.12); p(0, m + Y * 1.12);
    }
    void g_6 (double w, double h, [[maybe_unused]] double X, [[maybe_unused]] double Y)
    {
       double c = w / 2, t = h * .315, m = h * .39, y = curveY(w, h); z(); p(w - X, t); p(w, t); p(w, t * .9); r(w, 0, c, 0); r(0, 0, 0, y); p(0, h - y); r(0, h, c, h); r(w, h, w, m + (h - m) * .52); r(w, m, c + X * .1, m); r(X * 1.2, m, X, m + Y * .3); p(X, Y + (t - Y)); r(X, Y, c, Y); r(w - X, Y, w - X, t * .95); hole(X, m + Y * .92, w - X, h - Y, w, h);
    }
    void g_7 (double w, double h, [[maybe_unused]] double X, [[maybe_unused]] double Y)
    {
       double s = across(w * .5, h, X, Y); z(); p(0, 0); p(w, 0); p(w, Y * .95); r(w * .62, h * .5, w * .2 + s, h); p(w * .2, h); r(w * .5 - s * .28, h * .46, w - s * 1.02, Y); p(0, Y);
    }
    void g_8 (double w, double h, [[maybe_unused]] double X, [[maybe_unused]] double Y)
    {
       double m = h * .485, q = Y * .48, e = w * .955, a = (w - e) / 2, n = X * .3, v = mn (n * 1.5, h * .15); z(); p(w / 2, 0); r(w - a, 0, w - a, m * .46); p(w - a, m - v); r(w - a, m - v * .12, w - n, m); r(w, m + v * .12, w, m + v); p(w, m + (h - m) * .5); r(w, h, w / 2, h); r(0, h, 0, m + (h - m) * .5); p(0, m + v); r(0, m + v * .12, n, m); r(a, m - v * .12, a, m - v); p(a, m * .46); r(a, 0, w / 2, 0); hole(a + X, Y, w - a - X, m - q, w, h); hole(X, m + q, w - X, h - Y, w, h);
    }
    void g_9 (double w, double h, double X, double Y)       // a six, turned
    {
        const auto first = out.size();
        g_6 (w, h, X, Y);
        for (auto i = first; i < out.size(); ++i)
            for (size_t j = 0; j < out[i].size(); j += 3) { out[i][j] = w - out[i][j]; out[i][j + 1] = h - out[i][j + 1]; }
    }
};

using Draw = void (Pen::*) (double, double, double, double);
Draw drawFor (juce::juce_wchar c)
{
    switch (c)
    {
        case 'A': return &Pen::g_A;  case 'B': return &Pen::g_B;  case 'C': return &Pen::g_C;  case 'D': return &Pen::g_D;  case 'E': return &Pen::g_E;  case 'F': return &Pen::g_F;
        case 'G': return &Pen::g_G;  case 'H': return &Pen::g_H;  case 'I': return &Pen::g_I;  case 'K': return &Pen::g_K;  case 'L': return &Pen::g_L;  case 'M': return &Pen::g_M;
        case 'N': return &Pen::g_N;  case 'O': case '0': return &Pen::g_O;  case 'P': return &Pen::g_P;  case 'R': return &Pen::g_R;  case 'S': return &Pen::g_S;  case 'T': return &Pen::g_T;
        case 'U': return &Pen::g_U;  case 'V': return &Pen::g_V;  case 'W': return &Pen::g_W;  case 'Y': return &Pen::g_Y;  case '1': return &Pen::g_1;  case '2': return &Pen::g_2;
        case '3': return &Pen::g_3;  case '4': return &Pen::g_4;  case '5': return &Pen::g_5;  case '6': return &Pen::g_6;  case '7': return &Pen::g_7;  case '8': return &Pen::g_8;
        case '9': return &Pen::g_9;  case '+': return &Pen::g_plus;  case '.': return &Pen::g_dot;  case '/': return &Pen::g_slash;
        case 'J': return &Pen::g_J;  case 'Q': return &Pen::g_Q;  case 'X': return &Pen::g_X;  case 'Z': return &Pen::g_Z;
        case '-': return &Pen::g_hyphen;  case 0x2212: return &Pen::g_minus;
        default:  return nullptr;
    }
}

double wide (juce::juce_wchar c, double stem)
{
    if (c == 'I' || c == '.') return stem;
    static const std::map<juce::juce_wchar, double> w { { 'A', 1.08 }, { 'B', 1 }, { 'C', 0.98 }, { 'D', 1.01 }, { 'E', 0.86 }, { 'F', 0.82 }, { 'G', 1.02 }, { 'H', 1.02 }, { 'K', 1.06 }, { 'L', 0.8 }, { 'M', 1.3 }, { 'N', 1.06 }, { 'O', 1.04 },
                                                        { 'P', 0.96 }, { 'R', 1.02 }, { 'S', 0.98 }, { 'T', 0.92 }, { 'U', 1 }, { 'V', 1.06 }, { 'W', 1.56 }, { 'Y', 1.04 }, { '-', 0.5 }, { 0x2212, 0.62 }, { '+', 0.72 }, { '/', 0.6 }, { ' ', 0.36 } };
    const auto found = w.find (c);
    return found == w.end() ? 0.92 : found->second;
}

double kern (juce::juce_wchar a, juce::juce_wchar b)
{
    static const std::map<std::pair<juce::juce_wchar, juce::juce_wchar>, double> k { { { 'P', 'A' }, -0.15 }, { { 'W', 'A' }, -0.15 }, { { 'O', 'V' }, -0.06 }, { { 'V', 'E' }, -0.05 }, { { 'T', 'O' }, -0.05 }, { { 'E', 'A' }, -0.035 }, { { 'A', 'N' }, -0.03 },
                                                                                    { { 'A', 'C' }, -0.055 }, { { 'A', 'R' }, -0.03 }, { { 'C', 'O' }, 0.012 }, { { 'O', 'O' }, 0.012 }, { { 'O', 'T' }, -0.045 }, { { 'E', '-' }, 0.02 }, { { '-', 'E' }, 0.02 },
                                                                                    { { 'A', 'Y' }, -0.12 }, { { 'R', 'T' }, -0.02 }, { { 'A', 'S' }, -0.03 } };
    const auto found = k.find ({ a, b });
    return found == k.end() ? 0.0 : found->second;
}

// The corners, after drawing: jag cuts teeth into every curve and corner, soft rounds the corners
Contour finish (const std::vector<double>& c, double jag, double soft)
{
    const auto n = c.size();
    Contour o;
    o.reserve (n / 3);
    for (size_t i = 0; i < n; i += 3)
    {
        const auto x = c[i], y = c[i + 1], kind = c[i + 2];
        const auto add = [&o] (double px, double py) { o.emplace_back ((float) px, (float) py); };
        if (jag <= 0.002 && soft <= 0.3) { add (x, y); continue; }
        const auto a = (i + n - 3) % n, b = (i + 3) % n;
        const auto ax = c[a] - x, ay = c[a + 1] - y, bx = c[b] - x, by = c[b + 1] - y;
        const auto la = mx (1e-6, std::hypot (ax, ay)), lb = mx (1e-6, std::hypot (bx, by));
        if (juce::exactlyEqual (kind, 0.0))
        {
            const auto dot = (ax * bx + ay * by) / la / lb, d = mn (soft, la * 0.48, lb * 0.48);
            if (dot < -0.94 || d < 0.3) { add (x, y); continue; }
            const auto x0 = x + ax / la * d, y0 = y + ay / la * d, x1 = x + bx / lb * d, y1 = y + by / lb * d, tx = x - (x0 + x1) / 2, ty = y - (y0 + y1) / 2;
            for (int q = 0; q <= 8; ++q)
            {
                const auto t = q / 8.0, u = 1 - t, s = (q & 1) != 0 ? -jag * 0.62 : 0.0;
                add (u * u * x0 + 2 * u * t * x + t * t * x1 + tx * s, u * u * y0 + 2 * u * t * y + t * t * y1 + ty * s);
            }
        }
        else
        {
            const auto nx = c[b + 1] - c[a + 1], ny = c[a] - c[b], l = mx (1e-6, std::hypot (nx, ny));
            const auto s = std::abs (kind) < 0.01 ? 0.0 : (kind > 0 ? 1 : -1) * mn (std::abs (kind) * 0.055, 7) * jag;
            add (x + nx / l * s, y + ny / l * s);
        }
    }
    return o;
}
}

std::vector<Contour> glyph (juce::juce_wchar c, float w, float h, float X, float Y, Corners corners)
{
    std::vector<Contour> done;
    if (const auto draw = drawFor (c); draw != nullptr && w > 0.5f && h > 0.5f)
    {
        Pen pen;
        (pen.*draw) (w, h, mn (X, w * (c == 'I' ? 1.0 : 0.46)), mn (Y, h * 0.3));
        for (const auto& contour : pen.out) done.push_back (finish (contour, corners.jag, corners.soft));
    }
    return done;
}

Line setLine (const juce::String& text, float x, float width, float stem, float gap, float unit)
{
    Line line;
    double free = 0, at = x;
    const auto n = text.length();
    for (int i = 0; i < n; ++i) free += wide (text[i], stem) + (i > 0 ? gap + kern (text[i - 1], text[i]) : 0.0);
    const auto u = unit > 0 ? (double) unit : width / mx (0.01, free);
    for (int i = 0; i < n; ++i)
    {
        if (i > 0) at += (gap + kern (text[i - 1], text[i])) * u;
        const auto w = wide (text[i], stem) * u;
        line.letters.push_back ({ text[i], (float) at, (float) w });
        at += w;
    }
    line.unit = (float) u;
    line.end = (float) at;
    return line;
}
}
