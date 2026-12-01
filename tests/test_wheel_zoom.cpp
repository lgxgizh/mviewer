// Magnitude-aware wheel zoom: one notched click is exactly `step`,
// small trackpad deltas scale by |delta|/120, and a single event is
// clamped to two notches.
#include "core/render/WheelZoom.h"

#include <QCoreApplication>
#include <QPoint>
#include <QPointF>
#include <QWheelEvent>

#include <cmath>
#include <iostream>

namespace
{
int g_failures = 0;

void check(bool condition, const char *message)
{
    std::cout << (condition ? "[ok] " : "[FAIL] ") << message << "\n";
    if (!condition)
        ++g_failures;
}

bool nearly(double a, double b, double eps = 1e-12)
{
    return std::fabs(a - b) <= eps;
}

QWheelEvent makeWheel(int pixelY, int angleY)
{
    return QWheelEvent(QPointF(0, 0), QPointF(0, 0), QPoint(0, pixelY), QPoint(0, angleY),
                       Qt::NoButton, Qt::NoModifier, Qt::ScrollUpdate, false);
}
} // namespace

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);

    using mviewer::ui::wheelZoomFactor;
    constexpr double kRaw = 1.25;
    constexpr double kViewer = 1.15;

    const QWheelEvent notchUp = makeWheel(0, 120);
    const QWheelEvent notchDown = makeWheel(0, -120);
    check(nearly(wheelZoomFactor(&notchUp, kRaw), kRaw), "one notched click at 1.25 is 1.25");
    check(nearly(wheelZoomFactor(&notchDown, kRaw), 1.0 / kRaw),
          "one notched click down at 1.25 is 0.8");
    check(nearly(wheelZoomFactor(&notchUp, kViewer), kViewer), "one notched click at 1.15 is 1.15");
    check(nearly(wheelZoomFactor(&notchDown, kViewer), 1.0 / kViewer),
          "one notched click down at 1.15 is 1/1.15");

    const QWheelEvent fine = makeWheel(0, 15);
    check(nearly(wheelZoomFactor(&fine, kRaw), std::pow(kRaw, 15.0 / 120.0)),
          "a 15-degree trackpad tick is a 1/8 step");

    const QWheelEvent pixelOnly = makeWheel(40, 0);
    check(nearly(wheelZoomFactor(&pixelOnly, kRaw), kRaw),
          "40 px of pixelDelta counts as one notched click");

    const QWheelEvent both = makeWheel(80, 120);
    check(nearly(wheelZoomFactor(&both, kRaw), kRaw), "angleDelta wins when both deltas are set");

    const QWheelEvent burst = makeWheel(0, 600);
    check(nearly(wheelZoomFactor(&burst, kRaw), kRaw * kRaw),
          "a single event is clamped to two notches");

    const QWheelEvent none = makeWheel(0, 0);
    check(nearly(wheelZoomFactor(&none, kRaw), 1.0), "a zero-delta event is a no-op");
    check(nearly(wheelZoomFactor(nullptr, kRaw), 1.0), "a null event is a no-op");
    check(nearly(wheelZoomFactor(&notchUp, 1.0), 1.0), "step <= 1 is rejected");

    std::cout << (g_failures ? "FAILED" : "PASSED") << " (" << g_failures << " failure(s))\n";
    return g_failures ? 1 : 0;
}
