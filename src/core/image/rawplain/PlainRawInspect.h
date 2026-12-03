#pragma once

#include "core/image/ImageBuffer.h"
#include "core/image/rawplain/PlainRawFile.h"
#include "core/image/rawplain/PlainRawFormat.h"

#include <cstdint>
#include <vector>

// Bayer phase views, quad statistics, and rectangle samples for plain RAW.
// Uses the caller's Params and samples (no resolvePlainRawFile). Qt-free.
// Never throws. Mono has no colour filter: plane, Gr-Gb, and split views
// fall back to the full-canvas mosaic gray image.

namespace mviewer::core::rawplain
{

enum class BayerPhase : std::uint8_t
{
    R = 0,
    Gr = 1, // green on the same row as R
    Gb = 2, // green on the same row as B
    B = 3,
    Mono = 4
};

// Strictly (x & 1, y & 1) and Cfa. Cfa::Mono -> Mono.
// Slot ((y & 1) << 1) | (x & 1) matches cfaColorAt, but the two greens stay split:
//   RGGB: R  Gr Gb B
//   BGGR: B  Gb Gr R
//   GRBG: Gr R  B  Gb
//   GBRG: Gb B  R  Gr
constexpr BayerPhase bayerPhaseAt(Cfa cfa, int x, int y) noexcept
{
    if (cfa == Cfa::Mono)
    {
        return BayerPhase::Mono;
    }
    constexpr BayerPhase kPattern[4][4] = {
        {BayerPhase::R, BayerPhase::Gr, BayerPhase::Gb, BayerPhase::B},
        {BayerPhase::B, BayerPhase::Gb, BayerPhase::Gr, BayerPhase::R},
        {BayerPhase::Gr, BayerPhase::R, BayerPhase::B, BayerPhase::Gb},
        {BayerPhase::Gb, BayerPhase::B, BayerPhase::R, BayerPhase::Gr},
    };
    const int which = static_cast<int>(cfa);
    if (which < 0 || which > 3)
    {
        return BayerPhase::Mono;
    }
    const int slot = ((y & 1) << 1) | (x & 1);
    return kPattern[which][slot];
}

enum class RawViewMode : std::uint8_t
{
    DemosaicRgb = 0,
    RawMosaicGray,
    PlaneR,
    PlaneGr,
    PlaneGb,
    PlaneB,
    GrGbDiff,
    SplitQuad
};

struct RawInspectOptions
{
    RawViewMode mode = RawViewMode::DemosaicRgb;
    bool subtractBlackLevel = true;
    bool applyWbAndGamma = false; // linear mosaic and planes unless set
    double grGbDiffGain = 8.0;
    bool keepFullCanvas = true; // Plane* and GrGbDiff: 2x2 nearest fill back to W x H
};

// DemosaicRgb reuses renderPlainRaw. subtractBlackLevel false treats black as 0.
// applyWbAndGamma false skips white balance and sRGB (p.gain still applies).
// applyWbAndGamma true uses p.wb and p.srgbGamma.
// RawMosaicGray is the uninterpolated mosaic, W x H, Grayscale8.
// Plane* extracts that phase. keepFullCanvas fills each 2x2 quad with the phase
// sample (0 when that phase lies outside the frame). keepFullCanvas false is
// W/2 x H/2, one sample per quad; a 0 side yields an empty image.
// GrGbDiff is mid-gray 128 + clamp(int((Gr - Gb) * gain), -128, 127), truncating
// toward zero. Black subtract cancels, so it is not applied. applyWbAndGamma is
// ignored (the figure is in DN). A quad missing Gr or Gb is 128. Same canvas
// rule as Plane*.
// SplitQuad is a W x H Grayscale8 collage: TL R, TR Gr, BL Gb, BR B. Each
// quadrant is the half-res plane placed at W/2 x H/2 (nearest, 1:1 when the
// side is even). keepFullCanvas is ignored. A leftover odd column or row stays 0.
// maxEdge > 0 scales the longest edge the way renderPlainRaw does (nearest for
// every mode except DemosaicRgb, which uses the existing preview path).
// Empty ImageData on invalid input.
ImageData renderPlainRawInspect(const Params &p, const std::vector<std::uint16_t> &samples,
                                const RawInspectOptions &opts, int maxEdge = 0);

struct PhaseChannelStats
{
    int64_t count = 0;
    double mean = 0;
    double stdDev = 0; // population, 0 when count < 1
    std::uint16_t minVal = 0;
    std::uint16_t maxVal = 0;
    int64_t clippedHighCount = 0; // sample >= effectiveWhiteLevel
    int64_t belowBlackCount = 0;  // sample < blackLevel; only meaningful if black > 0
};

struct BayerQuadStats
{
    bool valid = false;
    int bitDepth = 10;
    int blackLevel = 0;
    int whiteLevel = 1023;
    PhaseChannelStats r;
    PhaseChannelStats gr;
    PhaseChannelStats gb;
    PhaseChannelStats b;
    double grGbRatio = 1.0;      // mean(Gr - black) / mean(Gb - black); 1 when Gb mean is 0
    double grGbDiffStdDev = 0.0; // population stddev of per-quad (Gr - Gb) after BLC
};

// roiW or roiH <= 0 selects the full frame. The rectangle is clipped to the
// frame. Counts are phase samples inside the clipped ROI, not interpolated
// pixels. A quad contributes to grGbDiffStdDev only when both Gr and Gb lie
// inside the ROI. Mono leaves the four channels empty (valid stays true when
// the frame itself is valid). valid is false on bad params or a size mismatch.
// An ROI that misses the frame is valid with zero counts.
BayerQuadStats computeBayerQuadStats(const Params &p, const std::vector<std::uint16_t> &samples,
                                     int roiX, int roiY, int roiW, int roiH);

// In-memory window. values is width * height, row-major, of the rectangle
// clipped to the frame. valid is false when the frame is bad, the request is
// empty, or the clip is empty.
struct RawSamplePatch
{
    bool valid = false;
    int x0 = 0;
    int y0 = 0;
    int width = 0;
    int height = 0;
    int bitDepth = 10;
    int blackLevel = 0;
    int whiteLevel = 0; // effectiveWhiteLevel(params); 0 when the patch is invalid
    Cfa cfa = Cfa::RGGB;
    std::vector<std::uint16_t> values;
};

RawSamplePatch samplePlainRawRect(const Params &p, const std::vector<std::uint16_t> &samples,
                                  int x0, int y0, int width, int height);

// Same clip as the in-memory overload, read from the four-frame LRU in
// PlainRawSample.cpp. CachedOrAsync does not read the payload on the caller
// thread: a miss returns valid=false after starting one background fill.
RawSamplePatch samplePlainRawRect(const std::string &path, int x0, int y0, int width, int height,
                                  SampleRead mode = SampleRead::Blocking);

} // namespace mviewer::core::rawplain
