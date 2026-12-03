#pragma once

#include "core/analysis/PixelGridSample.h"
#include "core/image/rawplain/PlainRawInspect.h"
#include "core/image/yuv/YuvPlaneRender.h"

#include <QString>
#include <QWidget>

class QAbstractButton;
class QButtonGroup;
class QCheckBox;
class QPushButton;
class QToolButton;

namespace mviewer::ui
{

// On-canvas plane switcher for plain RAW and YUV. Hidden for every other path.
// Keys are handled by the viewer and Compare, not by this widget.
class RawInspectBar : public QWidget
{
    Q_OBJECT

  public:
    explicit RawInspectBar(QWidget *parent = nullptr);

    void setPath(const QString &path);
    QString path() const
    {
        return m_path;
    }

    void setRawOptions(const mviewer::core::rawplain::RawInspectOptions &opts);
    mviewer::core::rawplain::RawInspectOptions rawOptions() const
    {
        return m_raw;
    }

    void setYuvOptions(const mviewer::core::yuv::YuvPlaneRenderOptions &opts);
    mviewer::core::yuv::YuvPlaneRenderOptions yuvOptions() const
    {
        return m_yuv;
    }

    void setShowPixelValues(bool on);
    bool showPixelValues() const;

  signals:
    void rawOptionsChanged(const mviewer::core::rawplain::RawInspectOptions &opts);
    void yuvOptionsChanged(const mviewer::core::yuv::YuvPlaneRenderOptions &opts);
    void pixelValuesChanged(bool on);
    void paramsRequested(const QString &path);

  private:
    void buildUi();
    void connectControls();
    void applyKindVisibility();
    void syncModeButtons();
    void onModeClicked(int id);

    QString m_path;
    mviewer::PixelGridInspectKind m_kind = mviewer::PixelGridInspectKind::None;
    mviewer::core::rawplain::RawInspectOptions m_raw;
    mviewer::core::yuv::YuvPlaneRenderOptions m_yuv;
    bool m_updating = false;

    QButtonGroup *m_modes = nullptr;
    QToolButton *m_rgb = nullptr;
    QToolButton *m_mosaic = nullptr;
    QToolButton *m_r = nullptr;
    QToolButton *m_gr = nullptr;
    QToolButton *m_gb = nullptr;
    QToolButton *m_b = nullptr;
    QToolButton *m_grGb = nullptr;
    QToolButton *m_split = nullptr;
    QToolButton *m_y = nullptr;
    QToolButton *m_u = nullptr;
    QToolButton *m_v = nullptr;
    QToolButton *m_chroma = nullptr;
    QCheckBox *m_subtract = nullptr;
    QCheckBox *m_linear = nullptr;
    QCheckBox *m_values = nullptr;
    QCheckBox *m_falseColor = nullptr;
    QPushButton *m_params = nullptr;
};

} // namespace mviewer::ui
