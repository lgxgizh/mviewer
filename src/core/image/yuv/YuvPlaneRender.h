#pragma once

#include "core/image/ImageBuffer.h"
#include "core/image/yuv/YuvFormat.h"
#include "core/image/yuv/YuvToRgb.h"
#include "core/image/yuv/YuvUnpack.h"

#include <cstdint>

// Native Y/U/V inspect views. Reads YuvPlanes directly (never reconstructs
// planes from 8-bit RGB). Qt-free. Never throws. Empty ImageData on failure.
//
// Rgb uses renderYuvImage with ChromaUpsample::Bilinear, ignoring opts.upsample,
// so the inspect default of Nearest does not change ordinary RGB.
// PlaneY / PlaneU / PlaneV / ChromaUV / SplitYuv use opts.upsample (default
// Nearest) so 4:2:0 block edges stay visible.
// PlaneY/U/V are Grayscale8 unless falseColorChroma is set (then RGB24).
// U false colour is blue (high) to yellow (low). V is red (high) to green (low).
// Neutral chroma is 128 at 8-bit (right-shift of a deeper code).
// ChromaUV sets Y to 128 << (bitDepth - 8) for bitDepth >= 8 (half code for
// shallower depths) and converts the real U/V. S400 has no chroma: PlaneU and
// PlaneV are flat 128, and ChromaUV is the gray RGB of that mid luma.
// SplitYuv is RGB24, W x H: TL RGB, TR Y, BL U, BR V. Each quadrant is W/2 x H/2
// nearest. An odd leftover column or row stays 0.
// maxEdge > 0 scales the longest edge. Rgb uses renderYuvImage's scaler; the
// other modes nearest-scale the inspect image.

namespace mviewer::core::yuv
{

enum class YuvViewMode : std::uint8_t
{
    Rgb = 0,
    PlaneY,
    PlaneU,
    PlaneV,
    ChromaUV,
    SplitYuv
};

struct YuvPlaneRenderOptions
{
    YuvViewMode mode = YuvViewMode::Rgb;
    bool falseColorChroma = false;
    ChromaUpsample upsample = ChromaUpsample::Nearest;
};

ImageData renderYuvPlaneView(const YuvPlanes &planes, const Format &f,
                             const YuvPlaneRenderOptions &opts, int maxEdge = 0);

} // namespace mviewer::core::yuv
