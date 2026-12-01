// MainWindow keyboard routing while a child or the viewer window has focus.
#include "fileop_targets.h"
#include "mainwindow_p.h"
#include "shortcutdigits.h"

namespace mviewer_keys
{
QWidget *textEntryWidget(QWidget *widget);
bool textEntryOwnsKey(QWidget *widget, const QKeyEvent *key);

// keyPressEvent yields printable keys to a focused editor. Unmodified I and M
// are the exception: they toggle the metadata overlay even when focusAddressBar
// left the address bar focused. textEntryOwnsKey stays true so an event whose
// target is the editor still inserts the letter.
bool yieldPrintableToFocusedEntry(const QKeyEvent *key)
{
    if (!key)
        return false;
    const auto mods = key->modifiers() & ~Qt::KeyboardModifiers(Qt::KeypadModifier);
    if (mods != Qt::NoModifier)
        return true;
    const int code = key->key();
    return code != Qt::Key_I && code != Qt::Key_M;
}
} // namespace mviewer_keys

void MainWindow::focusAddressBar()
{
    QLineEdit *edit = m_pathEdit;
    if (tertiaryNavActive() && m_tertiaryPathEdit)
        edit = m_tertiaryPathEdit;
    else if (secondaryNavActive() && m_secondaryPathEdit)
        edit = m_secondaryPathEdit;
    if (!edit)
        return;
    // ImageViewer is a separate top-level window. setFocus() on a widget in an
    // inactive window only stores a pending focus child, so
    // QApplication::focusWidget() stays on the viewer. Raise and activate
    // first, then focus with ActiveWindowFocusReason so the address bar is the
    // focus widget as soon as this window is active. selectAll() is explicit:
    // ActiveWindowFocusReason does not select on its own.
    raise();
    activateWindow();
    edit->setFocus(Qt::ActiveWindowFocusReason);
    edit->selectAll();
}

bool MainWindow::forwardGlobalShortcut(QObject *watched, QKeyEvent *ke, Qt::KeyboardModifiers mods)
{
    // Bare digit 2 (200%) stays with the viewer. Modified 0–2 still reach
    // MainWindow for ratings and color labels.
    static const QSet<int> viewerOwns = {
        Qt::Key_Left,   Qt::Key_Right,      Qt::Key_Plus, Qt::Key_Equal, Qt::Key_Minus,
        Qt::Key_0,      Qt::Key_1,          Qt::Key_2,    Qt::Key_F,     Qt::Key_F11,
        Qt::Key_Escape, Qt::Key_Underscore, Qt::Key_G};
    static const QList<int> globalKeys = {
        Qt::Key_Space, Qt::Key_M,      Qt::Key_I,       Qt::Key_G, Qt::Key_D,    Qt::Key_F,
        Qt::Key_F6,    Qt::Key_C,      Qt::Key_P,       Qt::Key_S, Qt::Key_Plus, Qt::Key_Equal,
        Qt::Key_Minus, Qt::Key_0,      Qt::Key_1,       Qt::Key_2, Qt::Key_F11,  Qt::Key_Home,
        Qt::Key_End,   Qt::Key_PageUp, Qt::Key_PageDown};
    // Shift+digit is reported as a symbol on Windows; route by the digit.
    const int key = mviewer::ui::normalizedShortcutKey(ke);
    const bool isGlobalKey =
        globalKeys.contains(key) || ((ke->modifiers() & Qt::ControlModifier) &&
                                     (key == Qt::Key_C || (key >= Qt::Key_1 && key <= Qt::Key_6)));
    if (!isGlobalKey || watched == this)
        return false;
    // Also forward from the image viewer (it has its own keyPressEvent
    // that handles zoom/navigation, but Home/End/PageUp/PageDown and
    // workflow keys like C/S/Space should still reach MainWindow).
    if (watched == m_imageViewer)
    {
        // Alt+D is only a WindowShortcut QAction. keyPressEvent skips QAction
        // dispatch, so the viewer would otherwise drop it.
        if (mods == Qt::AltModifier && ke->key() == Qt::Key_D)
        {
            focusAddressBar();
            return true;
        }
        // Ctrl+F is the address bar. Ctrl+1..6 are view modes, not zoom.
        const bool ctrlGallery = (mods & Qt::ControlModifier) &&
                                 (key == Qt::Key_F || (key >= Qt::Key_1 && key <= Qt::Key_6));
        // Bare G toggles Display Adjust in the viewer. MainWindow's G (grid
        // view) must not steal it; modified G still reaches MainWindow.
        const bool viewerOwnsKey =
            viewerOwns.contains(key) && (key != Qt::Key_G || mods == Qt::NoModifier);
        if (viewerOwnsKey && !ctrlGallery)
            return false; // let the viewer handle it
    }
    keyPressEvent(ke);
    return true;
}

bool MainWindow::routeSearchEditKey(QKeyEvent *ke)
{
    if (ke->key() == Qt::Key_Return || ke->key() == Qt::Key_Enter)
    {
        if (m_thumbnailPanel)
            m_thumbnailPanel->setFocus();
        return true;
    }
    if (ke->key() == Qt::Key_Escape)
    {
        if (!m_searchEdit->text().isEmpty())
            m_searchEdit->clear();
        if (m_thumbnailPanel)
            m_thumbnailPanel->setFocus();
        return true;
    }
    // Letters, digits, and Space are filter text, not shortcuts.
    return false;
}

// -1: not handled, continue. 0: filterKeyPress returns false. 1: returns true.
int MainWindow::routeViewerModifierKeys(QObject *watched, QKeyEvent *ke, Qt::KeyboardModifiers mods)
{
    // Animated sequences own bare Space (play/pause). Still images keep
    // Space = quick compare via the global forward below.
    if (watched == m_imageViewer && ke->key() == Qt::Key_Space && mods == Qt::NoModifier &&
        m_imageViewer->sequenceInfo().animated)
        return 0;
    // Shift+C / Shift+B copy the pixel under the cursor (hex / RGB). Plain C
    // is compare and plain B is a browse-mode key; those modifiers must reach
    // ImageViewer instead of being consumed as global shortcuts.
    const auto shiftBare = ke->modifiers() & (Qt::ShiftModifier | Qt::ControlModifier |
                                              Qt::AltModifier | Qt::MetaModifier);
    if (shiftBare == Qt::ShiftModifier && (ke->key() == Qt::Key_C || ke->key() == Qt::Key_B))
    {
        if (watched == m_imageViewer)
            return 0;
        if (m_imageViewer)
        {
            QApplication::sendEvent(m_imageViewer, ke);
            return 1;
        }
        return 0;
    }
    // Esc stops a running slideshow before the viewer's own ladder (clear a
    // real drag selection, else close metadata the user opened, else leave
    // the image view and fullscreen together). A click without a drag is not
    // a selection; that stays in ImageViewer.
    if (ke->key() == Qt::Key_Escape && mods == Qt::NoModifier && m_slideshowTimer &&
        m_slideshowTimer->isActive())
    {
        stopSlideshow();
        return 1;
    }
    // While the viewer window has focus (e.g. slideshow fullscreen), 'S'
    // still toggles the slideshow; the viewer itself has no such binding.
    if (watched == m_imageViewer && ke->key() == Qt::Key_S && !ke->modifiers())
    {
        toggleSlideshow();
        return 1;
    }
    // Gallery Ctrl+L locks viewer zoom. Plain L stays a normal key, and text
    // editors keep Ctrl+L.
    if (mods == Qt::ControlModifier && ke->key() == Qt::Key_L && watched != m_imageViewer)
    {
        if (!mviewer_keys::textEntryWidget(qobject_cast<QWidget *>(watched)) && m_imageViewer)
        {
            QApplication::sendEvent(m_imageViewer, ke);
            return 1;
        }
    }
    // Viewer focus: F5 refresh still reaches the main window.
    if (watched == m_imageViewer)
    {
        const int key = mviewer::ui::normalizedShortcutKey(ke);
        const bool refresh = mods == Qt::NoModifier && key == Qt::Key_F5;
        if (refresh)
        {
            keyPressEvent(ke);
            return 1;
        }
    }
    return -1;
}

bool MainWindow::filterKeyPress(QObject *watched, QKeyEvent *ke)
{
    // Editors keep printable keys and Ctrl+C. Returning false lets the widget
    // that owns the event insert the character or copy its own selection.
    if (mviewer_keys::textEntryOwnsKey(qobject_cast<QWidget *>(watched), ke))
        return false;
    // A focused right-pane editor keeps Ctrl+F (see secondaryEditorKeepsKey).
    if (tertiaryEditorKeepsKey(watched, ke) || secondaryEditorKeepsKey(watched, ke))
        return true;
    if (watched == m_searchEdit)
        return routeSearchEditKey(ke);
    const auto mods = ke->modifiers() & ~Qt::KeyboardModifiers(Qt::KeypadModifier);
    const int viewerMods = routeViewerModifierKeys(watched, ke, mods);
    if (viewerMods == 0)
        return false;
    if (viewerMods == 1)
        return true;
    // Viewer Delete / F2 / Ctrl+M name the image on screen. A viewer that is
    // only open behind the browser must not take those keys.
    if (routeViewerFileOpKeys(watched, ke, mods))
        return true;
    // Forward navigation / workflow shortcuts from child widgets so they work
    // regardless of which panel has focus.
    if (forwardGlobalShortcut(watched, ke, mods))
        return true;
    return false;
}

bool MainWindow::routeViewerFileOpKeys(QObject *watched, QKeyEvent *ke, Qt::KeyboardModifiers mods)
{
    if (!m_imageViewer)
        return false;
    auto *widget = qobject_cast<QWidget *>(watched);
    const bool eventOnViewer =
        watched == m_imageViewer || (widget && m_imageViewer->isAncestorOf(widget));
    if (!viewerOwnsFileOpKeys(eventOnViewer, m_imageViewer->isVisible(),
                              m_imageViewer->isActiveWindow()))
        return false;
    switch (viewerFileOpForKey(mviewer::ui::normalizedShortcutKey(ke), mods))
    {
    case ViewerFileOp::Rename:
        renameViewerImage();
        return true;
    case ViewerFileOp::Delete:
        deleteViewerImage();
        return true;
    case ViewerFileOp::Move:
        moveViewerImage();
        return true;
    case ViewerFileOp::None:
        break;
    }
    return false;
}
