// NOLINTBEGIN
// Native YUV plane views.

#include "core/image/yuv/YuvFormat.h"
#include "core/image/yuv/YuvPlaneRender.h"

#include <cstdint>
#include <cstdio>
#include <vector>

using mviewer::core::yuv::applyPixFmtName;
using mviewer::core::yuv::chromaHeight;
using mviewer::core::yuv::ChromaUpsample;
using mviewer::core::yuv::chromaWidth;
using mviewer::core::yuv::Format;
using mviewer::core::yuv::renderYuvPlaneView;
using mviewer::core::yuv::Subsampling;
using mviewer::core::yuv::YuvPlaneRenderOptions;
using mviewer::core::yuv::YuvPlanes;
using mviewer::core::yuv::YuvViewMode;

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

static Format makeFormat(const char *pix, int width, int height)
{
    Format format;
    format.width = width;
    format.height = height;
    format.bitDepth = 8;
    CHECK(applyPixFmtName(pix, format));
    format.width = width;
    format.height = height;
    format.bitDepth = 8;
    return format;
}

static YuvPlanes makePlanes(const Format &format)
{
    YuvPlanes planes;
    planes.width = format.width;
    planes.height = format.height;
    planes.bitDepth = format.bitDepth;
    planes.y.assign(
        static_cast<std::size_t>(format.width) * static_cast<std::size_t>(format.height), 0);
    for (int y = 0; y < format.height; ++y)
    {
        for (int x = 0; x < format.width; ++x)
        {
            const std::uint16_t code = (x % 2 == 0) ? 16 : 235;
            planes.y[static_cast<std::size_t>(y) * static_cast<std::size_t>(format.width) +
                     static_cast<std::size_t>(x)] = code;
        }
    }
    if (format.subsampling == Subsampling::S400)
    {
        return planes;
    }
    planes.chromaWidth = chromaWidth(format);
    planes.chromaHeight = chromaHeight(format);
    const std::size_t n = static_cast<std::size_t>(planes.chromaWidth) *
                          static_cast<std::size_t>(planes.chromaHeight);
    planes.u.assign(n, 128);
    planes.v.assign(n, 128);
    return planes;
}

static int grayAt(const ImageData &image, int x, int y)
{
    CHECK(image.format == PixelFormat::Grayscale8);
    CHECK(image.buffer != nullptr);
    if (image.isNull())
    {
        return -1;
    }
    return image.buffer
        ->data()[static_cast<std::size_t>(y) * static_cast<std::size_t>(image.width) +
                 static_cast<std::size_t>(x)];
}

static void rgbAt(const ImageData &image, int x, int y, int &r, int &g, int &b)
{
    CHECK(image.format == PixelFormat::RGB24);
    CHECK(image.buffer != nullptr);
    const std::uint8_t *px = image.buffer->data() +
                             (static_cast<std::size_t>(y) * static_cast<std::size_t>(image.width) +
                              static_cast<std::size_t>(x)) *
                                 3u;
    r = px[0];
    g = px[1];
    b = px[2];
}

static bool sameRgb(const ImageData &image, int x0, int y0, int x1, int y1)
{
    int r0 = 0;
    int g0 = 0;
    int b0 = 0;
    int r1 = 0;
    int g1 = 0;
    int b1 = 0;
    rgbAt(image, x0, y0, r0, g0, b0);
    rgbAt(image, x1, y1, r1, g1, b1);
    return r0 == r1 && g0 == g1 && b0 == b1;
}

static void test420()
{
    const Format format = makeFormat("yuv420p", 4, 4);
    YuvPlanes planes = makePlanes(format);
    CHECK(planes.chromaWidth == 2 && planes.chromaHeight == 2);
    planes.u[0] = 128;
    planes.u[1] = 200;
    planes.u[2] = 40;
    planes.u[3] = 220;
    planes.v[0] = 128;
    planes.v[1] = 160;
    planes.v[2] = 90;
    planes.v[3] = 30;

    YuvPlaneRenderOptions opts;
    opts.mode = YuvViewMode::PlaneY;
    const ImageData yPlane = renderYuvPlaneView(planes, format, opts);
    CHECK(!yPlane.isNull());
    CHECK(yPlane.width == 4 && yPlane.height == 4);
    CHECK(grayAt(yPlane, 0, 0) == 16);
    CHECK(grayAt(yPlane, 1, 0) == 235);
    CHECK(grayAt(yPlane, 2, 1) == 16);

    opts.mode = YuvViewMode::PlaneU;
    opts.upsample = ChromaUpsample::Nearest;
    const ImageData uPlane = renderYuvPlaneView(planes, format, opts);
    CHECK(uPlane.width == 4 && uPlane.height == 4);
    CHECK(grayAt(uPlane, 0, 0) == 128);
    CHECK(grayAt(uPlane, 1, 0) == 128);
    CHECK(grayAt(uPlane, 0, 1) == 128);
    CHECK(grayAt(uPlane, 1, 1) == 128);
    CHECK(grayAt(uPlane, 2, 0) == 200);
    CHECK(grayAt(uPlane, 3, 1) == 200);
    CHECK(grayAt(uPlane, 0, 2) == 40);
    CHECK(grayAt(uPlane, 2, 2) == 220);

    opts.mode = YuvViewMode::PlaneV;
    const ImageData vPlane = renderYuvPlaneView(planes, format, opts);
    CHECK(grayAt(vPlane, 0, 0) == 128);
    CHECK(grayAt(vPlane, 1, 1) == 128);
    CHECK(grayAt(vPlane, 2, 0) == 160);
    CHECK(grayAt(vPlane, 0, 3) == 90);

    opts.mode = YuvViewMode::Rgb;
    const ImageData rgb = renderYuvPlaneView(planes, format, opts);
    CHECK(!rgb.isNull());
    CHECK(rgb.format == PixelFormat::RGB24);
    CHECK(rgb.width == 4 && rgb.height == 4);
    CHECK(rgb.buffer->size() == 4u * 4u * 3u);
    CHECK(!sameRgb(rgb, 0, 0, 1, 0));

    opts.mode = YuvViewMode::ChromaUV;
    const ImageData chroma = renderYuvPlaneView(planes, format, opts);
    CHECK(chroma.format == PixelFormat::RGB24);
    CHECK(chroma.width == 4 && chroma.height == 4);
    CHECK(sameRgb(chroma, 0, 0, 1, 0));
    CHECK(sameRgb(chroma, 0, 0, 1, 1));
    CHECK(!sameRgb(chroma, 0, 0, 2, 0));
    int cr = 0;
    int cg = 0;
    int cb = 0;
    int rr = 0;
    int rg = 0;
    int rb = 0;
    rgbAt(chroma, 0, 0, cr, cg, cb);
    rgbAt(rgb, 0, 0, rr, rg, rb);
    CHECK(cr != rr || cg != rg || cb != rb);

    opts.mode = YuvViewMode::SplitYuv;
    const ImageData split = renderYuvPlaneView(planes, format, opts);
    CHECK(split.format == PixelFormat::RGB24);
    CHECK(split.width == 4 && split.height == 4);
    int r = 0;
    int g = 0;
    int b = 0;
    rgbAt(split, 2, 0, r, g, b);
    CHECK(r == 16 && g == 16 && b == 16);
    rgbAt(split, 3, 0, r, g, b);
    CHECK(r == 16 && g == 16 && b == 16);
    rgbAt(split, 0, 2, r, g, b);
    CHECK(r == 128 && g == 128 && b == 128);
    rgbAt(split, 1, 2, r, g, b);
    CHECK(r == 200 && g == 200 && b == 200);
    rgbAt(split, 2, 2, r, g, b);
    CHECK(r == 128 && g == 128 && b == 128);
}

static void test422And444()
{
    const Format y422 = makeFormat("yuv422p", 4, 2);
    YuvPlanes p422 = makePlanes(y422);
    CHECK(p422.chromaWidth == 2 && p422.chromaHeight == 2);
    p422.u[0] = 11;
    p422.u[1] = 22;
    p422.u[2] = 33;
    p422.u[3] = 44;
    YuvPlaneRenderOptions opts;
    opts.mode = YuvViewMode::PlaneU;
    const ImageData u422 = renderYuvPlaneView(p422, y422, opts);
    CHECK(u422.width == 4 && u422.height == 2);
    CHECK(grayAt(u422, 0, 0) == 11);
    CHECK(grayAt(u422, 1, 0) == 11);
    CHECK(grayAt(u422, 2, 0) == 22);
    CHECK(grayAt(u422, 0, 1) == 33);
    CHECK(grayAt(u422, 0, 0) != grayAt(u422, 0, 1));

    const Format y444 = makeFormat("yuv444p", 2, 2);
    YuvPlanes p444 = makePlanes(y444);
    CHECK(p444.chromaWidth == 2 && p444.chromaHeight == 2);
    p444.u[0] = 10;
    p444.u[1] = 20;
    p444.u[2] = 30;
    p444.u[3] = 40;
    const ImageData u444 = renderYuvPlaneView(p444, y444, opts);
    CHECK(u444.width == 2 && u444.height == 2);
    CHECK(grayAt(u444, 0, 0) == 10);
    CHECK(grayAt(u444, 1, 0) == 20);
    CHECK(grayAt(u444, 0, 1) == 30);
    CHECK(grayAt(u444, 1, 1) == 40);

    YuvPlanes empty;
    CHECK(renderYuvPlaneView(empty, y444, opts).isNull());
}

int main()
{
    test420();
    test422And444();
    if (g_failures != 0)
    {
        std::printf("%d failed\n", g_failures);
        return 1;
    }
    std::printf("ok\n");
    return 0;
}
// NOLINTEND
