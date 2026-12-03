// NOLINTBEGIN
#include "plainrawparamsdialog.h"
#include "widgets/rawparamspreview.h"

#include "core/image/rawplain/PlainRawFormat.h"
#include "core/image/yuv/YuvFormat.h"
#include "core/scheduler/TaskScheduler.h"

#include <QApplication>
#include <QColor>
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QImage>

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <cstdio>
#include <mutex>
#include <thread>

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

using mviewer::ui::RawParamsPreviewWidget;
using Request = RawParamsPreviewWidget::TestDecodeRequest;
using Result = RawParamsPreviewWidget::TestDecodeResult;
namespace raw = mviewer::core::rawplain;
namespace yuv = mviewer::core::yuv;

// qWait-shaped: process posted timer events, then sleep so a thumbnail worker can
// leave the pool queue. Spinning processEvents alone keeps that worker queued.
void pump(int ms)
{
    QElapsedTimer timer;
    timer.start();
    while (timer.elapsed() < ms)
    {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
        const int left = ms - static_cast<int>(timer.elapsed());
        if (left <= 0)
        {
            break;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(left < 10 ? left : 10));
    }
}

void drainPool()
{
    TaskScheduler::instance().drain(TaskScheduler::ThumbnailPool, std::chrono::milliseconds(5000));
    QCoreApplication::processEvents(QEventLoop::AllEvents, 50);
}

template <typename Pred> bool waitUntil(Pred pred, int ms)
{
    QElapsedTimer timer;
    timer.start();
    while (timer.elapsed() < ms)
    {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
        if (pred())
        {
            return true;
        }
        const int left = ms - static_cast<int>(timer.elapsed());
        if (left <= 0)
        {
            break;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(left < 10 ? left : 10));
    }
    QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
    return pred();
}

raw::Params rawSize(int width)
{
    raw::Params params;
    params.width = width;
    params.height = 8;
    params.bitDepth = 8;
    params.packing = raw::Packing::Bits8;
    params.cfa = raw::Cfa::RGGB;
    return params;
}

Result solid(const QColor &color, int durationMs)
{
    Result result;
    result.durationMs = durationMs;
    result.image = QImage(8, 8, QImage::Format_RGB32);
    result.image.fill(color);
    return result;
}

void testDebounceUsesLastParams()
{
    RawParamsPreviewWidget widget(RawParamsPreviewWidget::Kind::PlainRaw);
    widget.setDebounceMs(100);
    std::atomic<int> calls{0};
    std::atomic<int> seenWidth{-1};
    std::atomic<std::uint64_t> seenGen{0};
    widget.setTestDecode(
        [&](const Request &request)
        {
            ++calls;
            seenWidth.store(request.rawParams.width);
            seenGen.store(request.generation);
            return solid(Qt::green, 4);
        });
    widget.setFileSize(64);
    widget.setRawParams(rawSize(8), raw::DumpKind::Sensor);
    widget.setSourcePath(QStringLiteral("dummy.raw"));
    widget.setRawParams(rawSize(16), raw::DumpKind::Sensor);
    widget.scheduleRefresh();
    widget.setYuvFormat(yuv::Format{}, yuv::ChromaUpsample::Nearest);
    widget.setRawParams(rawSize(32), raw::DumpKind::Sensor);
    widget.scheduleRefresh();
    const auto generation = widget.generation();
    pump(40);
    CHECK(calls.load() == 0);
    pump(150);
    drainPool();
    CHECK(calls.load() == 1);
    CHECK(seenWidth.load() == 32);
    CHECK(seenGen.load() == generation);
    CHECK(widget.appliedGeneration() == generation);
    CHECK(widget.generation() == generation);
}

void testYuvDebounceUsesLastFormat()
{
    RawParamsPreviewWidget widget(RawParamsPreviewWidget::Kind::Yuv);
    widget.setDebounceMs(100);
    std::atomic<int> calls{0};
    std::atomic<int> seenWidth{-1};
    widget.setTestDecode(
        [&](const Request &request)
        {
            ++calls;
            seenWidth.store(request.yuvFormat.width);
            return solid(Qt::green, 6);
        });
    yuv::Format format;
    format.width = 8;
    format.height = 8;
    widget.setFileSize(100);
    widget.setYuvFormat(format, yuv::ChromaUpsample::Bilinear);
    widget.setSourcePath(QStringLiteral("dummy.yuv"));
    format.width = 16;
    widget.setYuvFormat(format, yuv::ChromaUpsample::Nearest);
    widget.scheduleRefresh();
    format.width = 24;
    widget.setYuvFormat(format, yuv::ChromaUpsample::Bilinear);
    const auto generation = widget.generation();
    pump(40);
    CHECK(calls.load() == 0);
    pump(150);
    drainPool();
    CHECK(calls.load() == 1);
    CHECK(seenWidth.load() == 24);
    CHECK(widget.appliedGeneration() == generation);
}

void testStaleResultDoesNotOverwrite()
{
    RawParamsPreviewWidget widget(RawParamsPreviewWidget::Kind::PlainRaw);
    widget.setDebounceMs(0);
    std::mutex mutex;
    std::condition_variable ready;
    std::atomic<bool> releaseFirst{false};
    std::atomic<int> calls{0};
    std::atomic<std::uint64_t> firstGeneration{0};

    widget.setTestDecode(
        [&](const Request &request)
        {
            ++calls;
            const bool older = request.generation == firstGeneration.load();
            Result result = solid(older ? Qt::red : Qt::blue, older ? 1 : 9);
            if (older)
            {
                std::unique_lock lock(mutex);
                ready.wait(lock, [&] { return releaseFirst.load(); });
            }
            return result;
        });

    widget.setFileSize(64);
    widget.setRawParams(rawSize(8), raw::DumpKind::Sensor);
    widget.setSourcePath(QStringLiteral("blocked.raw"));
    firstGeneration.store(widget.generation());
    CHECK(waitUntil([&] { return calls.load() >= 1; }, 2000));

    widget.scheduleRefresh();
    const auto newer = widget.generation();
    CHECK(newer != firstGeneration.load());
    pump(40);
    {
        std::lock_guard lock(mutex);
        releaseFirst.store(true);
    }
    ready.notify_all();
    drainPool();
    pump(30);

    CHECK(calls.load() >= 2);
    CHECK(widget.appliedGeneration() == newer);
    CHECK(widget.statusText().contains(QStringLiteral("9")));
    const QImage image = widget.previewPixmap().toImage();
    CHECK(!image.isNull());
    if (!image.isNull())
    {
        const QColor color = image.pixelColor(image.width() / 2, image.height() / 2);
        CHECK(color.blue() > color.red());
        CHECK(color.blue() > 200);
    }
}

void blockAndDestroy(RawParamsPreviewWidget *preview, QObject *owner)
{
    std::mutex mutex;
    std::condition_variable ready;
    std::atomic<bool> entered{false};
    std::atomic<bool> release{false};
    preview->setDebounceMs(0);
    preview->setTestDecode(
        [&](const Request &)
        {
            std::unique_lock lock(mutex);
            entered.store(true);
            ready.notify_all();
            ready.wait(lock, [&] { return release.load(); });
            return solid(Qt::green, 2);
        });
    preview->scheduleRefresh();
    CHECK(waitUntil([&] { return entered.load(); }, 2000));
    delete owner;
    {
        std::lock_guard lock(mutex);
        release.store(true);
    }
    ready.notify_all();
    drainPool();
}

void testDestroyDuringDecode()
{
    auto *widget = new RawParamsPreviewWidget(RawParamsPreviewWidget::Kind::Yuv);
    yuv::Format format;
    format.width = 16;
    format.height = 16;
    widget->setYuvFormat(format, yuv::ChromaUpsample::Nearest);
    widget->setFileSize(1000);
    widget->setSourcePath(QStringLiteral("dummy.yuv"));
    blockAndDestroy(widget, widget);
}

void testCloseDialogDuringDecode()
{
    auto *dialog = new PlainRawParamsDialog(QStringLiteral("frame.raw"), 128, rawSize(16), false);
    auto *preview = dialog->findChild<RawParamsPreviewWidget *>(QStringLiteral("rawParamsPreview"));
    CHECK(preview != nullptr);
    if (preview == nullptr)
    {
        delete dialog;
        return;
    }
    dialog->setSourcePath(QStringLiteral("dummy.raw"));
    blockAndDestroy(preview, dialog);
}

} // namespace

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    testDebounceUsesLastParams();
    testYuvDebounceUsesLastFormat();
    testStaleResultDoesNotOverwrite();
    testDestroyDuringDecode();
    testCloseDialogDuringDecode();
    if (g_failures == 0)
    {
        std::printf("test_rawparams_preview: all passed\n");
        return 0;
    }
    return 1;
}
// NOLINTEND
