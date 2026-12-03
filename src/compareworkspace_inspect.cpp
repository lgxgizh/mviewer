#include "compareworkspace_p.h"

#include "core/analysis/PixelGridSample.h"
#include "core/analysis/RawInspectRender.h"
#include "core/image/QtConvert.h"
#include "core/image/rawplain/PlainRawFile.h"
#include "core/image/yuv/YuvSampleProbe.h"
#include "rawinspect_keys.h"

#include <QComboBox>
#include <QCoreApplication>
#include <QHBoxLayout>
#include <QMetaObject>
#include <QPointer>

#include <atomic>
#include <chrono>
#include <memory>
#include <utility>

// Compare inspect plane. Separate from d->channelCombo (Shift+1..6 OverlayMode).
// Each RAW or YUV pane renders from its own cached samples. JPEG panes stay
// on the default RGB LOD. Nothing is written to DiskCache or ImageRepository.

namespace
{

constexpr int kPack = 16;

using mviewer::core::rawplain::RawViewMode;
using mviewer::core::yuv::YuvViewMode;

struct PaneDelivery
{
    mviewer::CachedInspectImage rendered;
    QImage image;
};

void addPlaneItem(QComboBox *combo, int kind, int mode, const QString &label)
{
    combo->addItem(label, kind * kPack + mode);
}

void addRawPlaneItems(QComboBox *combo, bool both)
{
    const int kind = static_cast<int>(mviewer::PixelGridInspectKind::PlainRaw);
    addPlaneItem(combo, kind, static_cast<int>(RawViewMode::DemosaicRgb),
                 both ? QCoreApplication::translate("RawInspectBar", "RAW RGB")
                      : QCoreApplication::translate("RawInspectBar", "RGB"));
    addPlaneItem(combo, kind, static_cast<int>(RawViewMode::RawMosaicGray),
                 QCoreApplication::translate("RawInspectBar", "Mosaic"));
    addPlaneItem(combo, kind, static_cast<int>(RawViewMode::PlaneR),
                 QCoreApplication::translate("RawInspectBar", "R"));
    addPlaneItem(combo, kind, static_cast<int>(RawViewMode::PlaneGr),
                 QCoreApplication::translate("RawInspectBar", "Gr"));
    addPlaneItem(combo, kind, static_cast<int>(RawViewMode::PlaneGb),
                 QCoreApplication::translate("RawInspectBar", "Gb"));
    addPlaneItem(combo, kind, static_cast<int>(RawViewMode::PlaneB),
                 QCoreApplication::translate("RawInspectBar", "B"));
    addPlaneItem(combo, kind, static_cast<int>(RawViewMode::GrGbDiff),
                 QCoreApplication::translate("RawInspectBar", "Gr-Gb"));
    addPlaneItem(combo, kind, static_cast<int>(RawViewMode::SplitQuad),
                 both ? QCoreApplication::translate("RawInspectBar", "RAW 2×2")
                      : QCoreApplication::translate("RawInspectBar", "2×2"));
}

void addYuvPlaneItems(QComboBox *combo, bool both)
{
    const int kind = static_cast<int>(mviewer::PixelGridInspectKind::Yuv);
    addPlaneItem(combo, kind, static_cast<int>(YuvViewMode::Rgb),
                 both ? QCoreApplication::translate("RawInspectBar", "YUV RGB")
                      : QCoreApplication::translate("RawInspectBar", "RGB"));
    addPlaneItem(combo, kind, static_cast<int>(YuvViewMode::PlaneY),
                 QCoreApplication::translate("RawInspectBar", "Y"));
    addPlaneItem(combo, kind, static_cast<int>(YuvViewMode::PlaneU),
                 QCoreApplication::translate("RawInspectBar", "U"));
    addPlaneItem(combo, kind, static_cast<int>(YuvViewMode::PlaneV),
                 QCoreApplication::translate("RawInspectBar", "V"));
    addPlaneItem(combo, kind, static_cast<int>(YuvViewMode::ChromaUV),
                 QCoreApplication::translate("RawInspectBar", "Chroma UV"));
    addPlaneItem(combo, kind, static_cast<int>(YuvViewMode::SplitYuv),
                 both ? QCoreApplication::translate("RawInspectBar", "YUV 2×2")
                      : QCoreApplication::translate("RawInspectBar", "2×2"));
}

} // namespace

struct CompareInspectChrome
{
    QComboBox *combo = nullptr;
    mviewer::core::rawplain::RawInspectOptions raw;
    mviewer::core::yuv::YuvPlaneRenderOptions yuv;
    bool showPixelValues = true;
    bool syncing = false;
    int kindMask = 0;
    int lastKind = static_cast<int>(mviewer::PixelGridInspectKind::PlainRaw);
    std::uint64_t generation = 0;
    std::vector<TaskScheduler::TaskHandle> tasks;
    std::shared_ptr<std::atomic<bool>> alive = std::make_shared<std::atomic<bool>>(true);
    std::uint64_t rawHook = 0;
    std::uint64_t yuvHook = 0;
    bool hooksArmed = false;
    // Set before member teardown. `d` is destroyed before ~QWidget deletes the
    // child combo, so the slot must not run after this.
    bool closing = false;

    void disarm();

    ~CompareInspectChrome()
    {
        disarm();
    }
};

void CompareInspectChrome::disarm()
{
    closing = true;
    if (alive)
        alive->store(false, std::memory_order_release);
    if (rawHook != 0)
    {
        mviewer::core::rawplain::removeOnPlainRawSampleFillDone(rawHook);
        rawHook = 0;
    }
    if (yuvHook != 0)
    {
        mviewer::core::yuv::YuvSampleProbe::instance().removeOnFillDone(yuvHook);
        yuvHook = 0;
    }
    hooksArmed = false;
    for (auto &task : tasks)
        TaskScheduler::cancel(task);
    tasks.clear();
    ++generation;
}

namespace
{

void syncInspectCombo(CompareInspectChrome &chrome)
{
    if (!chrome.combo)
        return;
    const int mode = chrome.lastKind == static_cast<int>(mviewer::PixelGridInspectKind::Yuv)
                         ? static_cast<int>(chrome.yuv.mode)
                         : static_cast<int>(chrome.raw.mode);
    const int index = chrome.combo->findData(chrome.lastKind * kPack + mode);
    chrome.syncing = true;
    if (index >= 0)
        chrome.combo->setCurrentIndex(index);
    chrome.syncing = false;
}

void rebuildInspectItems(CompareInspectChrome &chrome, int mask)
{
    chrome.kindMask = mask;
    if ((mask & 1) == 0)
        chrome.lastKind = static_cast<int>(mviewer::PixelGridInspectKind::Yuv);
    else if ((mask & 2) == 0)
        chrome.lastKind = static_cast<int>(mviewer::PixelGridInspectKind::PlainRaw);
    if (!chrome.combo)
        return;
    chrome.syncing = true;
    chrome.combo->clear();
    const bool both = mask == 3;
    if ((mask & 1) != 0)
        addRawPlaneItems(chrome.combo, both);
    if ((mask & 2) != 0)
        addYuvPlaneItems(chrome.combo, both);
    chrome.syncing = false;
    syncInspectCombo(chrome);
}

int inspectKindMask(const std::vector<std::string> &paths)
{
    int mask = 0;
    for (const std::string &path : paths)
    {
        const auto kind = mviewer::pixelGridInspectKind(path);
        if (kind == mviewer::PixelGridInspectKind::PlainRaw)
            mask |= 1;
        else if (kind == mviewer::PixelGridInspectKind::Yuv)
            mask |= 2;
    }
    return mask;
}

bool inspectWorkOutstanding(const CompareInspectChrome &chrome, const QList<RawImageView *> &views)
{
    if (!chrome.tasks.empty())
        return true;
    for (RawImageView *view : views)
    {
        if (view && view->hasInspectRaster())
            return true;
    }
    return false;
}

bool inspectAlive(const CompareInspectChrome &chrome)
{
    return chrome.alive && chrome.alive->load(std::memory_order_acquire);
}

} // namespace

CompareWorkspace::Private::Private() = default;
CompareWorkspace::Private::~Private() = default;

void CompareWorkspace::armInspectFillHooks()
{
    if (!d->inspect || d->inspect->closing || d->inspect->hooksArmed)
        return;
    CompareInspectChrome &chrome = *d->inspect;
    if (!chrome.alive)
        chrome.alive = std::make_shared<std::atomic<bool>>(true);
    if (!chrome.alive->load(std::memory_order_acquire))
        return;
    chrome.hooksArmed = true;
    QPointer<CompareWorkspace> guard(this);
    const std::shared_ptr<std::atomic<bool>> alive = chrome.alive;
    const auto retry = [guard, alive]()
    {
        if (!alive || !alive->load(std::memory_order_acquire) || !guard)
            return;
        guard->retryInspectAfterFill();
    };
    chrome.rawHook = mviewer::core::rawplain::addOnPlainRawSampleFillDone(retry);
    chrome.yuvHook = mviewer::core::yuv::YuvSampleProbe::instance().addOnFillDone(retry);
}

void CompareWorkspace::addInspectPlaneControl(QHBoxLayout *toolLayout)
{
    if (!d->inspect)
    {
        d->inspect = std::make_unique<CompareInspectChrome>();
        d->inspect->raw.keepFullCanvas = true;
    }
    auto *combo = new QComboBox(this);
    combo->setObjectName(QStringLiteral("compareInspectPlaneCombo"));
    combo->setFocusPolicy(Qt::NoFocus);
    combo->setMaximumWidth(180);
    combo->setToolTip(QCoreApplication::translate(
        "RawInspectBar", "Switch the RAW or YUV inspect plane for every matching pane"));
    combo->hide();
    d->inspect->combo = combo;
    connect(combo, QOverload<int>::of(&QComboBox::currentIndexChanged), this,
            [this](int)
            {
                if (!d->inspect || d->inspect->closing || d->inspect->syncing || !d->inspect->combo)
                    return;
                if (!inspectAlive(*d->inspect))
                    return;
                const int packed = d->inspect->combo->currentData().toInt();
                const int kind = packed / 16;
                const int mode = packed % 16;
                d->inspect->lastKind = kind;
                if (kind == static_cast<int>(mviewer::PixelGridInspectKind::PlainRaw))
                    d->inspect->raw.mode = static_cast<RawViewMode>(mode);
                else if (kind == static_cast<int>(mviewer::PixelGridInspectKind::Yuv))
                    d->inspect->yuv.mode = static_cast<YuvViewMode>(mode);
                d->inspect->raw.keepFullCanvas = true;
                scheduleInspectPaneRenders();
            });
    if (toolLayout)
        toolLayout->addWidget(combo);
}

void CompareWorkspace::shutdownInspect()
{
    if (!d->inspect)
        return;
    CompareInspectChrome &chrome = *d->inspect;
    // The combo outlives `d` (~QWidget deletes children after members). Block
    // its slot before that, or currentIndexChanged submits work after cancel.
    if (chrome.combo)
        chrome.combo->blockSignals(true);
    chrome.disarm();
    if (chrome.combo)
    {
        chrome.combo->disconnect(this);
        chrome.combo = nullptr;
    }
}

void CompareWorkspace::drainDecodePoolAfterCancel()
{
    // Soft cancel does not stop a decode already inside DiskCache::put. Join
    // the decode pool before per-thread SQLite connections are torn down.
    TaskScheduler::instance().drain(TaskScheduler::DecodePool, std::chrono::seconds(30));
}

void CompareWorkspace::setInspectPlane(int kind, int mode)
{
    if (!d->inspect || d->inspect->closing)
        return;
    if (kind == static_cast<int>(mviewer::PixelGridInspectKind::PlainRaw))
        d->inspect->raw.mode = static_cast<RawViewMode>(mode);
    else if (kind == static_cast<int>(mviewer::PixelGridInspectKind::Yuv))
        d->inspect->yuv.mode = static_cast<YuvViewMode>(mode);
    else
        return;
    d->inspect->raw.keepFullCanvas = true;
    d->inspect->lastKind = kind;
    syncInspectCombo(*d->inspect);
    scheduleInspectPaneRenders();
}

int CompareWorkspace::inspectPlaneMode(int kind) const
{
    if (!d->inspect)
        return 0;
    if (kind == static_cast<int>(mviewer::PixelGridInspectKind::PlainRaw))
        return static_cast<int>(d->inspect->raw.mode);
    if (kind == static_cast<int>(mviewer::PixelGridInspectKind::Yuv))
        return static_cast<int>(d->inspect->yuv.mode);
    return 0;
}

void CompareWorkspace::refreshInspectPlaneUi()
{
    if (!d->inspect || !d->inspect->combo || d->inspect->closing)
        return;
    const int mask = inspectKindMask(m_comparePaths);
    if (mask == 0)
    {
        d->inspect->kindMask = 0;
        d->inspect->combo->hide();
        // JPEG/PNG has no inspect plane. Skip the render walk unless a previous
        // RAW/YUV raster or task still needs to be dropped.
        if (inspectWorkOutstanding(*d->inspect, m_cellViews))
            scheduleInspectPaneRenders();
        return;
    }
    if (mask != d->inspect->kindMask)
        rebuildInspectItems(*d->inspect, mask);
    else
        syncInspectCombo(*d->inspect);
    d->inspect->combo->show();
    scheduleInspectPaneRenders();
}

void CompareWorkspace::applyInspectPixelValues()
{
    if (!d->inspect || d->inspect->closing)
        return;
    const int count = static_cast<int>(m_cellViews.size());
    for (int i = 0; i < count; ++i)
    {
        RawImageView *view = m_cellViews.at(i);
        if (!view)
            continue;
        const std::string path = i < static_cast<int>(m_comparePaths.size())
                                     ? m_comparePaths[static_cast<size_t>(i)]
                                     : view->pixelGridSourcePath().toUtf8().toStdString();
        const auto decision = mviewer::decidePaneInspect(mviewer::pixelGridInspectKind(path),
                                                         d->inspect->raw, d->inspect->yuv);
        if (decision.touchPixelValues)
            view->setShowPixelValues(d->inspect->showPixelValues);
    }
}

bool CompareWorkspace::handleInspectCompareKey(QKeyEvent *event)
{
    if (!event || !d->inspect || d->inspect->closing)
        return false;
    bool anyRaw = false;
    bool anyYuv = false;
    for (const std::string &path : m_comparePaths)
    {
        const auto kind = mviewer::pixelGridInspectKind(path);
        anyRaw = anyRaw || kind == mviewer::PixelGridInspectKind::PlainRaw;
        anyYuv = anyYuv || kind == mviewer::PixelGridInspectKind::Yuv;
    }
    if (!anyRaw && !anyYuv)
        return false;
    const auto rawAction =
        anyRaw ? mviewer::mapInspectShortcutQt(mviewer::PixelGridInspectKind::PlainRaw,
                                               event->key(), event->modifiers())
               : mviewer::InspectAction{};
    const auto yuvAction = anyYuv
                               ? mviewer::mapInspectShortcutQt(mviewer::PixelGridInspectKind::Yuv,
                                                               event->key(), event->modifiers())
                               : mviewer::InspectAction{};
    const bool toggle = rawAction.kind == mviewer::InspectActionKind::TogglePixelValues ||
                        yuvAction.kind == mviewer::InspectActionKind::TogglePixelValues;
    if (toggle)
    {
        if (!event->isAutoRepeat())
        {
            d->inspect->showPixelValues = !d->inspect->showPixelValues;
            applyInspectPixelValues();
        }
        return true;
    }
    const bool rawMode = rawAction.kind == mviewer::InspectActionKind::SetRawMode;
    const bool yuvMode = yuvAction.kind == mviewer::InspectActionKind::SetYuvMode;
    if (!rawMode && !yuvMode)
        return false;
    if (event->isAutoRepeat())
        return true;
    if (rawMode)
    {
        d->inspect->raw.mode = rawAction.rawMode;
        d->inspect->raw.keepFullCanvas = true;
        d->inspect->lastKind = static_cast<int>(mviewer::PixelGridInspectKind::PlainRaw);
    }
    if (yuvMode)
    {
        d->inspect->yuv.mode = yuvAction.yuvMode;
        if (!rawMode)
            d->inspect->lastKind = static_cast<int>(mviewer::PixelGridInspectKind::Yuv);
    }
    syncInspectCombo(*d->inspect);
    scheduleInspectPaneRenders();
    return true;
}

void CompareWorkspace::retryInspectAfterFill()
{
    if (!d->inspect || d->inspect->closing || !inspectAlive(*d->inspect))
        return;
    const bool rawPlane = d->inspect->raw.mode != RawViewMode::DemosaicRgb;
    const bool yuvPlane = d->inspect->yuv.mode != YuvViewMode::Rgb;
    if (!rawPlane && !yuvPlane)
        return;
    bool need = false;
    const int count = static_cast<int>(m_cellViews.size());
    for (int i = 0; i < count; ++i)
    {
        RawImageView *view = m_cellViews.at(i);
        if (!view || view->hasInspectRaster())
            continue;
        const std::string path = i < static_cast<int>(m_comparePaths.size())
                                     ? m_comparePaths[static_cast<size_t>(i)]
                                     : view->pixelGridSourcePath().toUtf8().toStdString();
        const auto decision = mviewer::decidePaneInspect(mviewer::pixelGridInspectKind(path),
                                                         d->inspect->raw, d->inspect->yuv);
        if (decision.replaceRaster)
            need = true;
    }
    if (need)
        fillInspectPanes(false);
}

void CompareWorkspace::scheduleInspectPaneRenders()
{
    if (!d->inspect || d->inspect->closing)
        return;
    fillInspectPanes(true);
}

void CompareWorkspace::fillInspectPanes(bool resetRaster)
{
    if (!d->inspect)
        return;
    auto *chrome = d->inspect.get();
    if (chrome->closing)
        return;
    if (!chrome->alive)
        chrome->alive = std::make_shared<std::atomic<bool>>(true);
    if (!chrome->alive->load(std::memory_order_acquire))
        return;
    ++chrome->generation;
    for (auto &task : chrome->tasks)
        TaskScheduler::cancel(task);
    chrome->tasks.clear();
    const std::uint64_t generation = chrome->generation;
    const auto raw = chrome->raw;
    const auto yuv = chrome->yuv;
    const std::shared_ptr<std::atomic<bool>> alive = chrome->alive;
    bool wantAsync = false;
    const int count = static_cast<int>(m_cellViews.size());
    for (int i = 0; i < count; ++i)
    {
        RawImageView *view = m_cellViews.at(i);
        if (!view)
            continue;
        const std::string path = i < static_cast<int>(m_comparePaths.size())
                                     ? m_comparePaths[static_cast<size_t>(i)]
                                     : view->pixelGridSourcePath().toUtf8().toStdString();
        const auto decision =
            mviewer::decidePaneInspect(mviewer::pixelGridInspectKind(path), raw, yuv);
        if (decision.touchPixelValues)
            view->setShowPixelValues(chrome->showPixelValues);
        if (!decision.replaceRaster)
        {
            view->clearInspectRaster();
            continue;
        }
        if (!resetRaster && view->hasInspectRaster())
            continue;
        view->clearInspectRaster();
        wantAsync = true;
        const int frame = view->pixelGridFrameIndex();
        const QString qpath = QString::fromStdString(path);
        auto delivery = std::make_shared<PaneDelivery>();
        QPointer<CompareWorkspace> guard(this);
        chrome->tasks.push_back(TaskScheduler::instance().submit(
            TaskScheduler::Priority::Analysis,
            [path, frame, decision, delivery](const TaskScheduler::TaskContext &ctx)
            {
                if (ctx.isCancelled())
                    return;
                try
                {
                    delivery->rendered =
                        mviewer::renderCachedInspect(path, frame, decision.raw, decision.yuv);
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
            [guard, alive, generation, i, qpath, delivery]()
            {
                if (!qApp)
                    return;
                QMetaObject::invokeMethod(
                    qApp,
                    [guard, alive, generation, i, qpath, delivery]()
                    {
                        if (!alive || !alive->load(std::memory_order_acquire))
                            return;
                        CompareWorkspace *workspace = guard.data();
                        if (!workspace)
                            return;
                        if (!delivery->rendered.ready)
                            return;
                        workspace->applyInspectPaneRaster(i, generation, qpath, delivery->image,
                                                          delivery->rendered.sourceW,
                                                          delivery->rendered.sourceH);
                    },
                    Qt::QueuedConnection);
            }));
    }
    if (wantAsync)
        armInspectFillHooks();
}

void CompareWorkspace::applyInspectPaneRaster(int index, std::uint64_t generation,
                                              const QString &path, const QImage &image, int sourceW,
                                              int sourceH)
{
    if (!d->inspect || d->inspect->closing || !inspectAlive(*d->inspect) ||
        d->inspect->generation != generation)
        return;
    if (index < 0 || index >= m_cellViews.size() || image.isNull())
        return;
    if (!mviewer::inspectRasterKeepsView(sourceW, sourceH, image.width(), image.height()))
        return;
    RawImageView *view = m_cellViews.at(index);
    if (!view)
        return;
    const std::string current = index < static_cast<int>(m_comparePaths.size())
                                    ? m_comparePaths[static_cast<size_t>(index)]
                                    : std::string();
    if (!current.empty() && QString::fromStdString(current) != path)
        return;
    if (view->sourceSize().isValid() && (view->sourceSize().width() != image.width() ||
                                         view->sourceSize().height() != image.height()))
        return;
    view->setInspectRaster(image);
}
