#pragma once

#include "core/image/rawplain/PlainRawFormat.h"
#include "core/image/yuv/YuvFormat.h"
#include "core/image/yuv/YuvToRgb.h"
#include "core/scheduler/TaskScheduler.h"

#include <QImage>
#include <QPixmap>
#include <QSize>
#include <QString>
#include <QWidget>

#include <cstdint>
#include <functional>
#include <memory>

class QLabel;
class QResizeEvent;
class QSlider;
class QTimer;
class QToolButton;

namespace mviewer::ui
{

// Live thumbnail for the plain RAW and YUV parameter dialogs. Param edits
// restart a short debounce, then a Thumbnail-pool task decodes with the
// dialog's current (possibly unsaved) parameters. Results are applied only
// on the GUI thread and only for the latest generation.
class RawParamsPreviewWidget : public QWidget
{
    Q_OBJECT

  public:
    enum class Kind : std::uint8_t
    {
        PlainRaw,
        Yuv
    };

    enum class ViewMode : std::uint8_t
    {
        Fit,
        OneToOneCenter
    };

    // Thumbnail canvas. Fit scales into this pane; 1:1 shows the center.
    static constexpr int kPreviewEdge = 280;
    static constexpr int kPreviewPaneHeight = 260;

    // Stand-in for file I/O. Invoked on the worker thread when set.
    struct TestDecodeRequest
    {
        std::uint64_t generation = 0;
        Kind kind = Kind::PlainRaw;
        ViewMode viewMode = ViewMode::Fit;
        QString path;
        qint64 fileSize = 0;
        int frameIndex = 0;
        int frameAnchor = 0;
        mviewer::core::rawplain::Params rawParams;
        mviewer::core::rawplain::DumpKind dumpKind = mviewer::core::rawplain::DumpKind::Sensor;
        mviewer::core::yuv::Format yuvFormat;
        mviewer::core::yuv::ChromaUpsample chroma = mviewer::core::yuv::ChromaUpsample::Bilinear;
    };

    struct TestDecodeResult
    {
        QImage image;
        QString error;
        int durationMs = -1; // < 0 -> the widget measures worker time
    };

    using TestDecodeFn = std::function<TestDecodeResult(const TestDecodeRequest &)>;

    explicit RawParamsPreviewWidget(Kind kind, QWidget *parent = nullptr);
    ~RawParamsPreviewWidget() override;

    QSize sizeHint() const override;
    QSize minimumSizeHint() const override;

    void setSourcePath(const QString &path);
    void setFileSize(qint64 size);
    void setRawParams(const mviewer::core::rawplain::Params &params,
                      mviewer::core::rawplain::DumpKind kind);
    void setYuvFormat(const mviewer::core::yuv::Format &format,
                      mviewer::core::yuv::ChromaUpsample up);
    void scheduleRefresh();
    void setDebounceMs(int ms);
    int debounceMs() const;
    std::uint64_t generation() const;
    std::uint64_t appliedGeneration() const;
    ViewMode viewMode() const;
    void setViewMode(ViewMode mode);
    void cycleCfa();
    void swapUvOrder();
    void setFrameAnchor(int which);
    int frameAnchor() const;
    QString statusText() const;
    QPixmap previewPixmap() const;
    void setTestDecode(TestDecodeFn fn);

  signals:
    void rawParamsEdited(const mviewer::core::rawplain::Params &params);
    void yuvFormatEdited(const mviewer::core::yuv::Format &format);

  protected:
    void resizeEvent(QResizeEvent *event) override;

  private:
    struct Mailbox;

    void buildUi();
    void updateToolVisibility();
    void syncFitButton();
    void syncSwapText();
    void setStatus(const QString &text);
    void clearPixmap();
    QSize previewTarget() const;
    void showPixmap(const QPixmap &source);
    TestDecodeRequest captureRequest() const;
    void submitDecode();
    void applyDecoded(std::uint64_t generation, const TestDecodeResult &result);
    // Worker results are posted here. Only the GUI thread calls applyDecoded.
    static void drainMailbox(const std::shared_ptr<Mailbox> &box);
    static void deliverMailbox(const std::shared_ptr<Mailbox> &box);
    static void postResult(const std::shared_ptr<Mailbox> &box, std::uint64_t generation,
                           TestDecodeResult result);
    static void runPreviewJob(const TestDecodeRequest &request, const TestDecodeFn &hook,
                              const std::shared_ptr<Mailbox> &box,
                              const TaskScheduler::TaskContext &ctx);

    Kind m_kind;
    ViewMode m_viewMode = ViewMode::Fit;
    int m_debounceMs = 100;
    int m_frameAnchor = 0;
    std::uint64_t m_generation = 0;
    std::uint64_t m_appliedGeneration = 0;
    std::uint64_t m_submittedGeneration = 0;
    bool m_inPresent = false;
    QString m_path;
    qint64 m_fileSize = 0;
    mviewer::core::rawplain::Params m_raw;
    mviewer::core::rawplain::DumpKind m_dumpKind = mviewer::core::rawplain::DumpKind::Sensor;
    mviewer::core::yuv::Format m_yuv;
    mviewer::core::yuv::ChromaUpsample m_chroma = mviewer::core::yuv::ChromaUpsample::Bilinear;
    TestDecodeFn m_hook;
    TaskScheduler::TaskHandle m_task;
    std::shared_ptr<Mailbox> m_box;
    QTimer *m_timer = nullptr;
    QLabel *m_image = nullptr;
    QLabel *m_status = nullptr;
    QToolButton *m_fit = nullptr;
    QToolButton *m_cfa = nullptr;
    QToolButton *m_swap = nullptr;
    QSlider *m_frame = nullptr;
    QPixmap m_source;
    QPixmap m_shown;
};

} // namespace mviewer::ui
