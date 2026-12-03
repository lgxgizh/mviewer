#pragma once

#include "widgets/pixelgrid.h"

#include "core/image/rawplain/PlainRawInspect.h"
#include "core/image/yuv/YuvSampleProbe.h"

#include <QImage>
#include <QRect>
#include <QRectF>
#include <QString>

#include <functional>
#include <string>

class QPainter;

namespace mviewer::ui
{

// subtractBlackLevel draws max(0, DN - blackLevel). Saturation still compares
// the stored DN with the patch whiteLevel (effectiveWhiteLevel).
struct PixelGridValueOptions
{
    bool showValues = true;
    bool subtractBlackLevel = true;
};

// Return 0..255, or < 0 when that source pixel has no display sample.
using PixelGridLumaAt = std::function<int(int srcX, int srcY)>;

struct PixelGridValueContext
{
    QRectF imageDest;
    int srcX = 0;
    int srcY = 0;
    int srcW = 0;
    int srcH = 0;
    QRectF visible;
    PixelGridValueOptions options;
    // At most one patch is consulted. Both null, or an invalid patch: lines only.
    const mviewer::core::rawplain::RawSamplePatch *raw = nullptr;
    const mviewer::core::yuv::YuvSamplePatch *yuv = nullptr;
    PixelGridLumaAt lumaAt;
    // Optional. Each drawn cell appends its label ("y84", "u128,v16"). Null in production.
    std::string *drawnValues = nullptr;
};

struct PixelGridFetchedSamples
{
    mviewer::core::rawplain::RawSamplePatch raw;
    mviewer::core::yuv::YuvSamplePatch yuv;
};

// One CachedOrAsync window read when values are visible and the path is plain
// RAW or YUV. Any other path returns empty patches and does not call a probe.
PixelGridFetchedSamples fetchVisiblePixelGridSamples(const QRectF &imageDest, int srcX, int srcY,
                                                     int srcW, int srcH, const QRectF &visible,
                                                     const QString &path, int frameIndex,
                                                     bool showValues);

// Draws the 1px line grid, then marks and text when showValues, cellPx >= 44,
// and a valid patch is set. A cache miss (null or invalid patch) keeps the lines.
void drawPixelGridValues(QPainter &painter, const PixelGridValueContext &context);

// Lines, then a production fetch for path. display may be null; its source rect
// maps source pixels onto that raster for ink. A null raster uses the native
// code estimate in PixelGrid.h. drawnValues, when set, receives each label.
void drawPixelGridForPath(QPainter &painter, const QRectF &imageDest, int srcX, int srcY, int srcW,
                          int srcH, const QRectF &visible, const QString &path, int frameIndex,
                          const PixelGridValueOptions &options, const QImage *display,
                          const QRect &displaySource, std::string *drawnValues = nullptr);

} // namespace mviewer::ui
