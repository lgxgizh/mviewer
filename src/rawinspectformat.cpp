#include "rawinspectformat.h"

#include <QCoreApplication>

namespace mviewer::ui
{
namespace
{

QString rawUnavailable(int x, int y, int w, int h)
{
    return QCoreApplication::translate("RawInspectBar", "RAW ROI [%1,%2 %3x%4]: unavailable")
        .arg(x)
        .arg(y)
        .arg(w)
        .arg(h);
}

QString yuvUnavailable(int x, int y, int w, int h)
{
    return QCoreApplication::translate("RawInspectBar", "YUV ROI [%1,%2 %3x%4]: unavailable")
        .arg(x)
        .arg(y)
        .arg(w)
        .arg(h);
}

} // namespace

QString formatRawInspectRoiText(const mviewer::core::rawplain::BayerQuadStats &stats, int x, int y,
                                int w, int h)
{
    if (!stats.valid)
        return rawUnavailable(x, y, w, h);
    return QCoreApplication::translate(
               "RawInspectBar",
               "RAW ROI [%1,%2 %3x%4]: R %5 [%6-%7], Gr %8 [%9-%10], Gb %11 [%12-%13], "
               "B %14 [%15-%16], Gr/Gb %17")
        .arg(x)
        .arg(y)
        .arg(w)
        .arg(h)
        .arg(stats.r.mean, 0, 'f', 1)
        .arg(static_cast<int>(stats.r.minVal))
        .arg(static_cast<int>(stats.r.maxVal))
        .arg(stats.gr.mean, 0, 'f', 1)
        .arg(static_cast<int>(stats.gr.minVal))
        .arg(static_cast<int>(stats.gr.maxVal))
        .arg(stats.gb.mean, 0, 'f', 1)
        .arg(static_cast<int>(stats.gb.minVal))
        .arg(static_cast<int>(stats.gb.maxVal))
        .arg(stats.b.mean, 0, 'f', 1)
        .arg(static_cast<int>(stats.b.minVal))
        .arg(static_cast<int>(stats.b.maxVal))
        .arg(stats.grGbRatio, 0, 'f', 3);
}

QString formatYuvInspectRoiText(const mviewer::core::yuv::YuvRoiStats &stats, int x, int y, int w,
                                int h)
{
    if (!stats.valid)
        return yuvUnavailable(x, y, w, h);
    return QCoreApplication::translate(
               "RawInspectBar",
               "YUV ROI [%1,%2 %3x%4]: Y %5 [%6-%7], Cb %8 [%9-%10], Cr %11 [%12-%13], "
               "limited Y %14%%, chroma %15%%")
        .arg(x)
        .arg(y)
        .arg(w)
        .arg(h)
        .arg(stats.yMean, 0, 'f', 1)
        .arg(static_cast<int>(stats.yMin))
        .arg(static_cast<int>(stats.yMax))
        .arg(stats.cbMean, 0, 'f', 1)
        .arg(static_cast<int>(stats.cbMin))
        .arg(static_cast<int>(stats.cbMax))
        .arg(stats.crMean, 0, 'f', 1)
        .arg(static_cast<int>(stats.crMin))
        .arg(static_cast<int>(stats.crMax))
        .arg(stats.lumaLimitedOutOfRange * 100.0, 0, 'f', 1)
        .arg(stats.chromaLimitedOutOfRange * 100.0, 0, 'f', 1);
}

} // namespace mviewer::ui
