#pragma once

#include "core/analysis/ImageOverlay.h"
#include "domain/Selection.h"
#include "domain/SelectionInteraction.h"

#include <QColor>
#include <QImage>
#include <QPointF>
#include <QRect>
#include <QSize>
#include <QVector>
#include <QWidget>

#include <atomic>
#include <cstdint>
#include <memory>

class QTimer;

// RawImageView holds a QImage and renders it scaled to fit the widget
// size.  Supports zoom/pan via QPainter transforms in paintEvent:
//   wheel  -> zoom around cursor
//   drag   -> pan
class RawImageView : public QWidget
{
    Q_OBJECT

  public:
    explicit RawImageView(QWidget *parent = nullptr);
    ~RawImageView() override;

    const QImage &image() const
    {
        return m_image;
    }
    // The raster currently presented by the view. During momentary Compare
    // this is B's display raster while image() remains A's stable source.
    const QImage &displayImage() const
    {
        return m_transientImage.isNull() ? m_image : m_transientImage;
    }
    // Channel/zebra/false-color presentation of the current display raster.
    // Diff overlays stay on the unfiltered source so heatmaps remain RGB.
    const QImage &presentationImage() const
    {
        // Full-canvas inspect wins over the channel filter. Space-hold transient
        // still wins while it is held.
        if (m_transientImage.isNull() && !m_inspectImage.isNull())
            return m_inspectImage;
        return m_filteredDisplay.isNull() ? displayImage() : m_filteredDisplay;
    }
    void setDisplayOverlay(mviewer::OverlayMode mode);
    mviewer::OverlayMode displayOverlay() const
    {
        return m_displayOverlay;
    }
    void setFilenameOverlay(const QString &text, bool visible);
    QString filenameOverlayText() const
    {
        return m_filenameOverlayText;
    }
    bool filenameOverlayVisible() const
    {
        return m_filenameOverlayVisible;
    }
    // H3: expose the diff/heatmap overlay so the workspace can re-draw it when
    // rendering split/swipe/overlay modes (which hide the cell widgets).
    const QImage &overlay() const
    {
        return m_overlay;
    }
    double overlayOpacity() const
    {
        return m_overlayAlpha;
    }
    // Keep the original overload as an ABI/source-compatibility seam for the
    // single-image analysis view. Compare passes sourceSize when its display
    // image is an LOD rather than a full-resolution raster.
    void setImage(const QImage &img);
    void setImage(const QImage &img, const QSize &sourceSize);
    void setImage(const QImage &img, const QSize &sourceSize, const QRect &sourceRect);
    QSize sourceSize() const
    {
        return m_sourceSize;
    }
    // Full-frame stand-in painted beneath a region raster so pan never exposes
    // the background before the sharp region is re-rendered. It is captured
    // from the latest full-frame setImage() and dropped when the content key
    // (source identity + adjustments) or the source size changes.
    void setBackdropKey(quint64 key);
    void swapBackdrop(RawImageView &other) noexcept;
    // Paints the stand-in into fullDest (the whole source image's destination)
    // when coveredDest (the region raster's destination) leaves part of the
    // painter's clip/device uncovered. No-op for full-frame rasters.
    void paintBackdrop(QPainter &p, const QRectF &fullDest, const QRectF &coveredDest) const;
    bool hasBackdrop() const
    {
        return !m_backdrop.isNull();
    }
    const QImage &backdropImage() const
    {
        return m_backdrop;
    }
    quint64 backdropKey() const noexcept
    {
        return m_backdropKey;
    }
    QRect sourceRect() const
    {
        return m_sourceRect;
    }
    // Map a point in the complete source coordinate space to widget-local
    // coordinates. This deliberately uses sourceSize(), not the bounded
    // display raster dimensions, so covered-region/LOD panes keep annotations
    // registered with the source image.
    QPointF sourcePointToWidget(const QPointF &sourcePoint) const;
    QPoint displayPointForSource(int x, int y) const;
    void clear();

    // Momentary Compare changes presentation only. It deliberately leaves the
    // owned image, transform, ROI, overlays, and all CompareEngine state intact.
    void setTransientDisplay(const QImage &img, const QSize &sourceSize, const QRect &sourceRect);
    // Momentary Compare with the source pane's exact viewport (scale + offset +
    // optional backdrop stand-in for uncovered edges of a region raster).
    void setTransientDisplay(const QImage &img, const QSize &sourceSize, const QRect &sourceRect,
                             double renderScale, const QPointF &renderOffset,
                             const QImage &backdrop = {});
    // Paint-only scale for the transient raster. <= 0 keeps m_scale (pixel align).
    void setTransientRenderScale(double scale);
    void clearTransientDisplay();
    // ROI carried by the transient image: the source pane's selection and tag,
    // drawn with the presented transform while held (overlays follow the image).
    void setTransientSelection(const mviewer::domain::Selection &selection, const QString &tag);
    mviewer::domain::Selection transientSelection() const
    {
        return m_transientSelection;
    }
    // sourcePointToWidget() for what is on screen now: the transient viewport
    // (source size, scale, offset) while held, the pane's own otherwise.
    QPointF presentedSourcePointToWidget(const QPointF &sourcePoint) const;
    bool hasTransientDisplay() const
    {
        return !m_transientImage.isNull();
    }
    // Scale used to draw the presented raster (transient render scale, else m_scale).
    double presentedScale() const
    {
        return (!m_transientImage.isNull() && m_transientRenderScale > 0.0) ? m_transientRenderScale
                                                                            : m_scale;
    }
    // Pan used to draw the presented raster (transient offset while held, else offset()).
    QPointF presentedOffset() const
    {
        return (!m_transientImage.isNull() && m_hasTransientOffset) ? m_transientOffset : m_offset;
    }

    // Difference/heatmap overlay (compare mode). The workspace computes the overlay
    // from core-layer data and hands it in as a QImage — RawImageView only renders it,
    // it never decodes pixels (see AGENTS.md: no decode in the QWidget layer).
    void setOverlay(const QImage &overlay, double alpha = 0.5);
    void clearOverlay()
    {
        m_overlay = QImage();
        update();
    }
    void setMetricBadge(const QString &text);
    QString metricBadge() const
    {
        return m_metricBadge;
    }

    // 0-based grid index (set by CompareWorkspace so the inspector can label the cell).
    void setPixelGridEnabled(bool on);
    bool isPixelGridEnabled() const
    {
        return m_pixelGridEnabled;
    }
    // High-zoom DN / YUV digits. Default on. Empty path keeps the line grid only.
    void setShowPixelValues(bool on);
    bool isShowPixelValues() const
    {
        return m_showPixelValues;
    }
    // Full-canvas RAW/YUV inspect plane. Not the Space-hold transient.
    // Does not reset zoom, pan, or the ROI.
    void setInspectRaster(const QImage &image);
    void clearInspectRaster();
    bool hasInspectRaster() const
    {
        return !m_inspectImage.isNull();
    }
    void setPixelGridSource(const QString &path, int frameIndex = 0);
    void clearPixelGridSource();
    QString pixelGridSourcePath() const
    {
        return m_pixelGridPath;
    }
    int pixelGridFrameIndex() const
    {
        return m_pixelGridFrame;
    }
    // Source rectangle covered by presentationImage(). Full frame while a
    // full-canvas inspect plane is showing; the LOD rect otherwise.
    QRect presentationCoverage() const;
    // True when the painted raster is dense enough for presentationCoverage().
    // A stand-in smaller than that rect is not a lattice. A matching raster
    // stays eligible while the soft-load badge is still up.
    bool pixelGridMatchesPresentation() const;
    // Labels drawn by the last pixel-grid paint ("y84", "u128,v16"). Empty when
    // the grid was skipped or the sample patch was not ready.
    QString pixelGridDrawnValues() const
    {
        return m_pixelGridDrawnValues;
    }

    void setCellIndex(int idx)
    {
        m_cellIndex = idx;
    }
    int cellIndex() const
    {
        return m_cellIndex;
    }
    void setPaneTag(const QString &tag)
    {
        m_paneTag = tag;
        update();
    }
    QString paneTag() const
    {
        return m_paneTag;
    }

    void setDragging(bool dragging)
    {
        if (m_dragging == dragging)
            return;
        m_dragging = dragging;
        if (!m_dragging)
            update();
    }
    bool isDragging() const
    {
        return m_dragging;
    }

    // ROI selection in image coordinates. The widget renders it on top of the
    // fit/pan transform. CompareWorkspace drives this through the SelectionController
    // so a box drawn on one cell is mirrored across the grid.
    void setSelection(const mviewer::domain::Selection &sel)
    {
        m_selection = sel;
        update();
    }
    const mviewer::domain::Selection &selection() const
    {
        return m_selection;
    }
    void clearSelection()
    {
        m_selection = mviewer::domain::Selection{};
        update();
    }

    double scale() const
    {
        return m_scale;
    }
    const QPointF &offset() const
    {
        return m_offset;
    }

    // Apply to transform from image coords -> widget coords
    void setTransform(double scale, const QPointF &offset);
    // Constrain offset so image stays visible
    void clampOffset();

    // M16.1 (cursor-sync crosshair, n/n): a synced crosshair drawn at an
    // image-space position so the same point is marked in every compared cell.
    void setCrosshair(const QPointF &imgPos)
    {
        m_crosshair = imgPos;
        m_crosshairOn = true;
        update();
    }
    void clearCrosshair()
    {
        m_crosshairOn = false;
        update();
    }
    bool hasCrosshair() const
    {
        return m_crosshairOn;
    }

    // M16.1 (focus-lock / reference pin, n/1): mark this cell as the locked
    // reference. The workspace highlights it and uses it as the diff/inspector
    // base when comparing n images against 1 reference.
    void setFocused(bool on)
    {
        m_focused = on;
        update();
    }
    bool isFocused() const
    {
        return m_focused;
    }

    // A-4.3: Pixel Link markers (image-space points). Drawn as numbered dots so
    // the same index can be correlated across compared cells.
    void setLinkMarkers(const QVector<QPointF> &pts)
    {
        m_linkMarkers = pts;
        update();
    }
    void clearLinkMarkers()
    {
        m_linkMarkers.clear();
        update();
    }

    // H1: when the workspace decides this cell's diff was skipped because its size
    // does not match the base image, show a visible corner badge instead of letting
    // the diff overlay silently disappear (which would read as "no difference").
    void setSizeMismatch(bool on)
    {
        m_sizeMismatch = on;
        update();
    }
    // Soft pair-reload busy hint (corner badge). Does not clear the raster.
    void setSoftLoading(bool on)
    {
        if (m_softLoading == on)
            return;
        m_softLoading = on;
        update();
    }
    bool softLoading() const
    {
        return m_softLoading;
    }
    const QVector<QPointF> &linkMarkers() const
    {
        return m_linkMarkers;
    }

    // Map widget coords → image-space pixel coords (top-left origin).
    QPointF widgetToImage(const QPoint &pos) const;

  signals:
    void scaleChanged(double scale);
    void transformChanged();
    // Emitted on hover with the image-space pixel under the cursor (RGB + validity).
    // Mirrors ImageViewer::pixelInfo so the compare grid feeds the same inspector.
    void pixelInfo(int x, int y, int r, int g, int b, bool valid);
    // Emitted when the user finishes drawing a selection box (image coords).
    void selectionChanged(const mviewer::domain::Selection &sel);
    // Emitted during a right-button drag. The geometry is already normalized
    // and clipped to source pixels; CompareWorkspace uses this cheap signal to
    // mirror the live outline without starting statistics work.
    void selectionPreviewChanged(const mviewer::domain::Selection &sel);
    // M16.1: emitted on hover with the image-space cursor position so the
    // workspace can mirror a synced crosshair across all cells. A negative x
    // signals "cursor left the cell" (clear the crosshair).
    void crosshairMoved(const QPointF &imgPos);
    // M16.1: double-click toggles this cell as the locked reference (focus).
    void focusRequested(int cellIndex);

  public slots:
    void zoom(double factor, const QPointF &anchor = {});
    void resetFit();

  protected:
    void paintEvent(QPaintEvent *) override;
    void wheelEvent(QWheelEvent *) override;
    void mousePressEvent(QMouseEvent *) override;
    void mouseMoveEvent(QMouseEvent *) override;
    void mouseReleaseEvent(QMouseEvent *) override;
    void mouseDoubleClickEvent(QMouseEvent *) override;
    void leaveEvent(QEvent *) override;
    void resizeEvent(QResizeEvent *) override;

  private:
    void drawTransientROI(QPainter &p, const QRectF &destination, const QSize &sourceSize);
    void computeFit();
    // NOLINTBEGIN(bugprone-easily-swappable-parameters)
    void drawCrosshair(QPainter &p, double cx, double cy, double dw, double dh) const;
    // NOLINTEND(bugprone-easily-swappable-parameters)
    // Viewport-bounded cached base+overlay surface (UI thread only). Holds the
    // transformed base image plus the optional diff overlay so annotation-only
    // repaints (ROI, crosshair, focus border, link markers, size-mismatch badge)
    // never re-scale the full source image. Bounded by widget viewport pixels,
    // never by scaled source dimensions (50x zoom still allocates viewport size).
    void ensureBaseSurface();
    // Draws the cached surface, or a scaled reuse of it during a zoom burst.
    bool paintBaseSurface(QPainter &p);
    void drawCoalescedSurface(QPainter &p) const;
    void scheduleSurfaceRebuild();
    // Single source of truth for base image + diff overlay geometry; used by the
    // cached surface and by the direct-draw fallback (allocation failure or
    // pathological geometry).
    void drawBaseLayer(QPainter &p);
    void drawLiveOverlays(QPainter &p, double cx, double cy, int dw, int dh,
                          const QSize &sourceSize, double presented);
    void drawPixelValueGrid(QPainter &p, double cx, double cy, int dw, int dh,
                            const QSize &sourceSize);
    void syncPixelGridFillHooks();
    void removePixelGridFillHooks();
    void drawCornerBadge(QPainter &p, const QString &txt, const QColor &bg, bool right);
    void releaseBaseSurface();
    QSize renderSourceSize() const;
    QRect renderSourceRect() const;

    void rebuildFilteredDisplay();

    QImage m_image;
    QImage m_inspectImage; // full-canvas RAW/YUV inspect; not the Space-hold transient
    QImage m_filteredDisplay;
    QImage m_backdrop;
    QImage m_filteredBackdrop;
    QSize m_backdropSourceSize;
    quint64 m_backdropKey = 0;
    mviewer::OverlayMode m_displayOverlay = mviewer::OverlayMode::None;
    QString m_filenameOverlayText;
    bool m_filenameOverlayVisible = false;
    bool m_pixelGridEnabled = false;
    bool m_showPixelValues = true;
    QString m_pixelGridPath;
    int m_pixelGridFrame = 0;
    QString m_pixelGridDrawnValues;
    std::uint64_t m_plainRawFillHook = 0;
    std::uint64_t m_yuvFillHook = 0;
    std::shared_ptr<std::atomic<bool>> m_pixelGridAlive;
    QSize m_sourceSize;
    QRect m_sourceRect;
    QImage m_transientImage;
    QSize m_transientSourceSize;
    mviewer::domain::Selection m_transientSelection;
    QString m_transientPaneTag;
    QRect m_transientSourceRect;
    double m_transientRenderScale = 0.0;
    QPointF m_transientOffset;
    bool m_hasTransientOffset = false;
    QImage m_transientBackdrop;
    double m_scale = 1.0;
    double m_fitScale = 1.0;
    QPointF m_offset;
    bool m_dragging = false;
    QPoint m_lastMouse;
    int m_cellIndex = -1;
    QString m_paneTag;
    mviewer::domain::Selection m_selection;
    bool m_selecting = false;
    bool m_selectionMoved = false;
    QPointF m_selectStart;
    QPoint m_selectPressPos;
    mviewer::domain::Selection m_selectOrigin;
    mviewer::domain::SelectionHandle m_selectHandle = mviewer::domain::SelectionHandle::None;
    QImage m_overlay;
    double m_overlayAlpha = 0.5;

    // Cached base surface: rebuilt only when its rendering inputs change.
    QImage m_baseSurface;
    bool m_baseSurfaceValid = false;
    // True while a zoom/pan burst is reusing m_baseSurface instead of
    // rasterizing a new one. Cleared by the trailing rebuild.
    bool m_deferSurfaceRebuild = false;
    qint64 m_lastSurfaceRebuildMs = -100000;
    QTimer *m_surfaceRebuildTimer = nullptr;
    // Diagnostic (dynamic QObject property baseSurfaceRenderCount) incremented
    // whenever the cached surface is actually re-rasterized. Tests distinguish
    // annotation repaints from source rasterization through it.
    uint64_t m_baseSurfaceRenderCount = 0;
    // Cache key inputs the current surface was rasterized from.
    qint64 m_cachedImageKey = -1;
    qint64 m_cachedOverlayKey = -1;
    double m_cachedOverlayAlpha = -1.0;
    double m_cachedScale = 0.0;
    QPointF m_cachedOffset;
    QSize m_cachedViewport;
    QRect m_cachedSourceRect;
    qreal m_cachedDpr = 0.0;

    // M16.1 sync crosshair state (image-space position)
    bool m_crosshairOn = false;
    QPointF m_crosshair;
    int m_lastHoverPixelX = -1;
    int m_lastHoverPixelY = -1;
    // M16.1 focus-lock (reference) flag
    bool m_focused = false;

    // A-4.3: pixel-link markers (image-space, top-left origin)
    QVector<QPointF> m_linkMarkers;

    // H1: size-mismatch badge flag (set by CompareWorkspace::refreshCellDiff).
    bool m_sizeMismatch = false;
    bool m_softLoading = false;
    QString m_metricBadge;
};
