#include "imageviewer.h"

#include "core/analysis/PixelGrid.h"
#include "core/analysis/PixelGridSample.h"
#include "core/image/ImageBuffer.h"
#include "core/image/rawplain/PlainRawFile.h"
#include "core/image/yuv/YuvSampleProbe.h"
#include "widgets/pixelgrid_values.h"

#include <QPainter>

#include <atomic>
#include <memory>
#include <string>

void ImageViewer::setShowPixelValues(bool on)
{
    if (m_showPixelValues == on)
        return;
    m_showPixelValues = on;
    syncRawInspectPixelValues();
    update();
}

bool ImageViewer::isShowPixelValues() const
{
    return m_showPixelValues;
}

void ImageViewer::removePixelGridSampleHooks()
{
    if (m_pixelGridAlive)
        m_pixelGridAlive->store(false, std::memory_order_release);
    if (m_plainRawFillHook != 0)
    {
        mviewer::core::rawplain::removeOnPlainRawSampleFillDone(m_plainRawFillHook);
        m_plainRawFillHook = 0;
    }
    if (m_yuvFillHook != 0)
    {
        mviewer::core::yuv::YuvSampleProbe::instance().removeOnFillDone(m_yuvFillHook);
        m_yuvFillHook = 0;
    }
    m_pixelGridAlive.reset();
}

void ImageViewer::ensurePixelGridSampleHooks()
{
    if (property("mviewerClosing").toBool())
        return;
    if (m_plainRawFillHook != 0 || m_yuvFillHook != 0)
        return;
    if (!m_pixelGridAlive)
        m_pixelGridAlive = std::make_shared<std::atomic<bool>>(true);
    const std::shared_ptr<std::atomic<bool>> alive = m_pixelGridAlive;
    ImageViewer *const viewer = this;
    const auto refresh = [alive, viewer]()
    {
        if (!alive || !alive->load(std::memory_order_acquire))
            return;
        if (!viewer->isPixelGridEnabled() || !viewer->isShowPixelValues())
            return;
        const std::string path = viewer->currentPath().toUtf8().toStdString();
        if (mviewer::pixelGridInspectKind(path) == mviewer::PixelGridInspectKind::None)
            return;
        viewer->update();
    };
    m_plainRawFillHook = mviewer::core::rawplain::addOnPlainRawSampleFillDone(refresh);
    m_yuvFillHook = mviewer::core::yuv::YuvSampleProbe::instance().addOnFillDone(refresh);
}

void ImageViewer::drawPixelGridOverlay(QPainter &painter)
{
    if (!m_pixelGridEnabled)
        return;
    int imageW = 0;
    int imageH = 0;
    if (m_lodMode && m_raster.sourceSize.isValid())
    {
        imageW = m_raster.sourceSize.width();
        imageH = m_raster.sourceSize.height();
    }
    else if (m_tiles.imageW > 0 && m_tiles.imageH > 0)
    {
        imageW = m_tiles.imageW;
        imageH = m_tiles.imageH;
    }
    if (imageW <= 0 || imageH <= 0 || !mviewer::pixelGridVisible(m_view.scale))
        return;
    int sx = 0;
    int sy = 0;
    int sw = 0;
    int sh = 0;
    m_view.imageRectToScreen(0, 0, imageW, imageH, sx, sy, sw, sh);
    if (sw <= 0 || sh <= 0)
        return;

    const QRectF dest(sx, sy, sw, sh);
    const QRectF visible(rect());
    const double cellPx = mviewer::pixelGridCellPx(dest.width(), dest.height(), imageW, imageH);
    if (m_showPixelValues && mviewer::pixelGridValuesVisible(cellPx))
    {
        const std::string path = m_currentPath.toUtf8().toStdString();
        if (mviewer::pixelGridInspectKind(path) != mviewer::PixelGridInspectKind::None)
            ensurePixelGridSampleHooks();
    }

    mviewer::ui::PixelGridValueContext context;
    context.imageDest = dest;
    context.srcW = imageW;
    context.srcH = imageH;
    context.visible = visible;
    context.options.showValues = m_showPixelValues;
    context.lumaAt = [this](int x, int y)
    {
        const PixelRGBA px = sampleAnalysisPixel(x, y);
        if (!px.valid)
            return -1;
        return lumaRec601_8(px.r, px.g, px.b);
    };
    const mviewer::ui::PixelGridFetchedSamples fetched = mviewer::ui::fetchVisiblePixelGridSamples(
        dest, 0, 0, imageW, imageH, visible, m_currentPath, frameIndex(), m_showPixelValues);
    context.raw = fetched.raw.valid ? &fetched.raw : nullptr;
    context.yuv = fetched.yuv.valid ? &fetched.yuv : nullptr;
    mviewer::ui::drawPixelGridValues(painter, context);
}
