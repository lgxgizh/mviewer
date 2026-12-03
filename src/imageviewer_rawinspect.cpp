#include "imageviewer.h"
#include "imageviewer_p.h"

#include "core/analysis/RawInspectRender.h"
#include "core/image/QtConvert.h"
#include "core/image/rawplain/PlainRawFile.h"
#include "core/image/yuv/YuvSampleProbe.h"
#include "core/scheduler/TaskScheduler.h"
#include "rawinspect_keys.h"
#include "rawinspectformat.h"
#include "widgets/rawinspectbar.h"

#include <QApplication>
#include <QMetaObject>
#include <QPainter>
#include <QPointer>

#include <atomic>
#include <chrono>
#include <memory>
#include <utility>

// Viewer-local RAW/YUV inspect plane. The raster is rendered from the sample
// LRU (CachedOrAsync) and never written to DiskCache or ImageRepository.
// Default RGB keeps the existing LOD / m_raster path.

struct ImageViewerRawInspectState
{
    mviewer::core::rawplain::RawInspectOptions raw;
    mviewer::core::yuv::YuvPlaneRenderOptions yuv;
    QImage raster;
    QString path;
    int sourceW = 0;
    int sourceH = 0;
    bool rasterReady = false;
    std::uint64_t generation = 0;
    TaskScheduler::TaskHandle task;
    std::shared_ptr<std::atomic<bool>> alive = std::make_shared<std::atomic<bool>>(true);
    std::uint64_t rawHook = 0;
    std::uint64_t yuvHook = 0;
    bool roiDefer = false;
};

namespace
{

struct InspectDelivery
{
    mviewer::CachedInspectImage rendered;
    QImage image;
};

void dropInspectHooks(ImageViewerRawInspectState &state)
{
    if (state.alive)
        state.alive->store(false, std::memory_order_release);
    if (state.rawHook != 0)
    {
        mviewer::core::rawplain::removeOnPlainRawSampleFillDone(state.rawHook);
        state.rawHook = 0;
    }
    if (state.yuvHook != 0)
    {
        mviewer::core::yuv::YuvSampleProbe::instance().removeOnFillDone(state.yuvHook);
        state.yuvHook = 0;
    }
    TaskScheduler::cancel(state.task);
    state.task.reset();
}

} // namespace

ImageViewer::Private::Private() = default;

ImageViewer::Private::~Private()
{
    if (rawInspect)
        dropInspectHooks(*rawInspect);
}

void ImageViewer::shutdownRawInspect()
{
    // The bar is a child. ~QWidget destroys it after `d`, and its slots use `d`.
    if (d->rawInspectBar)
    {
        d->rawInspectBar->disconnect(this);
        d->rawInspectBar->hide();
    }
    if (!d->rawInspect)
        return;
    ++d->rawInspect->generation;
    d->rawInspect->raster = QImage();
    d->rawInspect->rasterReady = false;
    d->rawInspect->roiDefer = false;
    dropInspectHooks(*d->rawInspect);
}

void ImageViewer::ensureRawInspectChrome()
{
    if (d->rawInspect || property("mviewerClosing").toBool())
        return;
    d->rawInspect = std::make_unique<ImageViewerRawInspectState>();
    d->rawInspect->raw.keepFullCanvas = true;
    auto *bar = new mviewer::ui::RawInspectBar(this);
    d->rawInspectBar = bar;
    bar->setShowPixelValues(m_showPixelValues);
    bar->setRawOptions(d->rawInspect->raw);
    bar->setYuvOptions(d->rawInspect->yuv);
    bar->hide();
    connect(bar, &mviewer::ui::RawInspectBar::paramsRequested, this,
            [this](const QString &path) { emit yuvParamsRequested(path); });
    connect(bar, &mviewer::ui::RawInspectBar::rawOptionsChanged, this,
            [this](const mviewer::core::rawplain::RawInspectOptions &opts)
            {
                if (!d->rawInspect || property("mviewerClosing").toBool())
                    return;
                d->rawInspect->raw = opts;
                d->rawInspect->raw.keepFullCanvas = true;
                scheduleRawInspectRender();
            });
    connect(bar, &mviewer::ui::RawInspectBar::yuvOptionsChanged, this,
            [this](const mviewer::core::yuv::YuvPlaneRenderOptions &opts)
            {
                if (!d->rawInspect || property("mviewerClosing").toBool())
                    return;
                d->rawInspect->yuv = opts;
                scheduleRawInspectRender();
            });
    connect(bar, &mviewer::ui::RawInspectBar::pixelValuesChanged, this,
            [this](bool on) { setShowPixelValues(on); });
}

void ImageViewer::armRawInspectFillHooks()
{
    if (!d->rawInspect || property("mviewerClosing").toBool())
        return;
    if (d->rawInspect->rawHook != 0 || d->rawInspect->yuvHook != 0)
        return;
    if (!d->rawInspect->alive)
        d->rawInspect->alive = std::make_shared<std::atomic<bool>>(true);
    d->rawInspect->alive->store(true, std::memory_order_release);
    const std::shared_ptr<std::atomic<bool>> alive = d->rawInspect->alive;
    QPointer<ImageViewer> guard(this);
    const auto retry = [alive, guard]()
    {
        if (!alive || !alive->load(std::memory_order_acquire) || !guard)
            return;
        guard->retryRawInspectAfterFill();
    };
    d->rawInspect->rawHook = mviewer::core::rawplain::addOnPlainRawSampleFillDone(retry);
    d->rawInspect->yuvHook = mviewer::core::yuv::YuvSampleProbe::instance().addOnFillDone(retry);
}

void ImageViewer::retryRawInspectAfterFill()
{
    if (!d->rawInspect || property("mviewerClosing").toBool())
        return;
    if (!d->rawInspect->alive || !d->rawInspect->alive->load(std::memory_order_acquire))
        return;
    const std::string path = m_currentPath.toUtf8().toStdString();
    const auto kind = mviewer::pixelGridInspectKind(path);
    const bool wantPlane =
        !mviewer::inspectModeIsDefault(kind, d->rawInspect->raw, d->rawInspect->yuv);
    if (wantPlane && !d->rawInspect->rasterReady)
        scheduleRawInspectRender();
    if (d->rawInspect->roiDefer && !m_selectionImage.isEmpty())
        scheduleRoiStats(m_selectionImage);
}

void ImageViewer::refreshRawInspectBar()
{
    if (property("mviewerClosing").toBool())
        return;
    ensureRawInspectChrome();
    auto *bar = qobject_cast<mviewer::ui::RawInspectBar *>(d->rawInspectBar);
    if (!bar || !d->rawInspect)
        return;
    bar->setShowPixelValues(m_showPixelValues);
    bar->setRawOptions(d->rawInspect->raw);
    bar->setYuvOptions(d->rawInspect->yuv);
    bar->setPath(m_currentPath);
    if (mviewer::pixelGridInspectKind(m_currentPath.toUtf8().toStdString()) !=
        mviewer::PixelGridInspectKind::None)
        armRawInspectFillHooks();
    layoutFloatingOverlays();
    scheduleRawInspectRender();
}

void ImageViewer::syncRawInspectPixelValues()
{
    auto *bar = d ? qobject_cast<mviewer::ui::RawInspectBar *>(d->rawInspectBar) : nullptr;
    if (bar)
        bar->setShowPixelValues(m_showPixelValues);
}

bool ImageViewer::handleInspectKey(int key, Qt::KeyboardModifiers modifiers, bool autoRepeat)
{
    const auto kind = mviewer::pixelGridInspectKind(m_currentPath.toUtf8().toStdString());
    const mviewer::InspectAction action = mviewer::mapInspectShortcutQt(kind, key, modifiers);
    if (action.kind == mviewer::InspectActionKind::None)
        return false;
    if (property("mviewerClosing").toBool())
        return true;
    ensureRawInspectChrome();
    if (!d->rawInspect)
        return true;
    if (action.kind == mviewer::InspectActionKind::TogglePixelValues)
    {
        if (!autoRepeat)
            setShowPixelValues(!m_showPixelValues);
        return true;
    }
    if (autoRepeat)
        return true;
    auto *bar = qobject_cast<mviewer::ui::RawInspectBar *>(d->rawInspectBar);
    if (action.kind == mviewer::InspectActionKind::SetRawMode)
    {
        d->rawInspect->raw.mode = action.rawMode;
        d->rawInspect->raw.keepFullCanvas = true;
        if (bar)
            bar->setRawOptions(d->rawInspect->raw);
    }
    else
    {
        d->rawInspect->yuv.mode = action.yuvMode;
        if (bar)
            bar->setYuvOptions(d->rawInspect->yuv);
    }
    scheduleRawInspectRender();
    return true;
}

void ImageViewer::applyRawInspectRender(const QString &path, std::uint64_t generation,
                                        const QImage &image, int sourceW, int sourceH)
{
    if (!d->rawInspect || d->rawInspect->generation != generation || m_currentPath != path)
        return;
    if (image.isNull() ||
        !mviewer::inspectRasterKeepsView(sourceW, sourceH, image.width(), image.height()))
    {
        d->rawInspect->rasterReady = false;
        update();
        return;
    }
    d->rawInspect->raster = image;
    d->rawInspect->rasterReady = true;
    d->rawInspect->sourceW = sourceW;
    d->rawInspect->sourceH = sourceH;
    d->rawInspect->path = path;
    update();
}

void ImageViewer::scheduleRawInspectRender()
{
    if (!d->rawInspect)
        return;
    auto *state = d->rawInspect.get();
    ++state->generation;
    TaskScheduler::cancel(state->task);
    state->task.reset();
    state->raster = QImage();
    state->rasterReady = false;
    state->path = m_currentPath;
    state->sourceW = 0;
    state->sourceH = 0;
    const std::string path = m_currentPath.toUtf8().toStdString();
    const auto kind = mviewer::pixelGridInspectKind(path);
    if (kind == mviewer::PixelGridInspectKind::None ||
        mviewer::inspectModeIsDefault(kind, state->raw, state->yuv))
    {
        update();
        return;
    }
    armRawInspectFillHooks();
    const auto raw = state->raw;
    const auto yuv = state->yuv;
    const auto generation = state->generation;
    const auto frame = static_cast<std::int64_t>(frameIndex());
    const QString qpath = m_currentPath;
    const std::shared_ptr<std::atomic<bool>> alive = state->alive;
    auto delivery = std::make_shared<InspectDelivery>();
    QPointer<ImageViewer> guard(this);
    state->task = TaskScheduler::instance().submit(
        TaskScheduler::Priority::Analysis,
        [path, frame, raw, yuv, delivery](const TaskScheduler::TaskContext &ctx)
        {
            if (ctx.isCancelled())
                return;
            try
            {
                delivery->rendered = mviewer::renderCachedInspect(path, frame, raw, yuv);
                if (delivery->rendered.ready)
                    delivery->image = mvcore::toQImage(delivery->rendered.image).copy();
                delivery->rendered.image = {};
            }
            catch (...)
            {
                delivery->rendered = {};
                delivery->image = QImage();
            }
        },
        {}, std::chrono::steady_clock::time_point::max(),
        [guard, alive, qpath, generation, delivery]()
        {
            if (!qApp)
                return;
            QMetaObject::invokeMethod(
                qApp,
                [guard, alive, qpath, generation, delivery]()
                {
                    if (!alive || !alive->load(std::memory_order_acquire))
                        return;
                    ImageViewer *viewer = guard.data();
                    if (!viewer || viewer->property("mviewerClosing").toBool())
                        return;
                    if (!delivery->rendered.ready)
                        return;
                    viewer->applyRawInspectRender(qpath, generation, delivery->image,
                                                  delivery->rendered.sourceW,
                                                  delivery->rendered.sourceH);
                },
                Qt::QueuedConnection);
        });
    update();
}

bool ImageViewer::paintRawInspectRaster(QPainter &painter)
{
    if (!d->rawInspect || !d->rawInspect->rasterReady || d->rawInspect->path != m_currentPath)
        return false;
    const auto *state = d->rawInspect.get();
    if (state->raster.isNull())
        return false;
    const auto kind = mviewer::pixelGridInspectKind(m_currentPath.toUtf8().toStdString());
    if (mviewer::inspectModeIsDefault(kind, state->raw, state->yuv))
        return false;
    if (!mviewer::inspectRasterKeepsView(state->sourceW, state->sourceH, state->raster.width(),
                                         state->raster.height()))
        return false;
    refitFittedViewIfStale();
    m_view.screenW = width();
    m_view.screenH = height();
    int sx = 0;
    int sy = 0;
    int sw = 0;
    int sh = 0;
    m_view.imageRectToScreen(0, 0, state->raster.width(), state->raster.height(), sx, sy, sw, sh);
    if (sw <= 0 || sh <= 0)
        return false;
    painter.save();
    painter.setRenderHint(QPainter::SmoothPixmapTransform, m_view.scale < 1.0);
    painter.drawImage(QRect(sx, sy, sw, sh), state->raster);
    painter.restore();
    return true;
}

bool ImageViewer::scheduleInspectRoiStats(const QRect &selection)
{
    const std::string path = m_currentPath.toUtf8().toStdString();
    const auto kind = mviewer::pixelGridInspectKind(path);
    if (kind != mviewer::PixelGridInspectKind::PlainRaw &&
        kind != mviewer::PixelGridInspectKind::Yuv)
        return false;
    ensureRawInspectChrome();
    if (!d->rawInspect)
        return true;
    d->rawInspect->roiDefer = false;
    armRawInspectFillHooks();
    const std::uint64_t revision = m_roiRevision;
    const QString qpath = m_currentPath;
    const auto frame = static_cast<std::int64_t>(frameIndex());
    const int x = selection.x();
    const int y = selection.y();
    const int w = selection.width();
    const int h = selection.height();
    auto result = std::make_shared<mviewer::InspectRoiSample>();
    const std::shared_ptr<std::atomic<bool>> alive = d->rawInspect->alive;
    auto guard = std::make_shared<QPointer<ImageViewer>>(this);
    m_roiStatsRequest = TaskScheduler::instance().submit(
        TaskScheduler::Priority::Analysis,
        [path, frame, x, y, w, h, result](const TaskScheduler::TaskContext &ctx)
        {
            if (!ctx.isCancelled())
                *result = mviewer::inspectRoiFromCache(path, frame, x, y, w, h);
        },
        {}, std::chrono::steady_clock::time_point::max(),
        [guard, alive, qpath, revision, x, y, w, h, result]()
        {
            if (!qApp)
                return;
            QMetaObject::invokeMethod(
                qApp,
                [guard, alive, qpath, revision, x, y, w, h, result]()
                {
                    if (!alive || !alive->load(std::memory_order_acquire))
                        return;
                    ImageViewer *viewer = guard->data();
                    if (!viewer || viewer->m_roiRevision != revision ||
                        viewer->m_currentPath != qpath)
                        return;
                    if (!viewer->d->rawInspect)
                        return;
                    if (result->cacheMiss)
                    {
                        viewer->d->rawInspect->roiDefer = true;
                        return;
                    }
                    const QString text =
                        result->kind == mviewer::PixelGridInspectKind::Yuv
                            ? mviewer::ui::formatYuvInspectRoiText(result->yuv, x, y, w, h)
                            : mviewer::ui::formatRawInspectRoiText(result->raw, x, y, w, h);
                    emit viewer->regionStats(text);
                },
                Qt::QueuedConnection);
        });
    return true;
}
