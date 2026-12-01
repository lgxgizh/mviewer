// Browse fullscreen must fit a large JPEG, not leave scale 1 or a region crop.
// The first display raster is injected while the widget is still the restored
// 900x700 window (and again with Viewport::fit's failed scale 1 / fitScale 0).
// showBrowseFullscreen then refits in widget logical pixels. A region raster
// is replaced by a full-image fit LOD without a fixed sleep.

#include "check.h"
#include "imageviewer.h"

#include <QApplication>
#include <QImage>
#include <QPaintEvent>
#include <QTemporaryDir>

#include <algorithm>
#include <cmath>
#include <string>

struct ImageViewerPromotedRasterTestAccess
{
    static void prime(ImageViewer &viewer, const QString &path)
    {
        viewer.m_currentPath = path;
        viewer.m_analysisLoadIssued = true;
        viewer.m_lockZoom = false;
        viewer.m_fitMode = true;
        viewer.m_lodMode = false;
        viewer.m_raster = {};
        viewer.m_displayDegraded = false;
        viewer.m_loading = false;
    }

    static void deliver(ImageViewer &viewer, const QImage &image, const QRect &sourceRect,
                        const QSize &sourceSize)
    {
        viewer.applyDisplayRaster(viewer.m_currentPath, viewer.m_requestGen, nullptr, image,
                                  sourceRect, sourceSize, 1.0, viewer.m_displayColorTarget, false,
                                  viewer.m_displayRequestSerial);
    }

    static void failFit(ImageViewer &viewer)
    {
        viewer.m_fitMode = true;
        viewer.m_view.scale = 1.0;
        viewer.m_view.fitScale = 0.0;
        viewer.m_view.offsetX = 0.0;
        viewer.m_view.offsetY = 0.0;
        viewer.m_view.screenW = viewer.width();
        viewer.m_view.screenH = viewer.height();
    }

    static void staleFit(ImageViewer &viewer, int screenW, int screenH, double scale)
    {
        viewer.m_fitMode = true;
        viewer.m_view.scale = scale;
        viewer.m_view.fitScale = scale;
        viewer.m_view.offsetX = 0.0;
        viewer.m_view.offsetY = 0.0;
        viewer.m_view.screenW = screenW;
        viewer.m_view.screenH = screenH;
    }

    static void explicitZoom(ImageViewer &viewer, double scale, bool lock)
    {
        viewer.m_lockZoom = lock;
        viewer.m_fitMode = false;
        viewer.m_view.scale = scale;
        viewer.m_view.fitScale = 0.2;
        viewer.m_view.screenW = 120;
        viewer.m_view.screenH = 80;
    }

    static void paint(ImageViewer &viewer)
    {
        // Offscreen Qt reports QOpenGLWidget as unsupported, so QWidget::repaint
        // never enters paintEvent. Deliver the same event a repaint would.
        QPaintEvent event(viewer.rect());
        viewer.paintEvent(&event);
    }

    static bool fitMode(const ImageViewer &viewer)
    {
        return viewer.m_fitMode;
    }
    static QRect sourceRect(const ImageViewer &viewer)
    {
        return viewer.m_raster.sourceRect;
    }
};

namespace
{

constexpr int kSourceW = 8192;
constexpr int kSourceH = 6144;

using Access = ImageViewerPromotedRasterTestAccess;

void settleWindowed(ImageViewer &viewer)
{
    viewer.resize(900, 700);
    viewer.show();
    mviewer::test::waitFor([&] { return viewer.width() == 900 && viewer.height() == 700; }, 2000);
}

void paintNow(ImageViewer &viewer)
{
    Access::paint(viewer);
}

double maximizeScale(const ImageViewer &viewer, int iw, int ih)
{
    return std::min(static_cast<double>(viewer.width()) / iw,
                    static_cast<double>(viewer.height()) / ih) *
           kMaxFitMargin;
}

bool scaleIsMaximizeFit(const ImageViewer &viewer, int iw, int ih)
{
    const double expect = maximizeScale(viewer, iw, ih);
    return std::abs(viewer.viewTransform().scale - expect) < 1e-6;
}

bool fullSourceMapsIntoWidget(const ImageViewer &viewer, int iw, int ih)
{
    int sx = 0;
    int sy = 0;
    int sw = 0;
    int sh = 0;
    viewer.viewTransform().imageRectToScreen(0, 0, iw, ih, sx, sy, sw, sh);
    if (sw <= 0 || sh <= 0 || sw > viewer.width() + 1 || sh > viewer.height() + 1)
        return false;
    return sw >= viewer.width() - 2 || sh >= viewer.height() - 2;
}

bool rasterCoversSourceOrView(const ImageViewer &viewer, int iw, int ih)
{
    const QRect covered = Access::sourceRect(viewer);
    if (covered.contains(QRect(0, 0, iw, ih)))
        return true;
    int x = 0;
    int y = 0;
    int w = 0;
    int h = 0;
    viewer.viewTransform().visibleImageRect(iw, ih, x, y, w, h);
    return ImageViewer::displayRasterCoversView(covered, QRect(x, y, w, h));
}

std::string fitText(const ImageViewer &viewer, int iw, int ih)
{
    return "scale=" + std::to_string(viewer.viewTransform().scale) +
           " expect=" + std::to_string(maximizeScale(viewer, iw, ih)) +
           " widget=" + std::to_string(viewer.width()) + "x" + std::to_string(viewer.height());
}

QImage solidRaster()
{
    QImage image(32, 24, QImage::Format_RGB32);
    image.fill(QColor(30, 90, 140));
    return image;
}

void testPaintRefitsWithoutResize(const QString &path)
{
    ImageViewer viewer;
    settleWindowed(viewer);
    MVIEWER_CHECK(viewer.width() == 900 && viewer.height() == 700, "paint: windowed 900x700");
    Access::prime(viewer, path);
    const QSize source(kSourceW, kSourceH);
    Access::deliver(viewer, solidRaster(), QRect(0, 0, kSourceW, kSourceH), source);
    MVIEWER_CHECK(viewer.isLodDisplay(), "paint: injected raster is the LOD display");

    // Successful fit recorded for a different widget size. Overwriting screenW/H
    // before the stale check would hide the mismatch and keep this scale.
    const double staleScale = std::min(400.0 / kSourceW, 300.0 / kSourceH) * kComfortFitMargin;
    Access::staleFit(viewer, 400, 300, staleScale);
    viewer.setProperty("mviewerFullscreenRequested", true);
    paintNow(viewer);
    MVIEWER_CHECK(Access::fitMode(viewer), "paint: fit mode stays on");
    MVIEWER_CHECK(scaleIsMaximizeFit(viewer, kSourceW, kSourceH),
                  ("paint: stale screen refits " + fitText(viewer, kSourceW, kSourceH)).c_str());
    MVIEWER_CHECK(fullSourceMapsIntoWidget(viewer, kSourceW, kSourceH),
                  "paint: full source maps into the widget");

    // Failed Viewport::fit: scale is 1, not <=0, and the screen size already
    // matches. fitScale 0 is what marks it stale.
    Access::failFit(viewer);
    MVIEWER_CHECK(std::abs(viewer.viewTransform().scale - 1.0) < 1e-9,
                  "paint: failed fit is scale 1 before repaint");
    paintNow(viewer);
    MVIEWER_CHECK(scaleIsMaximizeFit(viewer, kSourceW, kSourceH),
                  ("paint: fitScale 0 refits " + fitText(viewer, kSourceW, kSourceH)).c_str());
    MVIEWER_CHECK(std::abs(viewer.viewTransform().scale - 1.0) > 1e-3,
                  "paint: refit scale is not 1");
}

void testZoomLockIsKept(const QString &path)
{
    ImageViewer viewer;
    settleWindowed(viewer);
    Access::prime(viewer, path);
    const QSize source(kSourceW, kSourceH);
    Access::deliver(viewer, solidRaster(), QRect(0, 0, kSourceW, kSourceH), source);
    constexpr double kExplicit = 2.5;
    Access::explicitZoom(viewer, kExplicit, true);
    viewer.setProperty("mviewerFullscreenRequested", true);
    paintNow(viewer);
    MVIEWER_CHECK(!Access::fitMode(viewer), "zoom lock: paint does not enter fit mode");
    MVIEWER_CHECK(std::abs(viewer.viewTransform().scale - kExplicit) < 1e-9,
                  "zoom lock: paint keeps the explicit scale");

    viewer.showBrowseFullscreen();
    QApplication::processEvents();
    MVIEWER_CHECK(!Access::fitMode(viewer), "zoom lock: fullscreen does not enter fit mode");
    MVIEWER_CHECK(std::abs(viewer.viewTransform().scale - kExplicit) < 1e-9,
                  "zoom lock: fullscreen keeps the explicit scale");

    Access::explicitZoom(viewer, kExplicit, false);
    paintNow(viewer);
    viewer.setFullscreenRequested(true);
    QApplication::processEvents();
    MVIEWER_CHECK(!Access::fitMode(viewer), "explicit zoom: safety net does not set fit mode");
    MVIEWER_CHECK(std::abs(viewer.viewTransform().scale - kExplicit) < 1e-9,
                  "explicit zoom: safety net keeps the scale");
}

void testBrowseFullscreenFitsRegion(const QString &path)
{
    ImageViewer viewer;
    settleWindowed(viewer);
    MVIEWER_CHECK(viewer.width() == 900 && viewer.height() == 700,
                  "fullscreen: first raster sees the restored 900x700 window");
    Access::prime(viewer, path);
    const QSize source(kSourceW, kSourceH);
    const QRect region(200, 150, 640, 480);
    Access::deliver(viewer, solidRaster(), region, source);
    MVIEWER_CHECK(viewer.isLodDisplay(), "fullscreen: region raster is on screen");
    MVIEWER_CHECK(Access::sourceRect(viewer) == region, "fullscreen: first pixels are the region");
    Access::failFit(viewer);
    MVIEWER_CHECK(Access::fitMode(viewer) && std::abs(viewer.viewTransform().scale - 1.0) < 1e-9,
                  "fullscreen: failed fit leaves scale 1");

    viewer.showBrowseFullscreen();
    const bool fitted = mviewer::test::waitFor(
        [&]
        {
            return Access::fitMode(viewer) && scaleIsMaximizeFit(viewer, kSourceW, kSourceH) &&
                   fullSourceMapsIntoWidget(viewer, kSourceW, kSourceH);
        },
        3000);
    MVIEWER_CHECK(
        fitted, ("fullscreen: MaximizeClient fit " + fitText(viewer, kSourceW, kSourceH)).c_str());
    MVIEWER_CHECK(std::abs(viewer.viewTransform().scale - 1.0) > 1e-3,
                  "fullscreen: fit scale is not 1");
    const bool covered = mviewer::test::waitFor(
        [&] { return rasterCoversSourceOrView(viewer, kSourceW, kSourceH); }, 20000);
    MVIEWER_CHECK(covered, "fullscreen: source rect covers the full image or the fitted view");
    MVIEWER_CHECK(Access::fitMode(viewer) && scaleIsMaximizeFit(viewer, kSourceW, kSourceH),
                  "fullscreen: fit survives the LOD upgrade");
}

} // namespace

int main(int argc, char **argv)
{
    qputenv("QT_QPA_PLATFORM", "offscreen");
    QTemporaryDir config;
    qputenv("XDG_CONFIG_HOME", config.path().toUtf8());
    QApplication app(argc, argv);
    QApplication::setOrganizationName(QStringLiteral("MViewerLodFitTest"));
    QApplication::setApplicationName(QStringLiteral("browse_fullscreen_lod_fit"));

    QTemporaryDir dir;
    MVIEWER_CHECK(dir.isValid(), "temp dir");
    const QString path = dir.filePath(QStringLiteral("huge.jpg"));
    QImage jpeg(kSourceW, kSourceH, QImage::Format_Grayscale8);
    jpeg.fill(80);
    MVIEWER_CHECK(jpeg.save(path, "JPEG", 85), "write 8192x6144 JPEG");

    if (mviewer::test::failures() == 0)
    {
        testPaintRefitsWithoutResize(path);
        testZoomLockIsKept(path);
        testBrowseFullscreenFitsRegion(path);
    }
    return mviewer::test::failures() == 0 ? 0 : 1;
}
