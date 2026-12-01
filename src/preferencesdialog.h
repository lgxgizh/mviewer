#pragma once

#include <QDialog>

class QTabWidget;
class QComboBox;
class QSpinBox;
class QCheckBox;
class QSlider;
class QSettings;
class QFormLayout;
class YuvExtensionMapEditor;
class PlainRawParamsEditor;

// F1 (M22): centralized Preferences dialog. Reads/writes the existing QSettings
// keys plus the new toggles introduced by F2/F3/F4 (autoAlignBeforeDiff,
// defaultAnalysisOverlay). No new persistence layer — QSettings stays the
// single source of truth. Emits settingsChanged() so the main window can
// re-apply view/sort/slideshow live.
class PreferencesDialog : public QDialog
{
    Q_OBJECT
  public:
    explicit PreferencesDialog(QWidget *parent = nullptr);

  signals:
    void settingsChanged();

  protected:
    // Item 5: a small screen must not clip the page bar or the page content.
    void showEvent(QShowEvent *event) override;

  private slots:
    void accept() override;

  private:
    void addUiAppearanceRows(QFormLayout *gl);
    QWidget *buildGeneralTab(QSettings &s);
    void addGpuAccelerationRow(QFormLayout *gl, QSettings &s);
    void addCacheRows(QFormLayout *gl, QSettings &s);
    QWidget *buildCompareTab(QSettings &s);
    QWidget *buildAnalysisTab(QSettings &s);
    QWidget *buildYuvTab();
    QWidget *buildPlainRawTab();
    QWidget *buildGrayRawTab();

    QComboBox *m_uiTheme = nullptr;
    QComboBox *m_uiLanguage = nullptr;
    QComboBox *m_viewMode = nullptr;
    QComboBox *m_sortMode = nullptr;
    QSpinBox *m_thumbSize = nullptr;
    QSpinBox *m_slideshowInterval = nullptr;
    QCheckBox *m_slideshowWrap = nullptr;
    QCheckBox *m_confirmDelete = nullptr;
    QCheckBox *m_confirmFileTransfer = nullptr;
    QCheckBox *m_confirmModifyFile = nullptr;
    QCheckBox *m_autoAlign = nullptr;
    QCheckBox *m_gpuAcceleration = nullptr;
    QCheckBox *m_colorManagement = nullptr;
    QCheckBox *m_autoCheckUpdates = nullptr;
    QCheckBox *m_translucentSidebar = nullptr;
    QComboBox *m_rawDisplayPolicy = nullptr;
    QComboBox *m_analysisOverlay = nullptr;
    QSlider *m_zebraThreshold = nullptr;
    QSpinBox *m_diskCacheMb = nullptr;
    QSpinBox *m_thumbCacheMb = nullptr;
    YuvExtensionMapEditor *m_yuvExtensionMap = nullptr;
    PlainRawParamsEditor *m_plainRawDefaults = nullptr;
    PlainRawParamsEditor *m_grayRawDefaults = nullptr;
};
