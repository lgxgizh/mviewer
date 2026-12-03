// NOLINTBEGIN
// Plain RAW phase inspect, quad stats, and rectangle samples.

#include "core/image/rawplain/PlainRawInspect.h"

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <vector>

using mviewer::core::rawplain::BayerPhase;
using mviewer::core::rawplain::bayerPhaseAt;
using mviewer::core::rawplain::BayerQuadStats;
using mviewer::core::rawplain::Cfa;
using mviewer::core::rawplain::computeBayerQuadStats;
using mviewer::core::rawplain::Packing;
using mviewer::core::rawplain::Params;
using mviewer::core::rawplain::RawInspectOptions;
using mviewer::core::rawplain::RawSamplePatch;
using mviewer::core::rawplain::RawViewMode;
using mviewer::core::rawplain::renderPlainRawInspect;
using mviewer::core::rawplain::samplePlainRawRect;
using mviewer::core::rawplain::WhiteBalance;

static int g_failures = 0;
#define CHECK(cond)                                                                                \
    do                                                                                             \
    {                                                                                              \
        if (!(cond))                                                                               \
        {                                                                                          \
            std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);                            \
            ++g_failures;                                                                          \
        }                                                                                          \
    } while (0)

static_assert(bayerPhaseAt(Cfa::RGGB, 0, 0) == BayerPhase::R);
static_assert(bayerPhaseAt(Cfa::RGGB, 1, 0) == BayerPhase::Gr);
static_assert(bayerPhaseAt(Cfa::RGGB, 0, 1) == BayerPhase::Gb);
static_assert(bayerPhaseAt(Cfa::RGGB, 1, 1) == BayerPhase::B);
static_assert(bayerPhaseAt(Cfa::BGGR, 1, 0) == BayerPhase::Gb);
static_assert(bayerPhaseAt(Cfa::BGGR, 0, 1) == BayerPhase::Gr);
static_assert(bayerPhaseAt(Cfa::Mono, 0, 0) == BayerPhase::Mono);

static bool near(double value, double expect)
{
    return std::fabs(value - expect) < 1e-9;
}

static int grayAt(const ImageData &image, int x, int y)
{
    CHECK(image.format == PixelFormat::Grayscale8);
    CHECK(image.buffer != nullptr);
    if (image.isNull() || x < 0 || y < 0 || x >= image.width || y >= image.height)
    {
        return -1;
    }
    return image.buffer
        ->data()[static_cast<std::size_t>(y) * static_cast<std::size_t>(image.width) +
                 static_cast<std::size_t>(x)];
}

static Params sensor(int width, int height, Cfa cfa, int black, int white)
{
    Params params;
    params.width = width;
    params.height = height;
    params.bitDepth = 8;
    params.packing = Packing::Bits8;
    params.blackLevel = black;
    params.whiteLevel = white;
    params.cfa = cfa;
    params.wb = WhiteBalance::None;
    params.srgbGamma = false;
    params.gain = 1.0;
    return params;
}

static void testPhases()
{
    struct Row
    {
        Cfa cfa;
        BayerPhase evenEven;
        BayerPhase oddEven;
        BayerPhase evenOdd;
        BayerPhase oddOdd;
    };
    const Row rows[] = {
        {Cfa::RGGB, BayerPhase::R, BayerPhase::Gr, BayerPhase::Gb, BayerPhase::B},
        {Cfa::BGGR, BayerPhase::B, BayerPhase::Gb, BayerPhase::Gr, BayerPhase::R},
        {Cfa::GRBG, BayerPhase::Gr, BayerPhase::R, BayerPhase::B, BayerPhase::Gb},
        {Cfa::GBRG, BayerPhase::Gb, BayerPhase::B, BayerPhase::R, BayerPhase::Gr},
    };
    for (const Row &row : rows)
    {
        CHECK(bayerPhaseAt(row.cfa, 0, 0) == row.evenEven);
        CHECK(bayerPhaseAt(row.cfa, 1, 0) == row.oddEven);
        CHECK(bayerPhaseAt(row.cfa, 0, 1) == row.evenOdd);
        CHECK(bayerPhaseAt(row.cfa, 1, 1) == row.oddOdd);
        CHECK(row.oddEven != row.evenOdd);
        CHECK(bayerPhaseAt(row.cfa, 2, 3) == row.evenOdd);
        CHECK(bayerPhaseAt(row.cfa, 3, 2) == row.oddEven);
        CHECK(bayerPhaseAt(row.cfa, 5, 4) == row.oddEven);
    }
    CHECK(bayerPhaseAt(Cfa::Mono, 1, 0) == BayerPhase::Mono);
    CHECK(bayerPhaseAt(Cfa::Mono, 4, 7) == BayerPhase::Mono);
}

static std::vector<std::uint16_t> rggbFrame()
{
    std::vector<std::uint16_t> samples(16, 0);
    auto put = [&](int x, int y, std::uint16_t value)
    { samples[static_cast<std::size_t>(y) * 4u + static_cast<std::size_t>(x)] = value; };
    put(0, 0, 100);
    put(1, 0, 150);
    put(2, 0, 101);
    put(3, 0, 151);
    put(0, 1, 180);
    put(1, 1, 200);
    put(2, 1, 181);
    put(3, 1, 201);
    put(0, 2, 102);
    put(1, 2, 152);
    put(2, 2, 103);
    put(3, 2, 153);
    put(0, 3, 182);
    put(1, 3, 202);
    put(2, 3, 183);
    put(3, 3, 203);
    return samples;
}

static void testPlanes()
{
    const Params params = sensor(4, 4, Cfa::RGGB, 0, 255);
    const std::vector<std::uint16_t> samples = rggbFrame();
    RawInspectOptions opts;
    opts.subtractBlackLevel = true;
    opts.applyWbAndGamma = false;
    opts.keepFullCanvas = true;

    opts.mode = RawViewMode::PlaneR;
    const ImageData red = renderPlainRawInspect(params, samples, opts);
    CHECK(!red.isNull());
    CHECK(red.width == 4 && red.height == 4);
    CHECK(grayAt(red, 0, 0) == 100);
    CHECK(grayAt(red, 1, 1) == 100);
    CHECK(grayAt(red, 3, 1) == 101);
    CHECK(grayAt(red, 0, 2) == 102);
    CHECK(grayAt(red, 2, 3) == 103);

    opts.mode = RawViewMode::PlaneGr;
    const ImageData gr = renderPlainRawInspect(params, samples, opts);
    CHECK(grayAt(gr, 0, 0) == 150);
    CHECK(grayAt(gr, 1, 0) == 150);
    CHECK(grayAt(gr, 2, 0) == 151);

    opts.mode = RawViewMode::PlaneGb;
    const ImageData gb = renderPlainRawInspect(params, samples, opts);
    CHECK(grayAt(gb, 0, 0) == 180);
    CHECK(grayAt(gb, 0, 1) == 180);
    CHECK(grayAt(gb, 2, 1) == 181);

    opts.mode = RawViewMode::PlaneB;
    const ImageData blue = renderPlainRawInspect(params, samples, opts);
    CHECK(grayAt(blue, 0, 0) == 200);
    CHECK(grayAt(blue, 1, 1) == 200);
    CHECK(grayAt(blue, 3, 3) == 203);

    opts.keepFullCanvas = false;
    opts.mode = RawViewMode::PlaneR;
    const ImageData half = renderPlainRawInspect(params, samples, opts);
    CHECK(half.width == 2 && half.height == 2);
    CHECK(grayAt(half, 0, 0) == 100);
    CHECK(grayAt(half, 1, 0) == 101);
    CHECK(grayAt(half, 0, 1) == 102);
    CHECK(grayAt(half, 1, 1) == 103);

    const Params bggr = sensor(2, 2, Cfa::BGGR, 0, 255);
    const std::vector<std::uint16_t> quad = {10, 20, 30, 40};
    opts.keepFullCanvas = true;
    opts.mode = RawViewMode::PlaneR;
    const ImageData bggrR = renderPlainRawInspect(bggr, quad, opts);
    CHECK(grayAt(bggrR, 0, 0) == 40);
    CHECK(grayAt(bggrR, 1, 0) == 40);
    opts.mode = RawViewMode::PlaneGr;
    const ImageData bggrGr = renderPlainRawInspect(bggr, quad, opts);
    CHECK(grayAt(bggrGr, 0, 0) == 30);
    opts.mode = RawViewMode::PlaneGb;
    const ImageData bggrGb = renderPlainRawInspect(bggr, quad, opts);
    CHECK(grayAt(bggrGb, 0, 1) == 20);
}

static void testDiff()
{
    const Params params = sensor(4, 2, Cfa::RGGB, 0, 255);
    const std::vector<std::uint16_t> samples = {0, 110, 0, 100, 100, 0, 200, 0};
    RawInspectOptions opts;
    opts.mode = RawViewMode::GrGbDiff;
    opts.grGbDiffGain = 8.0;
    opts.keepFullCanvas = true;
    const ImageData full = renderPlainRawInspect(params, samples, opts);
    CHECK(full.width == 4 && full.height == 2);
    CHECK(grayAt(full, 0, 0) == 208);
    CHECK(grayAt(full, 1, 1) == 208);
    CHECK(grayAt(full, 2, 0) == 0);
    CHECK(grayAt(full, 3, 1) == 0);
    CHECK(grayAt(full, 0, 0) > 128);

    opts.grGbDiffGain = 1.0;
    const ImageData unit = renderPlainRawInspect(params, samples, opts);
    CHECK(grayAt(unit, 0, 0) == 138);

    opts.grGbDiffGain = 8.0;
    opts.keepFullCanvas = false;
    const ImageData half = renderPlainRawInspect(params, samples, opts);
    CHECK(half.width == 2 && half.height == 1);
    CHECK(grayAt(half, 0, 0) == 208);
    CHECK(grayAt(half, 1, 0) == 0);
}

static void testStats()
{
    const Params params = sensor(4, 2, Cfa::RGGB, 16, 200);
    const std::vector<std::uint16_t> samples = {100, 80, 50, 90, 40, 10, 40, 220};
    const BayerQuadStats full = computeBayerQuadStats(params, samples, 0, 0, 0, 0);
    CHECK(full.valid);
    CHECK(full.bitDepth == 8);
    CHECK(full.blackLevel == 16);
    CHECK(full.whiteLevel == 200);
    CHECK(full.r.count == 2);
    CHECK(near(full.r.mean, 75.0));
    CHECK(near(full.r.stdDev, 25.0));
    CHECK(full.r.minVal == 50 && full.r.maxVal == 100);
    CHECK(full.r.clippedHighCount == 0 && full.r.belowBlackCount == 0);
    CHECK(full.gr.count == 2 && near(full.gr.mean, 85.0));
    CHECK(full.gb.count == 2 && near(full.gb.mean, 40.0));
    CHECK(full.b.count == 2 && near(full.b.mean, 115.0));
    CHECK(full.b.minVal == 10 && full.b.maxVal == 220);
    CHECK(full.b.clippedHighCount == 1);
    CHECK(full.b.belowBlackCount == 1);
    CHECK(near(full.grGbRatio, 69.0 / 24.0));
    CHECK(near(full.grGbDiffStdDev, 5.0));

    const BayerQuadStats roi = computeBayerQuadStats(params, samples, 2, 0, 2, 2);
    CHECK(roi.valid);
    CHECK(roi.r.count == 1 && near(roi.r.mean, 50.0));
    CHECK(roi.gr.count == 1 && near(roi.gr.mean, 90.0));
    CHECK(roi.gb.count == 1 && near(roi.gb.mean, 40.0));
    CHECK(roi.b.clippedHighCount == 1);
    CHECK(roi.b.belowBlackCount == 0);
    CHECK(near(roi.grGbRatio, 74.0 / 24.0));
    CHECK(near(roi.grGbDiffStdDev, 0.0));

    const BayerQuadStats one = computeBayerQuadStats(params, samples, 1, 0, 1, 1);
    CHECK(one.valid);
    CHECK(one.gr.count == 1 && near(one.gr.mean, 80.0));
    CHECK(one.r.count == 0 && one.gb.count == 0 && one.b.count == 0);
    CHECK(near(one.grGbRatio, 1.0));
    CHECK(near(one.grGbDiffStdDev, 0.0));

    const BayerQuadStats clipped = computeBayerQuadStats(params, samples, -1, -1, 2, 2);
    CHECK(clipped.valid);
    CHECK(clipped.r.count == 1 && near(clipped.r.mean, 100.0));
    CHECK(clipped.gr.count == 0);

    const BayerQuadStats miss = computeBayerQuadStats(params, samples, 100, 100, 2, 2);
    CHECK(miss.valid);
    CHECK(miss.r.count == 0 && miss.gr.count == 0);

    std::vector<std::uint16_t> bad = samples;
    bad.pop_back();
    CHECK(!computeBayerQuadStats(params, bad, 0, 0, 0, 0).valid);
}

static void testSmokeAndRect()
{
    const Params params = sensor(4, 4, Cfa::RGGB, 0, 255);
    const std::vector<std::uint16_t> samples = rggbFrame();
    RawInspectOptions opts;
    opts.mode = RawViewMode::DemosaicRgb;
    const ImageData rgb = renderPlainRawInspect(params, samples, opts);
    CHECK(!rgb.isNull());
    CHECK(rgb.width == 4 && rgb.height == 4);
    CHECK(rgb.format == PixelFormat::RGB24);

    opts.mode = RawViewMode::RawMosaicGray;
    const ImageData mosaic = renderPlainRawInspect(params, samples, opts);
    CHECK(!mosaic.isNull());
    CHECK(mosaic.width == 4 && mosaic.height == 4);
    CHECK(grayAt(mosaic, 1, 0) == 150);
    CHECK(grayAt(mosaic, 0, 1) == 180);

    opts.mode = RawViewMode::SplitQuad;
    const ImageData split = renderPlainRawInspect(params, samples, opts);
    CHECK(split.width == 4 && split.height == 4);
    CHECK(grayAt(split, 0, 0) == 100);
    CHECK(grayAt(split, 2, 0) == 150);
    CHECK(grayAt(split, 0, 2) == 180);
    CHECK(grayAt(split, 2, 2) == 200);

    const Params mono = sensor(2, 2, Cfa::Mono, 0, 255);
    const std::vector<std::uint16_t> flat = {7, 7, 7, 7};
    opts.mode = RawViewMode::PlaneR;
    opts.keepFullCanvas = false;
    const ImageData monoPlane = renderPlainRawInspect(mono, flat, opts);
    CHECK(monoPlane.width == 2 && monoPlane.height == 2);
    CHECK(grayAt(monoPlane, 0, 0) == 7);
    CHECK(grayAt(monoPlane, 1, 1) == 7);

    CHECK(renderPlainRawInspect(params, {1, 2, 3}, opts).isNull());

    std::vector<std::uint16_t> ramp(16);
    for (int i = 0; i < 16; ++i)
    {
        ramp[static_cast<std::size_t>(i)] = static_cast<std::uint16_t>(i);
    }
    const RawSamplePatch patch = samplePlainRawRect(params, ramp, -1, 1, 3, 10);
    CHECK(patch.valid);
    CHECK(patch.x0 == 0 && patch.y0 == 1);
    CHECK(patch.width == 2 && patch.height == 3);
    CHECK(patch.bitDepth == 8);
    CHECK(patch.cfa == Cfa::RGGB);
    CHECK(patch.values.size() == 6);
    const std::uint16_t expect[] = {4, 5, 8, 9, 12, 13};
    for (int i = 0; i < 6; ++i)
    {
        CHECK(patch.values[static_cast<std::size_t>(i)] == expect[i]);
    }
    CHECK(!samplePlainRawRect(params, ramp, 10, 10, 2, 2).valid);
    CHECK(!samplePlainRawRect(params, {1}, 0, 0, 1, 1).valid);
}

int main()
{
    testPhases();
    testPlanes();
    testDiff();
    testStats();
    testSmokeAndRect();
    if (g_failures != 0)
    {
        std::printf("%d failed\n", g_failures);
        return 1;
    }
    std::printf("ok\n");
    return 0;
}
// NOLINTEND
