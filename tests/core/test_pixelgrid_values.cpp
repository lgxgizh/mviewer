// NOLINTBEGIN
// Pixel-grid value lattice, chroma blocks, and CachedOrAsync probe seam.
// Qt-free: no QPainter and no ImageViewer.

#include "core/analysis/PixelGrid.h"
#include "core/analysis/PixelGridSample.h"
#include "core/image/rawplain/PlainRawFile.h"
#include "core/image/rawplain/PlainRawInspect.h"
#include "core/image/yuv/YuvSampleProbe.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <limits>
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

namespace
{

using mviewer::enumeratePixelGrid;
using mviewer::enumeratePixelGridCells;
using mviewer::fetchPixelGridPatch;
using mviewer::fetchPixelGridPatchWith;
using mviewer::formatPixelGridChannelValue;
using mviewer::PixelGridCell;
using mviewer::pixelGridCellPx;
using mviewer::PixelGridChroma;
using mviewer::pixelGridChromaBlockAt;
using mviewer::pixelGridChromaBlockHeight;
using mviewer::pixelGridChromaBlockWidth;
using mviewer::pixelGridChromaHasBorder;
using mviewer::pixelGridChromaUvLabel;
using mviewer::pixelGridCodeToLuma;
using mviewer::pixelGridInspectKind;
using mviewer::PixelGridInspectKind;
using mviewer::pixelGridPhaseLabelVisible;
using mviewer::pixelGridRawSaturated;
using mviewer::pixelGridRawShownCode;
using mviewer::pixelGridSampleWindow;
using mviewer::pixelGridValueInkIsBlack;
using mviewer::pixelGridValuesVisible;

const PixelGridCell *findCell(const std::vector<PixelGridCell> &cells, int x, int y)
{
    for (const PixelGridCell &cell : cells)
    {
        if (cell.srcX == x && cell.srcY == y)
            return &cell;
    }
    return nullptr;
}

bool hasCell(const std::vector<PixelGridCell> &cells, int x, int y)
{
    return findCell(cells, x, y) != nullptr;
}

void checkFullDest(const PixelGridCell &cell, double x, double y, double scale)
{
    CHECK(cell.destX == x);
    CHECK(cell.destY == y);
    CHECK(cell.destW == scale);
    CHECK(cell.destH == scale);
}

void testThresholds()
{
    CHECK(mviewer::kPixelGridMinScale == 8.0);
    CHECK(mviewer::kPixelGridValueMinCellPx == 44.0);
    CHECK(mviewer::kPixelGridPhaseLabelMinCellPx == 64.0);
    CHECK(pixelGridValuesVisible(44.0));
    CHECK(pixelGridValuesVisible(64.0));
    CHECK(pixelGridValuesVisible(80.0));
    CHECK(!pixelGridValuesVisible(43.0));
    CHECK(!pixelGridValuesVisible(8.0));
    CHECK(!pixelGridValuesVisible(0.0));
    CHECK(!pixelGridValuesVisible(std::numeric_limits<double>::quiet_NaN()));
    CHECK(pixelGridPhaseLabelVisible(64.0));
    CHECK(!pixelGridPhaseLabelVisible(63.0));
    CHECK(pixelGridCellPx(440.0, 880.0, 10, 10) == 44.0);
    CHECK(!pixelGridValuesVisible(pixelGridCellPx(430.0, 880.0, 10, 10)));
    CHECK(pixelGridCellPx(0.0, 100.0, 10, 10) == 0.0);

    const auto lines = enumeratePixelGrid(0, 0, 128, 128, 0, 0, 16, 16, 0, 0, 128, 128);
    CHECK(!lines.empty());
    CHECK(!pixelGridValuesVisible(8.0));

    CHECK(!pixelGridValueInkIsBlack(135));
    CHECK(pixelGridValueInkIsBlack(136));
    CHECK(!pixelGridValueInkIsBlack(-1));
    CHECK(!pixelGridValueInkIsBlack(0));
    CHECK(pixelGridValueInkIsBlack(255));

    CHECK(pixelGridCodeToLuma(128, 0, 255) == 128);
    CHECK(pixelGridCodeToLuma(0, 0, 255) == 0);
    CHECK(pixelGridCodeToLuma(255, 0, 255) == 255);
    CHECK(pixelGridCodeToLuma(50, 0, 100) == 128);
    CHECK(pixelGridCodeToLuma(200, 0, 100) == 255);
    CHECK(pixelGridCodeToLuma(-5, 0, 100) == 0);
    CHECK(pixelGridCodeToLuma(10, 10, 10) == 0);
    CHECK(pixelGridCodeToLuma(4, 8, 2) == 0);

    CHECK(pixelGridRawShownCode(100, 16, true) == 84);
    CHECK(pixelGridRawShownCode(10, 16, true) == 0);
    CHECK(pixelGridRawShownCode(10, 16, false) == 10);
    CHECK(pixelGridRawShownCode(16, 16, true) == 0);
    CHECK(pixelGridRawSaturated(1023, 1023));
    CHECK(!pixelGridRawSaturated(1022, 1023));
    CHECK(!pixelGridRawSaturated(10, 0));
    CHECK(pixelGridRawSaturated(1, 1));
}

void testFormatChannelValue()
{
    CHECK(formatPixelGridChannelValue('y', 84) == "y84");
    CHECK(formatPixelGridChannelValue('u', 128) == "u128");
    CHECK(formatPixelGridChannelValue('v', 16) == "v16");
    CHECK(formatPixelGridChannelValue('y', 0) == "y0");
    CHECK(formatPixelGridChannelValue('u', 1023) == "u1023");
    CHECK(formatPixelGridChannelValue('v', 65535) == "v65535");
    const std::string uvLine =
        formatPixelGridChannelValue('u', 128) + "," + formatPixelGridChannelValue('v', 16);
    CHECK(uvLine == "u128,v16");
    CHECK(uvLine.find(' ') == std::string::npos);
}

void testChromaBlocks()
{
    CHECK(pixelGridChromaBlockWidth(PixelGridChroma::S420) == 2);
    CHECK(pixelGridChromaBlockHeight(PixelGridChroma::S420) == 2);
    CHECK(pixelGridChromaHasBorder(PixelGridChroma::S420));
    CHECK(pixelGridChromaUvLabel(PixelGridChroma::S420, 0, 0));
    CHECK(pixelGridChromaUvLabel(PixelGridChroma::S420, 2, 4));
    CHECK(!pixelGridChromaUvLabel(PixelGridChroma::S420, 1, 0));
    CHECK(!pixelGridChromaUvLabel(PixelGridChroma::S420, 0, 1));
    CHECK(!pixelGridChromaUvLabel(PixelGridChroma::S420, 1, 1));
    CHECK(!pixelGridChromaUvLabel(PixelGridChroma::S420, 3, 2));
    CHECK(!pixelGridChromaUvLabel(PixelGridChroma::S420, -1, 0));
    const auto block420 = pixelGridChromaBlockAt(PixelGridChroma::S420, 3, 5);
    CHECK(block420.x == 2 && block420.y == 4);
    CHECK(block420.width == 2 && block420.height == 2);
    CHECK(block420.bordered);

    CHECK(pixelGridChromaBlockWidth(PixelGridChroma::S422) == 2);
    CHECK(pixelGridChromaBlockHeight(PixelGridChroma::S422) == 1);
    CHECK(pixelGridChromaHasBorder(PixelGridChroma::S422));
    CHECK(pixelGridChromaUvLabel(PixelGridChroma::S422, 0, 1));
    CHECK(pixelGridChromaUvLabel(PixelGridChroma::S422, 2, 5));
    CHECK(!pixelGridChromaUvLabel(PixelGridChroma::S422, 1, 0));
    CHECK(!pixelGridChromaUvLabel(PixelGridChroma::S422, 1, 1));
    CHECK(!pixelGridChromaUvLabel(PixelGridChroma::S422, -2, 0));
    const auto block422 = pixelGridChromaBlockAt(PixelGridChroma::S422, 3, 5);
    CHECK(block422.x == 2 && block422.y == 5);
    CHECK(block422.width == 2 && block422.height == 1);
    CHECK(block422.bordered);

    CHECK(!pixelGridChromaHasBorder(PixelGridChroma::S444));
    CHECK(pixelGridChromaBlockWidth(PixelGridChroma::S444) == 1);
    CHECK(pixelGridChromaBlockHeight(PixelGridChroma::S444) == 1);
    CHECK(pixelGridChromaUvLabel(PixelGridChroma::S444, 0, 0));
    CHECK(pixelGridChromaUvLabel(PixelGridChroma::S444, 3, 5));
    CHECK(!pixelGridChromaUvLabel(PixelGridChroma::S444, -1, 0));
    const auto block444 = pixelGridChromaBlockAt(PixelGridChroma::S444, 3, 5);
    CHECK(block444.x == 3 && block444.y == 5);
    CHECK(block444.width == 1 && block444.height == 1);
    CHECK(!block444.bordered);

    CHECK(!pixelGridChromaHasBorder(PixelGridChroma::S400));
    CHECK(!pixelGridChromaUvLabel(PixelGridChroma::S400, 0, 0));
    CHECK(!pixelGridChromaUvLabel(PixelGridChroma::S400, 2, 2));
    const auto block400 = pixelGridChromaBlockAt(PixelGridChroma::S400, 4, 1);
    CHECK(block400.width == 1 && block400.height == 1);
    CHECK(!block400.bordered);
}

void checkWindow(double destW, double destH, int srcX, int srcY, int srcW, int srcH, double visX,
                 double visY, double visW, double visH)
{
    const auto cells =
        enumeratePixelGridCells(0, 0, destW, destH, srcX, srcY, srcW, srcH, visX, visY, visW, visH);
    const auto window =
        pixelGridSampleWindow(0, 0, destW, destH, srcX, srcY, srcW, srcH, visX, visY, visW, visH);
    CHECK(window.valid == !cells.empty());
    if (cells.empty())
        return;
    int minX = cells.front().srcX;
    int minY = cells.front().srcY;
    int maxX = minX;
    int maxY = minY;
    for (const PixelGridCell &cell : cells)
    {
        CHECK(cell.srcX >= srcX && cell.srcY >= srcY);
        CHECK(cell.srcX < srcX + srcW && cell.srcY < srcY + srcH);
        minX = std::min(minX, cell.srcX);
        minY = std::min(minY, cell.srcY);
        maxX = std::max(maxX, cell.srcX);
        maxY = std::max(maxY, cell.srcY);
    }
    CHECK(window.x == minX && window.y == minY);
    CHECK(window.width == maxX - minX + 1);
    CHECK(window.height == maxY - minY + 1);
}

void testClipRect(double scale, int srcX, int srcY, double visX, double visY, double visW,
                  double visH)
{
    const int srcW = 16;
    const int srcH = 16;
    const double dest = scale * static_cast<double>(srcW);
    const auto cells =
        enumeratePixelGridCells(0, 0, dest, dest, srcX, srcY, srcW, srcH, visX, visY, visW, visH);
    CHECK(cells.size() == 4);
    CHECK(hasCell(cells, srcX, srcY));
    CHECK(hasCell(cells, srcX + 1, srcY));
    CHECK(hasCell(cells, srcX, srcY + 1));
    CHECK(hasCell(cells, srcX + 1, srcY + 1));
    CHECK(!hasCell(cells, srcX + 2, srcY));
    CHECK(!hasCell(cells, srcX, srcY + 2));
    const PixelGridCell *origin = findCell(cells, srcX, srcY);
    const PixelGridCell *next = findCell(cells, srcX + 1, srcY);
    CHECK(origin != nullptr && next != nullptr);
    if (origin != nullptr)
        checkFullDest(*origin, 0.0, 0.0, scale);
    if (next != nullptr)
        checkFullDest(*next, scale, 0.0, scale);
    checkWindow(dest, dest, srcX, srcY, srcW, srcH, visX, visY, visW, visH);
    const auto outside =
        enumeratePixelGridCells(0, 0, dest, dest, srcX, srcY, srcW, srcH, dest + 4, 0, 8, 8);
    CHECK(outside.empty());
}

void testClipping()
{
    // Scale 8: visible (4,4,12,10) covers a partial first cell and the next,
    // and stops on the zero-area edge where source x+2 begins.
    testClipRect(8.0, 0, 0, 4, 4, 12, 10);
    testClipRect(8.0, 10, 20, 4, 4, 12, 10);
    testClipRect(44.0, 0, 0, 22, 22, 44, 44);
    testClipRect(44.0, 10, 20, 22, 22, 44, 44);
    testClipRect(64.0, 0, 0, 32, 32, 64, 64);
    testClipRect(64.0, 10, 20, 32, 32, 64, 64);
}

void testHighZoomLayout()
{
    const auto cells =
        enumeratePixelGridCells(0, 0, 16000, 16000, 0, 0, 200, 200, 100, 100, 240, 160);
    CHECK(cells.size() == 12);
    CHECK(cells.front().srcX == 1 && cells.front().srcY == 1);
    for (const PixelGridCell &cell : cells)
    {
        CHECK(cell.destW == 80.0 && cell.destH == 80.0);
        CHECK(cell.srcX >= 0 && cell.srcX < 200);
        CHECK(cell.srcY >= 0 && cell.srcY < 200);
    }

    const auto capped = enumeratePixelGridCells(0, 0, 3520, 3520, 0, 0, 80, 80, 0, 0, 3520, 3520);
    CHECK(capped.size() == 2048);
    CHECK(capped.front().srcX == 0 && capped.front().srcY == 0);
    CHECK(capped.front().destX == 0.0 && capped.front().destW == 44.0);
    CHECK(capped[1].srcX == 1 && capped[1].srcY == 0);
    CHECK(capped[80].srcX == 0 && capped[80].srcY == 1);

    const auto ten = enumeratePixelGridCells(0, 0, 3520, 3520, 0, 0, 80, 80, 0, 0, 3520, 3520, 10);
    CHECK(ten.size() == 10);
    CHECK(ten.back().srcX == 9 && ten.back().srcY == 0);
    CHECK(enumeratePixelGridCells(0, 0, 80, 80, 0, 0, 2, 2, 0, 0, 80, 80, 0).empty());
}

void testProbeKind()
{
    int rawCalls = 0;
    int yuvCalls = 0;
    const auto rawFetch = [&](const std::string &, int, int, int, int)
    {
        ++rawCalls;
        return mviewer::core::rawplain::RawSamplePatch{};
    };
    const auto yuvFetch = [&](const std::string &, std::int64_t, int, int, int, int)
    {
        ++yuvCalls;
        return mviewer::core::yuv::YuvSamplePatch{};
    };
    const char *silent[] = {"photo.jpg", "photo.PNG", "image.jpeg", "plain.png", ""};
    for (const char *path : silent)
    {
        const auto fetched = fetchPixelGridPatchWith(path, 0, 0, 0, 4, 4, rawFetch, yuvFetch);
        CHECK(fetched.kind == PixelGridInspectKind::None);
        CHECK(!fetched.raw.valid && !fetched.yuv.valid);
    }
    CHECK(rawCalls == 0 && yuvCalls == 0);

    const char *rawPaths[] = {"shot.raw", "Shot.RAW", "frame.gray", "frame.GREY"};
    for (const char *path : rawPaths)
    {
        const auto fetched = fetchPixelGridPatchWith(path, 3, 1, 2, 4, 4, rawFetch, yuvFetch);
        CHECK(fetched.kind == PixelGridInspectKind::PlainRaw);
        CHECK(pixelGridInspectKind(path) == PixelGridInspectKind::PlainRaw);
    }
    CHECK(rawCalls == 4 && yuvCalls == 0);

    const char *yuvPaths[] = {"clip.yuv", "clip.Y4M"};
    for (const char *path : yuvPaths)
    {
        const auto fetched = fetchPixelGridPatchWith(path, 1, 0, 0, 2, 2, rawFetch, yuvFetch);
        CHECK(fetched.kind == PixelGridInspectKind::Yuv);
        CHECK(pixelGridInspectKind(path) == PixelGridInspectKind::Yuv);
    }
    CHECK(rawCalls == 4 && yuvCalls == 2);

    const auto skipped = fetchPixelGridPatchWith("shot.raw", 0, 0, 0, 1, 1, {}, {});
    CHECK(skipped.kind == PixelGridInspectKind::PlainRaw);
    CHECK(!skipped.raw.valid);
    CHECK(rawCalls == 4 && yuvCalls == 2);
}

void testJpegDoesNotOpen()
{
    std::atomic<int> rawOpens{0};
    std::atomic<int> yuvOpens{0};
    mviewer::core::rawplain::setPlainRawSampleOpenHook([&]() { rawOpens.fetch_add(1); });
    mviewer::core::yuv::YuvSampleProbe::instance().setOpenHook([&]() { yuvOpens.fetch_add(1); });
    const char *paths[] = {"plain.png", "photo.jpg", "photo.PNG"};
    for (const char *path : paths)
    {
        const auto fetched = fetchPixelGridPatch(path, 0, 0, 0, 8, 8);
        CHECK(fetched.kind == PixelGridInspectKind::None);
        CHECK(!fetched.raw.valid && !fetched.yuv.valid);
    }
    CHECK(rawOpens.load() == 0);
    CHECK(yuvOpens.load() == 0);
    mviewer::core::rawplain::setPlainRawSampleOpenHook({});
    mviewer::core::yuv::YuvSampleProbe::instance().setOpenHook({});
}

void testInMemoryWhiteLevel()
{
    using mviewer::core::rawplain::Cfa;
    using mviewer::core::rawplain::Packing;
    using mviewer::core::rawplain::Params;
    using mviewer::core::rawplain::samplePlainRawRect;
    using mviewer::core::rawplain::WhiteBalance;
    Params params;
    params.width = 2;
    params.height = 2;
    params.bitDepth = 8;
    params.packing = Packing::Bits8;
    params.blackLevel = 0;
    params.whiteLevel = 0;
    params.cfa = Cfa::RGGB;
    params.wb = WhiteBalance::None;
    params.srgbGamma = false;
    params.gain = 1.0;
    const std::vector<std::uint16_t> samples{10, 20, 30, 40};
    const auto full = samplePlainRawRect(params, samples, 0, 0, 2, 2);
    CHECK(full.valid);
    CHECK(full.whiteLevel == 255);
    CHECK(full.bitDepth == 8);
    CHECK(full.blackLevel == 0);
    CHECK(full.values.size() == 4 && full.values[0] == 10);
    params.whiteLevel = 200;
    const auto custom = samplePlainRawRect(params, samples, 0, 0, 2, 2);
    CHECK(custom.valid);
    CHECK(custom.whiteLevel == 200);
    const auto bad = samplePlainRawRect(params, {}, 0, 0, 2, 2);
    CHECK(!bad.valid);
    CHECK(bad.whiteLevel == 0);
}

void writeBytes(const std::filesystem::path &path, const std::vector<std::uint8_t> &bytes)
{
    std::ofstream out(path, std::ios::binary);
    out.write(reinterpret_cast<const char *>(bytes.data()),
              static_cast<std::streamsize>(bytes.size()));
}

std::vector<std::uint8_t> packLsb16(int w, int h, std::uint16_t first)
{
    std::vector<std::uint8_t> bytes(static_cast<std::size_t>(w) * static_cast<std::size_t>(h) * 2U);
    for (int y = 0; y < h; ++y)
    {
        for (int x = 0; x < w; ++x)
        {
            const int index = y * w + x;
            const auto value =
                index == 0 ? first
                           : static_cast<std::uint16_t>(static_cast<unsigned>(index) & 1023U);
            const std::size_t at = static_cast<std::size_t>(index) * 2U;
            bytes[at] = static_cast<std::uint8_t>(value & 0xFFU);
            bytes[at + 1] = static_cast<std::uint8_t>((value >> 8) & 0xFFU);
        }
    }
    return bytes;
}

void armRawOverride(const std::string &path)
{
    using mviewer::core::rawplain::Cfa;
    using mviewer::core::rawplain::Packing;
    using mviewer::core::rawplain::Params;
    using mviewer::core::rawplain::plainRawParamKey;
    using mviewer::core::rawplain::PlainRawParamStore;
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

bool waitForOpens(const std::atomic<int> &opens)
{
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    while (opens.load() == 0 && std::chrono::steady_clock::now() < deadline)
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    return opens.load() > 0;
}

void testRawAsync(const std::filesystem::path &dir)
{
    using mviewer::core::rawplain::PlainRawParamStore;
    using mviewer::core::rawplain::setOnPlainRawSampleFillDone;
    using mviewer::core::rawplain::setPlainRawSampleOpenHook;
    const auto fileA = dir / "async_64x32.raw";
    const auto fileB = dir / "async_b_64x32.raw";
    writeBytes(fileA, packLsb16(64, 32, 7));
    writeBytes(fileB, packLsb16(64, 32, 9));
    const std::string pathA = fileA.string();
    const std::string pathB = fileB.string();
    armRawOverride(pathA);
    armRawOverride(pathB);

    std::mutex gate;
    std::condition_variable cv;
    bool release = false;
    std::atomic<int> opens{0};
    std::atomic<int> callerOpens{0};
    std::atomic<int> primaryFills{0};
    std::atomic<int> extraFills{0};
    const auto caller = std::this_thread::get_id();
    std::uint64_t listener = 0;

    struct Guard
    {
        std::mutex &gate;
        std::condition_variable &cv;
        bool &release;
        std::uint64_t &listener;
        ~Guard()
        {
            {
                std::lock_guard<std::mutex> lock(gate);
                release = true;
            }
            cv.notify_all();
            mviewer::core::rawplain::waitForPlainRawSampleFills(5000);
            mviewer::core::rawplain::removeOnPlainRawSampleFillDone(listener);
            mviewer::core::rawplain::setOnPlainRawSampleFillDone({});
            mviewer::core::rawplain::setPlainRawSampleOpenHook({});
            mviewer::core::rawplain::PlainRawParamStore::instance().clearAll();
        }
    } guard{gate, cv, release, listener};

    setPlainRawSampleOpenHook(
        [&]()
        {
            if (std::this_thread::get_id() == caller)
                callerOpens.fetch_add(1);
            const int n = opens.fetch_add(1) + 1;
            if (n != 1)
                return;
            std::unique_lock<std::mutex> lock(gate);
            cv.wait_for(lock, std::chrono::seconds(8), [&]() { return release; });
        });
    setOnPlainRawSampleFillDone([&]() { primaryFills.fetch_add(1); });
    listener =
        mviewer::core::rawplain::addOnPlainRawSampleFillDone([&]() { extraFills.fetch_add(1); });

    const auto miss = fetchPixelGridPatch(pathA, 0, 0, 0, 2, 2);
    CHECK(miss.kind == PixelGridInspectKind::PlainRaw);
    CHECK(!miss.raw.valid);
    CHECK(waitForOpens(opens));
    CHECK(opens.load() == 1);
    CHECK(callerOpens.load() == 0);

    const auto again = fetchPixelGridPatch(pathA, 0, 1, 0, 2, 2);
    CHECK(!again.raw.valid);
    CHECK(opens.load() == 1);
    CHECK(callerOpens.load() == 0);

    {
        std::lock_guard<std::mutex> lock(gate);
        release = true;
    }
    cv.notify_all();
    CHECK(mviewer::core::rawplain::waitForPlainRawSampleFills(5000));
    CHECK(primaryFills.load() == 1);
    CHECK(extraFills.load() == 1);
    CHECK(opens.load() == 1);

    const auto hit = fetchPixelGridPatch(pathA, 0, 0, 0, 2, 2);
    CHECK(hit.raw.valid);
    CHECK(hit.raw.bitDepth == 10);
    CHECK(hit.raw.whiteLevel == 1023);
    CHECK(hit.raw.values.size() == 4);
    CHECK(hit.raw.values[0] == 7);
    CHECK(hit.raw.values[1] == 1);
    CHECK(hit.raw.values[2] == 64);
    CHECK(opens.load() == 1);
    CHECK(callerOpens.load() == 0);

    mviewer::core::rawplain::removeOnPlainRawSampleFillDone(listener);
    listener = 0;
    setOnPlainRawSampleFillDone({});
    const auto missB = fetchPixelGridPatch(pathB, 0, 0, 0, 1, 1);
    CHECK(!missB.raw.valid);
    CHECK(mviewer::core::rawplain::waitForPlainRawSampleFills(5000));
    CHECK(primaryFills.load() == 1);
    CHECK(extraFills.load() == 1);
    CHECK(opens.load() == 2);
    const auto hitB = fetchPixelGridPatch(pathB, 0, 0, 0, 1, 1);
    CHECK(hitB.raw.valid);
    CHECK(hitB.raw.values.size() == 1 && hitB.raw.values[0] == 9);
    CHECK(hitB.raw.whiteLevel == 1023);
}

std::vector<std::uint8_t> frame420(std::uint8_t y, std::uint8_t u, std::uint8_t v)
{
    std::vector<std::uint8_t> frame(12, y);
    frame[8] = u;
    frame[9] = u;
    frame[10] = v;
    frame[11] = v;
    return frame;
}

void testYuvAsync(const std::filesystem::path &dir)
{
    using mviewer::core::yuv::YuvSampleProbe;
    const auto folder = dir / "04x02";
    std::filesystem::create_directories(folder);
    const auto fileA = folder / "async_4x2_yuv420p.yuv";
    const auto fileB = folder / "async_b_4x2_yuv420p.yuv";
    writeBytes(fileA, frame420(42, 80, 90));
    writeBytes(fileB, frame420(11, 22, 33));
    const std::string pathA = fileA.string();
    const std::string pathB = fileB.string();
    YuvSampleProbe::instance().clear();

    std::mutex gate;
    std::condition_variable cv;
    bool release = false;
    std::atomic<int> opens{0};
    std::atomic<int> callerOpens{0};
    std::atomic<int> primaryFills{0};
    std::atomic<int> extraFills{0};
    const auto caller = std::this_thread::get_id();
    std::uint64_t listener = 0;

    struct Guard
    {
        std::mutex &gate;
        std::condition_variable &cv;
        bool &release;
        std::uint64_t &listener;
        ~Guard()
        {
            {
                std::lock_guard<std::mutex> lock(gate);
                release = true;
            }
            cv.notify_all();
            mviewer::core::yuv::YuvSampleProbe::instance().waitForFills(5000);
            mviewer::core::yuv::YuvSampleProbe::instance().removeOnFillDone(listener);
            mviewer::core::yuv::YuvSampleProbe::instance().setOnFillDone({});
            mviewer::core::yuv::YuvSampleProbe::instance().setOpenHook({});
        }
    } guard{gate, cv, release, listener};

    YuvSampleProbe::instance().setOpenHook(
        [&]()
        {
            if (std::this_thread::get_id() == caller)
                callerOpens.fetch_add(1);
            const int n = opens.fetch_add(1) + 1;
            if (n != 1)
                return;
            std::unique_lock<std::mutex> lock(gate);
            cv.wait_for(lock, std::chrono::seconds(8), [&]() { return release; });
        });
    YuvSampleProbe::instance().setOnFillDone([&]() { primaryFills.fetch_add(1); });
    listener = YuvSampleProbe::instance().addOnFillDone([&]() { extraFills.fetch_add(1); });

    const auto miss = fetchPixelGridPatch(pathA, 0, 0, 0, 4, 2);
    CHECK(miss.kind == PixelGridInspectKind::Yuv);
    CHECK(!miss.yuv.valid);
    CHECK(waitForOpens(opens));
    CHECK(opens.load() == 1);
    CHECK(callerOpens.load() == 0);

    const auto again = fetchPixelGridPatch(pathA, 0, 0, 0, 2, 2);
    CHECK(!again.yuv.valid);
    CHECK(opens.load() == 1);
    CHECK(callerOpens.load() == 0);

    {
        std::lock_guard<std::mutex> lock(gate);
        release = true;
    }
    cv.notify_all();
    CHECK(YuvSampleProbe::instance().waitForFills(5000));
    CHECK(primaryFills.load() == 1);
    CHECK(extraFills.load() == 1);
    CHECK(opens.load() == 1);

    const auto hit = fetchPixelGridPatch(pathA, 0, 0, 0, 4, 2);
    CHECK(hit.yuv.valid);
    CHECK(hit.yuv.width == 4 && hit.yuv.height == 2);
    CHECK(hit.yuv.y.size() == 8 && hit.yuv.y[0] == 42);
    CHECK(hit.yuv.cb.size() == 8 && hit.yuv.cb[0] == 80);
    CHECK(hit.yuv.cr.size() == 8 && hit.yuv.cr[0] == 90);
    CHECK(hit.yuv.bitDepth == 8);
    CHECK(opens.load() == 1);
    CHECK(callerOpens.load() == 0);

    YuvSampleProbe::instance().removeOnFillDone(listener);
    listener = 0;
    YuvSampleProbe::instance().setOnFillDone({});
    const auto missB = fetchPixelGridPatch(pathB, 0, 0, 0, 4, 2);
    CHECK(!missB.yuv.valid);
    CHECK(YuvSampleProbe::instance().waitForFills(5000));
    CHECK(primaryFills.load() == 1);
    CHECK(extraFills.load() == 1);
    CHECK(opens.load() == 2);
    const auto hitB = fetchPixelGridPatch(pathB, 0, 0, 0, 4, 2);
    CHECK(hitB.yuv.valid);
    CHECK(hitB.yuv.y.size() == 8 && hitB.yuv.y[0] == 11);
    CHECK(hitB.yuv.cb[0] == 22 && hitB.yuv.cr[0] == 33);
}

} // namespace

int main()
{
    testThresholds();
    testFormatChannelValue();
    testChromaBlocks();
    testClipping();
    testHighZoomLayout();
    testProbeKind();
    testJpegDoesNotOpen();
    testInMemoryWhiteLevel();

    const auto root = std::filesystem::temp_directory_path() /
                      ("mviewer-pixelgrid-" +
                       std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    std::filesystem::create_directories(root);
    testRawAsync(root);
    testYuvAsync(root);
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
