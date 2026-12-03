#pragma once

#include "core/image/yuv/YuvFormat.h"
#include "core/image/yuv/YuvUnpack.h"

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

// Raw Y/U/V code-value probe. Four unpacked frames, most recently used first,
// keyed by path + frameIndex + suffix + revision + file size.

namespace mviewer::core::yuv
{

// Same contract as mviewer::core::rawplain::SampleRead. Defined here so this
// header does not include the plain-RAW file API.
// Blocking reads the payload on a cache miss. CachedOrAsync returns an empty
// result on a miss and fills one frame on the Analysis pool. A key has at most
// one in-flight fill.
enum class SampleRead : std::uint8_t
{
    Blocking = 0,
    CachedOrAsync = 1
};

struct YuvSample
{
    bool valid = false;
    int x = 0;
    int y = 0;
    int64_t frameIndex = 0;
    int bitDepth = 8;
    bool hasChroma = false;
    int chromaX = 0;
    int chromaY = 0;
    uint16_t luma = 0;
    uint16_t cb = 0;
    uint16_t cr = 0;
};

// valid=false when x/y are outside the luma plane or the required planes are empty.
YuvSample sampleYuvPlanes(const YuvPlanes &planes, const Format &f, int x, int y);

// "Y=235 U=128 V=128 (8-bit, chroma 3,2)"; gray: "Y=235 (8-bit)"; invalid: "".
std::string formatYuvSample(const YuvSample &s);

// value / (2^bitDepth - 1). Returns 0 when bitDepth is outside 1..16.
double normalizedSample(uint16_t value, int bitDepth);

// Native-bitDepth Y / Cb / Cr over a rectangle. stdDev is population (N), 0 when
// the channel has no samples. Limited-range shares use 8-bit luma 16..235 and
// chroma 16..240, shifted left by (bitDepth - 8) when bitDepth >= 8. Shallower
// depths scale those codes by ((1 << bitDepth) - 1) / 255. A sample is outside
// when it is strictly below the low code or strictly above the high code.
// lumaLimitedOutOfRange is the fraction of luma samples in the ROI.
// chromaLimitedOutOfRange pools Cb and Cr. Each chroma sample is counted once
// when its subsampled block intersects the ROI (not once per luma pixel).
// S400 leaves the chroma fields at 0. w <= 0 or h <= 0 selects the full frame.
struct YuvRoiStats
{
    bool valid = false;
    int bitDepth = 8;
    double yMean = 0;
    double yStdDev = 0;
    uint16_t yMin = 0;
    uint16_t yMax = 0;
    double cbMean = 0;
    double cbStdDev = 0;
    uint16_t cbMin = 0;
    uint16_t cbMax = 0;
    double crMean = 0;
    double crStdDev = 0;
    uint16_t crMin = 0;
    uint16_t crMax = 0;
    double lumaLimitedOutOfRange = 0;
    double chromaLimitedOutOfRange = 0;
};

// y, and cb/cr when hasChroma, are width * height row-major. Cb/Cr repeat the
// nearest chroma sample that covers each luma pixel (same mapping as
// sampleYuvPlanes). When hasChroma is false, cb and cr are empty.
struct YuvSamplePatch
{
    bool valid = false;
    int x0 = 0;
    int y0 = 0;
    int width = 0;
    int height = 0;
    int bitDepth = 8;
    Subsampling subsampling = Subsampling::S420;
    bool hasChroma = true;
    std::vector<uint16_t> y;
    std::vector<uint16_t> cb;
    std::vector<uint16_t> cr;
};

YuvSamplePatch readCachedYuvRect(const YuvPlanes &planes, const Format &f, int x0, int y0, int w,
                                 int h);
YuvRoiStats computeYuvRoiStats(const YuvPlanes &planes, const Format &f, int x0, int y0, int w,
                               int h);

// Cache-backed. CachedOrAsync does not open or read the payload on the caller
// thread: a miss returns valid=false after scheduling one Analysis fill.
YuvSamplePatch readCachedYuvRect(const std::string &path, int64_t frameIndex, int x0, int y0, int w,
                                 int h, SampleRead mode = SampleRead::Blocking);
YuvRoiStats computeYuvRoiStats(const std::string &path, int64_t frameIndex, int x0, int y0, int w,
                               int h, SampleRead mode = SampleRead::Blocking);

// Full unpacked frame from the same four-slot LRU. CachedOrAsync does not read
// the payload on the caller thread: a miss returns valid=false after one fill.
struct CachedYuvFrame
{
    bool valid = false;
    Format format;
    YuvPlanes planes;
};

CachedYuvFrame cachedYuvFrame(const std::string &path, int64_t frameIndex,
                              SampleRead mode = SampleRead::Blocking);

// Thread-safe. The 4-slot LRU covers several sources on screen.
class YuvSampleProbe
{
  public:
    static YuvSampleProbe &instance();

    // Default mode is Blocking, which is what existing callers use.
    YuvSample sample(const std::string &path, int64_t frameIndex, int x, int y,
                     SampleRead mode = SampleRead::Blocking);
    void clear();
    uint64_t readCount() const;

    // Copied and invoked after a background fill inserts a frame. Not called
    // while the probe mutex is held. Delivered with mvcore::postToMainThread
    // (inline on the worker when no dispatcher is installed). Empty clears the
    // primary slot only. clear() and destruction drop a late call via an alive
    // flag. addOnFillDone stacks another listener so a viewer and a test do
    // not replace each other. removeOnFillDone is a no-op for 0.
    void setOnFillDone(std::function<void()> hook);
    std::uint64_t addOnFillDone(std::function<void()> hook);
    void removeOnFillDone(std::uint64_t id);

    // Invoked on the thread that opens the payload, before the read. Empty
    // clears it. Test seam; not used by the UI.
    void setOpenHook(std::function<void()> hook);

    // Blocks until the Analysis pool drains (CachedOrAsync fills run there).
    // False on timeout.
    bool waitForFills(int timeoutMs);

    YuvSampleProbe(const YuvSampleProbe &) = delete;
    YuvSampleProbe &operator=(const YuvSampleProbe &) = delete;

    // Opaque cache. Defined in YuvSampleProbe_cache.cpp. Incomplete here so
    // this header stays free of the LRU and scheduler types.
    struct ProbeState;

  private:
    YuvSampleProbe();
    ~YuvSampleProbe();

    bool copyPlanes(const std::string &path, int64_t frameIndex, SampleRead mode, Format &format,
                    YuvPlanes &planes);

    friend YuvSamplePatch readCachedYuvRect(const std::string &path, int64_t frameIndex, int x0,
                                            int y0, int w, int h, SampleRead mode);
    friend YuvRoiStats computeYuvRoiStats(const std::string &path, int64_t frameIndex, int x0,
                                          int y0, int w, int h, SampleRead mode);
    friend CachedYuvFrame cachedYuvFrame(const std::string &path, int64_t frameIndex,
                                         SampleRead mode);

    std::shared_ptr<ProbeState> m_state;
};

} // namespace mviewer::core::yuv
