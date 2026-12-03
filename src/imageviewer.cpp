#include "imageviewer.h"
#include "imageviewer_p.h"

#include "SquareLetterbox.h"

#include "application/ImageLoadingService.h"
#include "core/analysis/AnalysisEngine.h"
#include "core/analyzer/Analyzer.h"
#include "core/image/DisplayMip.h"
#include "core/image/ImageStats.h"
#include "core/image/QtConvert.h"
#include "core/render/RenderEngine.h"
#include "core/render/ZoomPercent.h"
#include "core/trace/Trace.h"
#include "gpu/GlOwnerContext.h"
#include "gpu/GpuTileUploader.h"
#include "gpu/ImageBlitterShader.h"
#include "widgets/displayadjustcontroller.h"

#include "widgets/WheelZoom.h"
#include <QApplication>
#include <QClipboard>
#include <QCloseEvent>
#include <QContextMenuEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QMatrix4x4>
#include <QMenu>
#include <QMessageBox>
#include <QMouseEvent>
#include <QOpenGLContext>
#include <QOpenGLFunctions>
#include <QOpenGLTextureBlitter>
#include <QPainter>
#include <QPointer>
#include <QRect>
#include <QResizeEvent>
#include <QSettings>
#include <QTimer>
#include <QWheelEvent>
#include <cmath>
#include <cstring>

const double kZoomStep = 1.15;

ImageViewer::ImageViewer(QWidget *parent)
    : QOpenGLWidget(parent), m_tileRequests(m_tileCache), m_overlayRequests(m_overlayCache),
      d(std::make_unique<Private>())
{
    m_lifetime = mviewer::core::AsyncLifetimeToken::create();
    setWindowTitle(tr("Image Viewer"));
    setMouseTracking(true);
    setCursor(Qt::OpenHandCursor);
    // The viewer is a standalone top-level window. Explicitly opt into
    // keyboard focus so ESC and the viewer's navigation/zoom keys are not left
    // with the thumbnail list after a double-click open.
    setFocusPolicy(Qt::StrongFocus);
    setAcceptDrops(true);
    setMinimumSize(200, 200);
    // Preserve the GL FBO between ticker-only loading-band paints.
    setUpdateBehavior(QOpenGLWidget::PartialUpdate);
    // Restore window geometry from the last session.
    QSettings settings;
    m_overlayMode =
        static_cast<mviewer::OverlayMode>(settings.value("defaultAnalysisOverlay", 0).toInt());
    m_zebraThreshold = settings.value("zebraThreshold", 2).toInt();
    restoreWindowGeometry();
    // Auto-hide cursor in fullscreen after 2.5s of inactivity.
    m_cursorHideTimer = new QTimer(this);
    m_cursorHideTimer->setSingleShot(true);
    m_cursorHideTimer->setInterval(2500);
    connect(m_cursorHideTimer, &QTimer::timeout, this,
            [this]()
            {
                if (property("mviewerFullscreenRequested").toBool() && !m_dragging && !m_selecting)
                {
                    m_cursorHidden = true;
                    setCursor(Qt::BlankCursor);
                }
            });
}

void ImageViewer::releaseColdMips(const QString &previousPath)
{
    if (previousPath.isEmpty() || previousPath == m_currentPath)
        return;
    mviewer::core::dropMips(previousPath.toUtf8().toStdString());
    std::vector<std::string> keep;
    if (!m_currentPath.isEmpty())
        keep.push_back(m_currentPath.toUtf8().toStdString());
    mviewer::core::trimMipsToBudget(96ull * 1024ull * 1024ull, keep);
}

ImageViewer::~ImageViewer()
{
    markClosing();
    // M46: invalidate the consumer-lifetime token before cancelling work. Every request this
    // viewer owns holds only a weak_ptr to it; once invalidated, the
    // repository suppresses any late client delivery before it can start. The
    // cancels below then also wait (bounded) for a delivery that already
    // started, so after this destructor returns no callback is running or will
    // run against this viewer.
    m_lifetime->invalidate();
    m_tileRequests.shutdown();
    m_overlayRequests.shutdown();
    const QString dyingPath = m_currentPath;
    m_currentPath.clear();
    releaseColdMips(dyingPath);
    // M29: drop any in-flight foreground decode / neighbor preload before
    // tearing down the GL context. A worker callback that lands after teardown
    // is harmless (the QPointer/path/generation guards suppress delivery), but
    // cancelling first also removes the wasted full-resolution decode work.
    cancelCurrentLoad();
    cancelPreloads();
    cancelDisplayRasterPreloads();
    cancelRoiStats();
    cancelExportJob();
    // M47: drop any in-flight LOD/region display raster request (queued work
    // never starts; an already-running decode finishes bounded and its
    // delivery is suppressed by the QPointer/lifetime guards).
    cancelDisplayRequest();
    // Owner cleanup restores the caller and runs before the widget base dies.
    m_glOwner.reset();
}

void ImageViewer::toggleFullscreen()
{
    setFullscreenRequested(!(property("mviewerFullscreenRequested").toBool() || isFullScreen()));
}

void ImageViewer::setProvisionalImage(const QString &path, const QImage &image,
                                      const QSize &sourceSize)
{
    if (path.isEmpty() || image.isNull())
        return;
    // A late warm thumbnail for the image already on screen at full quality
    // is stale: never downgrade (or re-fit) the sharp frame with it.
    if (browsePathEquals(m_currentPath, path) && hasDisplayImage())
        return;
    const QString previousPath = m_currentPath;
    if (!browsePathEquals(previousPath, path))
    {
        beginImageGeneration();
        clearLoadedGpu();
    }
    m_currentPath = path;
    ensureAnnotationsForCurrentPath();
    releaseColdMips(previousPath);
    m_provisionalPath = path;
    m_transitionImage = QImage();
    m_transitionSourceSize = QSize();
    // The provisional photo occupies exactly the rect the full image will
    // (source display aspect): unpad the gallery square, then crop-to-fill
    // the known aspect, so a 4:3 / barred thumb neither shows black bars nor
    // stretches, and the full frame lands without a geometry change.
    const QImage unpadded = mviewer::ui::photoFromSquareThumb(image);
    const bool known = sourceSize.width() > 0 && sourceSize.height() > 0;
    m_provisionalSourceSize = known ? sourceSize : unpadded.size();
    m_provisionalImage =
        known ? mviewer::ui::fillPhotoToAspect(unpadded, sourceSize.width(), sourceSize.height())
              : unpadded;
    m_view.screenW = width();
    m_view.screenH = height();
    // A warm thumbnail must not clear an explicit zoom while zoom lock is on.
    if (m_lockZoom && !m_fitMode && m_view.scale > 0.0)
    {
        const double sw = m_provisionalSourceSize.width();
        const double sh = m_provisionalSourceSize.height();
        m_view.offsetX = (m_view.screenW - sw * m_view.scale) / 2.0;
        m_view.offsetY = (m_view.screenH - sh * m_view.scale) / 2.0;
    }
    else
    {
        const FitPolicy fitPolicy = property("mviewerFullscreenRequested").toBool()
                                        ? FitPolicy::MaximizeClient
                                        : FitPolicy::Comfortable;
        m_view.fit(m_provisionalSourceSize.width(), m_provisionalSourceSize.height(), fitPolicy);
        m_fitMode = true;
    }
    advanceViewportRevision();
    emitZoom();
    update();
}

void ImageViewer::closeEvent(QCloseEvent *event)
{
    exitFullscreenForClose();
    markClosing();
    // Drop the hover sample and any sticky select mode before decode teardown.
    clearPixelInfo();
    if (m_selectMode)
        setSelectMode(false);
    m_selecting = false;
    m_selStart = m_selEnd = QPoint();
    m_selectionImage = QRect();
    m_lockedScreenRoi = QRect();
    // M29: stop stale decode/preload work before persisting geometry — a decode
    // callback already in flight must not repopulate preloads after close. The
    // QPointer/path/generation guards would still suppress UI delivery, but the
    // obsolete full-resolution work is dropped here.
    ++m_requestGen;
    beginImageGeneration();
    cancelCurrentLoad();
    cancelPreloads();
    cancelDisplayRasterPreloads();
    cancelDisplayRequest();
    cancelExportJob();
    clearLoadedGpu();
    {
        const QString closingPath = m_currentPath;
        m_currentPath.clear();
        releaseColdMips(closingPath);
    }
    m_tileCache.clear();
    m_overlayCache.clear();
    // Browse rotate uses SelectionModel, but a leftover path here used to make
    // a closed Viewer the write target. "No open file" after close.
    m_currentPath.clear();
    m_currentIndex = -1;
    m_provisionalPath.clear();
    m_provisionalImage = QImage();
    m_provisionalSourceSize = QSize();
    m_transitionImage = QImage();
    m_transitionSourceSize = QSize();
    persistWindowGeometry();
    event->accept();
    emit viewerClosed();
}

void ImageViewer::leaveEvent(QEvent *event)
{
    // Pixel Inspector lifecycle: the cursor left the view, so drop the hovered
    // sample. Base first (default no-op), then invalidate.
    QOpenGLWidget::leaveEvent(event);
    clearPixelInfo();
}

void ImageViewer::clearPixelInfo()
{
    m_lastHoverPixel = PixelRGBA{};
    m_lastHoverX = -1;
    m_lastHoverY = -1;
    emit pixelInfo(-1, -1, 0, 0, 0, 0, 0, 0, 0, 0, false);
}

void ImageViewer::cancelRoiStats()
{
    ++m_roiRevision;
    TaskScheduler::cancel(m_roiStatsRequest);
    m_roiStatsRequest.reset();
}

QString ImageViewer::roiStatsText(int x, int y, int w, int h, double lumMean, double vMean,
                                  int rMean, int gMean, int bMean)
{
    return tr("ROI [%1,%2,%3,%4]: lum=%5, V=%6, R=%7,G=%8,B=%9")
        .arg(x)
        .arg(y)
        .arg(w)
        .arg(h)
        .arg(lumMean, 0, 'f', 1)
        .arg(vMean, 0, 'f', 1)
        .arg(rMean)
        .arg(gMean)
        .arg(bMean);
}

void ImageViewer::scheduleRoiStats(const QRect &selection)
{
    cancelRoiStats();
    if (selection.isEmpty() || !hasDisplayImage())
        return;
    if (scheduleInspectRoiStats(selection))
        return;
    if (!m_frame || !m_frame->isValid())
    {
        scheduleRasterRoiStats(selection);
        return;
    }

    const auto frame = m_frame;
    const auto path = m_currentPath;
    const uint64_t revision = m_roiRevision;
    const mviewer::domain::Selection region{selection.x(), selection.y(), selection.width(),
                                            selection.height()};
    const auto result = std::make_shared<mviewer::core::PreviewStats>();
    auto guard = std::make_shared<QPointer<ImageViewer>>(this);
    m_roiStatsRequest = TaskScheduler::instance().submit(
        TaskScheduler::Priority::Analysis,
        [frame, region, result](const TaskScheduler::TaskContext &ctx)
        {
            if (!ctx.isCancelled())
                *result = mviewer::core::computePreviewStatsROI(frame->pixels(), region);
        },
        {}, std::chrono::steady_clock::time_point::max(),
        [guard, frame, path, region, revision, result]()
        {
            if (!guard || !qApp)
                return;
            QMetaObject::invokeMethod(
                qApp,
                [guard, frame, path, region, revision, result]()
                {
                    ImageViewer *viewer = guard->data();
                    if (!viewer || viewer->m_roiRevision != revision || viewer->m_frame != frame ||
                        viewer->m_currentPath != path || !result->valid)
                        return;
                    const QString text = ImageViewer::roiStatsText(
                        region.x, region.y, region.width, region.height, result->lumMean,
                        result->vMean, result->rMean, result->gMean, result->bMean);
                    emit viewer->regionStats(text);
                },
                Qt::QueuedConnection);
        });
}

void ImageViewer::advanceViewportRevision()
{
    ++m_viewRevision;
    // M47: any pan/zoom/fit/resize may invalidate the current display raster's
    // coverage or density; the (debounced) upgrade check runs on the next
    // event-loop turn.
    if (m_lodMode)
        scheduleDisplayUpgrade();
}

void ImageViewer::beginImageGeneration()
{
    ++m_imageGeneration;
    ++m_overlayGeneration;
    m_tileRequests.reset(m_imageGeneration);
    m_overlayRequests.reset(m_overlayGeneration);
    m_pinnedLod = -1;
    m_tileImageId.clear();
    cancelRoiStats();
}

void ImageViewer::cancelExportJob()
{
    ++m_exportGeneration;
    if (m_exportCancel)
        m_exportCancel->store(true, std::memory_order_release);
    TaskScheduler::cancel(m_exportTask);
    m_exportTask.reset();
    m_exportCancel.reset();
}

void ImageViewer::startExportJob(mviewer::exportjob::ExportJobConfig cfg, bool clipboard,
                                 const QString &destination)
{
    cancelExportJob();
    if (cfg.sources.empty())
        return;
    ensureAnalysisLoad();

    auto cancel = std::make_shared<std::atomic<bool>>(false);
    cfg.cancel = cancel;
    auto result = std::make_shared<mviewer::exportjob::ExportJobResult>();
    const uint64_t generation = m_exportGeneration;
    auto guard = std::make_shared<QPointer<ImageViewer>>(this);
    m_exportCancel = cancel;
    m_exportTask = TaskScheduler::instance().submit(
        TaskScheduler::Priority::Background,
        [cfg, result](const TaskScheduler::TaskContext &ctx)
        {
            if (!ctx.isCancelled())
                *result = mviewer::exportjob::run(cfg);
        },
        {}, std::chrono::steady_clock::time_point::max(),
        [guard, result, cancel, generation, clipboard, destination]()
        {
            if (cancel->load(std::memory_order_acquire) || !qApp)
                return;
            QMetaObject::invokeMethod(
                qApp,
                [guard, result, cancel, generation, clipboard, destination]()
                {
                    ImageViewer *viewer = guard ? guard->data() : nullptr;
                    if (!viewer || generation != viewer->m_exportGeneration ||
                        cancel->load(std::memory_order_acquire))
                        return;
                    viewer->m_exportTask.reset();
                    viewer->m_exportCancel.reset();
                    bool clipboardOk = false;
                    if (clipboard && result->done > 0 && !result->clipboardImage.isNull())
                    {
                        // Owning conversion is required here: the clipboard
                        // outlives this delivery, while toQImageRef() returns a
                        // non-owning alias whose buffer dies with `result`.
                        QImage image = mvcore::toQImage(result->clipboardImage);
                        if (!image.isNull())
                        {
                            QApplication::clipboard()->setImage(image);
                            clipboardOk = true;
                        }
                    }
                    const bool jobOk = result->failed == 0 && result->done > 0;
                    const QString detail = QString::fromStdString(result->message);
                    emit viewer->exportFinished(clipboard ? clipboardOk : jobOk, detail);
                    if (clipboard)
                    {
                        emit viewer->statusMessageRequested(
                            clipboardOk
                                ? viewer->tr("Copied image to clipboard")
                                : (detail.isEmpty() ? viewer->tr("Failed to copy to clipboard")
                                                    : detail),
                            clipboardOk ? 2000 : 4000);
                    }
                    Q_UNUSED(destination);
                },
                Qt::QueuedConnection);
        });
}

void ImageViewer::copyToClipboard(const QString &path)
{
    const QString source = path.isEmpty() ? m_currentPath : path;
    if (source.isEmpty())
        return;
    mviewer::exportjob::ExportJobConfig cfg;
    cfg.mode = mviewer::exportjob::Mode::Clipboard;
    cfg.sources.push_back(source.toStdString());
    cfg.frameIndex = (source == m_currentPath) ? frameIndex() : 0;
    cfg.preserveDisplayAppearance = true;
    startExportJob(std::move(cfg), true);
}

void ImageViewer::saveToPath(const QString &path)
{
    if (path.isEmpty() || m_currentPath.isEmpty())
        return;
    const QFileInfo info(path);
    QString format = info.suffix().toLower();
    if (format == "jpg")
        format = "jpeg";
    mviewer::exportjob::ExportJobConfig cfg;
    cfg.mode = mviewer::exportjob::Mode::Convert;
    cfg.sources.push_back(m_currentPath.toStdString());
    cfg.frameIndex = frameIndex();
    cfg.outDir = info.absolutePath().toStdString();
    cfg.destinationPath = path.toStdString();
    cfg.format = format.toStdString();
    cfg.preserveDisplayAppearance = true;
    startExportJob(std::move(cfg), false, path);
}

void ImageViewer::emitZoom()
{
    emit zoomChanged(mviewer::core::zoomPercentFromScale(m_view.scale));
}

bool ImageViewer::hasDisplayImage() const
{
    return (m_frame && m_frame->isValid()) || (m_lodMode && !m_raster.image.isNull());
}

QSize ImageViewer::displaySize() const
{
    if (m_frame && m_frame->isValid())
        return QSize(m_frame->width(), m_frame->height());
    if (m_lodMode && !m_raster.image.isNull())
        return m_raster.sourceSize;
    return QSize();
}

void ImageViewer::fitToWidget()
{
    if (!hasDisplayImage())
        return;
    // Delegate the fit math to Viewport; keep the Widget free of scale/offset.
    m_view.screenW = width();
    m_view.screenH = height();
    const QSize size = displaySize();
    m_view.fit(size.width(), size.height(),
               property("mviewerFullscreenRequested").toBool() ? FitPolicy::MaximizeClient
                                                               : FitPolicy::Comfortable);
    advanceViewportRevision();
    m_fitMode = true;
    emitZoom();
}

void ImageViewer::fitActiveImage()
{
    // Widget logical pixels, same space as QPainter. Not device pixels.
    if (width() <= 0 || height() <= 0)
        return;
    if (hasDisplayImage())
    {
        fitToWidget();
        requestFullImageFitLod();
        return;
    }
    if (m_provisionalImage.isNull())
        return;
    m_view.screenW = width();
    m_view.screenH = height();
    const QSize source =
        m_provisionalSourceSize.isValid() ? m_provisionalSourceSize : m_provisionalImage.size();
    const FitPolicy fitPolicy = property("mviewerFullscreenRequested").toBool()
                                    ? FitPolicy::MaximizeClient
                                    : FitPolicy::Comfortable;
    m_view.fit(source.width(), source.height(), fitPolicy);
    advanceViewportRevision();
    emitZoom();
}

bool ImageViewer::refitFittedViewIfStale()
{
    if (!m_fitMode || width() <= 0 || height() <= 0)
        return false;
    const bool stale = m_view.screenW != width() || m_view.screenH != height() ||
                       !(m_view.scale > 0.0) || !(m_view.fitScale > 0.0);
    if (!stale || (!hasDisplayImage() && m_provisionalImage.isNull()))
        return false;
    fitActiveImage();
    return true;
}

bool ImageViewer::lodRasterCoversFittedSource() const
{
    const int sw = m_raster.sourceSize.width();
    const int sh = m_raster.sourceSize.height();
    const QRect &covered = m_raster.sourceRect;
    if (sw <= 0 || sh <= 0 || covered.width() <= 0 || covered.height() <= 0)
        return false;
    if (covered.contains(QRect(0, 0, sw, sh)))
        return true;
    int vx = 0;
    int vy = 0;
    int vw = 0;
    int vh = 0;
    m_view.visibleImageRect(sw, sh, vx, vy, vw, vh);
    if (vw <= 0 || vh <= 0)
        return false;
    return displayRasterCoversView(covered, QRect(vx, vy, vw, vh));
}

bool ImageViewer::displayLodWantsFullSource(double viewDensity) const
{
    if (viewDensity < 1.0)
        return true;
    return m_lodMode && m_fitMode && !lodRasterCoversFittedSource();
}

void ImageViewer::requestFullImageFitLod()
{
    if (!m_fitMode || !m_lodMode || m_raster.image.isNull() || m_displayDegraded)
        return;
    if (!(m_view.fitScale > 0.0) && width() > 0 && height() > 0)
        fitToWidget();
    if (!(m_view.fitScale > 0.0) || lodRasterCoversFittedSource())
        return;
    requestDisplayRaster();
}

void ImageViewer::zoomIn()
{
    if (!hasDisplayImage())
        return;
    m_view.screenW = width();
    m_view.screenH = height();
    m_view.zoomAt(width() / 2.0, height() / 2.0, kZoomStep);
    advanceViewportRevision();
    m_fitMode = false;
    emitZoom();
    update();
}

void ImageViewer::zoomOut()
{
    if (!hasDisplayImage())
        return;
    m_view.screenW = width();
    m_view.screenH = height();
    m_view.zoomAt(width() / 2.0, height() / 2.0, 1.0 / kZoomStep);
    advanceViewportRevision();
    m_fitMode = false;
    emitZoom();
    update();
}

void ImageViewer::zoomFit()
{
    fitToWidget(); // sets m_fitMode and emits zoomChanged
    update();
}

void ImageViewer::zoomActual()
{
    if (!hasDisplayImage())
        return;
    // Keep the current view center stable while restoring 100%.
    m_view.screenW = width();
    m_view.screenH = height();
    m_view.zoomAt(width() / 2.0, height() / 2.0, 1.0 / m_view.scale);
    advanceViewportRevision();
    m_fitMode = false;
    emitZoom();
    update();
}

void ImageViewer::setLockZoom(bool lock)
{
    m_lockZoom = lock;
    emit statusMessageRequested(
        lock ? tr("Zoom lock enabled (keep zoom ratio when switching images)")
             : tr("Zoom lock disabled"),
        2000);
}

void ImageViewer::wheelEvent(QWheelEvent *event)
{
    if (!hasDisplayImage())
        return;

    m_view.screenW = width();
    m_view.screenH = height();
    const QPointF mouse = event->position();
    // Precision trackpads report many small angle/pixel deltas; scale by
    // magnitude so a light flick is not a full kZoomStep per tick.
    const double factor = mviewer::ui::wheelZoomFactor(event, kZoomStep);
    if (factor == 1.0)
        return;
    m_view.zoomAt(mouse.x(), mouse.y(), factor);
    advanceViewportRevision();
    m_fitMode = false;
    emitZoom();
    update();
}

void ImageViewer::mouseDoubleClickEvent(QMouseEvent *event)
{
    // Double-click toggles between fit-to-window and 100% at the cursor —
    // the standard image-viewer zoom gesture.
    if (event->button() != Qt::LeftButton || !hasDisplayImage())
    {
        QWidget::mouseDoubleClickEvent(event);
        return;
    }
    if (m_fitMode)
    {
        m_view.screenW = width();
        m_view.screenH = height();
        const QPointF p = event->position();
        m_view.zoomAt(p.x(), p.y(), 1.0 / m_view.scale);
        advanceViewportRevision();
        m_fitMode = false;
        emitZoom();
    }
    else
    {
        fitToWidget();
    }
    update();
}

void ImageViewer::mousePressEvent(QMouseEvent *event)
{
    // Mouse back/forward buttons (XButton1/2) navigate directory history.
    if (event->button() == Qt::BackButton)
    {
        emit requestDirBack();
        return;
    }
    if (event->button() == Qt::ForwardButton)
    {
        emit requestDirForward();
        return;
    }
    if (d->annotate.mode && event->button() == Qt::RightButton && hasDisplayImage())
    {
        handleAnnotateMouseEvent(event, 0);
        return;
    }
    if ((event->button() == Qt::LeftButton || event->button() == Qt::MiddleButton) &&
        hasDisplayImage())
    {
        if (d->annotate.mode && event->button() == Qt::LeftButton)
            handleAnnotateMouseEvent(event, 0);
        else if (d->profile.mode && event->button() == Qt::LeftButton)
            handleProfileMouseEvent(event, 0);
        else if (m_selectMode && event->button() == Qt::LeftButton)
        {
            cancelRoiStats();
            m_selecting = true;
            m_selectionImage = QRect();
            m_lockedScreenRoi = QRect();
            m_selStart = m_selEnd = event->pos();
            update();
        }
        else
        {
            m_dragging = true;
            m_lastMousePos = event->pos();
            setCursor(Qt::ClosedHandCursor);
        }
    }
}

void ImageViewer::mouseMoveEvent(QMouseEvent *event)
{
    // Auto-hide cursor: any mouse movement restores the cursor and restarts
    // the hide timer (fullscreen only).
    if (m_cursorHidden)
    {
        m_cursorHidden = false;
        setCursor(m_selectMode ? Qt::CrossCursor : Qt::OpenHandCursor);
    }
    if (property("mviewerFullscreenRequested").toBool())
        m_cursorHideTimer->start();

    if (m_selecting)
    {
        m_selEnd = event->pos();
        update();
    }
    else if (d->annotate.annotating)
        handleAnnotateMouseEvent(event, 1);
    else if (d->profile.dragging)
        handleProfileMouseEvent(event, 1);
    else if (m_dragging)
    {
        m_view.pan(event->pos().x() - m_lastMousePos.x(), event->pos().y() - m_lastMousePos.y());
        advanceViewportRevision();
        m_lastMousePos = event->pos();
        update();
        return;
    }

    updatePixelSampleAt(event->pos());
}

void ImageViewer::mouseReleaseEvent(QMouseEvent *event)
{
    if (event->button() == Qt::LeftButton || event->button() == Qt::MiddleButton)
    {
        if (m_selecting && event->button() == Qt::LeftButton)
            commitSelectionDrag();
        else if (d->annotate.annotating && event->button() == Qt::LeftButton)
            handleAnnotateMouseEvent(event, 2);
        else if (d->profile.dragging && event->button() == Qt::LeftButton)
            handleProfileMouseEvent(event, 2);
        else
        {
            m_dragging = false;
            setCursor(Qt::OpenHandCursor);
            updatePixelSampleAt(event->pos());
        }
    }
}

void ImageViewer::resizeEvent(QResizeEvent *event)
{
    QWidget::resizeEvent(event);
    bindDisplayColorScreen();
    // Keep the image fitted across window resizes while in fit mode; an
    // explicit zoom (wheel/keyboard/double-click) opts out of re-fitting.
    // LOD-only sources have no m_frame, so fit follows hasDisplayImage().
    if (m_fitMode && (hasDisplayImage() || !m_provisionalImage.isNull()))
        fitActiveImage();
    // Floating overlays are positioned from the viewport, so they must follow
    // every resize (including F11 fullscreen) or they keep stale coordinates.
    layoutFloatingOverlays();
}

void ImageViewer::setSelectMode(bool on)
{
    m_selectMode = on;
    setCursor(on ? Qt::CrossCursor : Qt::OpenHandCursor);
    update();
}

void ImageViewer::setOverlayMode(mviewer::OverlayMode m)
{
    if (m_overlayMode == m)
        return;
    m_overlayMode = m;
    ++m_overlayGeneration;
    m_overlayRequests.reset(m_overlayGeneration);
    m_overlayCache.clear();
    QSettings s;
    s.setValue("defaultAnalysisOverlay", static_cast<int>(m));
    update();
}

void ImageViewer::setZebraThreshold(int t)
{
    t = qBound(1, t, 40);
    if (m_zebraThreshold == t)
        return;
    m_zebraThreshold = t;
    ++m_overlayGeneration;
    m_overlayRequests.reset(m_overlayGeneration);
    m_overlayCache.clear();
    // Only need a repaint when an overlay is currently visible.
    if (m_overlayMode != mviewer::OverlayMode::None)
        update();
}
