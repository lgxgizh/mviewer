#include "core/analysis/RawInspectRender.h"

#include "core/image/rawplain/PlainRawFile.h"

namespace mviewer
{
namespace
{

using mviewer::core::rawplain::RawInspectOptions;
using mviewer::core::rawplain::RawViewMode;
using mviewer::core::yuv::YuvPlaneRenderOptions;
using mviewer::core::yuv::YuvViewMode;

CachedInspectImage finishInspect(int sourceW, int sourceH, ImageData image)
{
    CachedInspectImage out;
    out.sourceW = sourceW;
    out.sourceH = sourceH;
    out.ready = inspectRasterKeepsView(sourceW, sourceH, image.width, image.height);
    if (out.ready)
        out.image = std::move(image);
    return out;
}

CachedInspectImage renderCachedRaw(const std::string &path, const RawInspectOptions &raw)
{
    try
    {
        RawInspectOptions opts = raw;
        opts.keepFullCanvas = true;
        const auto frame = mviewer::core::rawplain::cachedPlainRawFrame(
            path, mviewer::core::rawplain::SampleRead::CachedOrAsync);
        if (!frame.valid)
        {
            CachedInspectImage miss;
            miss.cacheMiss = true;
            return miss;
        }
        return finishInspect(
            frame.params.width, frame.params.height,
            mviewer::core::rawplain::renderPlainRawInspect(frame.params, frame.samples, opts, 0));
    }
    catch (...)
    {
        return {};
    }
}

CachedInspectImage renderCachedYuv(const std::string &path, std::int64_t frameIndex,
                                   const YuvPlaneRenderOptions &yuv)
{
    try
    {
        const auto frame = mviewer::core::yuv::cachedYuvFrame(
            path, frameIndex, mviewer::core::yuv::SampleRead::CachedOrAsync);
        if (!frame.valid)
        {
            CachedInspectImage miss;
            miss.cacheMiss = true;
            return miss;
        }
        return finishInspect(
            frame.planes.width, frame.planes.height,
            mviewer::core::yuv::renderYuvPlaneView(frame.planes, frame.format, yuv, 0));
    }
    catch (...)
    {
        return {};
    }
}

} // namespace

bool inspectModeIsDefault(PixelGridInspectKind kind, const RawInspectOptions &raw,
                          const YuvPlaneRenderOptions &yuv) noexcept
{
    if (kind == PixelGridInspectKind::PlainRaw)
        return raw.mode == RawViewMode::DemosaicRgb;
    if (kind == PixelGridInspectKind::Yuv)
        return yuv.mode == YuvViewMode::Rgb;
    return true;
}

CachedInspectImage renderCachedInspect(const std::string &path, std::int64_t frameIndex,
                                       const RawInspectOptions &raw,
                                       const YuvPlaneRenderOptions &yuv)
{
    try
    {
        const PixelGridInspectKind kind = pixelGridInspectKind(path);
        if (kind == PixelGridInspectKind::None || inspectModeIsDefault(kind, raw, yuv))
            return {};
        if (kind == PixelGridInspectKind::PlainRaw)
            return renderCachedRaw(path, raw);
        return renderCachedYuv(path, frameIndex, yuv);
    }
    catch (...)
    {
        return {};
    }
}

InspectRoiSample inspectRoiFromCache(const std::string &path, std::int64_t frameIndex, int roiX,
                                     int roiY, int roiW, int roiH)
{
    InspectRoiSample out;
    try
    {
        out.kind = pixelGridInspectKind(path);
        if (out.kind == PixelGridInspectKind::None)
            return out;
        out.handled = true;
        if (out.kind == PixelGridInspectKind::PlainRaw)
        {
            const auto frame = mviewer::core::rawplain::cachedPlainRawFrame(
                path, mviewer::core::rawplain::SampleRead::CachedOrAsync);
            if (!frame.valid)
            {
                out.cacheMiss = true;
                return out;
            }
            out.raw = mviewer::core::rawplain::computeBayerQuadStats(frame.params, frame.samples,
                                                                     roiX, roiY, roiW, roiH);
            out.ready = out.raw.valid;
            return out;
        }
        const auto frame = mviewer::core::yuv::cachedYuvFrame(
            path, frameIndex, mviewer::core::yuv::SampleRead::CachedOrAsync);
        if (!frame.valid)
        {
            out.cacheMiss = true;
            return out;
        }
        out.yuv = mviewer::core::yuv::computeYuvRoiStats(frame.planes, frame.format, roiX, roiY,
                                                         roiW, roiH);
        out.ready = out.yuv.valid;
        return out;
    }
    catch (...)
    {
        return {};
    }
}

PaneInspectDecision decidePaneInspect(PixelGridInspectKind kind, const RawInspectOptions &raw,
                                      const YuvPlaneRenderOptions &yuv)
{
    PaneInspectDecision out;
    if (kind == PixelGridInspectKind::PlainRaw)
    {
        out.touchPixelValues = true;
        out.raw = raw;
        out.raw.keepFullCanvas = true;
        out.replaceRaster = raw.mode != RawViewMode::DemosaicRgb;
        return out;
    }
    if (kind == PixelGridInspectKind::Yuv)
    {
        out.touchPixelValues = true;
        out.yuv = yuv;
        out.replaceRaster = yuv.mode != YuvViewMode::Rgb;
        return out;
    }
    return out;
}

} // namespace mviewer
