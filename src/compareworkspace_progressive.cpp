#include "compareworkspace_caption.h"
#include "compareworkspace_p.h"
#include "compareworkspace_prefetch.h"

#include "application/ImageLoadingService.h"
#include "core/image/ImageFrame.h"
#include "core/image/QtConvert.h"
#include "previewpanel.h"

#include <QFileInfo>
#include <QTimer>

#include <algorithm>

namespace
{
int countKeptFrames(const std::vector<std::shared_ptr<ImageFrame>> &frames)
{
    int n = 0;
    for (const auto &f : frames)
    {
        if (!f)
            continue;
        if (!f->pixels().isNull() || !f->metadata().filePath.empty())
            ++n;
    }
    return n;
}

QString basenameOfPath(const std::string &path)
{
    return QFileInfo(QString::fromUtf8(path.data(), static_cast<int>(path.size()))).fileName();
}
} // namespace

void CompareWorkspace::noteCompareInteraction()
{
    m_interactionBusy = true;
    ++m_interactionGen;
    const uint64_t gen = m_interactionGen;
    QPointer<CompareWorkspace> guard(this);
    QTimer::singleShot(140, this,
                       [guard, gen]()
                       {
                           CompareWorkspace *ws = guard.data();
                           if (!ws || ws->m_interactionGen != gen)
                               return;
                           ws->m_interactionBusy = false;
                           ws->flushDeferredCompareAnalysis();
                       });
}

void CompareWorkspace::flushDeferredCompareAnalysis()
{
    if (m_interactionBusy || (m_loadInFlight && m_softPairReload))
        return;
    const bool wantDiff = m_deferredDiffRefresh;
    const bool wantHist = m_deferredHistRefresh;
    m_deferredDiffRefresh = false;
    m_deferredHistRefresh = false;
    if (wantDiff)
        refreshAllDiffOverlays();
    if (wantHist && d->sidePanel && d->sidePanel->isVisible())
        refreshHistograms();
}

bool CompareWorkspace::shouldDeferHeavyCompareWork() const
{
    return m_interactionBusy || (m_loadInFlight && m_softPairReload);
}

TaskScheduler::Priority CompareWorkspace::deferredAnalysisPriority() const
{
    // Soft-load of the next pair still owns Decode. Primary diff on this load
    // generation and threshold gates stay Analysis (m_loadInFlight is already
    // clear, and forceDecode / display tasks must not retag them).
    if (m_loadInFlight && m_softPairReload)
        return TaskScheduler::Priority::Background;
    return TaskScheduler::Priority::Analysis;
}

void CompareWorkspace::applySoftReloadPlaceholders(const std::vector<std::string> &paths)
{
    const int n = std::min(static_cast<int>(paths.size()), static_cast<int>(m_cellViews.size()));
    // The pair (or a preview of it) is changing now. Drop PSNR/SSIM until a
    // diff batch for this pair lands; a soft reload must not keep the previous
    // badge on a pane whose path or bitmap already moved.
    for (RawImageView *view : m_cellViews)
    {
        if (!view)
            continue;
        view->setMetricBadge(QString());
        view->setToolTip(QString());
    }
    presentDiffMetrics(tr("PSNR: —  SSIM: —"));
    auto &svc = mviewer::application::ImageLoadingService::instance();
    for (int i = 0; i < n; ++i)
    {
        RawImageView *view = m_cellViews[i];
        if (!view)
            continue;

        const std::string &path = paths[static_cast<size_t>(i)];
        const bool samePath = i < static_cast<int>(m_comparePaths.size()) &&
                              m_comparePaths[static_cast<size_t>(i)] == path;

        const QString name = basenameOfPath(path);
        if (i < m_cellLabels.size())
        {
            setComparePaneCaptionText(m_cellLabels[i], name);
            clearComparePaneCaptionStatus(m_cellLabels[i]);
        }
        view->setFilenameOverlay(name, m_filenameOverlay);

        // Pair switch: the pane re-enters its display state machine (stand-in
        // under the badge, cheap first, then sharp).
        view->setSoftLoading(true);
        if (m_session)
            m_session->displayState.beginPane(i, !view->image().isNull());
        if (samePath)
            continue;

        // Fast first paint: warm Browse/Preview thumbnail when available.
        // Use the thumb's real pixel size — claiming full source geometry here
        // makes nearest-neighbour blit look like a low-res mosaic.
        ImageData preview;
        const std::string key = PreviewPanel::previewCacheKey(path);
        if (!svc.getPreviewCache(key, preview) || preview.isNull())
            continue;
        const QImage q = mvcore::toQImageFast(preview);
        if (q.isNull())
            continue;
        const auto paint = mviewer::ui::softPaintGeometry(q.size(), q.size());
        const double oldScale = view->scale();
        const QPointF oldOffset = view->offset();
        const QSize oldSource = view->sourceSize();
        tagPaneContent(i);
        view->setImage(q, paint.sourceSize, paint.sourceRect);
        if (oldSource.isValid() && oldSource == paint.sourceSize)
            view->setTransform(oldScale, oldOffset);
    }
    update();
}

void CompareWorkspace::clearSoftLoadingIndicators()
{
    if (m_session)
        m_session->displayState.clearBadges();
    for (RawImageView *view : m_cellViews)
    {
        if (view)
            view->setSoftLoading(false);
    }
}

void CompareWorkspace::applyFramesToExistingPanes()
{
    const int n = m_engine.imageCount();
    QStringList allPaths;
    allPaths.reserve(n);
    for (int idx = 0; idx < n; ++idx)
    {
        const ImageFrame *f = m_engine.imageAt(idx);
        if (f && !f->metadata().filePath.empty())
            allPaths.append(QString::fromStdString(f->metadata().filePath));
        else if (f && !f->metadata().fileName.empty())
            allPaths.append(QString::fromStdString(f->metadata().fileName));
        else
            allPaths.append(QString());
    }
    const QStringList disambiguated = disambiguateCaptions(allPaths);

    for (int i = 0; i < n && i < m_cellViews.size(); ++i)
    {
        const ImageFrame *img = m_engine.imageAt(i);
        QString name;
        if (i < disambiguated.size() && !disambiguated[i].isEmpty())
            name = disambiguated[i];
        else if (img)
            name = QString::fromUtf8(img->metadata().fileName.data(),
                                     static_cast<int>(img->metadata().fileName.size()));
        if (i < m_cellLabels.size() && img)
        {
            setComparePaneCaptionText(m_cellLabels[i], name);
            clearComparePaneCaptionStatus(m_cellLabels[i]);
        }
        if (RawImageView *view = m_cellViews[i])
        {
            // Keep softLoading until applyDisplayBatchResult lands a real display
            // raster. Clearing here marks blankPane=false while a warm thumb is
            // still showing, so scheduleDisplayMaterialization may skip the
            // cheap→upgrade path and leave a sticky mosaic with no Loading badge.
            view->setPaneTag(QString(QChar('A' + i)));
            if (img)
                view->setFilenameOverlay(name, m_filenameOverlay);
            if (img && !img->metadata().filePath.empty())
                view->setPixelGridSource(QString::fromStdString(img->metadata().filePath),
                                         img->frameIndex());
            else
                view->clearPixelGridSource();
        }
    }

    std::vector<int> all;
    all.reserve(static_cast<size_t>(n));
    for (int i = 0; i < n; ++i)
        all.push_back(i);
    scheduleDisplayMaterialization(all);
    refreshAllDiffOverlays();
}

bool CompareWorkspace::finishLoadInPlaceIfPossible(
    const std::vector<std::shared_ptr<ImageFrame>> &frames)
{
    const int prevPanes = m_cellViews.size();
    const int kept = countKeptFrames(frames);
    if (!mviewer::ui::canReuseComparePanes(prevPanes, kept))
        return false;

    const bool blinkActive = d->blinkChk && d->blinkChk->isChecked();
    if (blinkActive)
        return false;

    // Engine already holds the new frames; panes stay alive.
    if (m_engine.imageCount() != prevPanes)
        return false;

    applyFramesToExistingPanes();
    return true;
}

void CompareWorkspace::seedWarmDisplay(const QString &path, const QImage &image,
                                       const QSize &sourceSize, const QRect &sourceRect)
{
    if (path.isEmpty() || image.isNull() || !sourceSize.isValid() || sourceSize.width() <= 0 ||
        sourceSize.height() <= 0)
        return;
    mviewer::ui::CompareWarmSeed seed;
    seed.path = path.toUtf8().toStdString();
    seed.image = image;
    seed.sourceSize = sourceSize;
    seed.sourceRect = sourceRect.isValid() ? sourceRect : QRect(QPoint(0, 0), sourceSize);
    // Latest seed for a path wins.
    for (auto &existing : m_pendingWarmSeeds)
    {
        if (existing.path == seed.path)
        {
            existing = std::move(seed);
            applyPendingWarmSeeds();
            return;
        }
    }
    m_pendingWarmSeeds.push_back(std::move(seed));
    applyPendingWarmSeeds();
}

void CompareWorkspace::applyPendingWarmSeeds()
{
    if (m_pendingWarmSeeds.empty() || m_cellViews.isEmpty())
        return;
    for (const auto &seed : m_pendingWarmSeeds)
    {
        for (int i = 0; i < static_cast<int>(m_comparePaths.size()) && i < m_cellViews.size(); ++i)
        {
            if (m_comparePaths[static_cast<size_t>(i)] != seed.path)
                continue;
            RawImageView *view = m_cellViews[i];
            if (!view)
                continue;
            const double oldScale = view->scale();
            const QPointF oldOffset = view->offset();
            const QSize oldSource = view->sourceSize();
            // QImage is implicit-shared — no forced deep copy. Keep softLoading
            // so cheap→full / pyramid upgrade still runs after the warm paint.
            // The bitmap is about to change; the previous pair's badge is not
            // this image's PSNR/SSIM.
            view->setSoftLoading(true);
            if (m_session)
                m_session->displayState.noteStandIn(i);
            view->setMetricBadge(QString());
            tagPaneContent(i);
            const auto paint =
                mviewer::ui::softPaintGeometry(seed.image.size(), seed.sourceSize, seed.sourceRect);
            view->setImage(seed.image, paint.sourceSize, paint.sourceRect);
            if (oldSource.isValid() && oldSource == paint.sourceSize)
                view->setTransform(oldScale, oldOffset);
        }
    }
    // Consumed once panes matched; keep unmatched for a later layout.
    std::vector<mviewer::ui::CompareWarmSeed> leftover;
    leftover.reserve(m_pendingWarmSeeds.size());
    for (const auto &seed : m_pendingWarmSeeds)
    {
        bool matched = false;
        for (const auto &path : m_comparePaths)
        {
            if (path == seed.path)
            {
                matched = true;
                break;
            }
        }
        if (!matched)
            leftover.push_back(seed);
    }
    m_pendingWarmSeeds = std::move(leftover);
    update();
}

CompareWorkspace::DisplayRequest CompareWorkspace::buildPaneDisplayRequest(int pane,
                                                                           bool preferCheap) const
{
    if (!preferCheap)
        return sourceDisplayRequest(pane);
    const mviewer::ui::CompareDisplayPlanningInput input = displayPlanningInput(pane);
    if (input.sourceWidth <= 0 || input.sourceHeight <= 0)
        return sourceDisplayRequest(pane);
    const auto cheap = mviewer::ui::planCompareDisplayCheap(input);
    if (!cheap.isValid())
        return sourceDisplayRequest(pane);
    DisplayRequest req;
    req.target = QSize(cheap.targetWidth, cheap.targetHeight);
    req.sourceRect = QRect(cheap.sourceRect.x, cheap.sourceRect.y, cheap.sourceRect.width,
                           cheap.sourceRect.height);
    req.region = cheap.region;
    req.provisional = true;
    return req;
}
