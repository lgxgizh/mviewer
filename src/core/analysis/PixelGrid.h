#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <string>
#include <vector>

namespace mviewer
{

// Pixel-accurate inspection grid. Line lattice from 800% (scale >= 8). Value
// text from a 44px cell; CFA / chroma labels from a 64px cell. See
// pixelGridValuesVisible and pixelGridPhaseLabelVisible.
inline constexpr double kPixelGridMinScale = 8.0;
inline constexpr double kPixelGridValueMinCellPx = 44.0;
inline constexpr double kPixelGridPhaseLabelMinCellPx = 64.0;

inline bool pixelGridVisible(double scale)
{
    return std::isfinite(scale) && scale >= kPixelGridMinScale;
}

// cellPx is min(scaleX, scaleY): the shorter on-screen edge of one source pixel.
inline bool pixelGridValuesVisible(double cellPx)
{
    return std::isfinite(cellPx) && cellPx >= kPixelGridValueMinCellPx;
}

inline bool pixelGridPhaseLabelVisible(double cellPx)
{
    return std::isfinite(cellPx) && cellPx >= kPixelGridPhaseLabelMinCellPx;
}

inline double pixelGridCellPx(double destW, double destH, int srcW, int srcH)
{
    if (srcW <= 0 || srcH <= 0 || !(destW > 0.0) || !(destH > 0.0))
        return 0.0;
    const double scaleX = destW / static_cast<double>(srcW);
    const double scaleY = destH / static_cast<double>(srcH);
    if (!std::isfinite(scaleX) || !std::isfinite(scaleY))
        return 0.0;
    return std::min(scaleX, scaleY);
}

// Black ink when the cell background is lighter than this. luma < 0 is unknown
// and stays white so a missing sample does not disappear into a dark field.
inline bool pixelGridValueInkIsBlack(int luma)
{
    return luma > 135;
}

// Map a native code onto 8-bit display luma. high <= low yields 0. Used when
// the painted raster is missing: RAW passes blackLevel..whiteLevel when the
// overlay subtracts black, otherwise 0..whiteLevel. YUV passes 0..(2^bits-1)
// of the native Y (not an 8-bit RGB reconstruction).
inline int pixelGridCodeToLuma(int value, int low, int high)
{
    if (high <= low || value <= low)
        return 0;
    if (value >= high)
        return 255;
    const int span = high - low;
    const int raised = (value - low) * 255 + span / 2;
    return raised / span;
}

// Shown RAW digits. subtractBlackLevel draws max(0, DN - blackLevel), not the
// literal text "DN-BLC". Saturation still compares the stored DN with whiteLevel.
inline int pixelGridRawShownCode(int dn, int blackLevel, bool subtractBlackLevel)
{
    if (!subtractBlackLevel || dn <= blackLevel)
        return subtractBlackLevel ? 0 : dn;
    return dn - blackLevel;
}

inline bool pixelGridRawSaturated(int dn, int whiteLevel)
{
    return whiteLevel > 0 && dn >= whiteLevel;
}

// YUV on-canvas sample text. `channel` is a lowercase letter ('y', 'u', 'v')
// written immediately before the decimal code, with no space ("y84", "u128").
inline std::string formatPixelGridChannelValue(char channel, int value)
{
    return std::string(1, channel) + std::to_string(value);
}

// Chroma shared by neighbouring luma samples. S444 is one sample per pixel
// (UV label on every cell, no extra border). S400 has no chroma. S420 is a
// 2x2 block and S422 is 2x1; UV text belongs on the top-left sample only.
enum class PixelGridChroma : std::uint8_t
{
    S444 = 0,
    S422,
    S420,
    S400
};

inline int pixelGridChromaBlockWidth(PixelGridChroma chroma)
{
    if (chroma == PixelGridChroma::S420 || chroma == PixelGridChroma::S422)
        return 2;
    return 1;
}

inline int pixelGridChromaBlockHeight(PixelGridChroma chroma)
{
    return chroma == PixelGridChroma::S420 ? 2 : 1;
}

inline bool pixelGridChromaHasBorder(PixelGridChroma chroma)
{
    return chroma == PixelGridChroma::S420 || chroma == PixelGridChroma::S422;
}

inline bool pixelGridChromaUvLabel(PixelGridChroma chroma, int x, int y)
{
    if (x < 0 || y < 0 || chroma == PixelGridChroma::S400)
        return false;
    if (chroma == PixelGridChroma::S444)
        return true;
    if ((x & 1) != 0)
        return false;
    if (chroma == PixelGridChroma::S420 && (y & 1) != 0)
        return false;
    return true;
}

struct PixelGridChromaBlock
{
    int x = 0;
    int y = 0;
    int width = 1;
    int height = 1;
    bool bordered = false;
};

inline PixelGridChromaBlock pixelGridChromaBlockAt(PixelGridChroma chroma, int x, int y)
{
    PixelGridChromaBlock block;
    block.width = pixelGridChromaBlockWidth(chroma);
    block.height = pixelGridChromaBlockHeight(chroma);
    block.bordered = pixelGridChromaHasBorder(chroma);
    if (x < 0)
        x = 0;
    if (y < 0)
        y = 0;
    block.x = block.width > 1 ? (x & ~1) : x;
    block.y = block.height > 1 ? (y & ~1) : y;
    return block;
}

// Grid lines only describe real source pixels when the raster on screen has
// at least one raster pixel per covered source pixel. Over a soft/cheap
// stand-in (Browse thumb, 640px provisional) the lattice would sit on top of
// upscaled blocks and read as a mosaic with grid seams, so callers skip it.
inline bool pixelGridMatchesRaster(int rasterWidth, int rasterHeight, int sourceRectWidth,
                                   int sourceRectHeight, bool softLoading)
{
    if (softLoading)
        return false;
    if (rasterWidth <= 0 || rasterHeight <= 0 || sourceRectWidth <= 0 || sourceRectHeight <= 0)
        return false;
    // One pixel of rounding slack on either axis.
    return rasterWidth + 1 >= sourceRectWidth && rasterHeight + 1 >= sourceRectHeight;
}

struct PixelGridLine
{
    double x1 = 0;
    double y1 = 0;
    double x2 = 0;
    double y2 = 0;
};

// dest maps the source rectangle (srcX, srcY, srcW, srcH) into widget space.
// Only lines that intersect the visible widget rectangle are emitted.
inline std::vector<PixelGridLine> enumeratePixelGrid(double destX, double destY, double destW,
                                                     double destH, int srcX, int srcY, int srcW,
                                                     int srcH, double visX, double visY,
                                                     double visW, double visH, int maxLines = 400)
{
    std::vector<PixelGridLine> out;
    if (srcW <= 0 || srcH <= 0 || destW <= 0.0 || destH <= 0.0 || visW <= 0.0 || visH <= 0.0)
        return out;
    const double scaleX = destW / static_cast<double>(srcW);
    const double scaleY = destH / static_cast<double>(srcH);
    if (!pixelGridVisible(std::min(scaleX, scaleY)))
        return out;

    const double destR = destX + destW;
    const double destB = destY + destH;
    const double clipL = std::max(visX, destX);
    const double clipT = std::max(visY, destY);
    const double clipR = std::min(visX + visW, destR);
    const double clipB = std::min(visY + visH, destB);
    if (clipR <= clipL || clipB <= clipT)
        return out;

    const int x0 = srcX + static_cast<int>(std::floor((clipL - destX) / scaleX));
    const int x1 = srcX + static_cast<int>(std::ceil((clipR - destX) / scaleX));
    const int y0 = srcY + static_cast<int>(std::floor((clipT - destY) / scaleY));
    const int y1 = srcY + static_cast<int>(std::ceil((clipB - destY) / scaleY));
    const int xStart = std::max(srcX, x0);
    const int xEnd = std::min(srcX + srcW, x1);
    const int yStart = std::max(srcY, y0);
    const int yEnd = std::min(srcY + srcH, y1);

    const int estimate = std::max(0, xEnd - xStart + 1) + std::max(0, yEnd - yStart + 1);
    out.reserve(static_cast<size_t>(std::min(estimate, maxLines)));

    for (int x = xStart; x <= xEnd && static_cast<int>(out.size()) < maxLines; ++x)
    {
        const double wx = destX + static_cast<double>(x - srcX) * scaleX;
        if (wx < clipL - 0.5 || wx > clipR + 0.5)
            continue;
        out.push_back(PixelGridLine{wx, clipT, wx, clipB});
    }
    for (int y = yStart; y <= yEnd && static_cast<int>(out.size()) < maxLines; ++y)
    {
        const double wy = destY + static_cast<double>(y - srcY) * scaleY;
        if (wy < clipT - 0.5 || wy > clipB + 0.5)
            continue;
        out.push_back(PixelGridLine{clipL, wy, clipR, wy});
    }
    return out;
}

struct PixelGridCell
{
    int srcX = 0;
    int srcY = 0;
    double destX = 0;
    double destY = 0;
    double destW = 0;
    double destH = 0;
};

// Inclusive source span whose cells have positive-area overlap with the
// visible widget rect, clipped to the source rectangle. Not gated on scale.
struct PixelGridIndexSpan
{
    int x0 = 0;
    int y0 = 0;
    int x1 = 0;
    int y1 = 0;
    bool valid = false;
};

struct PixelGridSampleWindow
{
    int x = 0;
    int y = 0;
    int width = 0;
    int height = 0;
    bool valid = false;
};

inline int pixelGridFloorToInt(double value)
{
    if (!std::isfinite(value))
        return 0;
    const double limit = static_cast<double>(std::numeric_limits<int>::max());
    if (value >= limit)
        return std::numeric_limits<int>::max();
    if (value <= static_cast<double>(std::numeric_limits<int>::min()))
        return std::numeric_limits<int>::min();
    return static_cast<int>(std::floor(value));
}

inline int pixelGridCeilToInt(double value)
{
    if (!std::isfinite(value))
        return 0;
    const double limit = static_cast<double>(std::numeric_limits<int>::max());
    if (value >= limit)
        return std::numeric_limits<int>::max();
    if (value <= static_cast<double>(std::numeric_limits<int>::min()))
        return std::numeric_limits<int>::min();
    return static_cast<int>(std::ceil(value));
}

inline int pixelGridClampAdd(int src0, int delta)
{
    const std::int64_t sum = static_cast<std::int64_t>(src0) + static_cast<std::int64_t>(delta);
    if (sum > std::numeric_limits<int>::max())
        return std::numeric_limits<int>::max();
    if (sum < std::numeric_limits<int>::min())
        return std::numeric_limits<int>::min();
    return static_cast<int>(sum);
}

// First source pixel whose cell extends strictly past clip0.
inline int pixelGridFirstOverlapping(double clip0, double origin, double scale, int src0)
{
    const int index = pixelGridClampAdd(src0, pixelGridFloorToInt((clip0 - origin) / scale));
    const double cellEnd =
        origin + static_cast<double>(static_cast<std::int64_t>(index) - src0 + 1) * scale;
    if (std::isfinite(cellEnd) && cellEnd <= clip0 && index < std::numeric_limits<int>::max())
        return index + 1;
    return index;
}

// Last source pixel whose cell starts strictly before clip1.
inline int pixelGridLastOverlapping(double clip1, double origin, double scale, int src0)
{
    const int index = pixelGridClampAdd(src0, pixelGridCeilToInt((clip1 - origin) / scale) - 1);
    const double cellStart =
        origin + static_cast<double>(static_cast<std::int64_t>(index) - src0) * scale;
    if (std::isfinite(cellStart) && cellStart >= clip1 && index > std::numeric_limits<int>::min())
        return index - 1;
    return index;
}

inline PixelGridIndexSpan pixelGridVisibleSpan(double destX, double destY, double destW,
                                               double destH, int srcX, int srcY, int srcW, int srcH,
                                               double visX, double visY, double visW, double visH)
{
    PixelGridIndexSpan span;
    if (srcW <= 0 || srcH <= 0 || !(destW > 0.0) || !(destH > 0.0) || !(visW > 0.0) ||
        !(visH > 0.0))
        return span;
    const double scaleX = destW / static_cast<double>(srcW);
    const double scaleY = destH / static_cast<double>(srcH);
    if (!std::isfinite(scaleX) || !std::isfinite(scaleY) || !(scaleX > 0.0) || !(scaleY > 0.0))
        return span;
    const double clipL = std::max(visX, destX);
    const double clipT = std::max(visY, destY);
    const double clipR = std::min(visX + visW, destX + destW);
    const double clipB = std::min(visY + visH, destY + destH);
    if (!(clipR > clipL) || !(clipB > clipT))
        return span;

    int x0 = pixelGridFirstOverlapping(clipL, destX, scaleX, srcX);
    int x1 = pixelGridLastOverlapping(clipR, destX, scaleX, srcX);
    int y0 = pixelGridFirstOverlapping(clipT, destY, scaleY, srcY);
    int y1 = pixelGridLastOverlapping(clipB, destY, scaleY, srcY);
    const int xLast = pixelGridClampAdd(srcX, srcW - 1);
    const int yLast = pixelGridClampAdd(srcY, srcH - 1);
    x0 = std::max(x0, srcX);
    y0 = std::max(y0, srcY);
    x1 = std::min(x1, xLast);
    y1 = std::min(y1, yLast);
    if (x0 > x1 || y0 > y1)
        return span;
    span.x0 = x0;
    span.y0 = y0;
    span.x1 = x1;
    span.y1 = y1;
    span.valid = true;
    return span;
}

inline PixelGridSampleWindow pixelGridSampleWindow(double destX, double destY, double destW,
                                                   double destH, int srcX, int srcY, int srcW,
                                                   int srcH, double visX, double visY, double visW,
                                                   double visH)
{
    PixelGridSampleWindow window;
    const PixelGridIndexSpan span = pixelGridVisibleSpan(destX, destY, destW, destH, srcX, srcY,
                                                         srcW, srcH, visX, visY, visW, visH);
    if (!span.valid)
        return window;
    window.valid = true;
    window.x = span.x0;
    window.y = span.y0;
    window.width = span.x1 - span.x0 + 1;
    window.height = span.y1 - span.y0 + 1;
    return window;
}

// Same dest / source / visible mapping as enumeratePixelGrid. A cell that only
// touches the clip edge is omitted. A partial overlap is emitted with the full
// source-pixel dest rect (not the clipped fragment). Cells outside the source
// rectangle are not emitted. maxCells caps the result (row-major, top first).
inline std::vector<PixelGridCell> enumeratePixelGridCells(double destX, double destY, double destW,
                                                          double destH, int srcX, int srcY,
                                                          int srcW, int srcH, double visX,
                                                          double visY, double visW, double visH,
                                                          int maxCells = 2048)
{
    std::vector<PixelGridCell> out;
    if (maxCells <= 0)
        return out;
    const PixelGridIndexSpan span = pixelGridVisibleSpan(destX, destY, destW, destH, srcX, srcY,
                                                         srcW, srcH, visX, visY, visW, visH);
    if (!span.valid || srcW <= 0 || srcH <= 0)
        return out;
    const double scaleX = destW / static_cast<double>(srcW);
    const double scaleY = destH / static_cast<double>(srcH);
    const double clipL = std::max(visX, destX);
    const double clipT = std::max(visY, destY);
    const double clipR = std::min(visX + visW, destX + destW);
    const double clipB = std::min(visY + visH, destY + destH);
    for (int y = span.y0; y <= span.y1 && static_cast<int>(out.size()) < maxCells; ++y)
    {
        for (int x = span.x0; x <= span.x1 && static_cast<int>(out.size()) < maxCells; ++x)
        {
            PixelGridCell cell;
            cell.srcX = x;
            cell.srcY = y;
            cell.destX = destX + static_cast<double>(x - srcX) * scaleX;
            cell.destY = destY + static_cast<double>(y - srcY) * scaleY;
            cell.destW = scaleX;
            cell.destH = scaleY;
            if (cell.destX < clipR && cell.destX + cell.destW > clipL && cell.destY < clipB &&
                cell.destY + cell.destH > clipT)
                out.push_back(cell);
        }
    }
    return out;
}

} // namespace mviewer
