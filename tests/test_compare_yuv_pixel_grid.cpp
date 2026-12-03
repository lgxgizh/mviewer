// Compare pixel-grid values for a mixed YUV + JPEG pair.
//
// A full-canvas Y plane over a smaller viewport tile used to fail
// pixelGridMatchesRaster (tile vs full frame) inside RawImageView::drawLiveOverlays,
// so neither lines nor y84 / u128,v16 were painted. A dense raster with the
// soft-load badge still up was skipped the same way. Thresholds stay 8 / 44 / 64.

#include "compareworkspace.h"
#include "core/analysis/PixelGridSample.h"
#include "core/image/yuv/YuvPlaneRender.h"
#include "core/image/yuv/YuvSampleProbe.h"
#include "core/scheduler/TaskScheduler.h"
#include "widgets/rawimageview.h"

#include <QApplication>
#include <QDialog>
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QTemporaryDir>
#include <QVBoxLayout>

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <vector>

namespace
{
int g_failures = 0;

void check(bool cond, const char *message)
{
    std::printf("%s %s\n", cond ? "[ok]" : "FAIL:", message);
    std::fflush(stdout);
    if (!cond)
        ++g_failures;
}

void phase(const char *name)
{
    std::printf("--- %s ---\n", name);
    std::fflush(stdout);
}

void pump(int ms = 30)
{
    QElapsedTimer timer;
    timer.start();
    do
        QApplication::processEvents(QEventLoop::AllEvents, 10);
    while (timer.elapsed() < ms);
}

template <typename Pred> bool waitTrue(Pred pred, int timeoutMs)
{
    QElapsedTimer timer;
    timer.start();
    while (!pred() && timer.elapsed() < timeoutMs)
        pump(20);
    return pred();
}

bool writeI420(const QString &path)
{
    // 16x12 yuv420p: Y=84, U=128, V=16. Folder name carries the size.
    constexpr int kY = 16 * 12;
    constexpr int kC = 8 * 6;
    std::vector<unsigned char> raw(static_cast<size_t>(kY + kC + kC), 84);
    std::fill(raw.begin() + kY, raw.begin() + kY + kC, static_cast<unsigned char>(128));
    std::fill(raw.begin() + kY + kC, raw.end(), static_cast<unsigned char>(16));
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly))
        return false;
    return file.write(reinterpret_cast<const char *>(raw.data()),
                      static_cast<qint64>(raw.size())) == static_cast<qint64>(raw.size());
}

QString writeJpeg(const QDir &dir)
{
    QImage image(32, 24, QImage::Format_RGB32);
    image.fill(QColor(180, 40, 40));
    const QString path = dir.filePath(QStringLiteral("side.jpg"));
    image.save(path, "JPEG");
    return path;
}

RawImageView *pane(CompareWorkspace *ws, int index)
{
    for (RawImageView *view : ws->findChildren<RawImageView *>())
        if (view->cellIndex() == index)
            return view;
    return nullptr;
}

QString paintValues(RawImageView *view, double scale)
{
    view->setTransform(scale, QPointF());
    view->repaint();
    return view->pixelGridDrawnValues();
}

void unload(QDialog &host, CompareWorkspace *ws)
{
    if (QWidget *popup = QApplication::activePopupWidget())
        popup->close();
    ws->setImages({});
    waitTrue([&] { return ws->comparedImageCount() == 0; }, 10000);
    TaskScheduler::instance().drain(TaskScheduler::AnalysisPool, std::chrono::seconds(5));
    TaskScheduler::instance().drain(TaskScheduler::DecodePool, std::chrono::seconds(5));
    host.hide();
    pump(30);
}

void testMixedYuvJpegGrid(const QDir &dir)
{
    phase("yuv + jpeg pixel grid values");
    const QString folder = dir.filePath(QStringLiteral("16x12"));
    check(QDir().mkpath(folder), "16x12 folder is created");
    const QString yuvPath = QDir(folder).filePath(QStringLiteral("solid.yuv"));
    const QString jpegPath = writeJpeg(dir);
    check(writeI420(yuvPath), "16x12 yuv420p file is written");
    check(QFileInfo(jpegPath).size() > 0, "jpeg file is written");

    QDialog host;
    auto *layout = new QVBoxLayout(&host);
    auto *ws = new CompareWorkspace(&host);
    layout->addWidget(ws);
    ws->setImages({yuvPath, jpegPath});
    host.resize(1280, 860);
    host.show();

    check(waitTrue([&] { return ws->comparedImageCount() == 2; }, 30000), "both images loaded");
    RawImageView *yuv = pane(ws, 0);
    RawImageView *jpeg = pane(ws, 1);
    const bool ready = yuv && jpeg &&
                       waitTrue(
                           [&]
                           {
                               return yuv->width() > 32 && yuv->height() > 32 &&
                                      jpeg->width() > 32 && jpeg->height() > 32 &&
                                      yuv->sourceSize() == QSize(16, 12) &&
                                      jpeg->sourceSize() == QSize(32, 24) &&
                                      !yuv->image().isNull() && !jpeg->image().isNull() &&
                                      yuv->pixelGridSourcePath().endsWith(QStringLiteral(".yuv"),
                                                                          Qt::CaseInsensitive);
                           },
                           30000);
    if (yuv && jpeg)
    {
        std::printf("  yuv source %dx%d image %dx%d path %s\n", yuv->sourceSize().width(),
                    yuv->sourceSize().height(), yuv->image().width(), yuv->image().height(),
                    qPrintable(yuv->pixelGridSourcePath()));
        std::printf("  jpeg source %dx%d image %dx%d path %s\n", jpeg->sourceSize().width(),
                    jpeg->sourceSize().height(), jpeg->image().width(), jpeg->image().height(),
                    qPrintable(jpeg->pixelGridSourcePath()));
    }
    check(ready, "yuv and jpeg panes show their images");
    if (!ready || !yuv || !jpeg)
    {
        unload(host, ws);
        return;
    }

    const std::string probePath = yuv->pixelGridSourcePath().toUtf8().toStdString();
    const mviewer::core::yuv::YuvSample warmed =
        mviewer::core::yuv::YuvSampleProbe::instance().sample(
            probePath, yuv->pixelGridFrameIndex(), 0, 0, mviewer::core::yuv::SampleRead::Blocking);
    std::printf("  probe valid %d y %u u %u v %u\n", warmed.valid ? 1 : 0,
                static_cast<unsigned>(warmed.luma), static_cast<unsigned>(warmed.cb),
                static_cast<unsigned>(warmed.cr));
    check(warmed.valid && warmed.luma == 84 && warmed.cb == 128 && warmed.cr == 16,
          "probe reads y84 u128 v16");
    check(mviewer::pixelGridInspectKind(jpeg->pixelGridSourcePath().toUtf8().toStdString()) ==
              mviewer::PixelGridInspectKind::None,
          "jpeg pane is not a yuv sample source");

    ws->setPixelGridEnabled(true);
    check(yuv->isPixelGridEnabled() && jpeg->isPixelGridEnabled() && yuv->isShowPixelValues(),
          "compare pixel grid and values are on");

    ws->setInspectPlane(static_cast<int>(mviewer::PixelGridInspectKind::Yuv),
                        static_cast<int>(mviewer::core::yuv::YuvViewMode::PlaneY));
    const bool plane = waitTrue(
        [&]
        {
            return yuv->hasInspectRaster() && yuv->presentationImage().width() + 1 >= 16 &&
                   yuv->presentationImage().height() + 1 >= 12;
        },
        15000);
    check(plane, "Y plane installs a full-canvas inspect raster");
    if (!plane)
    {
        unload(host, ws);
        return;
    }

    // Reproduce the reported mismatch: high-zoom viewport tile smaller than the
    // frame, while the Y plane still covers the whole source.
    QImage lod(4, 3, QImage::Format_RGB32);
    lod.fill(Qt::black);
    yuv->setImage(lod, QSize(16, 12), QRect(6, 4, 4, 3));
    yuv->setSoftLoading(false);
    check(yuv->hasInspectRaster(), "lod tile leaves the inspect plane in place");
    check(yuv->image().size() == QSize(4, 3), "viewport tile is smaller than the frame");
    check(yuv->pixelGridMatchesPresentation(), "painted inspect raster matches its coverage");

    const QString yOnly = paintValues(yuv, 50.0);
    std::printf("  cell 50 drawn: %s\n", qPrintable(yOnly));
    check(yOnly.contains(QStringLiteral("y84")), "Y plane draws y84 when the cell is 50 px");
    check(!yOnly.contains(QStringLiteral("u128,v16")), "50 px cells omit the chroma label");

    const QString yuvText = paintValues(yuv, 80.0);
    std::printf("  cell 80 drawn: %s\n", qPrintable(yuvText));
    check(yuvText.contains(QStringLiteral("y84")) && yuvText.contains(QStringLiteral("u128,v16")),
          "Y plane draws y84 and u128,v16 when the cell is 80 px");

    yuv->setSoftLoading(true);
    const QString whileSoft = paintValues(yuv, 80.0);
    check(whileSoft.contains(QStringLiteral("y84")) &&
              whileSoft.contains(QStringLiteral("u128,v16")),
          "a dense inspect plane still draws values while the soft-load badge is up");

    yuv->clearInspectRaster();
    QImage full(16, 12, QImage::Format_RGB32);
    full.fill(QColor(30, 30, 30));
    yuv->setImage(full, QSize(16, 12));
    yuv->setSoftLoading(true);
    check(!yuv->hasInspectRaster() && yuv->image().size() == QSize(16, 12) && yuv->softLoading(),
          "default rgb is a dense raster with the badge still up");
    const QString rgb = paintValues(yuv, 80.0);
    std::printf("  rgb drawn: %s\n", qPrintable(rgb));
    check(rgb.contains(QStringLiteral("y84")) && rgb.contains(QStringLiteral("u128,v16")),
          "default rgb draws y84 and u128,v16");

    yuv->setSoftLoading(false);
    QImage standIn(8, 6, QImage::Format_RGB32);
    standIn.fill(Qt::black);
    yuv->setImage(standIn, QSize(16, 12), QRect(0, 0, 16, 12));
    check(!yuv->hasInspectRaster() && !yuv->pixelGridMatchesPresentation(),
          "a stand-in smaller than its source rect is not a lattice");
    const QString lie = paintValues(yuv, 80.0);
    check(lie.isEmpty(), "a lower-density stand-in draws no yuv values");

    const QString jpegText = paintValues(jpeg, 80.0);
    std::printf("  jpeg drawn: %s\n", qPrintable(jpegText));
    check(!jpegText.contains(QStringLiteral("y84")) && !jpegText.contains(QStringLiteral("u128")),
          "jpeg pane draws no yuv sample values");

    unload(host, ws);
}

} // namespace

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    QTemporaryDir tmp;
    if (!tmp.isValid())
        return 1;
    testMixedYuvJpegGrid(QDir(tmp.path()));
    std::printf("=== compare yuv pixel grid tests: %s (%d) ===\n",
                g_failures == 0 ? "PASS" : "FAIL", g_failures);
    return g_failures == 0 ? 0 : 1;
}
