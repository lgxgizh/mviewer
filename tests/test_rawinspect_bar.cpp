// NOLINTBEGIN
// Offscreen Phase 4 bar, pose, compare plane, and Qt shortcut adapter.

#include "compareworkspace.h"
#include "core/analysis/PixelGridSample.h"
#include "core/image/rawplain/PlainRawFile.h"
#include "core/image/rawplain/PlainRawInspect.h"
#include "core/image/yuv/YuvPlaneRender.h"
#include "core/image/yuv/YuvSampleProbe.h"
#include "core/scheduler/TaskScheduler.h"
#include "imageviewer.h"
#include "rawinspect_keys.h"
#include "widgets/rawimageview.h"
#include "widgets/rawinspectbar.h"

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QKeyEvent>
#include <QPushButton>
#include <QToolButton>

#include <atomic>
#include <chrono>
#include <cstdio>
#include <thread>

static int g_failures = 0;
#define CHECK(cond)                                                                                \
    do                                                                                             \
    {                                                                                              \
        if (!(cond))                                                                               \
        {                                                                                          \
            std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);                            \
            ++g_failures;                                                                          \
        }                                                                                          \
    } while (0)

using mviewer::InspectActionKind;
using mviewer::InspectMods;
using mviewer::PixelGridInspectKind;
using mviewer::core::rawplain::RawViewMode;
using mviewer::core::yuv::YuvViewMode;

void testBarVisibility()
{
    std::atomic<int> opens{0};
    mviewer::core::rawplain::setPlainRawSampleOpenHook([&]() { opens.fetch_add(1); });
    mviewer::core::yuv::YuvSampleProbe::instance().setOpenHook([&]() { opens.fetch_add(1); });

    mviewer::ui::RawInspectBar bar;
    CHECK(bar.objectName() == QLatin1String("rawInspectBar"));
    bar.setPath(QStringLiteral("photo.jpg"));
    CHECK(bar.isHidden());
    bar.setPath(QStringLiteral("photo.png"));
    CHECK(bar.isHidden());
    bar.setPath(QStringLiteral("notes.txt"));
    CHECK(bar.isHidden());
    CHECK(opens.load() == 0);

    bar.setPath(QStringLiteral("sensor.raw"));
    CHECK(!bar.isHidden());
    auto *mosaic = bar.findChild<QToolButton *>(QStringLiteral("rawInspectModeMosaic"));
    auto *yButton = bar.findChild<QToolButton *>(QStringLiteral("rawInspectModeY"));
    auto *subtract = bar.findChild<QCheckBox *>(QStringLiteral("rawInspectSubtractBlack"));
    auto *linear = bar.findChild<QCheckBox *>(QStringLiteral("rawInspectLinear"));
    auto *values = bar.findChild<QCheckBox *>(QStringLiteral("rawInspectPixelValues"));
    auto *falseColor = bar.findChild<QCheckBox *>(QStringLiteral("rawInspectFalseColor"));
    CHECK(mosaic && !mosaic->isHidden());
    CHECK(yButton && yButton->isHidden());
    CHECK(subtract && subtract->isChecked() && !subtract->isHidden());
    CHECK(linear && linear->isChecked());
    CHECK(values && values->isChecked());
    CHECK(falseColor && falseColor->isHidden() && !falseColor->isChecked());
    CHECK(bar.rawOptions().mode == RawViewMode::DemosaicRgb);
    CHECK(bar.rawOptions().subtractBlackLevel);
    CHECK(!bar.rawOptions().applyWbAndGamma);

    mosaic->click();
    CHECK(bar.rawOptions().mode == RawViewMode::RawMosaicGray);
    CHECK(bar.rawOptions().keepFullCanvas);

    QString paramsPath;
    QObject::connect(&bar, &mviewer::ui::RawInspectBar::paramsRequested,
                     [&](const QString &path) { paramsPath = path; });
    auto *params = bar.findChild<QPushButton *>(QStringLiteral("rawInspectParamsButton"));
    CHECK(params != nullptr);
    if (params)
        params->click();
    CHECK(paramsPath == QLatin1String("sensor.raw"));

    bar.setPath(QStringLiteral("clip.y4m"));
    CHECK(!bar.isHidden());
    CHECK(mosaic->isHidden());
    CHECK(yButton && !yButton->isHidden());
    CHECK(falseColor && !falseColor->isHidden());
    CHECK(subtract->isHidden());
    auto *chroma = bar.findChild<QToolButton *>(QStringLiteral("rawInspectModeChroma"));
    CHECK(chroma && !chroma->isHidden());
    chroma->click();
    CHECK(bar.yuvOptions().mode == YuvViewMode::ChromaUV);

    bar.setPath(QStringLiteral("photo.PNG"));
    CHECK(bar.isHidden());
    CHECK(opens.load() == 0);
    mviewer::core::rawplain::setPlainRawSampleOpenHook({});
    mviewer::core::yuv::YuvSampleProbe::instance().setOpenHook({});
}

void testInspectRasterKeepsPose()
{
    RawImageView view;
    QImage image(8, 6, QImage::Format_RGB32);
    image.fill(Qt::black);
    view.setImage(image, QSize(16, 12));
    view.setTransform(2.5, QPointF(3.0, 4.0));
    mviewer::domain::Selection selection;
    selection.x = 1;
    selection.y = 2;
    selection.width = 3;
    selection.height = 4;
    view.setSelection(selection);
    const double scale = view.scale();
    const QPointF offset = view.offset();

    QImage plane(16, 12, QImage::Format_RGB32);
    plane.fill(Qt::red);
    view.setInspectRaster(plane);
    CHECK(view.hasInspectRaster());
    CHECK(view.scale() == scale);
    CHECK(view.offset() == offset);
    CHECK(view.selection().x == 1 && view.selection().y == 2);
    CHECK(view.selection().width == 3 && view.selection().height == 4);

    view.setImage(image, QSize(16, 12));
    CHECK(view.hasInspectRaster());

    view.clearInspectRaster();
    CHECK(!view.hasInspectRaster());
    view.setTransform(scale, offset);
    CHECK(view.scale() == scale);
    CHECK(view.offset() == offset);
}

void testComparePlaneSync()
{
    CompareWorkspace workspace;
    auto *combo = workspace.findChild<QComboBox *>(QStringLiteral("compareInspectPlaneCombo"));
    CHECK(combo != nullptr);
    if (!combo)
        return;
    CHECK(combo->isHidden());
    workspace.setInspectPlane(static_cast<int>(PixelGridInspectKind::PlainRaw),
                              static_cast<int>(RawViewMode::PlaneR));
    workspace.setInspectPlane(static_cast<int>(PixelGridInspectKind::Yuv),
                              static_cast<int>(YuvViewMode::ChromaUV));
    CHECK(workspace.inspectPlaneMode(static_cast<int>(PixelGridInspectKind::PlainRaw)) ==
          static_cast<int>(RawViewMode::PlaneR));
    CHECK(workspace.inspectPlaneMode(static_cast<int>(PixelGridInspectKind::Yuv)) ==
          static_cast<int>(YuvViewMode::ChromaUV));

    workspace.setImages(
        {QStringLiteral("a.raw"), QStringLiteral("b.raw"), QStringLiteral("c.jpg")});
    CHECK(!combo->isHidden());
    int rawItems = 0;
    int yuvItems = 0;
    for (int i = 0; i < combo->count(); ++i)
    {
        const int kind = combo->itemData(i).toInt() / 16;
        if (kind == static_cast<int>(PixelGridInspectKind::PlainRaw))
            ++rawItems;
        else if (kind == static_cast<int>(PixelGridInspectKind::Yuv))
            ++yuvItems;
    }
    CHECK(rawItems == 8);
    CHECK(yuvItems == 0);
    CHECK(workspace.inspectPlaneMode(static_cast<int>(PixelGridInspectKind::PlainRaw)) ==
          static_cast<int>(RawViewMode::PlaneR));
    QKeyEvent alt6(QEvent::KeyPress, Qt::Key_6, Qt::AltModifier);
    QApplication::sendEvent(&workspace, &alt6);
    CHECK(workspace.inspectPlaneMode(static_cast<int>(PixelGridInspectKind::PlainRaw)) ==
          static_cast<int>(RawViewMode::GrGbDiff));
    QKeyEvent plain1(QEvent::KeyPress, Qt::Key_1, Qt::NoModifier);
    QApplication::sendEvent(&workspace, &plain1);
    CHECK(workspace.inspectPlaneMode(static_cast<int>(PixelGridInspectKind::PlainRaw)) ==
          static_cast<int>(RawViewMode::GrGbDiff));

    workspace.setImages({QStringLiteral("only.jpg"), QStringLiteral("only.png")});
    CHECK(combo->isHidden());
}

void testViewerKeysAndQtAdapter()
{
    CHECK(mviewer::inspectModsFromQt(Qt::AltModifier | Qt::KeypadModifier) == InspectMods::Alt);
    CHECK(mviewer::inspectModsFromQt(Qt::ControlModifier | Qt::AltModifier) ==
          InspectMods::CtrlAlt);
    CHECK(mviewer::mapInspectShortcutQt(PixelGridInspectKind::PlainRaw, Qt::Key_V,
                                        Qt::ControlModifier | Qt::AltModifier)
              .kind == InspectActionKind::None);
    CHECK(
        mviewer::mapInspectShortcutQt(PixelGridInspectKind::None, Qt::Key_V, Qt::NoModifier).kind ==
        InspectActionKind::None);
    CHECK(
        mviewer::mapInspectShortcutQt(PixelGridInspectKind::PlainRaw, Qt::Key_3, Qt::ShiftModifier)
            .kind == InspectActionKind::None);
    CHECK(
        mviewer::mapInspectShortcutQt(PixelGridInspectKind::Yuv, Qt::Key_4, Qt::AltModifier).kind ==
        InspectActionKind::SetYuvMode);

    std::atomic<int> callerOpens{0};
    const auto caller = std::this_thread::get_id();
    mviewer::core::rawplain::setPlainRawSampleOpenHook(
        [&]()
        {
            if (std::this_thread::get_id() == caller)
                callerOpens.fetch_add(1);
        });
    mviewer::core::yuv::YuvSampleProbe::instance().setOpenHook(
        [&]()
        {
            if (std::this_thread::get_id() == caller)
                callerOpens.fetch_add(1);
        });

    ImageViewer viewer;
    QImage image(8, 8, QImage::Format_RGB32);
    image.fill(Qt::black);
    viewer.setShowPixelValues(false);
    viewer.setProvisionalImage(QStringLiteral("plain.jpg"), image, QSize(8, 8));
    auto *bar = viewer.findChild<mviewer::ui::RawInspectBar *>(QStringLiteral("rawInspectBar"));
    CHECK(bar && bar->isHidden());
    QKeyEvent jpegV(QEvent::KeyPress, Qt::Key_V, Qt::NoModifier);
    QApplication::sendEvent(&viewer, &jpegV);
    CHECK(!viewer.isShowPixelValues());

    viewer.setProvisionalImage(QStringLiteral("sensor.raw"), image, QSize(8, 8));
    bar = viewer.findChild<mviewer::ui::RawInspectBar *>(QStringLiteral("rawInspectBar"));
    CHECK(bar && !bar->isHidden());
    QKeyEvent alt2(QEvent::KeyPress, Qt::Key_2, Qt::AltModifier);
    QApplication::sendEvent(&viewer, &alt2);
    CHECK(bar->rawOptions().mode == RawViewMode::PlaneR);
    QKeyEvent bareV(QEvent::KeyPress, Qt::Key_V, Qt::NoModifier);
    QApplication::sendEvent(&viewer, &bareV);
    CHECK(viewer.isShowPixelValues());
    CHECK(bar->showPixelValues());
    CHECK(callerOpens.load() == 0);

    viewer.setProvisionalImage(QStringLiteral("clip.yuv"), image, QSize(8, 8));
    bar = viewer.findChild<mviewer::ui::RawInspectBar *>(QStringLiteral("rawInspectBar"));
    CHECK(bar && !bar->isHidden());
    QKeyEvent alt4(QEvent::KeyPress, Qt::Key_4, Qt::AltModifier);
    QApplication::sendEvent(&viewer, &alt4);
    CHECK(bar->yuvOptions().mode == YuvViewMode::ChromaUV);
    CHECK(callerOpens.load() == 0);

    mviewer::core::rawplain::waitForPlainRawSampleFills(2000);
    mviewer::core::yuv::YuvSampleProbe::instance().waitForFills(2000);
    CHECK(callerOpens.load() == 0);
    mviewer::core::rawplain::setPlainRawSampleOpenHook({});
    mviewer::core::yuv::YuvSampleProbe::instance().setOpenHook({});
}

int main(int argc, char **argv)
{
    qputenv("QT_QPA_PLATFORM", QByteArrayLiteral("offscreen"));
    QApplication app(argc, argv);
    testBarVisibility();
    testInspectRasterKeepsPose();
    testComparePlaneSync();
    testViewerKeysAndQtAdapter();
    TaskScheduler::instance().drain(TaskScheduler::DecodePool, std::chrono::milliseconds(2000));
    TaskScheduler::instance().drain(TaskScheduler::AnalysisPool, std::chrono::milliseconds(2000));
    if (g_failures != 0)
    {
        std::printf("%d failed\n", g_failures);
        return 1;
    }
    std::printf("ok\n");
    return 0;
}
// NOLINTEND
