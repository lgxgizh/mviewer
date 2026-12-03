#include "core/image/rawplain/PlainRawInspect.h"

#include "core/image/rawplain/PlainRawPreview.h"
#include "core/image/rawplain/PlainRawRender.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace mviewer::core::rawplain
{
namespace
{

struct Tone
{
    int black = 0;
    int white = 1;
    double mulR = 1.0;
    double mulG = 1.0;
    double mulB = 1.0;
    bool gamma = false;
};

struct PhaseOff
{
    int dx = 0;
    int dy = 0;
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

bool phaseOff(Cfa cfa, BayerPhase phase, PhaseOff &off)
{
    if (cfa == Cfa::Mono || phase == BayerPhase::Mono)
    {
        return false;
    }
    for (int dy = 0; dy < 2; ++dy)
    {
        for (int dx = 0; dx < 2; ++dx)
        {
            if (bayerPhaseAt(cfa, dx, dy) == phase)
            {
                off.dx = dx;
                off.dy = dy;
                return true;
            }
        }
    }
    return false;
}

bool sampleAt(const Params &p, const std::vector<std::uint16_t> &samples, int x, int y,
              std::uint16_t &out)
{
    if (x < 0 || y < 0 || x >= p.width || y >= p.height)
    {
        return false;
    }
    const std::size_t index = static_cast<std::size_t>(y) * static_cast<std::size_t>(p.width) +
                              static_cast<std::size_t>(x);
    if (index >= samples.size())
    {
        return false;
    }
    out = samples[index];
    return true;
}

int scaleLinear(int sample, int black, int white)
{
    if (white <= black)
    {
        return 0;
    }
    int value = sample - black;
    const int range = white - black;
    if (value < 0)
    {
        value = 0;
    }
    if (value > range)
    {
        value = range;
    }
    return (value * 255 + range / 2) / range;
}

int scaleTone(int sample, const Tone &tone, double mul)
{
    if (!std::isfinite(mul) || !(mul > 0.0))
    {
        mul = 0.0;
    }
    if (!tone.gamma && std::fabs(mul - 1.0) < 1e-12)
    {
        return scaleLinear(sample, tone.black, tone.white);
    }
    if (tone.white <= tone.black)
    {
        return 0;
    }
    const double range = static_cast<double>(tone.white - tone.black);
    double t = (static_cast<double>(sample) - static_cast<double>(tone.black)) / range;
    if (t < 0.0)
    {
        t = 0.0;
    }
    if (t > 1.0)
    {
        t = 1.0;
    }
    t *= mul;
    if (!std::isfinite(t) || t < 0.0)
    {
        t = 0.0;
    }
    if (t > 1.0)
    {
        t = 1.0;
    }
    if (tone.gamma)
    {
        t = srgbEncode(t);
    }
    long rounded = std::lround(t * 255.0);
    if (rounded < 0)
    {
        rounded = 0;
    }
    if (rounded > 255)
    {
        rounded = 255;
    }
    return static_cast<int>(rounded);
}

double mulFor(const Tone &tone, BayerPhase phase)
{
    if (phase == BayerPhase::R)
    {
        return tone.mulR;
    }
    if (phase == BayerPhase::B)
    {
        return tone.mulB;
    }
    return tone.mulG;
}

Params displayParams(const Params &p, const RawInspectOptions &opts)
{
    Params adj = p;
    if (!opts.subtractBlackLevel)
    {
        adj.blackLevel = 0;
    }
    if (!opts.applyWbAndGamma)
    {
        adj.srgbGamma = false;
    }
    return adj;
}

Tone makeTone(const Params &p, const std::vector<std::uint16_t> &samples,
              const RawInspectOptions &opts)
{
    const Params adj = displayParams(p, opts);
    Tone tone;
    tone.black = adj.blackLevel;
    tone.white = effectiveWhiteLevel(adj);
    tone.gamma = opts.applyWbAndGamma && p.srgbGamma;
    WbGains gains;
    if (opts.applyWbAndGamma)
    {
        gains = computeWhiteBalance(adj, samples);
    }
    tone.mulR = gains.r * adj.gain;
    tone.mulG = gains.g * adj.gain;
    tone.mulB = gains.b * adj.gain;
    return tone;
}

int codeAt(const Params &p, const std::vector<std::uint16_t> &samples, const Tone &tone, int x,
           int y, BayerPhase phase)
{
    std::uint16_t raw = 0;
    if (!sampleAt(p, samples, x, y, raw))
    {
        return 0;
    }
    return scaleTone(static_cast<int>(raw), tone, mulFor(tone, phase));
}

ImageData scaleNearest(const ImageData &src, int outW, int outH)
{
    if (src.isNull() || outW < 1 || outH < 1 || !src.buffer)
    {
        return {};
    }
    if (outW == src.width && outH == src.height)
    {
        return src;
    }
    const int channels = src.format == PixelFormat::Grayscale8 ? 1 : 3;
    ImageData dst = makeImageData(outW, outH, src.format);
    if (dst.isNull() || !dst.buffer)
    {
        return {};
    }
    const std::uint8_t *in = src.buffer->data();
    std::uint8_t *out = dst.buffer->data();
    for (int y = 0; y < outH; ++y)
    {
        const int sy = static_cast<int>((static_cast<std::int64_t>(y) * src.height) / outH);
        for (int x = 0; x < outW; ++x)
        {
            const int sx = static_cast<int>((static_cast<std::int64_t>(x) * src.width) / outW);
            const std::uint8_t *sp =
                in + (static_cast<std::size_t>(sy) * static_cast<std::size_t>(src.width) +
                      static_cast<std::size_t>(sx)) *
                         static_cast<std::size_t>(channels);
            std::uint8_t *dp = out + (static_cast<std::size_t>(y) * static_cast<std::size_t>(outW) +
                                      static_cast<std::size_t>(x)) *
                                         static_cast<std::size_t>(channels);
            for (int c = 0; c < channels; ++c)
            {
                dp[c] = sp[c];
            }
        }
    }
    return dst;
}

ImageData applyMaxEdge(const ImageData &image, int maxEdge)
{
    if (image.isNull())
    {
        return image;
    }
    int outW = 0;
    int outH = 0;
    if (!detail::previewDimensions(image.width, image.height, maxEdge, outW, outH))
    {
        return image;
    }
    return scaleNearest(image, outW, outH);
}

ImageData renderDemosaic(const Params &p, const std::vector<std::uint16_t> &samples,
                         const RawInspectOptions &opts, int maxEdge)
{
    const Params adj = displayParams(p, opts);
    if (!opts.applyWbAndGamma)
    {
        return renderPlainRawWithGains(adj, samples, WbGains{}, maxEdge);
    }
    return renderPlainRaw(adj, samples, maxEdge);
}

ImageData renderMosaic(const Params &p, const std::vector<std::uint16_t> &samples, const Tone &tone)
{
    ImageData image = makeImageData(p.width, p.height, PixelFormat::Grayscale8);
    if (image.isNull() || !image.buffer)
    {
        return {};
    }
    std::uint8_t *dst = image.buffer->data();
    for (int y = 0; y < p.height; ++y)
    {
        for (int x = 0; x < p.width; ++x)
        {
            const BayerPhase phase = bayerPhaseAt(p.cfa, x, y);
            dst[static_cast<std::size_t>(y) * static_cast<std::size_t>(p.width) +
                static_cast<std::size_t>(x)] =
                static_cast<std::uint8_t>(codeAt(p, samples, tone, x, y, phase));
        }
    }
    return image;
}

void paintQuad(std::uint8_t *dst, int width, int height, int qx, int qy, int code)
{
    for (int dy = 0; dy < 2; ++dy)
    {
        for (int dx = 0; dx < 2; ++dx)
        {
            const int x = qx + dx;
            const int y = qy + dy;
            if (x < 0 || y < 0 || x >= width || y >= height)
            {
                continue;
            }
            dst[static_cast<std::size_t>(y) * static_cast<std::size_t>(width) +
                static_cast<std::size_t>(x)] = static_cast<std::uint8_t>(code);
        }
    }
}

ImageData renderPlane(const Params &p, const std::vector<std::uint16_t> &samples, const Tone &tone,
                      BayerPhase phase, bool full)
{
    PhaseOff off;
    if (!phaseOff(p.cfa, phase, off))
    {
        return {};
    }
    if (!full)
    {
        const int outW = p.width / 2;
        const int outH = p.height / 2;
        ImageData image = makeImageData(outW, outH, PixelFormat::Grayscale8);
        if (image.isNull() || !image.buffer)
        {
            return {};
        }
        std::uint8_t *dst = image.buffer->data();
        for (int j = 0; j < outH; ++j)
        {
            for (int i = 0; i < outW; ++i)
            {
                const int code = codeAt(p, samples, tone, i * 2 + off.dx, j * 2 + off.dy, phase);
                dst[static_cast<std::size_t>(j) * static_cast<std::size_t>(outW) +
                    static_cast<std::size_t>(i)] = static_cast<std::uint8_t>(code);
            }
        }
        return image;
    }
    ImageData image = makeImageData(p.width, p.height, PixelFormat::Grayscale8);
    if (image.isNull() || !image.buffer)
    {
        return {};
    }
    std::uint8_t *dst = image.buffer->data();
    for (int qy = 0; qy < p.height; qy += 2)
    {
        for (int qx = 0; qx < p.width; qx += 2)
        {
            const int code = codeAt(p, samples, tone, qx + off.dx, qy + off.dy, phase);
            paintQuad(dst, p.width, p.height, qx, qy, code);
        }
    }
    return image;
}

int diffDisplay(int gr, int gb, double gain)
{
    if (!std::isfinite(gain))
    {
        gain = 0.0;
    }
    const double scaled = static_cast<double>(gr - gb) * gain;
    if (!std::isfinite(scaled))
    {
        if (scaled > 0.0)
        {
            return 255;
        }
        if (scaled < 0.0)
        {
            return 0;
        }
        return 128;
    }
    if (scaled >= 127.0)
    {
        return 255;
    }
    if (scaled <= -128.0)
    {
        return 0;
    }
    return 128 + static_cast<int>(scaled);
}

int quadDiffCode(const Params &p, const std::vector<std::uint16_t> &samples, int qx, int qy,
                 double gain)
{
    PhaseOff gr;
    PhaseOff gb;
    if (!phaseOff(p.cfa, BayerPhase::Gr, gr) || !phaseOff(p.cfa, BayerPhase::Gb, gb))
    {
        return 128;
    }
    std::uint16_t grRaw = 0;
    std::uint16_t gbRaw = 0;
    if (!sampleAt(p, samples, qx + gr.dx, qy + gr.dy, grRaw) ||
        !sampleAt(p, samples, qx + gb.dx, qy + gb.dy, gbRaw))
    {
        return 128;
    }
    return diffDisplay(static_cast<int>(grRaw), static_cast<int>(gbRaw), gain);
}

ImageData renderDiff(const Params &p, const std::vector<std::uint16_t> &samples, double gain,
                     bool full)
{
    if (!full)
    {
        const int outW = p.width / 2;
        const int outH = p.height / 2;
        ImageData image = makeImageData(outW, outH, PixelFormat::Grayscale8);
        if (image.isNull() || !image.buffer)
        {
            return {};
        }
        std::uint8_t *dst = image.buffer->data();
        for (int j = 0; j < outH; ++j)
        {
            for (int i = 0; i < outW; ++i)
            {
                dst[static_cast<std::size_t>(j) * static_cast<std::size_t>(outW) +
                    static_cast<std::size_t>(i)] =
                    static_cast<std::uint8_t>(quadDiffCode(p, samples, i * 2, j * 2, gain));
            }
        }
        return image;
    }
    ImageData image = makeImageData(p.width, p.height, PixelFormat::Grayscale8);
    if (image.isNull() || !image.buffer)
    {
        return {};
    }
    std::uint8_t *dst = image.buffer->data();
    for (int qy = 0; qy < p.height; qy += 2)
    {
        for (int qx = 0; qx < p.width; qx += 2)
        {
            paintQuad(dst, p.width, p.height, qx, qy, quadDiffCode(p, samples, qx, qy, gain));
        }
    }
    return image;
}

void fillQuadrant(ImageData &dst, const Params &p, const std::vector<std::uint16_t> &samples,
                  const Tone &tone, BayerPhase phase, int ox, int oy, int qw, int qh)
{
    if (dst.isNull() || !dst.buffer || qw < 1 || qh < 1)
    {
        return;
    }
    PhaseOff off;
    if (!phaseOff(p.cfa, phase, off))
    {
        return;
    }
    std::uint8_t *pixels = dst.buffer->data();
    for (int j = 0; j < qh; ++j)
    {
        if (oy + j >= dst.height)
        {
            break;
        }
        for (int i = 0; i < qw; ++i)
        {
            if (ox + i >= dst.width)
            {
                break;
            }
            const int code = codeAt(p, samples, tone, i * 2 + off.dx, j * 2 + off.dy, phase);
            pixels[static_cast<std::size_t>(oy + j) * static_cast<std::size_t>(dst.width) +
                   static_cast<std::size_t>(ox + i)] = static_cast<std::uint8_t>(code);
        }
    }
}

ImageData renderSplit(const Params &p, const std::vector<std::uint16_t> &samples, const Tone &tone)
{
    ImageData image = makeImageData(p.width, p.height, PixelFormat::Grayscale8);
    if (image.isNull())
    {
        return {};
    }
    const int qw = p.width / 2;
    const int qh = p.height / 2;
    fillQuadrant(image, p, samples, tone, BayerPhase::R, 0, 0, qw, qh);
    fillQuadrant(image, p, samples, tone, BayerPhase::Gr, qw, 0, qw, qh);
    fillQuadrant(image, p, samples, tone, BayerPhase::Gb, 0, qh, qw, qh);
    fillQuadrant(image, p, samples, tone, BayerPhase::B, qw, qh, qw, qh);
    return image;
}

ImageData renderMode(const Params &p, const std::vector<std::uint16_t> &samples,
                     const RawInspectOptions &opts, RawViewMode mode)
{
    const Tone tone = makeTone(p, samples, opts);
    switch (mode)
    {
    case RawViewMode::RawMosaicGray:
        return renderMosaic(p, samples, tone);
    case RawViewMode::PlaneR:
        return renderPlane(p, samples, tone, BayerPhase::R, opts.keepFullCanvas);
    case RawViewMode::PlaneGr:
        return renderPlane(p, samples, tone, BayerPhase::Gr, opts.keepFullCanvas);
    case RawViewMode::PlaneGb:
        return renderPlane(p, samples, tone, BayerPhase::Gb, opts.keepFullCanvas);
    case RawViewMode::PlaneB:
        return renderPlane(p, samples, tone, BayerPhase::B, opts.keepFullCanvas);
    case RawViewMode::GrGbDiff:
        return renderDiff(p, samples, opts.grGbDiffGain, opts.keepFullCanvas);
    case RawViewMode::SplitQuad:
        return renderSplit(p, samples, tone);
    case RawViewMode::DemosaicRgb:
        break;
    }
    return {};
}

bool clipWindow(int frameW, int frameH, int x, int y, int w, int h, int &x0, int &y0, int &rw,
                int &rh)
{
    if (w <= 0 || h <= 0 || frameW <= 0 || frameH <= 0)
    {
        return false;
    }
    const std::int64_t left = std::max<std::int64_t>(0, x);
    const std::int64_t top = std::max<std::int64_t>(0, y);
    const std::int64_t right = std::min<std::int64_t>(frameW, static_cast<std::int64_t>(x) + w);
    const std::int64_t bottom = std::min<std::int64_t>(frameH, static_cast<std::int64_t>(y) + h);
    if (right <= left || bottom <= top)
    {
        return false;
    }
    x0 = static_cast<int>(left);
    y0 = static_cast<int>(top);
    rw = static_cast<int>(right - left);
    rh = static_cast<int>(bottom - top);
    return true;
}

} // namespace

ImageData renderPlainRawInspect(const Params &p, const std::vector<std::uint16_t> &samples,
                                const RawInspectOptions &opts, int maxEdge)
{
    try
    {
        if (!frameOk(p, samples))
        {
            return {};
        }
        if (opts.mode == RawViewMode::DemosaicRgb)
        {
            return renderDemosaic(p, samples, opts, maxEdge);
        }
        RawViewMode mode = opts.mode;
        if (p.cfa == Cfa::Mono)
        {
            mode = RawViewMode::RawMosaicGray;
        }
        return applyMaxEdge(renderMode(p, samples, opts, mode), maxEdge);
    }
    catch (...)
    {
        return {};
    }
}

RawSamplePatch samplePlainRawRect(const Params &p, const std::vector<std::uint16_t> &samples,
                                  int x0, int y0, int width, int height)
{
    try
    {
        RawSamplePatch patch;
        if (!frameOk(p, samples))
        {
            return patch;
        }
        int cx = 0;
        int cy = 0;
        int cw = 0;
        int ch = 0;
        if (!clipWindow(p.width, p.height, x0, y0, width, height, cx, cy, cw, ch))
        {
            return patch;
        }
        patch.valid = true;
        patch.x0 = cx;
        patch.y0 = cy;
        patch.width = cw;
        patch.height = ch;
        patch.bitDepth = p.bitDepth;
        patch.blackLevel = p.blackLevel;
        patch.whiteLevel = effectiveWhiteLevel(p);
        patch.cfa = p.cfa;
        patch.values.resize(static_cast<std::size_t>(cw) * static_cast<std::size_t>(ch));
        for (int y = 0; y < ch; ++y)
        {
            for (int x = 0; x < cw; ++x)
            {
                std::uint16_t raw = 0;
                sampleAt(p, samples, cx + x, cy + y, raw);
                patch.values[static_cast<std::size_t>(y) * static_cast<std::size_t>(cw) +
                             static_cast<std::size_t>(x)] = raw;
            }
        }
        return patch;
    }
    catch (...)
    {
        return {};
    }
}

RawSamplePatch samplePlainRawRect(const std::string &path, int x0, int y0, int width, int height,
                                  SampleRead mode)
{
    try
    {
        const CachedPlainRaw frame = cachedPlainRawFrame(path, mode);
        if (!frame.valid)
        {
            return {};
        }
        RawSamplePatch patch =
            samplePlainRawRect(frame.params, frame.samples, x0, y0, width, height);
        if (patch.valid)
        {
            patch.whiteLevel = effectiveWhiteLevel(frame.params);
        }
        return patch;
    }
    catch (...)
    {
        return {};
    }
}

} // namespace mviewer::core::rawplain
