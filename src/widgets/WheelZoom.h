#pragma once

#include <QWheelEvent>

#include <algorithm>
#include <cmath>

namespace mviewer::ui
{

// Convert a wheel / trackpad event into a multiplicative zoom factor.
//
// One click of a notched mouse wheel reports angleDelta.y() == 120 and must
// apply exactly `step` (or 1/step). Precision trackpads fire many small
// angleDelta or pixelDelta events; the exponent follows the magnitude so a
// light flick no longer jumps a full step per tick. A single event is clamped
// to two notches so a burst cannot slam the zoom range in one go.
inline double wheelZoomFactor(const QWheelEvent *event, double step)
{
    if (!event || !(step > 1.0) || !std::isfinite(step))
        return 1.0;
    double notches = 0.0;
    if (event->angleDelta().y() != 0)
        notches = event->angleDelta().y() / 120.0;
    else if (event->pixelDelta().y() != 0)
        // ~40 px of pixelDelta is treated as one notched-wheel click.
        notches = event->pixelDelta().y() / 40.0;
    if (notches == 0.0)
        return 1.0;
    notches = std::clamp(notches, -2.0, 2.0);
    const double factor = std::pow(step, notches);
    return std::isfinite(factor) && factor > 0.0 ? factor : 1.0;
}

} // namespace mviewer::ui
