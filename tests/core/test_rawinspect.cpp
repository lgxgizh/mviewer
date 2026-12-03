// NOLINTBEGIN
// Phase 4 inspect helpers: shortcuts, pane sync, full-canvas size, CachedOrAsync.

#include "core/analysis/RawInspectKeys.h"
#include "core/analysis/RawInspectRender.h"
#include "core/image/rawplain/PlainRawFile.h"
#include "core/image/rawplain/PlainRawInspect.h"
#include "core/image/yuv/YuvSampleProbe.h"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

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

using mviewer::InspectActionKind;
using mviewer::InspectKey;
using mviewer::InspectMods;
using mviewer::mapInspectShortcut;
using mviewer::PixelGridInspectKind;
using mviewer::core::rawplain::Cfa;
using mviewer::core::rawplain::Packing;
using mviewer::core::rawplain::Params;
using mviewer::core::rawplain::plainRawParamKey;
using mviewer::core::rawplain::PlainRawParamStore;
using mviewer::core::rawplain::RawInspectOptions;
using mviewer::core::rawplain::RawViewMode;
using mviewer::core::rawplain::renderPlainRawInspect;
using mviewer::core::rawplain::WhiteBalance;
using mviewer::core::yuv::YuvPlaneRenderOptions;
using mviewer::core::yuv::YuvSampleProbe;
using mviewer::core::yuv::YuvViewMode;

InspectKey digitKey(int index)
{
    return static_cast<InspectKey>(static_cast<int>(InspectKey::Digit0) + index);
}

void testShortcuts()
{
    const RawViewMode rawModes[] = {RawViewMode::DemosaicRgb, RawViewMode::RawMosaicGray,
                                    RawViewMode::PlaneR,      RawViewMode::PlaneGr,
                                    RawViewMode::PlaneGb,     RawViewMode::PlaneB,
                                    RawViewMode::GrGbDiff,    RawViewMode::SplitQuad};
    for (int i = 0; i < 8; ++i)
    {
        const auto action =
            mapInspectShortcut(PixelGridInspectKind::PlainRaw, digitKey(i), InspectMods::Alt);
        CHECK(action.kind == InspectActionKind::SetRawMode);
        CHECK(action.rawMode == rawModes[i]);
    }
    const YuvViewMode yuvModes[] = {YuvViewMode::Rgb,      YuvViewMode::PlaneY,
                                    YuvViewMode::PlaneU,   YuvViewMode::PlaneV,
                                    YuvViewMode::ChromaUV, YuvViewMode::SplitYuv};
    for (int i = 0; i < 6; ++i)
    {
        const auto action =
            mapInspectShortcut(PixelGridInspectKind::Yuv, digitKey(i), InspectMods::Alt);
        CHECK(action.kind == InspectActionKind::SetYuvMode);
        CHECK(action.yuvMode == yuvModes[i]);
    }
    CHECK(
        mapInspectShortcut(PixelGridInspectKind::Yuv, InspectKey::Digit6, InspectMods::Alt).kind ==
        InspectActionKind::None);
    CHECK(
        mapInspectShortcut(PixelGridInspectKind::Yuv, InspectKey::Digit7, InspectMods::Alt).kind ==
        InspectActionKind::None);

    const auto toggle =
        mapInspectShortcut(PixelGridInspectKind::PlainRaw, InspectKey::V, InspectMods::None);
    CHECK(toggle.kind == InspectActionKind::TogglePixelValues);
    CHECK(mapInspectShortcut(PixelGridInspectKind::Yuv, InspectKey::V, InspectMods::None).kind ==
          InspectActionKind::TogglePixelValues);
    CHECK(mapInspectShortcut(PixelGridInspectKind::None, InspectKey::V, InspectMods::None).kind ==
          InspectActionKind::None);

    CHECK(mapInspectShortcut(PixelGridInspectKind::PlainRaw, InspectKey::Digit2, InspectMods::Shift)
              .kind == InspectActionKind::None);
    CHECK(mapInspectShortcut(PixelGridInspectKind::PlainRaw, InspectKey::Digit0, InspectMods::None)
              .kind == InspectActionKind::None);
    CHECK(mapInspectShortcut(PixelGridInspectKind::Yuv, InspectKey::V, InspectMods::CtrlAlt).kind ==
          InspectActionKind::None);
    CHECK(
        mapInspectShortcut(PixelGridInspectKind::PlainRaw, InspectKey::V, InspectMods::Ctrl).kind ==
        InspectActionKind::None);
    CHECK(
        mapInspectShortcut(PixelGridInspectKind::PlainRaw, InspectKey::V, InspectMods::Alt).kind ==
        InspectActionKind::None);
}

void testPaneSync()
{
    RawInspectOptions raw;
    raw.mode = RawViewMode::GrGbDiff;
    raw.keepFullCanvas = false;
    raw.subtractBlackLevel = false;
    YuvPlaneRenderOptions yuv;
    yuv.mode = YuvViewMode::ChromaUV;
    yuv.falseColorChroma = true;

    const auto jpeg = mviewer::decidePaneInspect(PixelGridInspectKind::None, raw, yuv);
    CHECK(!jpeg.replaceRaster);
    CHECK(!jpeg.touchPixelValues);
    CHECK(jpeg.raw.mode == RawViewMode::DemosaicRgb);
    CHECK(jpeg.yuv.mode == YuvViewMode::Rgb);

    const auto rawA = mviewer::decidePaneInspect(PixelGridInspectKind::PlainRaw, raw, yuv);
    const auto rawB = mviewer::decidePaneInspect(PixelGridInspectKind::PlainRaw, raw, yuv);
    CHECK(rawA.replaceRaster && rawB.replaceRaster);
    CHECK(rawA.touchPixelValues && rawB.touchPixelValues);
    CHECK(rawA.raw.mode == RawViewMode::GrGbDiff && rawB.raw.mode == rawA.raw.mode);
    CHECK(rawA.raw.keepFullCanvas && rawB.raw.keepFullCanvas);
    CHECK(!rawA.raw.subtractBlackLevel && !rawB.raw.subtractBlackLevel);

    const auto yuvA = mviewer::decidePaneInspect(PixelGridInspectKind::Yuv, raw, yuv);
    const auto yuvB = mviewer::decidePaneInspect(PixelGridInspectKind::Yuv, raw, yuv);
    CHECK(yuvA.replaceRaster && yuvB.replaceRaster);
    CHECK(yuvA.yuv.mode == YuvViewMode::ChromaUV && yuvB.yuv.mode == yuvA.yuv.mode);
    CHECK(yuvA.yuv.falseColorChroma && yuvB.yuv.falseColorChroma);
    CHECK(yuvA.touchPixelValues && yuvB.touchPixelValues);

    raw.mode = RawViewMode::DemosaicRgb;
    const auto rawDefault = mviewer::decidePaneInspect(PixelGridInspectKind::PlainRaw, raw, yuv);
    CHECK(!rawDefault.replaceRaster);
    CHECK(rawDefault.touchPixelValues);
    yuv.mode = YuvViewMode::Rgb;
    const auto yuvDefault = mviewer::decidePaneInspect(PixelGridInspectKind::Yuv, raw, yuv);
    CHECK(!yuvDefault.replaceRaster);
    CHECK(yuvDefault.touchPixelValues);
}

void testKeepFullCanvasGeometry()
{
    Params params;
    params.width = 4;
    params.height = 4;
    params.bitDepth = 10;
    params.packing = Packing::Lsb16;
    params.cfa = Cfa::RGGB;
    params.blackLevel = 0;
    params.whiteLevel = 1023;
    params.wb = WhiteBalance::None;
    params.srgbGamma = false;
    params.gain = 1.0;
    const std::vector<std::uint16_t> samples(16, 100);
    RawInspectOptions opts;
    opts.keepFullCanvas = true;
    opts.mode = RawViewMode::PlaneR;
    const auto red = renderPlainRawInspect(params, samples, opts);
    CHECK(mviewer::inspectRasterKeepsView(4, 4, red.width, red.height));
    opts.mode = RawViewMode::GrGbDiff;
    const auto diff = renderPlainRawInspect(params, samples, opts);
    CHECK(mviewer::inspectRasterKeepsView(4, 4, diff.width, diff.height));
    opts.mode = RawViewMode::SplitQuad;
    const auto split = renderPlainRawInspect(params, samples, opts);
    CHECK(mviewer::inspectRasterKeepsView(4, 4, split.width, split.height));
    opts.mode = RawViewMode::PlaneR;
    opts.keepFullCanvas = false;
    const auto half = renderPlainRawInspect(params, samples, opts);
    CHECK(half.width == 2 && half.height == 2);
    CHECK(!mviewer::inspectRasterKeepsView(4, 4, half.width, half.height));
}

void writeBytes(const std::filesystem::path &path, const std::vector<std::uint8_t> &bytes)
{
    std::ofstream out(path, std::ios::binary);
    out.write(reinterpret_cast<const char *>(bytes.data()),
              static_cast<std::streamsize>(bytes.size()));
}

std::vector<std::uint8_t> packLsb16(int w, int h)
{
    std::vector<std::uint8_t> bytes(static_cast<std::size_t>(w) * static_cast<std::size_t>(h) * 2U);
    for (int i = 0; i < w * h; ++i)
    {
        const auto value = static_cast<std::uint16_t>(100 + (i & 15));
        const std::size_t at = static_cast<std::size_t>(i) * 2U;
        bytes[at] = static_cast<std::uint8_t>(value & 0xFFU);
        bytes[at + 1] = static_cast<std::uint8_t>((value >> 8) & 0xFFU);
    }
    return bytes;
}

void armRawOverride(const std::string &path)
{
    Params params;
    params.width = 64;
    params.height = 32;
    params.bitDepth = 10;
    params.packing = Packing::Lsb16;
    params.cfa = Cfa::RGGB;
    params.whiteLevel = 0;
    params.blackLevel = 0;
    PlainRawParamStore::instance().setOverride(plainRawParamKey(path), params);
}

void testNoPayloadOnCaller(const std::filesystem::path &dir)
{
    const auto rawFile = dir / "inspect_64x32.raw";
    writeBytes(rawFile, packLsb16(64, 32));
    const std::string rawPath = rawFile.string();
    armRawOverride(rawPath);

    const auto yuvDir = dir / "04x02";
    std::filesystem::create_directories(yuvDir);
    const auto yuvFile = yuvDir / "inspect_4x2_yuv420p.yuv";
    std::vector<std::uint8_t> frame(12, 40);
    frame[8] = 80;
    frame[9] = 80;
    frame[10] = 90;
    frame[11] = 90;
    writeBytes(yuvFile, frame);
    const std::string yuvPath = yuvFile.string();
    YuvSampleProbe::instance().clear();

    std::atomic<int> callerOpens{0};
    std::atomic<int> opens{0};
    std::mutex gate;
    std::condition_variable cv;
    bool release = false;
    const auto caller = std::this_thread::get_id();
    const auto holdOpen = [&]()
    {
        if (std::this_thread::get_id() == caller)
            callerOpens.fetch_add(1);
        opens.fetch_add(1);
        std::unique_lock<std::mutex> lock(gate);
        cv.wait_for(lock, std::chrono::seconds(8), [&]() { return release; });
    };
    mviewer::core::rawplain::setPlainRawSampleOpenHook(holdOpen);
    YuvSampleProbe::instance().setOpenHook(holdOpen);

    RawInspectOptions raw;
    raw.mode = RawViewMode::PlaneR;
    raw.keepFullCanvas = false;
    YuvPlaneRenderOptions yuv;
    yuv.mode = YuvViewMode::ChromaUV;

    const auto jpeg = mviewer::renderCachedInspect("photo.jpg", 0, raw, yuv);
    CHECK(!jpeg.ready && !jpeg.cacheMiss);
    const auto pngRoi = mviewer::inspectRoiFromCache("photo.png", 0, 0, 0, 4, 4);
    CHECK(!pngRoi.handled && !pngRoi.cacheMiss);
    const auto rawDefaultOpts = RawInspectOptions{};
    const auto yuvDefaultOpts = YuvPlaneRenderOptions{};
    const auto rawDefault =
        mviewer::renderCachedInspect(rawPath, 0, rawDefaultOpts, yuvDefaultOpts);
    const auto yuvDefault =
        mviewer::renderCachedInspect(yuvPath, 0, rawDefaultOpts, yuvDefaultOpts);
    CHECK(!rawDefault.ready && !rawDefault.cacheMiss);
    CHECK(!yuvDefault.ready && !yuvDefault.cacheMiss);
    CHECK(callerOpens.load() == 0);

    const auto rawMiss = mviewer::renderCachedInspect(rawPath, 0, raw, yuvDefaultOpts);
    const auto yuvMiss = mviewer::renderCachedInspect(yuvPath, 0, rawDefaultOpts, yuv);
    const auto roiMiss = mviewer::inspectRoiFromCache(rawPath, 0, 0, 0, 8, 8);
    CHECK(rawMiss.cacheMiss && !rawMiss.ready);
    CHECK(yuvMiss.cacheMiss && !yuvMiss.ready);
    CHECK(roiMiss.handled && roiMiss.cacheMiss && !roiMiss.ready);
    const auto rawAgain = mviewer::renderCachedInspect(rawPath, 0, raw, yuvDefaultOpts);
    CHECK(rawAgain.cacheMiss && !rawAgain.ready);
    CHECK(callerOpens.load() == 0);

    {
        std::lock_guard<std::mutex> lock(gate);
        release = true;
    }
    cv.notify_all();
    CHECK(mviewer::core::rawplain::waitForPlainRawSampleFills(5000));
    CHECK(YuvSampleProbe::instance().waitForFills(5000));
    CHECK(callerOpens.load() == 0);
    CHECK(opens.load() >= 1);

    const auto rawHit = mviewer::renderCachedInspect(rawPath, 0, raw, yuvDefaultOpts);
    CHECK(rawHit.ready);
    CHECK(mviewer::inspectRasterKeepsView(rawHit.sourceW, rawHit.sourceH, rawHit.image.width,
                                          rawHit.image.height));
    CHECK(rawHit.image.width == 64 && rawHit.image.height == 32);
    const auto yuvHit = mviewer::renderCachedInspect(yuvPath, 0, rawDefaultOpts, yuv);
    CHECK(yuvHit.ready);
    CHECK(mviewer::inspectRasterKeepsView(yuvHit.sourceW, yuvHit.sourceH, yuvHit.image.width,
                                          yuvHit.image.height));
    CHECK(yuvHit.image.width == 4 && yuvHit.image.height == 2);
    const auto roiHit = mviewer::inspectRoiFromCache(yuvPath, 0, 0, 0, 4, 2);
    CHECK(roiHit.handled && roiHit.ready && !roiHit.cacheMiss);
    CHECK(roiHit.yuv.valid);
    CHECK(callerOpens.load() == 0);

    mviewer::core::rawplain::setPlainRawSampleOpenHook({});
    YuvSampleProbe::instance().setOpenHook({});
    PlainRawParamStore::instance().clearAll();
    YuvSampleProbe::instance().clear();
}

int main()
{
    testShortcuts();
    testPaneSync();
    testKeepFullCanvasGeometry();
    const auto root = std::filesystem::temp_directory_path() /
                      ("mviewer-rawinspect-" +
                       std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    std::filesystem::create_directories(root);
    testNoPayloadOnCaller(root);
    std::error_code ec;
    std::filesystem::remove_all(root, ec);
    if (g_failures != 0)
    {
        std::printf("%d failed\n", g_failures);
        return 1;
    }
    std::printf("ok\n");
    return 0;
}
// NOLINTEND
