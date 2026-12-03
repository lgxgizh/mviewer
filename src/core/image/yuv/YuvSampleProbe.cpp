#include "core/image/yuv/YuvSampleProbe.h"

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace mviewer::core::yuv
{
namespace
{

bool planeCovers(const std::vector<uint16_t> &plane, int width, int height)
{
    if (width <= 0 || height <= 0)
        return false;
    const int64_t need = static_cast<int64_t>(width) * static_cast<int64_t>(height);
    return need > 0 && static_cast<int64_t>(plane.size()) >= need;
}

int clampIndex(int value, int limit)
{
    if (value < 0)
        return 0;
    if (limit <= 0)
        return 0;
    if (value >= limit)
        return limit - 1;
    return value;
}

} // namespace

YuvSample sampleYuvPlanes(const YuvPlanes &planes, const Format &f, int x, int y)
{
    YuvSample sample;
    sample.x = x;
    sample.y = y;
    sample.bitDepth = planes.bitDepth > 0 ? planes.bitDepth : f.bitDepth;
    sample.hasChroma = f.subsampling != Subsampling::S400;

    if (x < 0 || y < 0 || x >= planes.width || y >= planes.height)
        return sample;
    if (!planeCovers(planes.y, planes.width, planes.height))
        return sample;

    if (sample.hasChroma)
    {
        if (!planeCovers(planes.u, planes.chromaWidth, planes.chromaHeight) ||
            !planeCovers(planes.v, planes.chromaWidth, planes.chromaHeight))
            return sample;
        const int shiftX = chromaShiftX(f.subsampling);
        const int shiftY = chromaShiftY(f.subsampling);
        const int cx = clampIndex(shiftX >= 0 ? (x >> shiftX) : x, planes.chromaWidth);
        const int cy = clampIndex(shiftY >= 0 ? (y >> shiftY) : y, planes.chromaHeight);
        sample.chromaX = cx;
        sample.chromaY = cy;
        sample.cb = sampleAt(planes.u, planes.chromaWidth, planes.chromaHeight, cx, cy);
        sample.cr = sampleAt(planes.v, planes.chromaWidth, planes.chromaHeight, cx, cy);
    }

    sample.luma = sampleAt(planes.y, planes.width, planes.height, x, y);
    sample.valid = true;
    return sample;
}

std::string formatYuvSample(const YuvSample &s)
{
    if (!s.valid)
        return {};
    std::string text = "Y=" + std::to_string(s.luma);
    if (s.hasChroma)
    {
        text += " U=" + std::to_string(s.cb);
        text += " V=" + std::to_string(s.cr);
        text += " (";
        text += std::to_string(s.bitDepth);
        text += "-bit, chroma ";
        text += std::to_string(s.chromaX);
        text += ",";
        text += std::to_string(s.chromaY);
        text += ")";
    }
    else
    {
        text += " (";
        text += std::to_string(s.bitDepth);
        text += "-bit)";
    }
    return text;
}

double normalizedSample(uint16_t value, int bitDepth)
{
    if (bitDepth <= 0 || bitDepth > 16)
        return 0.0;
    const int maxCode = (1 << bitDepth) - 1;
    if (maxCode <= 0)
        return 0.0;
    return static_cast<double>(value) / static_cast<double>(maxCode);
}

namespace
{

bool usablePlanes(const YuvPlanes &planes, const Format &f)
{
    if (!isValid(f) || planes.width != f.width || planes.height != f.height)
        return false;
    if (planes.bitDepth != f.bitDepth || planes.bitDepth < 1 || planes.bitDepth > 16)
        return false;
    if (!planeCovers(planes.y, planes.width, planes.height))
        return false;
    if (f.subsampling == Subsampling::S400)
        return true;
    return planes.chromaWidth == chromaWidth(f) && planes.chromaHeight == chromaHeight(f) &&
           planeCovers(planes.u, planes.chromaWidth, planes.chromaHeight) &&
           planeCovers(planes.v, planes.chromaWidth, planes.chromaHeight);
}

bool clipRect(int frameW, int frameH, int x, int y, int w, int h, int &x0, int &y0, int &rw,
              int &rh)
{
    if (w <= 0 || h <= 0 || frameW <= 0 || frameH <= 0)
        return false;
    const int64_t left = std::max<int64_t>(0, x);
    const int64_t top = std::max<int64_t>(0, y);
    const int64_t right =
        std::min<int64_t>(frameW, static_cast<int64_t>(x) + static_cast<int64_t>(w));
    const int64_t bottom =
        std::min<int64_t>(frameH, static_cast<int64_t>(y) + static_cast<int64_t>(h));
    if (right <= left || bottom <= top)
        return false;
    x0 = static_cast<int>(left);
    y0 = static_cast<int>(top);
    rw = static_cast<int>(right - left);
    rh = static_cast<int>(bottom - top);
    return true;
}

struct Running
{
    int64_t count = 0;
    int64_t outside = 0;
    double mean = 0.0;
    double m2 = 0.0;
    uint16_t minVal = 0;
    uint16_t maxVal = 0;

    void add(uint16_t value, int low, int high)
    {
        if (count == 0)
        {
            minVal = value;
            maxVal = value;
        }
        else
        {
            if (value < minVal)
                minVal = value;
            if (value > maxVal)
                maxVal = value;
        }
        ++count;
        const double x = static_cast<double>(value);
        const double delta = x - mean;
        mean += delta / static_cast<double>(count);
        m2 += delta * (x - mean);
        if (static_cast<int>(value) < low || static_cast<int>(value) > high)
            ++outside;
    }

    double stdDev() const
    {
        if (count <= 0)
            return 0.0;
        const double var = m2 > 0.0 ? m2 / static_cast<double>(count) : 0.0;
        return std::sqrt(var);
    }
};

int scaledLimited(int code8, int bitDepth)
{
    if (bitDepth >= 8)
        return code8 << (bitDepth - 8);
    if (bitDepth < 1)
        return 0;
    const int maxCode = (1 << bitDepth) - 1;
    return (code8 * maxCode) / 255;
}

bool blockHits(int bx0, int by0, int bx1, int by1, int x0, int y0, int x1, int y1)
{
    return bx1 > x0 && bx0 < x1 && by1 > y0 && by0 < y1;
}

void accumulateChroma(const YuvPlanes &planes, const Format &f, int x0, int y0, int x1, int y1,
                      int bitDepth, Running &cb, Running &cr)
{
    if (f.subsampling == Subsampling::S400)
        return;
    const int shiftX = chromaShiftX(f.subsampling);
    const int shiftY = chromaShiftY(f.subsampling);
    const int blockW = 1 << shiftX;
    const int blockH = 1 << shiftY;
    const int low = scaledLimited(16, bitDepth);
    const int high = scaledLimited(240, bitDepth);
    for (int cy = 0; cy < planes.chromaHeight; ++cy)
    {
        const int by0 = cy * blockH;
        if (!blockHits(0, by0, planes.chromaWidth * blockW, by0 + blockH, x0, y0, x1, y1))
            continue;
        for (int cx = 0; cx < planes.chromaWidth; ++cx)
        {
            const int bx0 = cx * blockW;
            if (!blockHits(bx0, by0, bx0 + blockW, by0 + blockH, x0, y0, x1, y1))
                continue;
            cb.add(sampleAt(planes.u, planes.chromaWidth, planes.chromaHeight, cx, cy), low, high);
            cr.add(sampleAt(planes.v, planes.chromaWidth, planes.chromaHeight, cx, cy), low, high);
        }
    }
}

void fillChannel(const Running &run, double &mean, double &stdDev, uint16_t &minVal,
                 uint16_t &maxVal)
{
    if (run.count <= 0)
        return;
    mean = run.mean;
    stdDev = run.stdDev();
    minVal = run.minVal;
    maxVal = run.maxVal;
}

} // namespace

YuvSamplePatch readCachedYuvRect(const YuvPlanes &planes, const Format &f, int x0, int y0, int w,
                                 int h)
{
    try
    {
        YuvSamplePatch patch;
        if (!usablePlanes(planes, f))
            return patch;
        int cx = 0;
        int cy = 0;
        int cw = 0;
        int ch = 0;
        if (!clipRect(planes.width, planes.height, x0, y0, w, h, cx, cy, cw, ch))
            return patch;
        patch.valid = true;
        patch.x0 = cx;
        patch.y0 = cy;
        patch.width = cw;
        patch.height = ch;
        patch.bitDepth = planes.bitDepth;
        patch.subsampling = f.subsampling;
        patch.hasChroma = f.subsampling != Subsampling::S400;
        const std::size_t n = static_cast<std::size_t>(cw) * static_cast<std::size_t>(ch);
        patch.y.resize(n);
        if (patch.hasChroma)
        {
            patch.cb.resize(n);
            patch.cr.resize(n);
        }
        const int shiftX = chromaShiftX(f.subsampling);
        const int shiftY = chromaShiftY(f.subsampling);
        for (int row = 0; row < ch; ++row)
        {
            for (int col = 0; col < cw; ++col)
            {
                const int x = cx + col;
                const int y = cy + row;
                const std::size_t index =
                    static_cast<std::size_t>(row) * static_cast<std::size_t>(cw) +
                    static_cast<std::size_t>(col);
                patch.y[index] = sampleAt(planes.y, planes.width, planes.height, x, y);
                if (!patch.hasChroma)
                    continue;
                const int cxi = shiftX > 0 ? (x >> shiftX) : x;
                const int cyi = shiftY > 0 ? (y >> shiftY) : y;
                patch.cb[index] =
                    sampleAt(planes.u, planes.chromaWidth, planes.chromaHeight, cxi, cyi);
                patch.cr[index] =
                    sampleAt(planes.v, planes.chromaWidth, planes.chromaHeight, cxi, cyi);
            }
        }
        return patch;
    }
    catch (...)
    {
        return {};
    }
}

YuvRoiStats computeYuvRoiStats(const YuvPlanes &planes, const Format &f, int x0, int y0, int w,
                               int h)
{
    try
    {
        YuvRoiStats stats;
        if (!usablePlanes(planes, f))
            return stats;
        if (w <= 0 || h <= 0)
        {
            x0 = 0;
            y0 = 0;
            w = planes.width;
            h = planes.height;
        }
        int cx = 0;
        int cy = 0;
        int cw = 0;
        int ch = 0;
        stats.bitDepth = planes.bitDepth;
        stats.valid = true;
        if (!clipRect(planes.width, planes.height, x0, y0, w, h, cx, cy, cw, ch))
            return stats;
        const int lumaLow = scaledLimited(16, planes.bitDepth);
        const int lumaHigh = scaledLimited(235, planes.bitDepth);
        Running yRun;
        for (int y = cy; y < cy + ch; ++y)
        {
            for (int x = cx; x < cx + cw; ++x)
                yRun.add(sampleAt(planes.y, planes.width, planes.height, x, y), lumaLow, lumaHigh);
        }
        fillChannel(yRun, stats.yMean, stats.yStdDev, stats.yMin, stats.yMax);
        if (yRun.count > 0)
            stats.lumaLimitedOutOfRange =
                static_cast<double>(yRun.outside) / static_cast<double>(yRun.count);
        Running cbRun;
        Running crRun;
        accumulateChroma(planes, f, cx, cy, cx + cw, cy + ch, planes.bitDepth, cbRun, crRun);
        fillChannel(cbRun, stats.cbMean, stats.cbStdDev, stats.cbMin, stats.cbMax);
        fillChannel(crRun, stats.crMean, stats.crStdDev, stats.crMin, stats.crMax);
        const int64_t chromaCount = cbRun.count + crRun.count;
        if (chromaCount > 0)
            stats.chromaLimitedOutOfRange = static_cast<double>(cbRun.outside + crRun.outside) /
                                            static_cast<double>(chromaCount);
        return stats;
    }
    catch (...)
    {
        return {};
    }
}

} // namespace mviewer::core::yuv
