#include "widgets/rawinspectbar.h"

#include "core/analysis/PixelGridSample.h"

#include <QButtonGroup>
#include <QCheckBox>
#include <QHBoxLayout>
#include <QPushButton>
#include <QToolButton>

namespace mviewer::ui
{
namespace
{

constexpr int kIdRgb = 0;
constexpr int kIdMosaic = 1;
constexpr int kIdR = 2;
constexpr int kIdGr = 3;
constexpr int kIdGb = 4;
constexpr int kIdB = 5;
constexpr int kIdGrGb = 6;
constexpr int kIdSplit = 7;
constexpr int kIdY = 8;
constexpr int kIdU = 9;
constexpr int kIdV = 10;
constexpr int kIdChroma = 11;

using mviewer::core::rawplain::RawViewMode;
using mviewer::core::yuv::YuvViewMode;

QToolButton *makeModeButton(QWidget *parent, const QString &name, const QString &text,
                            const QString &tip)
{
    auto *button = new QToolButton(parent);
    button->setObjectName(name);
    button->setText(text);
    button->setToolTip(tip);
    button->setCheckable(true);
    button->setAutoRaise(true);
    button->setFocusPolicy(Qt::NoFocus);
    return button;
}

RawViewMode rawModeFromId(int id)
{
    switch (id)
    {
    case kIdMosaic:
        return RawViewMode::RawMosaicGray;
    case kIdR:
        return RawViewMode::PlaneR;
    case kIdGr:
        return RawViewMode::PlaneGr;
    case kIdGb:
        return RawViewMode::PlaneGb;
    case kIdB:
        return RawViewMode::PlaneB;
    case kIdGrGb:
        return RawViewMode::GrGbDiff;
    case kIdSplit:
        return RawViewMode::SplitQuad;
    default:
        return RawViewMode::DemosaicRgb;
    }
}

YuvViewMode yuvModeFromId(int id)
{
    switch (id)
    {
    case kIdY:
        return YuvViewMode::PlaneY;
    case kIdU:
        return YuvViewMode::PlaneU;
    case kIdV:
        return YuvViewMode::PlaneV;
    case kIdChroma:
        return YuvViewMode::ChromaUV;
    case kIdSplit:
        return YuvViewMode::SplitYuv;
    default:
        return YuvViewMode::Rgb;
    }
}

int idForRawMode(RawViewMode mode)
{
    switch (mode)
    {
    case RawViewMode::RawMosaicGray:
        return kIdMosaic;
    case RawViewMode::PlaneR:
        return kIdR;
    case RawViewMode::PlaneGr:
        return kIdGr;
    case RawViewMode::PlaneGb:
        return kIdGb;
    case RawViewMode::PlaneB:
        return kIdB;
    case RawViewMode::GrGbDiff:
        return kIdGrGb;
    case RawViewMode::SplitQuad:
        return kIdSplit;
    case RawViewMode::DemosaicRgb:
        return kIdRgb;
    }
    return kIdRgb;
}

int idForYuvMode(YuvViewMode mode)
{
    switch (mode)
    {
    case YuvViewMode::PlaneY:
        return kIdY;
    case YuvViewMode::PlaneU:
        return kIdU;
    case YuvViewMode::PlaneV:
        return kIdV;
    case YuvViewMode::ChromaUV:
        return kIdChroma;
    case YuvViewMode::SplitYuv:
        return kIdSplit;
    case YuvViewMode::Rgb:
        return kIdRgb;
    }
    return kIdRgb;
}

} // namespace

RawInspectBar::RawInspectBar(QWidget *parent) : QWidget(parent)
{
    setObjectName(QStringLiteral("rawInspectBar"));
    // Same floating-card QSS as DisplayAdjustPanel (QWidget#rawInspectBar).
    setAttribute(Qt::WA_StyledBackground, true);
    setFocusPolicy(Qt::NoFocus);
    m_raw.keepFullCanvas = true;
    buildUi();
    connectControls();
    syncModeButtons();
    hide();
}

void RawInspectBar::buildUi()
{
    m_modes = new QButtonGroup(this);
    m_modes->setExclusive(true);

    m_rgb = makeModeButton(this, QStringLiteral("rawInspectModeRgb"), tr("RGB"), tr("RGB (Alt+0)"));
    m_mosaic = makeModeButton(this, QStringLiteral("rawInspectModeMosaic"), tr("Mosaic"),
                              tr("Mosaic (Alt+1)"));
    m_r = makeModeButton(this, QStringLiteral("rawInspectModeR"), tr("R"), tr("Red plane (Alt+2)"));
    m_gr =
        makeModeButton(this, QStringLiteral("rawInspectModeGr"), tr("Gr"), tr("Gr plane (Alt+3)"));
    m_gb =
        makeModeButton(this, QStringLiteral("rawInspectModeGb"), tr("Gb"), tr("Gb plane (Alt+4)"));
    m_b =
        makeModeButton(this, QStringLiteral("rawInspectModeB"), tr("B"), tr("Blue plane (Alt+5)"));
    m_grGb = makeModeButton(this, QStringLiteral("rawInspectModeGrGb"), tr("Gr-Gb"),
                            tr("Gr-Gb difference (Alt+6)"));
    m_split = makeModeButton(this, QStringLiteral("rawInspectModeSplit"), tr("2×2"),
                             tr("2×2 split (Alt+7 RAW, Alt+5 YUV)"));
    m_y = makeModeButton(this, QStringLiteral("rawInspectModeY"), tr("Y"), tr("Y plane (Alt+1)"));
    m_u = makeModeButton(this, QStringLiteral("rawInspectModeU"), tr("U"), tr("U plane (Alt+2)"));
    m_v = makeModeButton(this, QStringLiteral("rawInspectModeV"), tr("V"), tr("V plane (Alt+3)"));
    m_chroma = makeModeButton(this, QStringLiteral("rawInspectModeChroma"), tr("Chroma UV"),
                              tr("Chroma UV (Alt+4)"));

    const QToolButton *buttons[] = {m_rgb,  m_mosaic, m_r, m_gr, m_gb, m_b,
                                    m_grGb, m_split,  m_y, m_u,  m_v,  m_chroma};
    const int ids[] = {kIdRgb,  kIdMosaic, kIdR, kIdGr, kIdGb, kIdB,
                       kIdGrGb, kIdSplit,  kIdY, kIdU,  kIdV,  kIdChroma};
    auto *row = new QHBoxLayout(this);
    row->setContentsMargins(8, 4, 8, 4);
    row->setSpacing(4);
    for (int i = 0; i < 12; ++i)
    {
        m_modes->addButton(const_cast<QToolButton *>(buttons[i]), ids[i]);
        row->addWidget(const_cast<QToolButton *>(buttons[i]));
    }

    m_subtract = new QCheckBox(tr("Subtract black"), this);
    m_subtract->setObjectName(QStringLiteral("rawInspectSubtractBlack"));
    m_subtract->setToolTip(tr("Subtract the sensor black level"));
    m_subtract->setChecked(m_raw.subtractBlackLevel);
    m_subtract->setFocusPolicy(Qt::NoFocus);

    m_linear = new QCheckBox(tr("Linear"), this);
    m_linear->setObjectName(QStringLiteral("rawInspectLinear"));
    m_linear->setToolTip(tr("Linear: skip white balance and sRGB gamma"));
    m_linear->setChecked(!m_raw.applyWbAndGamma);
    m_linear->setFocusPolicy(Qt::NoFocus);

    m_falseColor = new QCheckBox(tr("False color"), this);
    m_falseColor->setObjectName(QStringLiteral("rawInspectFalseColor"));
    m_falseColor->setToolTip(tr("False-color chroma"));
    m_falseColor->setChecked(m_yuv.falseColorChroma);
    m_falseColor->setFocusPolicy(Qt::NoFocus);

    m_values = new QCheckBox(tr("Pixel values"), this);
    m_values->setObjectName(QStringLiteral("rawInspectPixelValues"));
    m_values->setToolTip(tr("Show pixel values (V)"));
    m_values->setChecked(true);
    m_values->setFocusPolicy(Qt::NoFocus);

    m_params = new QPushButton(tr("Params…"), this);
    m_params->setObjectName(QStringLiteral("rawInspectParamsButton"));
    m_params->setToolTip(tr("Edit RAW or YUV parameters"));
    m_params->setFocusPolicy(Qt::NoFocus);

    row->addWidget(m_subtract);
    row->addWidget(m_linear);
    row->addWidget(m_falseColor);
    row->addWidget(m_values);
    row->addWidget(m_params);
}

void RawInspectBar::connectControls()
{
    connect(m_modes, &QButtonGroup::idClicked, this, &RawInspectBar::onModeClicked);
    connect(m_subtract, &QCheckBox::toggled, this,
            [this](bool on)
            {
                if (m_updating)
                    return;
                m_raw.subtractBlackLevel = on;
                emit rawOptionsChanged(m_raw);
            });
    connect(m_linear, &QCheckBox::toggled, this,
            [this](bool on)
            {
                if (m_updating)
                    return;
                m_raw.applyWbAndGamma = !on;
                emit rawOptionsChanged(m_raw);
            });
    connect(m_falseColor, &QCheckBox::toggled, this,
            [this](bool on)
            {
                if (m_updating)
                    return;
                m_yuv.falseColorChroma = on;
                emit yuvOptionsChanged(m_yuv);
            });
    connect(m_values, &QCheckBox::toggled, this,
            [this](bool on)
            {
                if (m_updating)
                    return;
                emit pixelValuesChanged(on);
            });
    connect(m_params, &QPushButton::clicked, this,
            [this]()
            {
                if (!m_path.isEmpty())
                    emit paramsRequested(m_path);
            });
}

void RawInspectBar::setPath(const QString &path)
{
    m_path = path;
    m_kind = mviewer::pixelGridInspectKind(path.toUtf8().toStdString());
    if (m_kind == mviewer::PixelGridInspectKind::None)
    {
        hide();
        return;
    }
    applyKindVisibility();
    syncModeButtons();
    show();
}

void RawInspectBar::setRawOptions(const mviewer::core::rawplain::RawInspectOptions &opts)
{
    m_updating = true;
    m_raw = opts;
    m_raw.keepFullCanvas = true;
    m_subtract->setChecked(m_raw.subtractBlackLevel);
    m_linear->setChecked(!m_raw.applyWbAndGamma);
    if (m_kind == mviewer::PixelGridInspectKind::PlainRaw)
        syncModeButtons();
    m_updating = false;
}

void RawInspectBar::setYuvOptions(const mviewer::core::yuv::YuvPlaneRenderOptions &opts)
{
    m_updating = true;
    m_yuv = opts;
    m_falseColor->setChecked(m_yuv.falseColorChroma);
    if (m_kind == mviewer::PixelGridInspectKind::Yuv)
        syncModeButtons();
    m_updating = false;
}

void RawInspectBar::setShowPixelValues(bool on)
{
    m_updating = true;
    m_values->setChecked(on);
    m_updating = false;
}

bool RawInspectBar::showPixelValues() const
{
    return m_values->isChecked();
}

void RawInspectBar::applyKindVisibility()
{
    const bool raw = m_kind == mviewer::PixelGridInspectKind::PlainRaw;
    m_mosaic->setVisible(raw);
    m_r->setVisible(raw);
    m_gr->setVisible(raw);
    m_gb->setVisible(raw);
    m_b->setVisible(raw);
    m_grGb->setVisible(raw);
    m_subtract->setVisible(raw);
    m_linear->setVisible(raw);
    m_y->setVisible(!raw);
    m_u->setVisible(!raw);
    m_v->setVisible(!raw);
    m_chroma->setVisible(!raw);
    m_falseColor->setVisible(!raw);
    m_rgb->setVisible(true);
    m_split->setVisible(true);
    m_values->setVisible(true);
    m_params->setVisible(true);
}

void RawInspectBar::syncModeButtons()
{
    const int id = m_kind == mviewer::PixelGridInspectKind::Yuv ? idForYuvMode(m_yuv.mode)
                                                                : idForRawMode(m_raw.mode);
    if (QAbstractButton *button = m_modes->button(id))
    {
        m_updating = true;
        button->setChecked(true);
        m_updating = false;
    }
}

void RawInspectBar::onModeClicked(int id)
{
    if (m_updating)
        return;
    if (m_kind == mviewer::PixelGridInspectKind::PlainRaw)
    {
        m_raw.mode = rawModeFromId(id);
        m_raw.keepFullCanvas = true;
        emit rawOptionsChanged(m_raw);
        return;
    }
    if (m_kind == mviewer::PixelGridInspectKind::Yuv)
    {
        m_yuv.mode = yuvModeFromId(id);
        emit yuvOptionsChanged(m_yuv);
    }
}

} // namespace mviewer::ui
