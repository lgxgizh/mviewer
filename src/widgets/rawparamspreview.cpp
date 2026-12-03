#include "widgets/rawparamspreview.h"
#include "widgets/rawparamspreview_decode.h"

#include "core/MainThreadDispatcher.h"

#include <QCoreApplication>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QMetaObject>
#include <QPointer>
#include <QResizeEvent>
#include <QSignalBlocker>
#include <QSizePolicy>
#include <QSlider>
#include <QThread>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <limits>
#include <mutex>
#include <optional>
#include <utility>

namespace mviewer::ui
{

namespace rawplain = mviewer::core::rawplain;
namespace yuv = mviewer::core::yuv;

struct RawParamsPreviewWidget::Mailbox
{
    std::mutex mu;
    std::atomic<bool> alive{true};
    QPointer<RawParamsPreviewWidget> self;
    struct Item
    {
        std::uint64_t generation = 0;
        TestDecodeResult result;
    };
    std::optional<Item> item;
};

namespace
{

int elapsedMs(std::chrono::steady_clock::time_point started)
{
    const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
                             std::chrono::steady_clock::now() - started)
                             .count();
    if (elapsed <= 0)
    {
        return 0;
    }
    constexpr auto kMax =
        static_cast<std::chrono::milliseconds::rep>(std::numeric_limits<int>::max());
    if (elapsed > kMax)
    {
        return std::numeric_limits<int>::max();
    }
    return static_cast<int>(elapsed);
}

} // namespace

void RawParamsPreviewWidget::drainMailbox(const std::shared_ptr<Mailbox> &box)
{
    if (!box || !box->alive.load(std::memory_order_acquire))
    {
        return;
    }
    Mailbox::Item item;
    {
        std::lock_guard<std::mutex> lock(box->mu);
        if (!box->alive.load(std::memory_order_acquire) || !box->item.has_value())
        {
            return;
        }
        item = std::move(*box->item);
        box->item.reset();
    }
    if (box->self.isNull())
    {
        return;
    }
    box->self->applyDecoded(item.generation, item.result);
}

void RawParamsPreviewWidget::deliverMailbox(const std::shared_ptr<Mailbox> &box)
{
    QCoreApplication *app = QCoreApplication::instance();
    if (app == nullptr || !box)
    {
        return;
    }
    if (QThread::currentThread() != app->thread())
    {
        QMetaObject::invokeMethod(app, [box]() { deliverMailbox(box); }, Qt::QueuedConnection);
        return;
    }
    drainMailbox(box);
}

void RawParamsPreviewWidget::postResult(const std::shared_ptr<Mailbox> &box,
                                        std::uint64_t generation, TestDecodeResult result)
{
    if (!box)
    {
        return;
    }
    {
        std::lock_guard<std::mutex> lock(box->mu);
        if (!box->alive.load(std::memory_order_acquire))
        {
            return;
        }
        if (!box->item.has_value() || generation >= box->item->generation)
        {
            Mailbox::Item item;
            item.generation = generation;
            item.result = std::move(result);
            box->item = std::move(item);
        }
    }
    mvcore::postToMainThread([box]() { deliverMailbox(box); });
}

void RawParamsPreviewWidget::runPreviewJob(const TestDecodeRequest &request,
                                           const TestDecodeFn &hook,
                                           const std::shared_ptr<Mailbox> &box,
                                           const TaskScheduler::TaskContext &ctx)
{
    if (!box || ctx.isCancelled() || !box->alive.load(std::memory_order_acquire))
    {
        return;
    }
    const auto started = std::chrono::steady_clock::now();
    TestDecodeResult result;
    if (hook)
    {
        result = hook(request);
    }
    else
    {
        result = previewdecode::decode(request);
    }
    if (ctx.isCancelled() || !box->alive.load(std::memory_order_acquire))
    {
        return;
    }
    if (result.durationMs < 0)
    {
        result.durationMs = elapsedMs(started);
    }
    if (!result.image.isNull())
    {
        result.image = result.image.copy();
    }
    postResult(box, request.generation, std::move(result));
}

RawParamsPreviewWidget::RawParamsPreviewWidget(Kind kind, QWidget *parent)
    : QWidget(parent), m_kind(kind), m_box(std::make_shared<Mailbox>())
{
    m_box->self = this;
    setObjectName(QStringLiteral("rawParamsPreview"));
    buildUi();
    m_timer = new QTimer(this);
    m_timer->setSingleShot(true);
    connect(m_timer, &QTimer::timeout, this, &RawParamsPreviewWidget::submitDecode);
    setStatus(tr("Preview is available when this dialog is opened from a file."));
}

RawParamsPreviewWidget::~RawParamsPreviewWidget()
{
    if (m_timer != nullptr)
    {
        m_timer->stop();
    }
    if (m_box)
    {
        m_box->alive.store(false, std::memory_order_release);
    }
    if (m_task)
    {
        TaskScheduler::cancel(m_task);
        m_task.reset();
    }
    if (m_box)
    {
        std::lock_guard<std::mutex> lock(m_box->mu);
        m_box->item.reset();
        m_box->self.clear();
    }
}

void RawParamsPreviewWidget::buildUi()
{
    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(4);

    auto *tools = new QHBoxLayout;
    tools->setContentsMargins(0, 0, 0, 0);
    m_fit = new QToolButton(this);
    m_fit->setObjectName(QStringLiteral("rawParamsPreviewFitToggle"));
    m_fit->setCheckable(true);
    m_fit->setToolTip(tr("Fit the thumbnail, or show the center at 1:1"));
    tools->addWidget(m_fit);
    connect(m_fit, &QToolButton::toggled, this, [this](bool checked)
            { setViewMode(checked ? ViewMode::OneToOneCenter : ViewMode::Fit); });

    m_cfa = new QToolButton(this);
    m_cfa->setObjectName(QStringLiteral("rawParamsPreviewCycleCfa"));
    m_cfa->setText(tr("CFA"));
    m_cfa->setToolTip(tr("Cycle the Bayer pattern"));
    tools->addWidget(m_cfa);
    connect(m_cfa, &QToolButton::clicked, this, &RawParamsPreviewWidget::cycleCfa);

    m_swap = new QToolButton(this);
    m_swap->setObjectName(QStringLiteral("rawParamsPreviewSwapUv"));
    m_swap->setToolTip(tr("Swap U and V order"));
    tools->addWidget(m_swap);
    connect(m_swap, &QToolButton::clicked, this, &RawParamsPreviewWidget::swapUvOrder);

    m_frame = new QSlider(Qt::Horizontal, this);
    m_frame->setObjectName(QStringLiteral("rawParamsPreviewFrame"));
    m_frame->setRange(0, 2);
    m_frame->setSingleStep(1);
    m_frame->setPageStep(1);
    m_frame->setMaximumWidth(120);
    m_frame->setToolTip(tr("Preview the first, middle, or last frame"));
    tools->addWidget(m_frame, 1);
    connect(m_frame, &QSlider::valueChanged, this, [this](int value) { setFrameAnchor(value); });
    root->addLayout(tools);

    m_image = new QLabel(this);
    m_image->setObjectName(m_kind == Kind::PlainRaw ? QStringLiteral("plainRawParamsPreview")
                                                    : QStringLiteral("yuvParamsPreview"));
    m_image->setAlignment(Qt::AlignCenter);
    // Below the 280px pane so a narrow dialog can stack this column.
    m_image->setMinimumSize(160, 120);
    m_image->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    m_image->setFrameShape(QFrame::StyledPanel);
    m_image->setScaledContents(false);
    root->addWidget(m_image, 1);

    m_status = new QLabel(this);
    m_status->setObjectName(QStringLiteral("rawParamsPreviewStatus"));
    m_status->setWordWrap(true);
    root->addWidget(m_status);

    syncFitButton();
    syncSwapText();
    updateToolVisibility();
}

QSize RawParamsPreviewWidget::sizeHint() const
{
    return QSize(kPreviewEdge + 8, kPreviewPaneHeight + 72);
}

QSize RawParamsPreviewWidget::minimumSizeHint() const
{
    return QSize(200, 160);
}

void RawParamsPreviewWidget::updateToolVisibility()
{
    const bool raw = m_kind == Kind::PlainRaw;
    if (m_cfa != nullptr)
    {
        const bool showCfa =
            raw && m_dumpKind != rawplain::DumpKind::Gray && m_raw.cfa != rawplain::Cfa::Mono;
        m_cfa->setVisible(showCfa);
    }
    if (m_swap != nullptr)
    {
        m_swap->setVisible(!raw);
    }
    if (m_frame != nullptr)
    {
        m_frame->setVisible(!raw);
    }
}

void RawParamsPreviewWidget::syncFitButton()
{
    if (m_fit == nullptr)
    {
        return;
    }
    const bool oneToOne = m_viewMode == ViewMode::OneToOneCenter;
    const QSignalBlocker blocker(m_fit);
    m_fit->setChecked(oneToOne);
    m_fit->setText(oneToOne ? tr("1:1") : tr("Fit"));
}

void RawParamsPreviewWidget::syncSwapText()
{
    if (m_swap == nullptr)
    {
        return;
    }
    m_swap->setText(m_yuv.order == yuv::PlaneOrder::VU ? tr("VU") : tr("UV"));
}

void RawParamsPreviewWidget::setStatus(const QString &text)
{
    if (m_status != nullptr)
    {
        m_status->setText(text);
    }
}

void RawParamsPreviewWidget::clearPixmap()
{
    m_source = QPixmap();
    m_shown = QPixmap();
    if (m_image != nullptr)
    {
        m_image->setPixmap(QPixmap());
        m_image->setText(QString());
    }
}

QSize RawParamsPreviewWidget::previewTarget() const
{
    if (m_image != nullptr)
    {
        const QSize have = m_image->contentsRect().size();
        if (have.width() >= 2 && have.height() >= 2)
        {
            return have;
        }
    }
    return QSize(kPreviewEdge, kPreviewPaneHeight);
}

void RawParamsPreviewWidget::showPixmap(const QPixmap &source)
{
    m_source = source;
    if (source.isNull())
    {
        clearPixmap();
        return;
    }
    const QSize target = previewTarget();
    QPixmap shown = source;
    if (m_viewMode == ViewMode::Fit)
    {
        shown = source.scaled(target, Qt::KeepAspectRatio, Qt::FastTransformation);
    }
    else if (source.width() > target.width() || source.height() > target.height())
    {
        const int w = (std::min)(source.width(), target.width());
        const int h = (std::min)(source.height(), target.height());
        const int x = (source.width() - w) / 2;
        const int y = (source.height() - h) / 2;
        shown = source.copy(x, y, w, h);
    }
    m_shown = shown;
    if (m_image != nullptr)
    {
        m_image->setText(QString());
        m_image->setPixmap(m_shown);
    }
}

void RawParamsPreviewWidget::setSourcePath(const QString &path)
{
    if (m_path == path)
    {
        return;
    }
    m_path = path;
    scheduleRefresh();
}

void RawParamsPreviewWidget::setFileSize(qint64 size)
{
    if (m_fileSize == size)
    {
        return;
    }
    m_fileSize = size;
    scheduleRefresh();
}

void RawParamsPreviewWidget::setRawParams(const rawplain::Params &params, rawplain::DumpKind kind)
{
    if (m_kind != Kind::PlainRaw)
    {
        return;
    }
    const bool same = m_raw == params && m_dumpKind == kind;
    m_raw = params;
    m_dumpKind = kind;
    updateToolVisibility();
    if (!same)
    {
        scheduleRefresh();
    }
}

void RawParamsPreviewWidget::setYuvFormat(const yuv::Format &format, yuv::ChromaUpsample up)
{
    if (m_kind != Kind::Yuv)
    {
        return;
    }
    const bool same = m_yuv == format && m_chroma == up;
    m_yuv = format;
    m_chroma = up;
    syncSwapText();
    if (!same)
    {
        scheduleRefresh();
    }
}

void RawParamsPreviewWidget::setDebounceMs(int ms)
{
    m_debounceMs = ms < 0 ? 0 : ms;
}

int RawParamsPreviewWidget::debounceMs() const
{
    return m_debounceMs;
}

std::uint64_t RawParamsPreviewWidget::generation() const
{
    return m_generation;
}

std::uint64_t RawParamsPreviewWidget::appliedGeneration() const
{
    return m_appliedGeneration;
}

RawParamsPreviewWidget::ViewMode RawParamsPreviewWidget::viewMode() const
{
    return m_viewMode;
}

void RawParamsPreviewWidget::setViewMode(ViewMode mode)
{
    m_viewMode = mode;
    syncFitButton();
    scheduleRefresh();
}

void RawParamsPreviewWidget::cycleCfa()
{
    if (m_kind != Kind::PlainRaw || m_raw.cfa == rawplain::Cfa::Mono)
    {
        return;
    }
    switch (m_raw.cfa)
    {
    case rawplain::Cfa::RGGB:
        m_raw.cfa = rawplain::Cfa::BGGR;
        break;
    case rawplain::Cfa::BGGR:
        m_raw.cfa = rawplain::Cfa::GRBG;
        break;
    case rawplain::Cfa::GRBG:
        m_raw.cfa = rawplain::Cfa::GBRG;
        break;
    case rawplain::Cfa::GBRG:
        m_raw.cfa = rawplain::Cfa::RGGB;
        break;
    case rawplain::Cfa::Mono:
        return;
    }
    emit rawParamsEdited(m_raw);
    scheduleRefresh();
}

void RawParamsPreviewWidget::swapUvOrder()
{
    if (m_kind != Kind::Yuv || m_yuv.packing != yuv::Packing::None ||
        m_yuv.subsampling == yuv::Subsampling::S400)
    {
        return;
    }
    m_yuv.order = m_yuv.order == yuv::PlaneOrder::VU ? yuv::PlaneOrder::UV : yuv::PlaneOrder::VU;
    syncSwapText();
    emit yuvFormatEdited(m_yuv);
    scheduleRefresh();
}

void RawParamsPreviewWidget::setFrameAnchor(int which)
{
    if (m_kind != Kind::Yuv)
    {
        return;
    }
    int clamped = which;
    if (clamped < 0)
    {
        clamped = 0;
    }
    if (clamped > 2)
    {
        clamped = 2;
    }
    if (m_frame != nullptr && m_frame->value() != clamped)
    {
        const QSignalBlocker blocker(m_frame);
        m_frame->setValue(clamped);
    }
    if (m_frameAnchor == clamped)
    {
        return;
    }
    m_frameAnchor = clamped;
    scheduleRefresh();
}

int RawParamsPreviewWidget::frameAnchor() const
{
    return m_frameAnchor;
}

QString RawParamsPreviewWidget::statusText() const
{
    return m_status == nullptr ? QString() : m_status->text();
}

QPixmap RawParamsPreviewWidget::previewPixmap() const
{
    return m_shown;
}

void RawParamsPreviewWidget::setTestDecode(TestDecodeFn fn)
{
    m_hook = std::move(fn);
}

void RawParamsPreviewWidget::resizeEvent(QResizeEvent *event)
{
    if (m_inPresent)
    {
        QWidget::resizeEvent(event);
        return;
    }
    m_inPresent = true;
    QWidget::resizeEvent(event);
    if (!m_source.isNull())
    {
        showPixmap(m_source);
    }
    m_inPresent = false;
}

void RawParamsPreviewWidget::scheduleRefresh()
{
    ++m_generation;
    if (m_task)
    {
        TaskScheduler::cancel(m_task);
        m_task.reset();
    }
    if (m_path.isEmpty())
    {
        if (m_timer != nullptr)
        {
            m_timer->stop();
        }
        clearPixmap();
        setStatus(tr("Preview is available when this dialog is opened from a file."));
        return;
    }
    if (m_timer != nullptr)
    {
        m_timer->start(m_debounceMs);
    }
}

RawParamsPreviewWidget::TestDecodeRequest RawParamsPreviewWidget::captureRequest() const
{
    TestDecodeRequest req;
    req.generation = m_generation;
    req.kind = m_kind;
    req.viewMode = m_viewMode;
    req.path = m_path;
    req.fileSize = m_fileSize;
    req.frameAnchor = m_frameAnchor;
    req.rawParams = m_raw;
    req.dumpKind = m_dumpKind;
    req.yuvFormat = m_yuv;
    req.chroma = m_chroma;
    req.frameIndex =
        m_kind == Kind::Yuv ? previewdecode::frameIndex(m_yuv, m_fileSize, m_frameAnchor) : 0;
    return req;
}

void RawParamsPreviewWidget::submitDecode()
{
    if (m_path.isEmpty() || !m_box || !m_box->alive.load(std::memory_order_acquire))
    {
        return;
    }
    if (m_task && m_submittedGeneration == m_generation)
    {
        return;
    }
    const TestDecodeRequest request = captureRequest();
    const std::uint64_t generation = request.generation;
    m_task = TaskScheduler::instance().submit(
        TaskScheduler::Priority::Thumbnail,
        [request, hook = m_hook, box = m_box](const TaskScheduler::TaskContext &ctx)
        { runPreviewJob(request, hook, box, ctx); });
    m_submittedGeneration = generation;
    if (!m_task)
    {
        setStatus(tr("Preview unavailable"));
        return;
    }
    setStatus(tr("Updating preview…"));
}

void RawParamsPreviewWidget::applyDecoded(std::uint64_t generation, const TestDecodeResult &result)
{
    if (generation != m_generation)
    {
        return;
    }
    m_appliedGeneration = generation;
    if (result.image.isNull() || !result.error.isEmpty())
    {
        clearPixmap();
        setStatus(result.error.isEmpty() ? tr("Preview unavailable") : result.error);
        return;
    }
    showPixmap(QPixmap::fromImage(result.image));
    const int ms = result.durationMs < 0 ? 0 : result.durationMs;
    setStatus(tr("%1 ms").arg(ms));
}

} // namespace mviewer::ui
