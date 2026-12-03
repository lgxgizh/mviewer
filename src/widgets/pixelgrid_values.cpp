#include "widgets/pixelgrid_values.h"

#include "core/analysis/PixelGridSample.h"
#include "core/image/ImageBuffer.h"

#include <QColor>
#include <QFont>
#include <QPainter>
#include <QPen>
#include <QString>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>

namespace mviewer::ui
{
namespace
{

constexpr int kSampleMaxEdge = 256;

int fontPx(double cellPx, double divisor, int lo, int hi)
{
    int px = static_cast<int>(cellPx / divisor);
    if (px < lo)
        px = lo;
    if (px > hi)
        px = hi;
    return px;
}

QFont monoFont(int pixelSize)
{
    QFont font(QStringLiteral("monospace"));
    font.setStyleHint(QFont::Monospace);
    font.setPixelSize(pixelSize);
    return font;
}

QColor phaseColor(mviewer::core::rawplain::BayerPhase phase)
{
    using mviewer::core::rawplain::BayerPhase;
    switch (phase)
    {
    case BayerPhase::R:
        return QColor(220, 32, 32);
    case BayerPhase::Gr:
        return QColor(32, 210, 48);
    case BayerPhase::Gb:
        return QColor(0, 190, 170);
    case BayerPhase::B:
        return QColor(32, 96, 230);
    case BayerPhase::Mono:
        break;
    }
    return {};
}

const char *phaseLabel(mviewer::core::rawplain::BayerPhase phase)
{
    using mviewer::core::rawplain::BayerPhase;
    switch (phase)
    {
    case BayerPhase::R:
        return "R";
    case BayerPhase::Gr:
        return "Gr";
    case BayerPhase::Gb:
        return "Gb";
    case BayerPhase::B:
        return "B";
    case BayerPhase::Mono:
        break;
    }
    return nullptr;
}

QColor inkFor(int luma, bool saturated)
{
    const bool black = mviewer::pixelGridValueInkIsBlack(luma);
    if (!saturated)
        return black ? QColor(0, 0, 0) : QColor(255, 255, 255);
    return black ? QColor(176, 32, 16) : QColor(255, 176, 32);
}

int clampLuma(int luma)
{
    if (luma < 0)
        return 0;
    if (luma > 255)
        return 255;
    return luma;
}

void appendDrawnValue(const PixelGridValueContext &context, const std::string &text)
{
    if (context.drawnValues == nullptr || text.empty())
        return;
    if (!context.drawnValues->empty())
        *context.drawnValues += ' ';
    *context.drawnValues += text;
}

int displayedLuma(const PixelGridLumaAt &lumaAt, int x, int y, int fallback)
{
    if (lumaAt)
    {
        const int sample = lumaAt(x, y);
        if (sample >= 0)
            return clampLuma(sample);
    }
    return clampLuma(fallback);
}

int yuvCodeMax(int bitDepth)
{
    if (bitDepth < 1 || bitDepth > 16)
        return 0;
    return (1 << bitDepth) - 1;
}

bool patchCode(const std::vector<std::uint16_t> &values, int x0, int y0, int width, int height,
               int x, int y, std::uint16_t &code)
{
    if (width <= 0 || height <= 0 || x < x0 || y < y0)
        return false;
    const int localX = x - x0;
    const int localY = y - y0;
    if (localX >= width || localY >= height)
        return false;
    const std::size_t index = static_cast<std::size_t>(localY) * static_cast<std::size_t>(width) +
                              static_cast<std::size_t>(localX);
    if (index >= values.size())
        return false;
    code = values[index];
    return true;
}

mviewer::PixelGridChroma chromaOf(mviewer::core::yuv::Subsampling subsampling)
{
    using mviewer::core::yuv::Subsampling;
    switch (subsampling)
    {
    case Subsampling::S422:
        return mviewer::PixelGridChroma::S422;
    case Subsampling::S420:
        return mviewer::PixelGridChroma::S420;
    case Subsampling::S400:
        return mviewer::PixelGridChroma::S400;
    case Subsampling::S444:
        break;
    }
    return mviewer::PixelGridChroma::S444;
}

int lumaFromDisplay(const QImage &image, const QRect &source, int x, int y)
{
    if (image.isNull() || source.width() <= 0 || source.height() <= 0)
        return -1;
    if (x < source.x() || y < source.y() || x >= source.x() + source.width() ||
        y >= source.y() + source.height())
        return -1;
    const double scaleX = static_cast<double>(image.width()) / static_cast<double>(source.width());
    const double scaleY =
        static_cast<double>(image.height()) / static_cast<double>(source.height());
    const int ix = static_cast<int>(std::floor((static_cast<double>(x - source.x())) * scaleX));
    const int iy = static_cast<int>(std::floor((static_cast<double>(y - source.y())) * scaleY));
    if (ix < 0 || iy < 0 || ix >= image.width() || iy >= image.height())
        return -1;
    const QColor color = image.pixelColor(ix, iy);
    return lumaRec601_8(color.red(), color.green(), color.blue());
}

void drawPhaseMark(QPainter &painter, const QRectF &cell, mviewer::core::rawplain::BayerPhase phase,
                   bool showLabel, const QFont &labelFont)
{
    const QColor color = phaseColor(phase);
    if (color.isValid())
    {
        painter.setPen(Qt::NoPen);
        painter.setBrush(color);
        painter.drawEllipse(QRectF(cell.x() + 2.0, cell.y() + 2.0, 4.0, 4.0));
    }
    const char *label = phaseLabel(phase);
    if (!showLabel || label == nullptr)
        return;
    painter.setFont(labelFont);
    painter.setPen(color.isValid() ? color : QColor(220, 220, 220));
    const QRectF box(cell.x() + 8.0, cell.y() + 1.0, cell.width() - 10.0,
                     labelFont.pixelSize() + 4.0);
    painter.drawText(box, Qt::AlignLeft | Qt::AlignVCenter, QString::fromLatin1(label));
}

void drawRawCell(QPainter &painter, const mviewer::PixelGridCell &cell,
                 const mviewer::core::rawplain::RawSamplePatch &patch,
                 const PixelGridValueContext &context, const QFont &valueFont,
                 const QFont &labelFont)
{
    std::uint16_t dn = 0;
    if (!patchCode(patch.values, patch.x0, patch.y0, patch.width, patch.height, cell.srcX,
                   cell.srcY, dn))
        return;
    const bool saturated = mviewer::pixelGridRawSaturated(static_cast<int>(dn), patch.whiteLevel);
    const int shown = mviewer::pixelGridRawShownCode(static_cast<int>(dn), patch.blackLevel,
                                                     context.options.subtractBlackLevel);
    const int low = context.options.subtractBlackLevel ? patch.blackLevel : 0;
    const int fallback = mviewer::pixelGridCodeToLuma(static_cast<int>(dn), low, patch.whiteLevel);
    const int luma = displayedLuma(context.lumaAt, cell.srcX, cell.srcY, fallback);
    const QRectF rect(cell.destX, cell.destY, cell.destW, cell.destH);
    const bool showLabel = mviewer::pixelGridPhaseLabelVisible(std::min(cell.destW, cell.destH));
    const auto phase = mviewer::core::rawplain::bayerPhaseAt(patch.cfa, cell.srcX, cell.srcY);
    drawPhaseMark(painter, rect, phase, showLabel, labelFont);
    painter.setFont(valueFont);
    painter.setPen(inkFor(luma, saturated));
    QRectF number = rect;
    if (showLabel)
        number.adjust(0.0, rect.height() * 0.16, 0.0, 0.0);
    painter.drawText(number, Qt::AlignCenter, QString::number(shown));
    appendDrawnValue(context, std::to_string(shown));
}

void drawYuvCell(QPainter &painter, const mviewer::PixelGridCell &cell,
                 const mviewer::core::yuv::YuvSamplePatch &patch, mviewer::PixelGridChroma chroma,
                 const PixelGridValueContext &context, const QFont &valueFont,
                 const QFont &labelFont)
{
    std::uint16_t yCode = 0;
    if (!patchCode(patch.y, patch.x0, patch.y0, patch.width, patch.height, cell.srcX, cell.srcY,
                   yCode))
        return;
    const int fallback =
        mviewer::pixelGridCodeToLuma(static_cast<int>(yCode), 0, yuvCodeMax(patch.bitDepth));
    const int luma = displayedLuma(context.lumaAt, cell.srcX, cell.srcY, fallback);
    const QRectF rect(cell.destX, cell.destY, cell.destW, cell.destH);
    const bool room = mviewer::pixelGridPhaseLabelVisible(std::min(cell.destW, cell.destH));
    std::uint16_t cb = 0;
    std::uint16_t cr = 0;
    const bool uv = room && patch.hasChroma &&
                    mviewer::pixelGridChromaUvLabel(chroma, cell.srcX, cell.srcY) &&
                    patchCode(patch.cb, patch.x0, patch.y0, patch.width, patch.height, cell.srcX,
                              cell.srcY, cb) &&
                    patchCode(patch.cr, patch.x0, patch.y0, patch.width, patch.height, cell.srcX,
                              cell.srcY, cr);
    painter.setPen(inkFor(luma, false));
    const std::string yText = mviewer::formatPixelGridChannelValue('y', static_cast<int>(yCode));
    appendDrawnValue(context, yText);
    if (!uv)
    {
        painter.setFont(valueFont);
        painter.drawText(rect, Qt::AlignCenter, QString::fromLatin1(yText.c_str()));
        return;
    }
    painter.setFont(valueFont);
    QRectF yBox = rect;
    yBox.setHeight(rect.height() * 0.62);
    painter.drawText(yBox, Qt::AlignCenter, QString::fromLatin1(yText.c_str()));
    painter.setFont(labelFont);
    QRectF uvBox = rect;
    uvBox.setTop(rect.top() + rect.height() * 0.48);
    const std::string uvText = mviewer::formatPixelGridChannelValue('u', static_cast<int>(cb)) +
                               "," +
                               mviewer::formatPixelGridChannelValue('v', static_cast<int>(cr));
    appendDrawnValue(context, uvText);
    painter.drawText(uvBox, Qt::AlignCenter, QString::fromLatin1(uvText.c_str()));
}

void drawChromaBorders(QPainter &painter, const PixelGridValueContext &context,
                       const std::vector<mviewer::PixelGridCell> &cells,
                       mviewer::PixelGridChroma chroma)
{
    if (!mviewer::pixelGridChromaHasBorder(chroma) || cells.empty() || context.srcW <= 0 ||
        context.srcH <= 0)
        return;
    const int blockW = mviewer::pixelGridChromaBlockWidth(chroma);
    const int blockH = mviewer::pixelGridChromaBlockHeight(chroma);
    int minX = cells.front().srcX;
    int minY = cells.front().srcY;
    int maxX = minX;
    int maxY = minY;
    for (const mviewer::PixelGridCell &cell : cells)
    {
        minX = std::min(minX, cell.srcX);
        minY = std::min(minY, cell.srcY);
        maxX = std::max(maxX, cell.srcX);
        maxY = std::max(maxY, cell.srcY);
    }
    const double scaleX = context.imageDest.width() / static_cast<double>(context.srcW);
    const double scaleY = context.imageDest.height() / static_cast<double>(context.srcH);
    const int originX = blockW > 1 ? (minX & ~1) : minX;
    const int originY = blockH > 1 ? (minY & ~1) : minY;
    QPen pen(QColor(64, 196, 255, 150), 1.5);
    pen.setCosmetic(true);
    painter.setPen(pen);
    painter.setBrush(Qt::NoBrush);
    const int srcRight = context.srcX + context.srcW;
    const int srcBottom = context.srcY + context.srcH;
    for (int y = originY; y <= maxY; y += blockH)
    {
        for (int x = originX; x <= maxX; x += blockW)
        {
            const int x1 = std::min(x + blockW, srcRight);
            const int y1 = std::min(y + blockH, srcBottom);
            if (x1 <= x || y1 <= y)
                continue;
            const double dx =
                context.imageDest.x() + static_cast<double>(x - context.srcX) * scaleX;
            const double dy =
                context.imageDest.y() + static_cast<double>(y - context.srcY) * scaleY;
            painter.drawRect(QRectF(dx, dy, static_cast<double>(x1 - x) * scaleX,
                                    static_cast<double>(y1 - y) * scaleY));
        }
    }
}

void drawValueCells(QPainter &painter, const PixelGridValueContext &context)
{
    const double cellPx = mviewer::pixelGridCellPx(
        context.imageDest.width(), context.imageDest.height(), context.srcW, context.srcH);
    if (!context.options.showValues || !mviewer::pixelGridValuesVisible(cellPx))
        return;
    const bool raw = context.raw != nullptr && context.raw->valid;
    const bool yuv = !raw && context.yuv != nullptr && context.yuv->valid;
    if (!raw && !yuv)
        return;
    const std::vector<mviewer::PixelGridCell> cells = mviewer::enumeratePixelGridCells(
        context.imageDest.x(), context.imageDest.y(), context.imageDest.width(),
        context.imageDest.height(), context.srcX, context.srcY, context.srcW, context.srcH,
        context.visible.x(), context.visible.y(), context.visible.width(),
        context.visible.height());
    if (cells.empty())
        return;
    painter.save();
    painter.setClipRect(context.visible.intersected(context.imageDest), Qt::IntersectClip);
    painter.setRenderHint(QPainter::Antialiasing, true);
    const QFont values = monoFont(fontPx(cellPx, 5.5, 8, 22));
    const QFont labels = monoFont(fontPx(cellPx, 8.0, 8, 14));
    if (yuv)
    {
        const mviewer::PixelGridChroma chroma = chromaOf(context.yuv->subsampling);
        drawChromaBorders(painter, context, cells, chroma);
        for (const mviewer::PixelGridCell &cell : cells)
            drawYuvCell(painter, cell, *context.yuv, chroma, context, values, labels);
    }
    else
    {
        for (const mviewer::PixelGridCell &cell : cells)
            drawRawCell(painter, cell, *context.raw, context, values, labels);
    }
    painter.restore();
}

bool windowTooLarge(const mviewer::PixelGridSampleWindow &window)
{
    return !window.valid || window.width <= 0 || window.height <= 0 ||
           window.width > kSampleMaxEdge || window.height > kSampleMaxEdge;
}

} // namespace

PixelGridFetchedSamples fetchVisiblePixelGridSamples(const QRectF &imageDest, int srcX, int srcY,
                                                     int srcW, int srcH, const QRectF &visible,
                                                     const QString &path, int frameIndex,
                                                     bool showValues)
{
    PixelGridFetchedSamples samples;
    try
    {
        if (!showValues || path.isEmpty())
            return samples;
        const double cellPx =
            mviewer::pixelGridCellPx(imageDest.width(), imageDest.height(), srcW, srcH);
        if (!mviewer::pixelGridValuesVisible(cellPx))
            return samples;
        const std::string utf8 = path.toUtf8().toStdString();
        if (mviewer::pixelGridInspectKind(utf8) == mviewer::PixelGridInspectKind::None)
            return samples;
        const mviewer::PixelGridSampleWindow window = mviewer::pixelGridSampleWindow(
            imageDest.x(), imageDest.y(), imageDest.width(), imageDest.height(), srcX, srcY, srcW,
            srcH, visible.x(), visible.y(), visible.width(), visible.height());
        if (windowTooLarge(window))
            return samples;
        const mviewer::PixelGridFetchedPatch fetched = mviewer::fetchPixelGridPatch(
            utf8, frameIndex, window.x, window.y, window.width, window.height);
        if (fetched.kind == mviewer::PixelGridInspectKind::PlainRaw)
            samples.raw = fetched.raw;
        else if (fetched.kind == mviewer::PixelGridInspectKind::Yuv)
            samples.yuv = fetched.yuv;
        return samples;
    }
    catch (...)
    {
        return {};
    }
}

void drawPixelGridValues(QPainter &painter, const PixelGridValueContext &context)
{
    try
    {
        drawPixelGrid(painter, context.imageDest, context.srcX, context.srcY, context.srcW,
                      context.srcH, context.visible);
        drawValueCells(painter, context);
    }
    catch (...)
    {
        // @FIXME: pixel-grid paint must not escape into the event loop.
    }
}

void drawPixelGridForPath(QPainter &painter, const QRectF &imageDest, int srcX, int srcY, int srcW,
                          int srcH, const QRectF &visible, const QString &path, int frameIndex,
                          const PixelGridValueOptions &options, const QImage *display,
                          const QRect &displaySource, std::string *drawnValues)
{
    try
    {
        PixelGridValueContext context;
        context.imageDest = imageDest;
        context.srcX = srcX;
        context.srcY = srcY;
        context.srcW = srcW;
        context.srcH = srcH;
        context.visible = visible;
        context.options = options;
        context.drawnValues = drawnValues;
        if (display != nullptr && !display->isNull())
        {
            const QImage *raster = display;
            const QRect source = displaySource;
            context.lumaAt = [raster, source](int x, int y)
            { return lumaFromDisplay(*raster, source, x, y); };
        }
        const PixelGridFetchedSamples fetched = fetchVisiblePixelGridSamples(
            imageDest, srcX, srcY, srcW, srcH, visible, path, frameIndex, options.showValues);
        context.raw = fetched.raw.valid ? &fetched.raw : nullptr;
        context.yuv = fetched.yuv.valid ? &fetched.yuv : nullptr;
        drawPixelGridValues(painter, context);
    }
    catch (...)
    {
        // @FIXME: pixel-grid paint must not escape into the event loop.
    }
}

} // namespace mviewer::ui
