#pragma once

#include "core/analysis/PixelGridSample.h"
#include "core/image/yuv/YuvPlaneRender.h"

#include <cstdint>

// Cache-only inspect render and ROI sample. Never writes DiskCache and never
// replaces an ImageRepository RGB entry. CachedOrAsync does not read the
// payload on the caller thread. Qt-free. Never throws.

namespace mviewer
{

struct CachedInspectImage
{
    bool ready = false;
    bool cacheMiss = false;
    ImageData image;
    int sourceW = 0;
    int sourceH = 0;
};

struct InspectRoiSample
{
    bool handled = false;
    bool ready = false;
    bool cacheMiss = false;
    PixelGridInspectKind kind = PixelGridInspectKind::None;
    mviewer::core::rawplain::BayerQuadStats raw;
    mviewer::core::yuv::YuvRoiStats yuv;
};

// What one compare pane should do with the shared inspect options.
// JPEG/PNG: both flags false. A default RAW/YUV mode keeps the LOD
// (replaceRaster false) but still accepts the pixel-value toggle.
struct PaneInspectDecision
{
    bool replaceRaster = false;
    bool touchPixelValues = false;
    mviewer::core::rawplain::RawInspectOptions raw{};
    mviewer::core::yuv::YuvPlaneRenderOptions yuv{};
};

bool inspectModeIsDefault(PixelGridInspectKind kind,
                          const mviewer::core::rawplain::RawInspectOptions &raw,
                          const mviewer::core::yuv::YuvPlaneRenderOptions &yuv) noexcept;

// True when the inspect raster is the same W x H as the source, so zoom, pan,
// and ROI stay on the same coordinates.
inline bool inspectRasterKeepsView(int sourceW, int sourceH, int rasterW, int rasterH) noexcept
{
    return sourceW > 0 && sourceH > 0 && rasterW == sourceW && rasterH == sourceH;
}

// Default DemosaicRgb / Rgb returns ready=false and does not touch the cache.
// Other modes render from cachedPlainRawFrame / cachedYuvFrame with
// keepFullCanvas forced on. A miss sets cacheMiss and leaves image empty.
CachedInspectImage renderCachedInspect(const std::string &path, std::int64_t frameIndex,
                                       const mviewer::core::rawplain::RawInspectOptions &raw,
                                       const mviewer::core::yuv::YuvPlaneRenderOptions &yuv);

// Plain RAW / YUV only. JPEG/PNG returns handled=false and does not probe.
// A cache miss sets cacheMiss and does not read the payload on this thread.
InspectRoiSample inspectRoiFromCache(const std::string &path, std::int64_t frameIndex, int roiX,
                                     int roiY, int roiW, int roiH);

PaneInspectDecision decidePaneInspect(PixelGridInspectKind kind,
                                      const mviewer::core::rawplain::RawInspectOptions &raw,
                                      const mviewer::core::yuv::YuvPlaneRenderOptions &yuv);

} // namespace mviewer
