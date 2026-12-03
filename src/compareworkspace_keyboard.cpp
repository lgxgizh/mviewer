// CompareWorkspace keyboard-first interaction (M20 P0#4).
#include "compareworkspace_p.h"
#include "compareworkspace_shortcuts.h"
#include "shortcutdigits.h"
#include "widgets/displayadjustpanel.h"

#include <QCoreApplication>
#include <QCursor>
#include <QKeyEvent>
#include <QTimer>

#include <algorithm>

// P0-4 / M20: keyboard-first compare — day-long work without the mouse.
void CompareWorkspace::keyPressEvent(QKeyEvent *event)
{
    if (handleInspectCompareKey(event) || handleBasicCompareKey(event) ||
        handleModeCompareKey(event) || handleChannelCompareKey(event) ||
        handleSyncCompareKey(event) || handleZoomCompareKey(event) ||
        handleAdvancedCompareKey(event))
        return;
    QWidget::keyPressEvent(event);
}

bool CompareWorkspace::handleBasicCompareKey(QKeyEvent *event)
{
    if (handleBasicCompareSpace(event) || handleBasicCompareEscape(event) ||
        handleROIKeyboardNudge(event))
        return true;
    // , / . step every multi-frame cell together, so a .yuv / .y4m pair stays
    // on the same frame index while scrubbing. Without a multi-frame cell the
    // keys keep their original meaning (overlay opacity step).
    if (event->isAutoRepeat())
        return false;
    if (event->modifiers() != Qt::NoModifier && event->modifiers() != Qt::KeypadModifier)
        return false;
    if (event->key() != Qt::Key_Comma && event->key() != Qt::Key_Period)
        return false;
    if (!stepFrameSync(event->key() == Qt::Key_Period ? 1 : -1))
        return false;
    event->accept();
    return true;
}

bool CompareWorkspace::handleBasicCompareSpace(QKeyEvent *event)
{
    if (event->key() != Qt::Key_Space || event->isAutoRepeat())
        return false;
    beginTemporaryCompare();
    event->accept();
    return true;
}

void CompareWorkspace::closeCompareHost()
{
    if (auto *dlg = qobject_cast<QDialog *>(window()))
        dlg->reject();
}

void CompareWorkspace::showCompareStatus(const QString &text, int msec)
{
    if (!d->compareStatusLabel)
        return;
    d->compareStatusLabel->setText(text);
    QTimer::singleShot(msec, d->compareStatusLabel,
                       [label = QPointer<QLabel>(d->compareStatusLabel), text]()
                       {
                           if (label && label->text() == text)
                               label->clear();
                       });
}

bool CompareWorkspace::handleBasicCompareEscape(QKeyEvent *event)
{
    if (event->key() != Qt::Key_Escape)
        return false;
    event->accept();
    if (m_temporaryCompareActive)
    {
        endTemporaryCompare();
        showCompareStatus(tr("Restored the image from before the temporary switch"));
        return true;
    }
    if (QWidget *host = window())
    {
        if (auto *panel = host->findChild<mviewer::ui::DisplayAdjustPanel *>())
        {
            if (panel->isVisible())
            {
                panel->requestClose();
                showCompareStatus(tr("Display adjust closed, press Esc again to exit"));
                return true;
            }
        }
    }
    const bool hasPaneRoi =
        std::any_of(m_cellViews.begin(), m_cellViews.end(),
                    [](RawImageView *view) { return view && !view->selection().isEmpty(); });
    if (hasPaneRoi || !m_lastSelection.isEmpty())
    {
        clearROI();
        showCompareStatus(tr("Selection cleared, press Esc again to exit"));
        return true;
    }
    closeCompareHost();
    return true;
}

namespace
{

QString compareShortcutName(const char *keys)
{
    const mviewer::cw::CompareShortcut *entry = mviewer::cw::findCompareShortcut(keys);
    if (entry && entry->name)
        return mviewer::cw::compareShortcutTr(entry->name);
    return QString::fromUtf8(keys ? keys : "");
}

QString compareModeStatus(const char *keys)
{
    return QCoreApplication::translate("CompareWorkspace", "Mode: %1")
        .arg(mviewer::cw::compareShortcutText(keys));
}

QString compareToggleStatus(const char *keys, bool on, const char *whenOn, const char *whenOff)
{
    // whenOn / whenOff are QT_TRANSLATE_NOOP("CompareWorkspace", ...) literals.
    const char *suffix = on ? whenOn : whenOff;
    return QCoreApplication::translate("CompareWorkspace", "%1: %2")
        .arg(compareShortcutName(keys),
             QCoreApplication::translate("CompareWorkspace", suffix ? suffix : ""));
}

int focusedUnlinkedPane(int focusIndex, const QList<RawImageView *> &views)
{
    const int count = static_cast<int>(views.size());
    if (focusIndex >= 0 && focusIndex < count)
        return focusIndex;
    for (int i = 0; i < count; ++i)
    {
        RawImageView *view = views.at(i);
        if (view && !view->selection().isEmpty())
            return i;
    }
    return count > 0 ? 0 : -1;
}

struct UnlinkedRoiTarget
{
    RawImageView *view = nullptr;
    mviewer::domain::Selection selection;
    int paneIndex = 0;
    int width = 0;
    int height = 0;
    bool ok = false;
};

UnlinkedRoiTarget unlinkedRoiTarget(int focusIndex, const QList<RawImageView *> &views)
{
    UnlinkedRoiTarget result;
    result.paneIndex = focusedUnlinkedPane(focusIndex, views);
    const int count = static_cast<int>(views.size());
    if (result.paneIndex < 0 || result.paneIndex >= count)
        return result;
    result.view = views.at(result.paneIndex);
    if (!result.view)
        return result;
    result.selection = result.view->selection();
    if (result.selection.isEmpty())
        return result;
    const QSize src = result.view->sourceSize();
    result.width = src.width();
    result.height = src.height();
    result.ok = result.width > 0 && result.height > 0;
    return result;
}

void linkedImageSize(const ImageFrame *first, int &imgW, int &imgH)
{
    imgW = 0;
    imgH = 0;
    if (!first)
        return;
    imgW = first->metadata().width > 0 ? first->metadata().width : first->width();
    imgH = first->metadata().height > 0 ? first->metadata().height : first->height();
}

void stepRoiSelection(mviewer::domain::Selection &sel, int key, bool shift, bool resize, int imgW,
                      int imgH)
{
    const int step = shift ? 10 : 1;
    if (resize)
    {
        if (key == Qt::Key_Right)
            sel.width = std::clamp(sel.width + step, 1, imgW - sel.x);
        else if (key == Qt::Key_Left)
            sel.width = (std::max)(1, sel.width - step);
        else if (key == Qt::Key_Down)
            sel.height = std::clamp(sel.height + step, 1, imgH - sel.y);
        else if (key == Qt::Key_Up)
            sel.height = (std::max)(1, sel.height - step);
        return;
    }
    if (key == Qt::Key_Left)
        sel.x = std::clamp(sel.x - step, 0, (std::max)(0, imgW - sel.width));
    else if (key == Qt::Key_Right)
        sel.x = std::clamp(sel.x + step, 0, (std::max)(0, imgW - sel.width));
    else if (key == Qt::Key_Up)
        sel.y = std::clamp(sel.y - step, 0, (std::max)(0, imgH - sel.height));
    else if (key == Qt::Key_Down)
        sel.y = std::clamp(sel.y + step, 0, (std::max)(0, imgH - sel.height));
}

} // namespace

bool CompareWorkspace::handleROIKeyboardNudge(QKeyEvent *event)
{
    const int key = event->key();
    if (key != Qt::Key_Left && key != Qt::Key_Right && key != Qt::Key_Up && key != Qt::Key_Down)
        return false;

    const auto mods = event->modifiers();
    const bool shift = (mods & Qt::ShiftModifier) != 0;
    const bool alt = (mods & Qt::AltModifier) != 0;
    const bool ctrl = (mods & Qt::ControlModifier) != 0;
    if (!alt && !shift)
        return false;

    RawImageView *focusedView = nullptr;
    int paneIndex = 0;
    int imgW = 0;
    int imgH = 0;
    mviewer::domain::Selection sel;

    if (!m_roiLinked)
    {
        const UnlinkedRoiTarget target = unlinkedRoiTarget(m_focusIndex, m_cellViews);
        if (!target.ok)
            return false;
        focusedView = target.view;
        paneIndex = target.paneIndex;
        sel = target.selection;
        imgW = target.width;
        imgH = target.height;
    }
    else if (m_lastSelection.isEmpty())
    {
        return false;
    }
    else
    {
        sel = m_lastSelection;
        linkedImageSize(m_engine.imageAt(0), imgW, imgH);
        if (imgW <= 0 || imgH <= 0)
            return false;
    }

    stepRoiSelection(sel, key, shift, ctrl && alt, imgW, imgH);
    if (focusedView)
        applySelectionFromView(focusedView, sel);
    else
        applySelectionToAll(sel);

    const QString paneInfo = m_roiLinked ? QString() : tr(" (Pane %1)").arg(paneIndex + 1);
    showCompareStatus(tr("Nudge ROI%1: X=%2 Y=%3 W=%4 H=%5")
                          .arg(paneInfo)
                          .arg(m_lastSelection.x)
                          .arg(m_lastSelection.y)
                          .arg(m_lastSelection.width)
                          .arg(m_lastSelection.height));
    event->accept();
    return true;
}

bool CompareWorkspace::handleModeCompareKey(QKeyEvent *event)
{
    const int key = event->key();
    if (event->modifiers() != Qt::NoModifier)
        return false;
    QCheckBox *target = nullptr;
    QString modeName;
    switch (key)
    {
    case Qt::Key_B:
        target = d->blinkChk;
        modeName = compareModeStatus("B");
        break;
    case Qt::Key_S:
        target = d->splitChk;
        modeName = compareModeStatus("S");
        break;
    case Qt::Key_W:
        target = m_swipeChk;
        modeName = compareModeStatus("W");
        break;
    case Qt::Key_O:
        target = d->overlayChk;
        modeName = compareModeStatus("O");
        break;
    case Qt::Key_K:
        target = d->checkerChk;
        modeName = compareModeStatus("K");
        break;
    case Qt::Key_H:
        target = d->diffHighlightChk;
        modeName = compareModeStatus("H");
        break;
    default:
        return false;
    }
    if (!target || !target->isEnabled())
        return false;
    const bool newState = !target->isChecked();
    target->setChecked(newState);
    showCompareStatus(newState ? modeName : tr("Mode turned off"));
    event->accept();
    return true;
}

bool CompareWorkspace::handleChannelCompareKey(QKeyEvent *event)
{
    if (event->modifiers() != Qt::ShiftModifier)
        return false;
    const int digit = mviewer::ui::shortcutDigit(event);
    if (digit == 0)
    {
        setOverlayMode(mviewer::OverlayMode::None);
        showCompareStatus(QCoreApplication::translate("CompareWorkspace", "Reset to %1")
                              .arg(compareShortcutName("Shift+0")));
        event->accept();
        return true;
    }
    if (digit < 1 || digit > 6)
        return false;
    setOverlayMode(mviewer::ui::channelOverlayForDigit(digit));
    event->accept();
    return true;
}

bool CompareWorkspace::handleSyncCompareKey(QKeyEvent *event)
{
    const int key = event->key();
    const auto mods = event->modifiers();
    const bool plain = (mods == Qt::NoModifier);
    if (handleTransformCompareKey(event))
        return true;
    // Sync toggles.
    if (plain && key == Qt::Key_Z && d->syncZoomChk)
    {
        d->syncZoomChk->setChecked(!d->syncZoomChk->isChecked());
        showCompareStatus(compareToggleStatus("Z", d->syncZoomChk->isChecked(),
                                              QT_TRANSLATE_NOOP("CompareWorkspace", "On"),
                                              QT_TRANSLATE_NOOP("CompareWorkspace", "Off")));
        event->accept();
        return true;
    }
    if (plain && key == Qt::Key_D && d->syncDragChk)
    {
        d->syncDragChk->setChecked(!d->syncDragChk->isChecked());
        showCompareStatus(compareToggleStatus("D", d->syncDragChk->isChecked(),
                                              QT_TRANSLATE_NOOP("CompareWorkspace", "On"),
                                              QT_TRANSLATE_NOOP("CompareWorkspace", "Off")));
        event->accept();
        return true;
    }
    // Crosshair / Pixel Link / Side panel.
    if (plain && key == Qt::Key_R && d->crosshairChk)
    {
        d->crosshairChk->setChecked(!d->crosshairChk->isChecked());
        showCompareStatus(compareToggleStatus("R", d->crosshairChk->isChecked(),
                                              QT_TRANSLATE_NOOP("CompareWorkspace", "On"),
                                              QT_TRANSLATE_NOOP("CompareWorkspace", "Off")));
        event->accept();
        return true;
    }
    if (plain && key == Qt::Key_L && d->pixelLinkChk)
    {
        d->pixelLinkChk->setChecked(!d->pixelLinkChk->isChecked());
        showCompareStatus(compareToggleStatus("L", d->pixelLinkChk->isChecked(),
                                              QT_TRANSLATE_NOOP("CompareWorkspace", "On"),
                                              QT_TRANSLATE_NOOP("CompareWorkspace", "Off")));
        event->accept();
        return true;
    }
    if (plain && key == Qt::Key_I && d->sideChk)
    {
        d->sideChk->setChecked(!d->sideChk->isChecked());
        showCompareStatus(compareToggleStatus("I", d->sideChk->isChecked(),
                                              QT_TRANSLATE_NOOP("CompareWorkspace", "Shown"),
                                              QT_TRANSLATE_NOOP("CompareWorkspace", "Hidden")));
        event->accept();
        return true;
    }
    // Fit all / Swap panes.
    if (plain && key == Qt::Key_F)
    {
        fitAll();
        showCompareStatus(tr("View Fitted to Window (Fit)"));
        event->accept();
        return true;
    }
    if (plain && key == Qt::Key_X)
    {
        onSwapPanes();
        showCompareStatus(tr("A/B panes swapped"));
        event->accept();
        return true;
    }
    return false;
}

bool CompareWorkspace::handleZoomCompareKey(QKeyEvent *event)
{
    const int key = event->key();
    const auto mods = event->modifiers();
    const bool plain = (mods == Qt::NoModifier);
    const bool ctrl = (mods == Qt::ControlModifier);

    // Plain 0 / Ctrl+0 fit the window. Ctrl+1 is 100%. Plain 1 previews an image.
    if ((ctrl || plain) && key == Qt::Key_0)
    {
        fitAll();
        showCompareStatus(tr("View Fitted to Window (Fit)"));
        if (m_compareCanvas)
            m_compareCanvas->update();
        update();
        event->accept();
        return true;
    }
    if (ctrl && key == Qt::Key_1)
    {
        zoomActual();
        event->accept();
        return true;
    }
    // Zoom in / out (+ / = / - / _).
    const bool isZoomIn = (key == Qt::Key_Plus || key == Qt::Key_Equal);
    const bool isZoomOut = (key == Qt::Key_Minus || key == Qt::Key_Underscore);
    if ((plain || ctrl || mods == Qt::ShiftModifier) && (isZoomIn || isZoomOut))
    {
        const double factor = isZoomIn ? 1.15 : (1.0 / 1.15);
        applyAnchorZoom(0, 0.0, 0.0, factor);
        const double currentScale = displayedScale(0);
        const int pct = static_cast<int>(std::round(currentScale * 100.0));
        showCompareStatus(isZoomIn ? tr("View zoomed in (%1%)").arg(pct)
                                   : tr("View zoomed out (%1%)").arg(pct));
        if (m_compareCanvas)
            m_compareCanvas->update();
        update();
        event->accept();
        return true;
    }
    return false;
}

bool CompareWorkspace::handleCompareSliderKey(QKeyEvent *event)
{
    const int key = event->key();
    if (event->modifiers() != Qt::NoModifier)
        return false;

    // Diff threshold ± ( [ / ] ).
    if ((key == Qt::Key_BracketLeft || key == Qt::Key_BracketRight) && d->thresholdSlider)
    {
        const int step = (key == Qt::Key_BracketRight) ? 5 : -5;
        d->thresholdSlider->setValue(qBound(0, d->thresholdSlider->value() + step, 255));
        event->accept();
        return true;
    }
    // Overlay alpha ± ( , / . ).
    if ((key == Qt::Key_Comma || key == Qt::Key_Period) && d->overlayAlphaSlider)
    {
        const int step = (key == Qt::Key_Period) ? 5 : -5;
        d->overlayAlphaSlider->setValue(qBound(0, d->overlayAlphaSlider->value() + step, 100));
        event->accept();
        return true;
    }
    return false;
}

bool CompareWorkspace::handleAdvancedCompareKey(QKeyEvent *event)
{
    const int key = event->key();
    const auto mods = event->modifiers();
    const bool plain = (mods == Qt::NoModifier);
    const bool ctrl = (mods == Qt::ControlModifier);

    if (handleClipboardCompareKey(event))
        return true;
    if (handleCompareSliderKey(event))
        return true;

    // M20: Ctrl+2 / Ctrl+4 / Ctrl+8 → named layout presets.
    if (ctrl && (key == Qt::Key_2 || key == Qt::Key_4 || key == Qt::Key_8))
    {
        const int n = (key == Qt::Key_2) ? 2 : (key == Qt::Key_4) ? 4 : 8;
        applyLayoutPreset(n);
        event->accept();
        return true;
    }
    // Plain 1–8 only preview images. Layout presets stay on Ctrl+2 / Ctrl+4 / Ctrl+8.
    if (plain && key >= Qt::Key_1 && key <= Qt::Key_8)
    {
        if (!event->isAutoRepeat())
            beginDigitTemporaryCompare(key - Qt::Key_0);
        event->accept();
        return true;
    }
    // ? / F1 toggles the shortcut table. The status line keeps pair guidance.
    if (plain && (key == Qt::Key_Question || key == Qt::Key_Slash || key == Qt::Key_F1))
    {
        showShortcutHelp();
        event->accept();
        return true;
    }
    return false;
}

void CompareWorkspace::keyReleaseEvent(QKeyEvent *event)
{
    if (event->isAutoRepeat())
    {
        QWidget::keyReleaseEvent(event);
        return;
    }
    if (event->key() == Qt::Key_Space && m_temporaryDigit == 0)
    {
        endTemporaryCompare();
        event->accept();
        return;
    }
    if (event->key() >= Qt::Key_1 && event->key() <= Qt::Key_8 &&
        m_temporaryDigit == event->key() - Qt::Key_0)
    {
        endTemporaryCompare();
        event->accept();
        return;
    }
    QWidget::keyReleaseEvent(event);
}

namespace
{
int findCellUnderMouse(const QVector<RawImageView *> &cellViews)
{
    const QPoint globalPos = QCursor::pos();
    for (int i = 0; i < cellViews.size(); ++i)
    {
        RawImageView *v = cellViews.at(i);
        if (v && v->isVisible())
        {
            const QPoint localPos = v->mapFromGlobal(globalPos);
            if (v->rect().contains(localPos))
                return i;
        }
    }
    return -1;
}
} // namespace

int CompareWorkspace::resolveEditCell() const
{
    const int count = static_cast<int>(m_cellViews.size());
    if (count <= 0)
        return -1;
    // 1. Pane under the mouse has top priority
    const int under = findCellUnderMouse(m_cellViews);
    if (under >= 0 && under < count)
        return under;
    if (m_hoverIdx >= 0 && m_hoverIdx < count)
        return m_hoverIdx;
    // 2. Explicitly focused compare cell
    if (m_focusIndex >= 0 && m_focusIndex < count)
        return m_focusIndex;
    // 3. Explicitly selected edit cell (click / prior transform)
    if (m_explicitEditIdx >= 0 && m_explicitEditIdx < count)
        return m_explicitEditIdx;
    // 4. Sticky edit index from a prior selection (never invent pane 0 here)
    if (m_editIdx >= 0 && m_editIdx < count)
        return m_editIdx;
    return -1;
}

void CompareWorkspace::syncEditCellAfterLoad()
{
    const int count = static_cast<int>(m_cellViews.size());
    m_editIdx = -1;
    m_explicitEditIdx = -1;
    if (count <= 0)
        return;
    int idx = -1;
    if (m_selection)
        idx = comparedImages().indexOf(m_selection->currentImage());
    if (idx < 0 && m_focusIndex >= 0 && m_focusIndex < count)
        idx = m_focusIndex;
    // Do not default to pane 0: with no selection/focus match, leave unset so
    // rotate/flip prompt the user instead of silently targeting cell 0.
    if (idx >= 0)
    {
        onEditCellSelected(idx);
        m_explicitEditIdx = idx;
    }
}

void CompareWorkspace::rotateCurrentCell(int degrees)
{
    const int count = m_engine.imageCount();
    if (count <= 0)
        return;

    if (m_syncRotate)
    {
        const size_t needed = static_cast<size_t>(count);
        if (m_cellAdjusts.size() < needed)
            m_cellAdjusts.resize(needed);

        std::vector<int> dirty;
        dirty.reserve(needed);
        for (int i = 0; i < count; ++i)
        {
            int rot = (m_cellAdjusts[static_cast<size_t>(i)].rotation + degrees) % 360;
            if (rot < 0)
                rot += 360;
            m_cellAdjusts[static_cast<size_t>(i)].rotation = rot;
            dirty.push_back(i);
        }

        const int targetIdx = resolveEditCell();
        int displayRot = m_cellAdjusts[0].rotation;
        if (targetIdx >= 0 && targetIdx < count)
        {
            m_editIdx = targetIdx;
            m_explicitEditIdx = targetIdx;
            displayRot = m_cellAdjusts[static_cast<size_t>(targetIdx)].rotation;
        }
        if (d->rotVal)
            d->rotVal->setText(QString::number(displayRot) + "°");

        scheduleDisplayMaterialization(dirty);
        onAdjEditFinished();
        update();
        showCompareStatus(tr("Rotated all comparison images in sync (not written to file)"));
        return;
    }

    const int idx = resolveEditCell();
    if (idx < 0)
    {
        showCompareStatus(
            tr("Click a pane to rotate first (preview only, does not modify the original file)"));
        return;
    }
    const int needed = idx + 1;
    if (static_cast<int>(m_cellAdjusts.size()) < needed)
        m_cellAdjusts.resize(static_cast<size_t>(needed));

    int rot = (m_cellAdjusts[static_cast<size_t>(idx)].rotation + degrees) % 360;
    if (rot < 0)
        rot += 360;
    m_cellAdjusts[static_cast<size_t>(idx)].rotation = rot;
    m_editIdx = idx;
    m_explicitEditIdx = idx;
    if (d->rotVal)
        d->rotVal->setText(QString::number(rot) + "°");
    applyAdjToCell(idx);
    onAdjEditFinished();
    update();
    const ImageFrame *img = m_engine.imageAt(idx);
    const QString name =
        img ? QString::fromStdString(img->metadata().fileName) : tr("Pane %1").arg(idx + 1);
    showCompareStatus(tr("Previewed rotation of %1 (not written to file)").arg(name));
}

void CompareWorkspace::flipCurrentCell(bool horizontal)
{
    const int count = m_engine.imageCount();
    if (count <= 0)
        return;

    if (m_syncRotate)
    {
        const size_t needed = static_cast<size_t>(count);
        if (m_cellAdjusts.size() < needed)
            m_cellAdjusts.resize(needed);

        std::vector<int> dirty;
        dirty.reserve(needed);
        for (int i = 0; i < count; ++i)
        {
            if (horizontal)
                m_cellAdjusts[static_cast<size_t>(i)].flipH =
                    !m_cellAdjusts[static_cast<size_t>(i)].flipH;
            else
                m_cellAdjusts[static_cast<size_t>(i)].flipV =
                    !m_cellAdjusts[static_cast<size_t>(i)].flipV;
            dirty.push_back(i);
        }

        const int targetIdx = resolveEditCell();
        if (targetIdx >= 0 && targetIdx < count)
        {
            m_editIdx = targetIdx;
            m_explicitEditIdx = targetIdx;
        }

        scheduleDisplayMaterialization(dirty);
        onAdjEditFinished();
        update();
        showCompareStatus(
            horizontal
                ? tr("Flipped all comparison images horizontally in sync (not written to file)")
                : tr("Flipped all comparison images vertically in sync (not written to file)"));
        return;
    }

    const int idx = resolveEditCell();
    if (idx < 0)
    {
        showCompareStatus(
            tr("Click a pane to flip first (preview only, does not modify the original file)"));
        return;
    }
    const int needed = idx + 1;
    if (static_cast<int>(m_cellAdjusts.size()) < needed)
        m_cellAdjusts.resize(static_cast<size_t>(needed));

    if (horizontal)
        m_cellAdjusts[static_cast<size_t>(idx)].flipH =
            !m_cellAdjusts[static_cast<size_t>(idx)].flipH;
    else
        m_cellAdjusts[static_cast<size_t>(idx)].flipV =
            !m_cellAdjusts[static_cast<size_t>(idx)].flipV;
    m_editIdx = idx;
    m_explicitEditIdx = idx;
    applyAdjToCell(idx);
    onAdjEditFinished();
    update();
    const ImageFrame *img = m_engine.imageAt(idx);
    const QString name =
        img ? QString::fromStdString(img->metadata().fileName) : tr("Pane %1").arg(idx + 1);
    showCompareStatus(horizontal
                          ? tr("Previewed horizontal flip of %1 (not written to file)").arg(name)
                          : tr("Previewed vertical flip of %1 (not written to file)").arg(name));
}

bool CompareWorkspace::handleTransformCompareKey(QKeyEvent *event)
{
    const int key = event->key();
    const auto mods = event->modifiers();
    const bool ctrl = (mods == Qt::ControlModifier);
    const bool shiftCtrl = (mods == (Qt::ControlModifier | Qt::ShiftModifier));
    const bool ctrlAlt = (mods == (Qt::ControlModifier | Qt::AltModifier));
    const bool alt = (mods == Qt::AltModifier);
    if (alt && key == Qt::Key_R)
    {
        setSyncRotate(!m_syncRotate);
        showCompareStatus(compareToggleStatus("Alt+R", m_syncRotate,
                                              QT_TRANSLATE_NOOP("CompareWorkspace", "On"),
                                              QT_TRANSLATE_NOOP("CompareWorkspace", "Off")));
        event->accept();
        return true;
    }
    if (ctrl && key == Qt::Key_R)
    {
        rotateCurrentCell(90);
        event->accept();
        return true;
    }
    if (shiftCtrl && key == Qt::Key_R)
    {
        rotateCurrentCell(-90);
        event->accept();
        return true;
    }
    if (shiftCtrl && key == Qt::Key_H)
    {
        flipCurrentCell(true);
        event->accept();
        return true;
    }
    if (ctrlAlt && key == Qt::Key_V)
    {
        flipCurrentCell(false);
        event->accept();
        return true;
    }
    return false;
}
