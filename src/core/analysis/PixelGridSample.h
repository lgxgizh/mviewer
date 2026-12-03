#pragma once

#include "core/analysis/PixelGrid.h"
#include "core/image/rawplain/PlainRawInspect.h"
#include "core/image/yuv/YuvSampleProbe.h"

#include <cstdint>
#include <functional>
#include <string>

// Which probe a pixel-grid paint may call. JPEG/PNG and every other path are
// None: the fetch helpers below do not open a RAW or YUV payload.

namespace mviewer
{

enum class PixelGridInspectKind : std::uint8_t
{
    None = 0,
    PlainRaw,
    Yuv
};

PixelGridInspectKind pixelGridInspectKind(const std::string &path);

struct PixelGridFetchedPatch
{
    PixelGridInspectKind kind = PixelGridInspectKind::None;
    mviewer::core::rawplain::RawSamplePatch raw;
    mviewer::core::yuv::YuvSamplePatch yuv;
};

using PixelGridRawFetch =
    std::function<mviewer::core::rawplain::RawSamplePatch(const std::string &, int, int, int, int)>;
using PixelGridYuvFetch = std::function<mviewer::core::yuv::YuvSamplePatch(
    const std::string &, std::int64_t, int, int, int, int)>;

// Calls rawFetch or yuvFetch only when pixelGridInspectKind says so. An empty
// function is skipped. JPEG/PNG therefore makes zero probe calls.
PixelGridFetchedPatch fetchPixelGridPatchWith(const std::string &path, std::int64_t frameIndex,
                                              int x, int y, int width, int height,
                                              const PixelGridRawFetch &rawFetch,
                                              const PixelGridYuvFetch &yuvFetch);

// Production fetch. Both probes use SampleRead::CachedOrAsync. A miss leaves
// the patch invalid and does not read the payload on this thread.
PixelGridFetchedPatch fetchPixelGridPatch(const std::string &path, std::int64_t frameIndex, int x,
                                          int y, int width, int height);

} // namespace mviewer
