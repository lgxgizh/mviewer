#include "widgets/rawimageview.h"

// Full-canvas RAW/YUV inspect plane. This is not the Space / 1-8 transient
// (m_transientImage). setImage() leaves it in place so an LOD upgrade does not
// wipe a plane that was built from the same source. clear() drops it.

void RawImageView::setInspectRaster(const QImage &image)
{
    if (image.isNull())
    {
        clearInspectRaster();
        return;
    }
    m_inspectImage = image;
    releaseBaseSurface();
    update();
}

void RawImageView::clearInspectRaster()
{
    if (m_inspectImage.isNull())
        return;
    m_inspectImage = QImage();
    releaseBaseSurface();
    update();
}
