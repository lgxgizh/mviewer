// Layered Escape handling for ImageViewer.
//
// Order: leave annotate or line-profile mode, then dismiss floating tool
// cards, then clear a real ROI (which also leaves box-select mode), then
// close the metadata overlay, then leave fullscreen / close the viewer.
// Box-select with no real drag is not its own layer — a click or a 2-pixel
// nudge must not take an extra Esc before returning to Browse.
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
    // A real drag is next. Select mode without a committed ROI is turned off
    // as we continue to metadata / close, so it does not consume this Esc.
    if (clearRealSelectionForEscape())
        return true;
    if (m_selectMode)
        setSelectMode(false);
    if (dismissOpenMetadata())
        return true;
    exitFullscreenForClose();
    close();
    return true;
}
