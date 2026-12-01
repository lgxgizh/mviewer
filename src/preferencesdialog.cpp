#include "preferencesdialog.h"
#include "Language.h"
#include "Theme.h"
#include "ThemeIcons.h"
#include "ThemeMetrics.h"
#include "cache_settings.h"
#include "core/image/DiskCache.h"
#include "core/image/decoder/RawDecodePlan.h"
#include "core/image/rawplain/PlainRawFile.h"
#include "display/DisplayColorContextProvider.h"
#include "gpu/GpuTileUploader.h"
#include "plainrawparamseditor.h"
#include "plainrawsettings.h"
#include "platform/WindowChrome.h"
#include "thumbnailpanel.h"
#include "thumbnailprovider.h"
#include "yuvextensionmapeditor.h"
#include "yuvparamsettings.h"

#include <QButtonGroup>
#include <QCheckBox>
#include <QComboBox>
#include <QCursor>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QScreen>
#include <QScrollArea>
#include <QSettings>
#include <QSlider>
#include <QSpinBox>
#include <QStackedWidget>
#include <QToolButton>
#include <QVBoxLayout>
#include <algorithm>

void PreferencesDialog::addUiAppearanceRows(QFormLayout *gl)
{
    m_uiTheme = new QComboBox;
    m_uiTheme->setObjectName(QStringLiteral("preferencesUiTheme"));
    m_uiTheme->addItem(tr("Follow system (default)"),
                       static_cast<int>(mviewer::ui::ThemeMode::System));
    m_uiTheme->addItem(tr("Dark mode"), static_cast<int>(mviewer::ui::ThemeMode::Dark));
    m_uiTheme->addItem(tr("Light mode"), static_cast<int>(mviewer::ui::ThemeMode::Light));
    m_uiTheme->setToolTip(tr(
        "Follow system switches automatically with the Windows \"app mode\" dark/light setting"));
    m_uiTheme->setCurrentIndex(
        m_uiTheme->findData(static_cast<int>(mviewer::ui::Theme::currentTheme())));
    gl->addRow(tr("Interface theme"), m_uiTheme);

    m_uiLanguage = new QComboBox;
    m_uiLanguage->setObjectName(QStringLiteral("preferencesUiLanguage"));
    m_uiLanguage->addItem(tr("Follow system (default)"),
                          static_cast<int>(mviewer::ui::LanguageMode::System));
    m_uiLanguage->addItem(QStringLiteral("English"),
                          static_cast<int>(mviewer::ui::LanguageMode::English));
    // i18n-allow: language endonym (always shown in its own script)
    m_uiLanguage->addItem(QStringLiteral("简体中文"),
                          static_cast<int>(mviewer::ui::LanguageMode::ChineseSimplified));
    m_uiLanguage->setToolTip(tr("UI language. Takes effect immediately without restarting."));
    {
        QSettings langSettings;
        const auto lang = mviewer::ui::Language::languageModeFromKey(
            langSettings.value(QStringLiteral("uiLanguage"), QStringLiteral("system")).toString());
        const int langIdx = m_uiLanguage->findData(static_cast<int>(lang));
        m_uiLanguage->setCurrentIndex(langIdx >= 0 ? langIdx : 0);
    }
    gl->addRow(tr("UI language"), m_uiLanguage);
    auto *languageHint = new QLabel(tr("UI language switches immediately for open windows."));
    languageHint->setObjectName(QStringLiteral("preferencesUiLanguageHint"));
    gl->addRow(QString(), languageHint);
}

QWidget *PreferencesDialog::buildGeneralTab(QSettings &s)
{
    auto *general = new QWidget;
    auto *gl = new QFormLayout(general);

    addUiAppearanceRows(gl);

    m_viewMode = new QComboBox;
    struct VM
    {
        const char *name;
        ThumbnailPanel::ViewMode v;
    };
    static const VM kVM[] = {{QT_TR_NOOP("Thumbnails"), ThumbnailPanel::Thumbnail},
                             {QT_TR_NOOP("Large icons"), ThumbnailPanel::LargeIcon},
                             {QT_TR_NOOP("Small icons"), ThumbnailPanel::SmallIcon},
                             {QT_TR_NOOP("Details"), ThumbnailPanel::Details},
                             {QT_TR_NOOP("Filmstrip"), ThumbnailPanel::Filmstrip},
                             {QT_TR_NOOP("Compact"), ThumbnailPanel::Compact},
                             {QT_TR_NOOP("List"), ThumbnailPanel::List}};
    for (const auto &e : kVM)
        m_viewMode->addItem(tr(e.name), static_cast<int>(e.v));
    const int vmIdx = m_viewMode->findData(static_cast<int>(ThumbnailPanel::viewModeFromInt(
        s.value("thumbViewMode", ThumbnailPanel::Thumbnail).toInt())));
    m_viewMode->setCurrentIndex(vmIdx >= 0 ? vmIdx : 0);
    gl->addRow(tr("Default view mode"), m_viewMode);

    m_sortMode = new QComboBox;
    struct SM
    {
        const char *name;
        ThumbnailPanel::SortMode v;
    };
    static const SM kSM[] = {{QT_TR_NOOP("File Name"), ThumbnailPanel::SortName},
                             {QT_TR_NOOP("Date"), ThumbnailPanel::SortDate},
                             {QT_TR_NOOP("Size"), ThumbnailPanel::SortSize},
                             {QT_TR_NOOP("Resolution"), ThumbnailPanel::SortResolution},
                             {QT_TR_NOOP("Type"), ThumbnailPanel::SortType},
                             {QT_TR_NOOP("Camera"), ThumbnailPanel::SortCamera},
                             {QT_TR_NOOP("Lens"), ThumbnailPanel::SortLens}};
    for (const auto &e : kSM)
        m_sortMode->addItem(tr(e.name), static_cast<int>(e.v));
    const int smIdx =
        m_sortMode->findData(s.value("thumbSortMode", ThumbnailPanel::SortName).toInt());
    m_sortMode->setCurrentIndex(smIdx >= 0 ? smIdx : 0);
    gl->addRow(tr("Default sort"), m_sortMode);

    m_thumbSize = new QSpinBox;
    m_thumbSize->setRange(ThumbnailPanel::kMinThumbSize, ThumbnailPanel::kMaxThumbSize);
    m_thumbSize->setValue(
        std::clamp(s.value("thumbSize", ThumbnailPanel::kDefaultThumbSize).toInt(),
                   ThumbnailPanel::kMinThumbSize, ThumbnailPanel::kMaxThumbSize));
    gl->addRow(tr("Thumbnail size"), m_thumbSize);

    m_slideshowInterval = new QSpinBox;
    m_slideshowInterval->setRange(500, 30000);
    m_slideshowInterval->setSingleStep(500);
    m_slideshowInterval->setValue(
        std::clamp(s.value("slideshowInterval", 3000).toInt(), 500, 30000));
    gl->addRow(tr("Slideshow interval (ms)"), m_slideshowInterval);

    m_slideshowWrap = new QCheckBox(tr("Loop slideshow"));
    m_slideshowWrap->setChecked(s.value("slideshowWrap", true).toBool());
    gl->addRow(m_slideshowWrap);

    m_confirmDelete = new QCheckBox(tr("Confirm before delete"));
    m_confirmDelete->setChecked(s.value("confirmDelete", true).toBool());
    gl->addRow(m_confirmDelete);

    m_confirmFileTransfer = new QCheckBox(tr("Confirm before copying or moving files"));
    m_confirmFileTransfer->setChecked(s.value("confirmFileTransfer", true).toBool());
    gl->addRow(m_confirmFileTransfer);

    m_confirmModifyFile =
        new QCheckBox(tr("Confirm before modifying the original file (rotate/flip)"));
    m_confirmModifyFile->setChecked(s.value("confirmModifyFile", true).toBool());
    gl->addRow(m_confirmModifyFile);

    addGpuAccelerationRow(gl, s);

    m_colorManagement = new QCheckBox(tr("Enable color management (CMS)"));
    m_colorManagement->setToolTip(tr("When enabled, convert colors using the display ICC profile; "
                                     "when disabled, use native RGB/sRGB"));
    m_colorManagement->setChecked(s.value("display/colorManagement", true).toBool());
    gl->addRow(m_colorManagement);

    m_autoCheckUpdates = new QCheckBox(tr("Automatically check for updates on startup"));
    m_autoCheckUpdates->setObjectName(QStringLiteral("preferencesAutoCheckUpdates"));
    m_autoCheckUpdates->setToolTip(
        tr("Only notifies when a newer release exists; Help → Check for Updates still works."));
    m_autoCheckUpdates->setChecked(s.value(QStringLiteral("autoCheckUpdates"), true).toBool());
    gl->addRow(m_autoCheckUpdates);

    m_translucentSidebar = new QCheckBox(tr("Use translucent sidebar (Windows 11)"));
    m_translucentSidebar->setObjectName(QStringLiteral("preferencesTranslucentSidebar"));
    m_translucentSidebar->setToolTip(tr("Mica backdrop in the title bar. Needs Windows 11 "
                                        "22H2 or later; takes effect after restart."));
    m_translucentSidebar->setChecked(mviewer::platform::WindowChrome::translucentSidebarEnabled());
    m_translucentSidebar->setEnabled(mviewer::platform::WindowChrome::currentFeatures().mica ||
                                     m_translucentSidebar->isChecked());
    gl->addRow(m_translucentSidebar);

    m_rawDisplayPolicy = new QComboBox;
    m_rawDisplayPolicy->setObjectName(QStringLiteral("preferencesRawDisplayPolicy"));
    m_rawDisplayPolicy->addItem(tr("Prefer embedded preview (fast)"), 0);
    m_rawDisplayPolicy->addItem(tr("Full decode when the preview is under 90% of the sensor"), 1);
    m_rawDisplayPolicy->addItem(tr("Always decode full RAW"), 2);
    m_rawDisplayPolicy->setToolTip(
        tr("The camera JPEG preview is fast. A full demosaic uses the sensor. "
           "The default stays on the fast preview."));
    const int rawPolicy = s.value(QStringLiteral("raw/displayPolicy"), 0).toInt();
    const int rawIdx = m_rawDisplayPolicy->findData(rawPolicy);
    m_rawDisplayPolicy->setCurrentIndex(rawIdx >= 0 ? rawIdx : 0);
    gl->addRow(tr("RAW display"), m_rawDisplayPolicy);

    addCacheRows(gl, s);

    return general;
}

void PreferencesDialog::addGpuAccelerationRow(QFormLayout *gl, QSettings &s)
{
    m_gpuAcceleration = new QCheckBox(tr("Enable GPU hardware-accelerated rendering"));
    m_gpuAcceleration->setToolTip(
        tr("Takes effect after saving preferences, without restarting. "
           "The MVIEWER_GPU environment variable still overrides this setting."));
    m_gpuAcceleration->setChecked(s.value("gpuAcceleration", true).toBool());
    gl->addRow(m_gpuAcceleration);
}

// Review P2-3: disk cache limits and Clear caches (applied in accept()).
void PreferencesDialog::addCacheRows(QFormLayout *gl, QSettings &s)
{
    m_diskCacheMb = new QSpinBox;
    m_diskCacheMb->setRange(mviewer::ui::kDiskCacheMbMin, mviewer::ui::kDiskCacheMbMax);
    m_diskCacheMb->setSingleStep(mviewer::ui::kDiskCacheMbStep);
    m_diskCacheMb->setValue(std::clamp(
        s.value(mviewer::ui::kDiskCacheMaxMbKey, mviewer::ui::kDiskCacheMbDefault).toInt(),
        mviewer::ui::kDiskCacheMbMin, mviewer::ui::kDiskCacheMbMax));
    gl->addRow(tr("Decoded image disk cache limit (MB)"), m_diskCacheMb);

    m_thumbCacheMb = new QSpinBox;
    m_thumbCacheMb->setRange(mviewer::ui::kThumbCacheMbMin, mviewer::ui::kThumbCacheMbMax);
    m_thumbCacheMb->setSingleStep(mviewer::ui::kThumbCacheMbStep);
    m_thumbCacheMb->setValue(std::clamp(
        s.value(mviewer::ui::kThumbCacheMaxMbKey, mviewer::ui::kThumbCacheMbDefault).toInt(),
        mviewer::ui::kThumbCacheMbMin, mviewer::ui::kThumbCacheMbMax));
    gl->addRow(tr("Thumbnail disk cache limit (MB)"), m_thumbCacheMb);

    auto *clearCaches = new QPushButton(tr("Clear caches now"));
    connect(clearCaches, &QPushButton::clicked, this,
            [this]()
            {
                DiskCache::instance().clear();
                ThumbnailProvider::clearDiskCache();
                QMessageBox::information(this, tr("Caches cleared"),
                                         tr("Decoded image and thumbnail caches were cleared."));
            });
    gl->addRow(clearCaches);

    auto *cacheNote = new QLabel(
        tr("Decoded copies of viewed images are kept on disk to speed up reopening. Clearing "
           "removes them."));
    cacheNote->setWordWrap(true);
    gl->addRow(cacheNote);
}

QWidget *PreferencesDialog::buildCompareTab(QSettings &s)
{
    auto *compare = new QWidget;
    auto *cl = new QFormLayout(compare);
    m_autoAlign = new QCheckBox(tr("Auto-align by integer-pixel shift before comparison (eliminate "
                                   "translation misalignment)"));
    m_autoAlign->setChecked(s.value("autoAlignBeforeDiff", false).toBool());
    cl->addRow(m_autoAlign);
    return compare;
}

QWidget *PreferencesDialog::buildAnalysisTab(QSettings &s)
{
    auto *analysis = new QWidget;
    auto *al = new QFormLayout(analysis);
    m_analysisOverlay = new QComboBox;
    m_analysisOverlay->addItem(tr("None"), 0);
    m_analysisOverlay->addItem(tr("Over/underexposure zebra"), 1);
    m_analysisOverlay->addItem(tr("False Color"), 2);
    m_analysisOverlay->addItem(tr("R Channel"), 3);
    m_analysisOverlay->addItem(tr("G Channel"), 4);
    m_analysisOverlay->addItem(tr("B Channel"), 5);
    m_analysisOverlay->addItem(tr("Y Luminance"), 6);
    m_analysisOverlay->addItem(tr("V Channel"), 7);
    const int ovIdx = m_analysisOverlay->findData(s.value("defaultAnalysisOverlay", 0).toInt());
    m_analysisOverlay->setCurrentIndex(ovIdx >= 0 ? ovIdx : 0);
    al->addRow(tr("Default analysis overlay"), m_analysisOverlay);

    // F4 (M22): shared zebra threshold (1–40), persisted as "zebraThreshold".
    m_zebraThreshold = new QSlider(Qt::Horizontal);
    m_zebraThreshold->setRange(1, 40);
    m_zebraThreshold->setValue(std::clamp(s.value("zebraThreshold", 2).toInt(), 1, 40));
    auto *zbBox = new QWidget;
    auto *zbL = new QHBoxLayout(zbBox);
    zbL->setContentsMargins(0, 0, 0, 0);
    zbL->addWidget(m_zebraThreshold);
    auto *zbVal = new QLabel(QString::number(m_zebraThreshold->value()), this);
    zbL->addWidget(zbVal);
    connect(m_zebraThreshold, &QSlider::valueChanged, zbVal,
            [zbVal](int v) { zbVal->setText(QString::number(v)); });
    al->addRow(tr("Zebra threshold (1–40)"), zbBox);

    return analysis;
}

namespace
{

// macOS settings layout: labels right-aligned against their controls, one
// rhythm for row/column gaps on every page.
void polishFormLayouts(QWidget *page)
{
    namespace m = mviewer::ui::metrics;
    for (auto *form : page->findChildren<QFormLayout *>())
    {
        form->setLabelAlignment(Qt::AlignRight | Qt::AlignVCenter);
        form->setFormAlignment(Qt::AlignHCenter | Qt::AlignTop);
        form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
        form->setHorizontalSpacing(m::kDialogSpacing);
        form->setVerticalSpacing(m::kFormRowSpacing);
    }
}

bool commitGrayRawDefaults(QWidget *parent, PlainRawParamsEditor *editor)
{
    if (editor == nullptr)
    {
        return true;
    }
    const QString problem = editor->validationError();
    if (!problem.isEmpty())
    {
        QMessageBox::warning(parent, PreferencesDialog::tr("Gray defaults"), problem);
        return false;
    }
    const auto params = editor->params();
    const auto installed = mviewer::core::rawplain::PlainRawParamStore::instance().defaults(
        mviewer::core::rawplain::DumpKind::Gray);
    if (!(params == installed))
    {
        mviewer::ui::saveGrayRawDefaults(params);
    }
    return true;
}

} // namespace

// F1 (M22) Preferences dialog.
PreferencesDialog::PreferencesDialog(QWidget *parent) : QDialog(parent)
{
    namespace m = mviewer::ui::metrics;
    setWindowTitle(tr("Preferences"));
    resize(600, 520);
    QSettings s;

    // Page switcher: icon-over-label toolbar buttons (macOS System Settings
    // style) driving a stacked widget, instead of underline tabs.
    auto *pages = new QStackedWidget(this);
    pages->setObjectName(QStringLiteral("preferencesPages"));
    auto *pageBar = new QWidget(this);
    pageBar->setObjectName(QStringLiteral("preferencesPageBar"));
    pageBar->setAttribute(Qt::WA_StyledBackground, true);
    auto *pageBarLayout = new QHBoxLayout(pageBar);
    pageBarLayout->setContentsMargins(0, 0, 0, m::kSpace8);
    pageBarLayout->setSpacing(m::kSpace4);
    pageBarLayout->addStretch(1);
    auto *pageGroup = new QButtonGroup(this);
    pageGroup->setExclusive(true);

    struct Page
    {
        QWidget *widget;
        QString title;
        const char *icon;
        const char *objectName;
    };
    const Page kPages[] = {
        {buildGeneralTab(s), tr("General"), "view_grid", "preferencesPageGeneral"},
        {buildCompareTab(s), tr("Compare"), "compare", "preferencesPageCompare"},
        {buildAnalysisTab(s), tr("Analyze"), "histogram", "preferencesPageAnalyze"},
        {buildYuvTab(), tr("YUV"), "filter", "preferencesPageYuv"},
        {buildPlainRawTab(), tr("RAW"), "filter", "preferencesPageRaw"},
        {buildGrayRawTab(), tr("Gray"), "filter", "preferencesPageGray"},
    };
    for (const auto &page : kPages)
    {
        polishFormLayouts(page.widget);
        // Each page scrolls on its own: on a 1080p 125%/150% display the RAW or
        // General page used to overflow the dialog and push the buttons away.
        auto *pageScroll = new QScrollArea(pages);
        pageScroll->setWidgetResizable(true);
        pageScroll->setFrameShape(QFrame::NoFrame);
        pageScroll->setWidget(page.widget);
        const int index = pages->addWidget(pageScroll);
        auto *button = new QToolButton(pageBar);
        button->setObjectName(QLatin1String(page.objectName));
        button->setProperty("preferencesPage", true);
        button->setText(page.title);
        button->setIcon(mviewer::ui::toolbarIcon(page.icon));
        button->setIconSize(QSize(22, 22));
        button->setToolButtonStyle(Qt::ToolButtonTextUnderIcon);
        button->setCheckable(true);
        button->setAutoRaise(true);
        button->setFocusPolicy(Qt::TabFocus);
        pageGroup->addButton(button, index);
        pageBarLayout->addWidget(button);
    }
    pageBarLayout->addStretch(1);
    connect(pageGroup, &QButtonGroup::idClicked, pages, &QStackedWidget::setCurrentIndex);
    if (auto *first = pageGroup->button(0))
        first->setChecked(true);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    connect(buttons, &QDialogButtonBox::accepted, this, &PreferencesDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);

    auto *main = new QVBoxLayout(this);
    main->setContentsMargins(m::kDialogMargin, m::kSpace12, m::kDialogMargin, m::kDialogMargin);
    main->setSpacing(m::kDialogSpacing);
    main->addWidget(pageBar);
    main->addWidget(pages, 1);
    main->addWidget(buttons);
}

QWidget *PreferencesDialog::buildYuvTab()
{
    m_yuvExtensionMap = new YuvExtensionMapEditor(this);
    m_yuvExtensionMap->setRules(mviewer::core::yuv::extensionRules());
    return m_yuvExtensionMap;
}

QWidget *PreferencesDialog::buildPlainRawTab()
{
    // ADR 033: global defaults for headerless .raw sensor dumps. Right-click >
    // RAW Parameters... overrides them for one file in the current session.
    auto *page = new QWidget(this);
    auto *layout = new QVBoxLayout(page);
    auto *intro = new QLabel(
        tr("Defaults for plain .raw sensor dumps (no header). The size is read from the file "
           "name, e.g. name_4096x3072.raw, and checked against the file size. Right-click a "
           "file > RAW Parameters... to change one file for this session."),
        page);
    intro->setWordWrap(true);
    layout->addWidget(intro);
    m_plainRawDefaults = new PlainRawParamsEditor(PlainRawParamsEditor::Mode::Defaults, page);
    m_plainRawDefaults->setObjectName(QStringLiteral("preferencesPlainRawDefaults"));
    m_plainRawDefaults->setParams(
        mviewer::core::rawplain::PlainRawParamStore::instance().defaults());
    layout->addWidget(m_plainRawDefaults);
    layout->addStretch(1);
    return page;
}

QWidget *PreferencesDialog::buildGrayRawTab()
{
    // ADR 034: global defaults for headerless .gray / .grey files. Right-click >
    // Gray Parameters... overrides them for one file in the current session.
    auto *page = new QWidget(this);
    auto *layout = new QVBoxLayout(page);
    auto *intro =
        new QLabel(tr("Defaults for headerless grayscale .gray / .grey files. "
                      "The size is read from the file name, e.g. scan_1024x768.gray, "
                      "and checked against the file size. Right-click a file > Gray Parameters... "
                      "to change one file for this session."),
                   page);
    intro->setWordWrap(true);
    layout->addWidget(intro);
    m_grayRawDefaults = new PlainRawParamsEditor(PlainRawParamsEditor::Mode::Defaults, page,
                                                 mviewer::core::rawplain::DumpKind::Gray);
    m_grayRawDefaults->setObjectName(QStringLiteral("preferencesGrayRawDefaults"));
    m_grayRawDefaults->setParams(mviewer::core::rawplain::PlainRawParamStore::instance().defaults(
        mviewer::core::rawplain::DumpKind::Gray));
    layout->addWidget(m_grayRawDefaults);
    layout->addStretch(1);
    return page;
}

void PreferencesDialog::accept()
{
    if (m_plainRawDefaults)
    {
        const QString problem = m_plainRawDefaults->validationError();
        if (!problem.isEmpty())
        {
            QMessageBox::warning(this, tr("RAW defaults"), problem);
            return;
        }
        const auto params = m_plainRawDefaults->params();
        if (!(params == mviewer::core::rawplain::PlainRawParamStore::instance().defaults()))
            mviewer::ui::savePlainRawDefaults(params);
    }
    if (!commitGrayRawDefaults(this, m_grayRawDefaults))
        return;
    if (m_yuvExtensionMap)
    {
        const QString problem = m_yuvExtensionMap->validationError();
        if (!problem.isEmpty())
        {
            QMessageBox::warning(this, tr("YUV file extensions"), problem);
            return;
        }
        const auto rules = m_yuvExtensionMap->rules();
        if (rules != mviewer::core::yuv::extensionRules())
            mviewer::ui::saveYuvExtensionMap(rules);
    }
    QSettings s;
    if (m_uiTheme)
    {
        // Re-applying an unchanged theme restyles the whole app (visible
        // flash); only switch when the user picked a different mode.
        const auto mode = static_cast<mviewer::ui::ThemeMode>(m_uiTheme->currentData().toInt());
        if (mode != mviewer::ui::Theme::currentTheme())
            mviewer::ui::Theme::applyTheme(mode);
    }
    if (m_uiLanguage)
    {
        const auto lang =
            static_cast<mviewer::ui::LanguageMode>(m_uiLanguage->currentData().toInt());
        if (lang != mviewer::ui::Language::current())
            mviewer::ui::Language::apply(lang);
    }
    s.setValue("thumbViewMode", m_viewMode->currentData().toInt());
    s.setValue("thumbSortMode", m_sortMode->currentData().toInt());
    s.setValue("thumbSize", m_thumbSize->value());
    s.setValue("slideshowInterval", m_slideshowInterval->value());
    s.setValue("slideshowWrap", m_slideshowWrap->isChecked());
    s.setValue("confirmDelete", m_confirmDelete->isChecked());
    s.setValue("confirmFileTransfer", m_confirmFileTransfer->isChecked());
    s.setValue("confirmModifyFile", m_confirmModifyFile->isChecked());
    s.setValue("gpuAcceleration", m_gpuAcceleration->isChecked());
    s.setValue("autoAlignBeforeDiff", m_autoAlign->isChecked());
    s.setValue("defaultAnalysisOverlay", m_analysisOverlay->currentData().toInt());
    s.setValue("zebraThreshold", m_zebraThreshold->value());
    const bool colorManagement = m_colorManagement->isChecked();
    s.setValue("display/colorManagement", colorManagement);
    s.setValue(QStringLiteral("autoCheckUpdates"), m_autoCheckUpdates->isChecked());
    mviewer::platform::WindowChrome::setTranslucentSidebarEnabled(
        m_translucentSidebar->isChecked());
    const int rawPolicy = m_rawDisplayPolicy ? m_rawDisplayPolicy->currentData().toInt() : 0;
    s.setValue(QStringLiteral("raw/displayPolicy"), rawPolicy);
    mviewer::core::setRawDisplayPolicy(mviewer::core::rawDisplayPolicyFromInt(rawPolicy));
    if (m_diskCacheMb)
        s.setValue(mviewer::ui::kDiskCacheMaxMbKey, m_diskCacheMb->value());
    if (m_thumbCacheMb)
        s.setValue(mviewer::ui::kThumbCacheMaxMbKey, m_thumbCacheMb->value());
    s.sync();
    mviewer::ui::applyCacheSettings();
    GpuTileUploader::resetEnabledCache();
    DisplayColorContextProvider::setColorManagementEnabled(colorManagement);
    emit settingsChanged();
    QDialog::accept();
}

void PreferencesDialog::showEvent(QShowEvent *event)
{
    QDialog::showEvent(event);
    // Item 5: on a small screen the 480x420 default (and the icon-over-label
    // page bar) used to run past the work area. Fit the dialog to the screen
    // and let the page bar wrap instead of clipping.
    const QScreen *screen = QGuiApplication::screenAt(QCursor::pos());
    if (!screen)
        screen = this->screen();
    if (!screen)
        return;
    const QRect avail = screen->availableGeometry();
    if (avail.isValid() && !avail.isEmpty())
        resize(std::min(width(), avail.width()), std::min(height(), avail.height()));
}
