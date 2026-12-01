#pragma once

#include <QWidget>

class QPushButton;
class QSlider;
class QLabel;
class QToolButton;

namespace mviewer::ui
{

// Live review adjustment controls (report feature 5): exposure, gamma,
// auto-stretch and a 3D LUT. The panel only mutates a
// mviewer::core::DisplayAdjust; the viewer pushes it into the display colour
// context, which invalidates the raster/tile caches and re-materializes.
class DisplayAdjustPanel : public QWidget
{
    Q_OBJECT

  public:
    explicit DisplayAdjustPanel(QWidget *parent = nullptr);

    void setExposure(double ev);
    void setGamma(double gamma);
    void setAutoStretch(bool on);
    void setLutLabel(const QString &label);
    void setLutToolTip(const QString &toolTip);
    void setLutLoaded(bool loaded);
    void requestClose()
    {
        emit closeRequested();
    }

  signals:
    void exposureChanged(double ev);
    void gammaChanged(double gamma);
    void autoStretchToggled(bool on);
    void loadLutRequested();
    void clearLutRequested();
    void resetRequested();
    void closeRequested();

  protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

  private:
    void updateReadout();

    QSlider *m_exposure = nullptr;
    QSlider *m_gamma = nullptr;
    QPushButton *m_autoStretch = nullptr;
    QPushButton *m_lut = nullptr;
    QPushButton *m_clearLut = nullptr;
    QPushButton *m_reset = nullptr;
    QToolButton *m_close = nullptr;
    QLabel *m_readout = nullptr;
};

} // namespace mviewer::ui
