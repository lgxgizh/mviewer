#include "core/image/rawplain/PlainRawInspect.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace mviewer::core::rawplain
{
namespace
{

struct Acc
{
    std::int64_t count = 0;
    double mean = 0.0;
    double m2 = 0.0;
    double sumBlc = 0.0;
    std::uint16_t minVal = 0;
    std::uint16_t maxVal = 0;
    std::int64_t clipped = 0;
    std::int64_t below = 0;

    void add(int sample, int black, int white)
    {
        int stored = sample;
        if (stored < 0)
        {
            stored = 0;
        }
        if (stored > 65535)
        {
            stored = 65535;
        }
        const auto code = static_cast<std::uint16_t>(stored);
        if (count == 0)
        {
            minVal = code;
            maxVal = code;
        }
        else
        {
            if (code < minVal)
            {
                minVal = code;
            }
            if (code > maxVal)
            {
                maxVal = code;
            }
        }
        ++count;
        const double x = static_cast<double>(code);
        const double delta = x - mean;
        mean += delta / static_cast<double>(count);
        m2 += delta * (x - mean);
        if (sample >= white)
        {
            ++clipped;
        }
        if (sample < black)
        {
            ++below;
        }
        sumBlc += x - static_cast<double>(black);
    }

    PhaseChannelStats finish() const
    {
        PhaseChannelStats stats;
        stats.count = count;
        if (count <= 0)
        {
            return stats;
        }
        stats.mean = mean;
        const double var = m2 > 0.0 ? m2 / static_cast<double>(count) : 0.0;
        stats.stdDev = std::sqrt(var);
        stats.minVal = minVal;
        stats.maxVal = maxVal;
        stats.clippedHighCount = clipped;
        stats.belowBlackCount = below;
        return stats;
    }
};

struct Box
{
    int x0 = 0;
    int y0 = 0;
    int x1 = 0;
    int y1 = 0;
};

bool frameOk(const Params &p, const std::vector<std::uint16_t> &samples)
{
    if (!isValid(p))
    {
        return false;
    }
    const std::int64_t need =
        static_cast<std::int64_t>(p.width) * static_cast<std::int64_t>(p.height);
    return need > 0 && static_cast<std::size_t>(need) == samples.size();
}

bool roiBox(int frameW, int frameH, int rx, int ry, int rw, int rh, Box &box)
{
    if (frameW <= 0 || frameH <= 0)
    {
        return false;
    }
    if (rw <= 0 || rh <= 0)
    {
        box.x0 = 0;
        box.y0 = 0;
        box.x1 = frameW;
        box.y1 = frameH;
        return true;
    }
    const std::int64_t left = std::max<std::int64_t>(0, rx);
    const std::int64_t top = std::max<std::int64_t>(0, ry);
    const std::int64_t right = std::min<std::int64_t>(frameW, static_cast<std::int64_t>(rx) +
                                                                  static_cast<std::int64_t>(rw));
    const std::int64_t bottom = std::min<std::int64_t>(frameH, static_cast<std::int64_t>(ry) +
                                                                   static_cast<std::int64_t>(rh));
    box.x0 = static_cast<int>(left);
    box.y0 = static_cast<int>(top);
    box.x1 = static_cast<int>(right > left ? right : left);
    box.y1 = static_cast<int>(bottom > top ? bottom : top);
    return true;
}

bool inside(const Box &box, int x, int y)
{
    return x >= box.x0 && y >= box.y0 && x < box.x1 && y < box.y1;
}

std::uint16_t rawAt(const std::vector<std::uint16_t> &samples, int width, int x, int y)
{
    const std::size_t index =
        static_cast<std::size_t>(y) * static_cast<std::size_t>(width) + static_cast<std::size_t>(x);
    return samples[index];
}

void accumulatePixels(const Params &p, const std::vector<std::uint16_t> &samples, const Box &box,
                      int black, int white, Acc acc[4])
{
    for (int y = box.y0; y < box.y1; ++y)
    {
        for (int x = box.x0; x < box.x1; ++x)
        {
            const BayerPhase phase = bayerPhaseAt(p.cfa, x, y);
            const int slot = static_cast<int>(phase);
            if (slot < 0 || slot > 3)
            {
                continue;
            }
            acc[slot].add(static_cast<int>(rawAt(samples, p.width, x, y)), black, white);
        }
    }
}

bool greenOff(Cfa cfa, BayerPhase phase, int &dx, int &dy)
{
    for (int py = 0; py < 2; ++py)
    {
        for (int px = 0; px < 2; ++px)
        {
            if (bayerPhaseAt(cfa, px, py) == phase)
            {
                dx = px;
                dy = py;
                return true;
            }
        }
    }
    return false;
}

double diffStdDev(const Params &p, const std::vector<std::uint16_t> &samples, const Box &box,
                  int black)
{
    int grx = 0;
    int gry = 0;
    int gbx = 0;
    int gby = 0;
    if (!greenOff(p.cfa, BayerPhase::Gr, grx, gry) || !greenOff(p.cfa, BayerPhase::Gb, gbx, gby))
    {
        return 0.0;
    }
    std::int64_t count = 0;
    double mean = 0.0;
    double m2 = 0.0;
    const int qy0 = box.y0 & ~1;
    const int qx0 = box.x0 & ~1;
    for (int qy = qy0; qy < box.y1; qy += 2)
    {
        for (int qx = qx0; qx < box.x1; qx += 2)
        {
            const int ax = qx + grx;
            const int ay = qy + gry;
            const int bx = qx + gbx;
            const int by = qy + gby;
            if (!inside(box, ax, ay) || !inside(box, bx, by))
            {
                continue;
            }
            if (ax >= p.width || ay >= p.height || bx >= p.width || by >= p.height)
            {
                continue;
            }
            const double diff = (static_cast<double>(rawAt(samples, p.width, ax, ay)) - black) -
                                (static_cast<double>(rawAt(samples, p.width, bx, by)) - black);
            ++count;
            const double delta = diff - mean;
            mean += delta / static_cast<double>(count);
            m2 += delta * (diff - mean);
        }
    }
    if (count <= 0)
    {
        return 0.0;
    }
    const double var = m2 > 0.0 ? m2 / static_cast<double>(count) : 0.0;
    return std::sqrt(var);
}

double blcRatio(const Acc &gr, const Acc &gb)
{
    if (gr.count <= 0 || gb.count <= 0)
    {
        return 1.0;
    }
    const double gbMean = gb.sumBlc / static_cast<double>(gb.count);
    if (gbMean == 0.0)
    {
        return 1.0;
    }
    const double grMean = gr.sumBlc / static_cast<double>(gr.count);
    return grMean / gbMean;
}

} // namespace

BayerQuadStats computeBayerQuadStats(const Params &p, const std::vector<std::uint16_t> &samples,
                                     int roiX, int roiY, int roiW, int roiH)
{
    try
    {
        BayerQuadStats stats;
        if (!frameOk(p, samples))
        {
            return stats;
        }
        Box box;
        if (!roiBox(p.width, p.height, roiX, roiY, roiW, roiH, box))
        {
            return stats;
        }
        const int black = p.blackLevel;
        const int white = effectiveWhiteLevel(p);
        Acc acc[4];
        accumulatePixels(p, samples, box, black, white, acc);
        stats.valid = true;
        stats.bitDepth = p.bitDepth;
        stats.blackLevel = black;
        stats.whiteLevel = white;
        stats.r = acc[static_cast<int>(BayerPhase::R)].finish();
        stats.gr = acc[static_cast<int>(BayerPhase::Gr)].finish();
        stats.gb = acc[static_cast<int>(BayerPhase::Gb)].finish();
        stats.b = acc[static_cast<int>(BayerPhase::B)].finish();
        stats.grGbRatio =
            blcRatio(acc[static_cast<int>(BayerPhase::Gr)], acc[static_cast<int>(BayerPhase::Gb)]);
        stats.grGbDiffStdDev = diffStdDev(p, samples, box, black);
        return stats;
    }
    catch (...)
    {
        return {};
    }
}

} // namespace mviewer::core::rawplain
