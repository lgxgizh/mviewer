#include "widgets/rawimageview.h"

#include "core/analysis/PixelGrid.h"
#include "core/analysis/PixelGridSample.h"
#include "core/image/rawplain/PlainRawFile.h"
#include "core/image/yuv/YuvSampleProbe.h"
#include "widgets/pixelgrid_values.h"

#include <QPainter>

#include <atomic>
#include <memory>
#include <string>

RawImageView::~RawImageView()
{
    removePixelGridFillHooks();
}

void RawImageView::setShowPixelValues(bool on)
{
    if (m_showPixelValues == on)
        return;
    m_showPixelValues = on;
    update();
}

void RawImageView::removePixelGridFillHooks()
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

void RawImageView::syncPixelGridFillHooks()
{
    const std::string path = m_pixelGridPath.toUtf8().toStdString();
    if (mviewer::pixelGridInspectKind(path) == mviewer::PixelGridInspectKind::None)
    {
        removePixelGridFillHooks();
        return;
    }
    if (m_plainRawFillHook != 0 || m_yuvFillHook != 0)
        return;
    if (!m_pixelGridAlive)
        m_pixelGridAlive = std::make_shared<std::atomic<bool>>(true);
    const std::shared_ptr<std::atomic<bool>> alive = m_pixelGridAlive;
    RawImageView *const view = this;
    const auto refresh = [alive, view]()
    {
        if (!alive || !alive->load(std::memory_order_acquire))
            return;
        if (!view->isPixelGridEnabled() || !view->isShowPixelValues())
            return;
        if (view->pixelGridSourcePath().isEmpty())
            return;
        const std::string current = view->pixelGridSourcePath().toUtf8().toStdString();
        if (mviewer::pixelGridInspectKind(current) == mviewer::PixelGridInspectKind::None)
            return;
        view->update();
    };
    m_plainRawFillHook = mviewer::core::rawplain::addOnPlainRawSampleFillDone(refresh);
    m_yuvFillHook = mviewer::core::yuv::YuvSampleProbe::instance().addOnFillDone(refresh);
}

void RawImageView::setPixelGridSource(const QString &path, int frameIndex)
{
    const bool changed = path != m_pixelGridPath || frameIndex != m_pixelGridFrame;
    m_pixelGridPath = path;
    m_pixelGridFrame = frameIndex;
    syncPixelGridFillHooks();
    if (changed)
        update();
}

void RawImageView::clearPixelGridSource()
{
    setPixelGridSource(QString(), 0);
}

QRect RawImageView::presentationCoverage() const
{
    return renderSourceRect();
}

bool RawImageView::pixelGridMatchesPresentation() const
{
    const QRect coverage = presentationCoverage();
    const QImage &raster = presentationImage();
    // softLoading is not a veto: a 1:1 presented raster, including a full-canvas
    // inspect plane over a smaller viewport tile, is not a lying lattice.
    // pixelGridMatchesRaster still refuses a raster smaller than the rect it covers.
    return mviewer::pixelGridMatchesRaster(raster.width(), raster.height(), coverage.width(),
                                           coverage.height(), false);
}

void RawImageView::drawPixelValueGrid(QPainter &p, double cx, double cy, int dw, int dh,
                                      const QSize &sourceSize)
{
    const QRectF dest(cx - dw / 2.0, cy - dh / 2.0, static_cast<double>(dw),
                      static_cast<double>(dh));
    mviewer::ui::PixelGridValueOptions options;
    options.showValues = m_showPixelValues;
    const QImage &raster = presentationImage();
    std::string drawn;
    mviewer::ui::drawPixelGridForPath(
        p, dest, 0, 0, sourceSize.width(), sourceSize.height(), QRectF(rect()), m_pixelGridPath,
        m_pixelGridFrame, options, raster.isNull() ? nullptr : &raster, renderSourceRect(), &drawn);
    m_pixelGridDrawnValues = QString::fromStdString(drawn);
}
