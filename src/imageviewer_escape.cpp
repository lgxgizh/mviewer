// Layered Escape handling for ImageViewer.
//
// Order: leave a drawing/tool mode, then dismiss floating tool cards, then
// clear a ROI, then close the metadata overlay, then leave fullscreen / close
// the viewer. A single Esc used to skip the first two layers and close the
// window while Display Adjust, scopes, the FFT spectrum, or a tool mode was
// still active.
#include "imageviewer.h"
#include "imageviewer_p.h"

bool ImageViewer::handleViewerEscape()
{
    if (d->annotate.mode)
    {
        setAnnotateMode(false);
        emit statusMessageRequested(tr("Annotate off"));
        return true;
    }
    if (d->profile.mode)
    {
        setProfileMode(false);
        emit statusMessageRequested(tr("Line profile off"));
        return true;
    }
    if (m_selectMode)
    {
        setSelectMode(false);
        emit statusMessageRequested(tr("Selection tool off"));
        return true;
    }
    if (isAdjustPanelVisible())
    {
        setAdjustPanelVisible(false);
        return true;
    }
    if (isScopesVisible())
    {
        setScopesVisible(false);
        return true;
    }
    if (d->tools.spectrumVisible)
    {
        setSpectrumVisible(false);
        return true;
    }
    // Slideshow is stopped earlier. A real drag is next, then metadata.
    if (clearRealSelectionForEscape())
        return true;
    if (dismissOpenMetadata())
        return true;
    exitFullscreenForClose();
    close();
    return true;
}
