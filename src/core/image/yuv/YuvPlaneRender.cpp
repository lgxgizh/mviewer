#include "core/image/yuv/YuvPlaneRender.h"

#include "core/image/yuv/YuvScaledRender.h"
#include "core/image/yuv/YuvSource.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace mviewer::core::yuv
{
namespace
{

bool planeSized(const std::vector<std::uint16_t> &plane, int width, int height)
{
    if (width <= 0 || height <= 0)
    {
        return false;
    }
    const std::int64_t need = static_cast<std::int64_t>(width) * static_cast<std::int64_t>(height);
    return need > 0 && static_cast<std::int64_t>(plane.size()) >= need;
}

bool frameOk(const YuvPlanes &planes, const Format &f)
{
    if (!isValid(f) || planes.width != f.width || planes.height != f.height)
    {
        return false;
    }
    if (planes.bitDepth != f.bitDepth || planes.bitDepth < 1 || planes.bitDepth > 16)
    {
        return false;
    }
    if (!planeSized(planes.y, planes.width, planes.height))
    {
        return false;
    }
    if (f.subsampling == Subsampling::S400)
    {
        return true;
    }
    return planes.chromaWidth == chromaWidth(f) && planes.chromaHeight == chromaHeight(f) &&
           planeSized(planes.u, planes.chromaWidth, planes.chromaHeight) &&
           planeSized(planes.v, planes.chromaWidth, planes.chromaHeight);
}

int normalizeTo8(int sample, int bitDepth)
{
    if (bitDepth < 1)
    {
        return 0;
    }
    if (bitDepth > 16)
    {
        bitDepth = 16;
    }
    if (sample < 0)
    {
        sample = 0;
    }
    if (bitDepth >= 8)
    {
        const int shifted = sample >> (bitDepth - 8);
        return shifted > 255 ? 255 : shifted;
    }
    const int maxCode = (1 << bitDepth) - 1;
    if (maxCode <= 0)
    {
        return 0;
    }
    const int scaled = (sample * 255 + maxCode / 2) / maxCode;
    return scaled > 255 ? 255 : scaled;
}

std::uint8_t clamp8(int value)
{
    if (value < 0)
    {
        return 0;
    }
    if (value > 255)
    {
        return 255;
    }
    return static_cast<std::uint8_t>(value);
}

std::uint16_t midLuma(int bitDepth)
{
    if (bitDepth >= 8 && bitDepth <= 16)
    {
        return static_cast<std::uint16_t>(128u << static_cast<unsigned>(bitDepth - 8));
    }
    if (bitDepth <= 1)
    {
        return 0;
    }
    if (bitDepth > 16)
    {
        bitDepth = 16;
    }
    return static_cast<std::uint16_t>(1u << static_cast<unsigned>(bitDepth - 1));
}

std::uint16_t nearestChroma(const std::vector<std::uint16_t> &plane, int cw, int ch, int shiftX,
                            int shiftY, int x, int y)
{
    if (cw <= 0 || ch <= 0 || plane.empty())
    {
        return 0;
    }
    int cx = shiftX > 0 ? (x >> shiftX) : x;
    int cy = shiftY > 0 ? (y >> shiftY) : y;
    if (cx < 0)
    {
        cx = 0;
    }
    if (cy < 0)
    {
        cy = 0;
    }
    if (cx >= cw)
    {
        cx = cw - 1;
    }
    if (cy >= ch)
    {
        cy = ch - 1;
    }
    return plane[static_cast<std::size_t>(cy) * static_cast<std::size_t>(cw) +
                 static_cast<std::size_t>(cx)];
}

std::uint16_t chromaSample(const std::vector<std::uint16_t> &plane, int cw, int ch, int shiftX,
                           int shiftY, int x, int y, ChromaUpsample up)
{
    if (up != ChromaUpsample::Bilinear || (shiftX == 0 && shiftY == 0))
    {
        return nearestChroma(plane, cw, ch, shiftX, shiftY, x, y);
    }
    const double fx =
        shiftX > 0 ? ((static_cast<double>(x) + 0.5) / static_cast<double>(1 << shiftX) - 0.5)
                   : static_cast<double>(x);
    const double fy =
        shiftY > 0 ? ((static_cast<double>(y) + 0.5) / static_cast<double>(1 << shiftY) - 0.5)
                   : static_cast<double>(y);
    const int x0 = static_cast<int>(std::floor(fx));
    const int y0 = static_cast<int>(std::floor(fy));
    const double tx = fx - static_cast<double>(x0);
    const double ty = fy - static_cast<double>(y0);
    auto at = [&](int cx, int cy)
    {
        if (cx < 0)
        {
            cx = 0;
        }
        if (cy < 0)
        {
            cy = 0;
        }
        if (cx >= cw)
        {
            cx = cw - 1;
        }
        if (cy >= ch)
        {
            cy = ch - 1;
        }
        return static_cast<double>(
            plane[static_cast<std::size_t>(cy) * static_cast<std::size_t>(cw) +
                  static_cast<std::size_t>(cx)]);
    };
    const double value = at(x0, y0) * (1.0 - tx) * (1.0 - ty) + at(x0 + 1, y0) * tx * (1.0 - ty) +
                         at(x0, y0 + 1) * (1.0 - tx) * ty + at(x0 + 1, y0 + 1) * tx * ty;
    long rounded = std::lround(value);
    if (rounded < 0)
    {
        rounded = 0;
    }
    if (rounded > 65535)
    {
        rounded = 65535;
    }
    return static_cast<std::uint16_t>(rounded);
}

void storeGray(ImageData &image, int x, int y, int code)
{
    image.buffer->data()[static_cast<std::size_t>(y) * static_cast<std::size_t>(image.width) +
                         static_cast<std::size_t>(x)] = static_cast<std::uint8_t>(code);
}

void storeRgb(ImageData &image, int x, int y, std::uint8_t r, std::uint8_t g, std::uint8_t b)
{
    std::uint8_t *px = image.buffer->data() +
                       (static_cast<std::size_t>(y) * static_cast<std::size_t>(image.width) +
                        static_cast<std::size_t>(x)) *
                           3u;
    px[0] = r;
    px[1] = g;
    px[2] = b;
}

void falseColor(bool uPlane, int gray, std::uint8_t &r, std::uint8_t &g, std::uint8_t &b)
{
    const int delta = gray - 128;
    if (uPlane)
    {
        r = clamp8(128 - delta);
        g = clamp8(128 - delta);
        b = clamp8(128 + delta);
        return;
    }
    r = clamp8(128 + delta);
    g = clamp8(128 - delta);
    b = clamp8(128);
}

ImageData renderLuma(const YuvPlanes &planes)
{
    ImageData image = makeImageData(planes.width, planes.height, PixelFormat::Grayscale8);
    if (image.isNull() || !image.buffer)
    {
        return {};
    }
    for (int y = 0; y < planes.height; ++y)
    {
        for (int x = 0; x < planes.width; ++x)
        {
            const std::size_t index =
                static_cast<std::size_t>(y) * static_cast<std::size_t>(planes.width) +
                static_cast<std::size_t>(x);
            storeGray(image, x, y, normalizeTo8(planes.y[index], planes.bitDepth));
        }
    }
    return image;
}

ImageData renderChromaPlane(const YuvPlanes &planes, const Format &f, bool uPlane,
                            const YuvPlaneRenderOptions &opts)
{
    const bool color = opts.falseColorChroma && f.subsampling != Subsampling::S400;
    ImageData image = makeImageData(planes.width, planes.height,
                                    color ? PixelFormat::RGB24 : PixelFormat::Grayscale8);
    if (image.isNull() || !image.buffer)
    {
        return {};
    }
    const int shiftX = chromaShiftX(f.subsampling);
    const int shiftY = chromaShiftY(f.subsampling);
    const std::vector<std::uint16_t> &plane = uPlane ? planes.u : planes.v;
    const bool have = f.subsampling != Subsampling::S400;
    for (int y = 0; y < planes.height; ++y)
    {
        for (int x = 0; x < planes.width; ++x)
        {
            const int gray =
                have ? normalizeTo8(chromaSample(plane, planes.chromaWidth, planes.chromaHeight,
                                                 shiftX, shiftY, x, y, opts.upsample),
                                    planes.bitDepth)
                     : 128;
            if (!color)
            {
                storeGray(image, x, y, gray);
                continue;
            }
            std::uint8_t r = 0;
            std::uint8_t g = 0;
            std::uint8_t b = 0;
            falseColor(uPlane, gray, r, g, b);
            storeRgb(image, x, y, r, g, b);
        }
    }
    return image;
}

ImageData renderChromaUv(const YuvPlanes &planes, const Format &f, ChromaUpsample up)
{
    YuvPlanes mid = planes;
    const std::uint16_t code = midLuma(planes.bitDepth);
    std::fill(mid.y.begin(), mid.y.end(), code);
    return renderYuvImage(mid, f, 0, up);
}

ImageData scaleNearest(const ImageData &src, int outW, int outH)
{
    if (src.isNull() || !src.buffer || outW < 1 || outH < 1)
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
    if (image.isNull() || maxEdge <= 0)
    {
        return image;
    }
    const int outW = scaled_detail::outputEdge(image.width, image.height, maxEdge, true);
    const int outH = scaled_detail::outputEdge(image.width, image.height, maxEdge, false);
    if (outW == image.width && outH == image.height)
    {
        return image;
    }
    return scaleNearest(image, outW, outH);
}

void blitNearest(const ImageData &src, ImageData &dst, int ox, int oy, int qw, int qh)
{
    if (src.isNull() || dst.isNull() || !src.buffer || !dst.buffer || qw < 1 || qh < 1)
    {
        return;
    }
    const int sc = src.format == PixelFormat::Grayscale8 ? 1 : 3;
    const int dc = dst.format == PixelFormat::Grayscale8 ? 1 : 3;
    const std::uint8_t *in = src.buffer->data();
    std::uint8_t *out = dst.buffer->data();
    for (int y = 0; y < qh; ++y)
    {
        if (oy + y >= dst.height)
        {
            break;
        }
        const int sy = static_cast<int>((static_cast<std::int64_t>(y) * src.height) / qh);
        for (int x = 0; x < qw; ++x)
        {
            if (ox + x >= dst.width)
            {
                break;
            }
            const int sx = static_cast<int>((static_cast<std::int64_t>(x) * src.width) / qw);
            const std::uint8_t *sp =
                in + (static_cast<std::size_t>(sy) * static_cast<std::size_t>(src.width) +
                      static_cast<std::size_t>(sx)) *
                         static_cast<std::size_t>(sc);
            std::uint8_t *dp =
                out + (static_cast<std::size_t>(oy + y) * static_cast<std::size_t>(dst.width) +
                       static_cast<std::size_t>(ox + x)) *
                          static_cast<std::size_t>(dc);
            if (sc == 1 && dc == 3)
            {
                dp[0] = dp[1] = dp[2] = sp[0];
                continue;
            }
            const int n = sc < dc ? sc : dc;
            for (int c = 0; c < n; ++c)
            {
                dp[c] = sp[c];
            }
        }
    }
}

ImageData renderSplit(const YuvPlanes &planes, const Format &f, const YuvPlaneRenderOptions &opts)
{
    ImageData canvas = makeImageData(planes.width, planes.height, PixelFormat::RGB24);
    if (canvas.isNull())
    {
        return {};
    }
    YuvPlaneRenderOptions part = opts;
    part.mode = YuvViewMode::Rgb;
    const int qw = planes.width / 2;
    const int qh = planes.height / 2;
    blitNearest(renderYuvImage(planes, f, 0, ChromaUpsample::Bilinear), canvas, 0, 0, qw, qh);
    blitNearest(renderLuma(planes), canvas, qw, 0, qw, qh);
    part.mode = YuvViewMode::PlaneU;
    blitNearest(renderChromaPlane(planes, f, true, part), canvas, 0, qh, qw, qh);
    blitNearest(renderChromaPlane(planes, f, false, part), canvas, qw, qh, qw, qh);
    return canvas;
}

ImageData renderMode(const YuvPlanes &planes, const Format &f, const YuvPlaneRenderOptions &opts)
{
    switch (opts.mode)
    {
    case YuvViewMode::Rgb:
        return renderYuvImage(planes, f, 0, ChromaUpsample::Bilinear);
    case YuvViewMode::PlaneY:
        return renderLuma(planes);
    case YuvViewMode::PlaneU:
        return renderChromaPlane(planes, f, true, opts);
    case YuvViewMode::PlaneV:
        return renderChromaPlane(planes, f, false, opts);
    case YuvViewMode::ChromaUV:
        return renderChromaUv(planes, f, opts.upsample);
    case YuvViewMode::SplitYuv:
        return renderSplit(planes, f, opts);
    }
    return {};
}

} // namespace

ImageData renderYuvPlaneView(const YuvPlanes &planes, const Format &f,
                             const YuvPlaneRenderOptions &opts, int maxEdge)
{
    try
    {
        if (!frameOk(planes, f))
        {
            return {};
        }
        if (opts.mode == YuvViewMode::Rgb)
        {
            return renderYuvImage(planes, f, maxEdge, ChromaUpsample::Bilinear);
        }
        return applyMaxEdge(renderMode(planes, f, opts), maxEdge);
    }
    catch (...)
    {
        return {};
    }
}

} // namespace mviewer::core::yuv
