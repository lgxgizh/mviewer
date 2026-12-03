// MainWindow UI construction: widgets, menus, docks, status bar (M20 P0#1).
#include "mainwindow_p.h"

#include <QSignalBlocker>
#include <QSpinBox>
#include <QStyle>
#include <QToolBar>

void MainWindow::setupUi()
{
    buildMenus();
    buildBrowserShell();
    QWidget *leftWidget = buildNavigationPanel();
    QWidget *rightWidget = buildGalleryPanel();
    buildAnalysisAndSearchPanels();
    buildCentralContainer(leftWidget, rightWidget);
    buildMetadataPanelUi();
    buildImageViewerUi();
    connectUiSignals();
    buildStatusBarUi();
}

void MainWindow::updateEmptyState()
{
    if (!m_emptyState || !m_thumbnailPanel)
        return;
    const bool show = currentDir().isEmpty();
    m_emptyState->setVisible(show);
    if (m_emptyStateOpen)
        m_emptyStateOpen->setVisible(show);
    if (m_emptyStateOpenFile)
        m_emptyStateOpenFile->setVisible(show);
    if (m_emptyStateRecent)
        m_emptyStateRecent->setVisible(show);
    if (show)
        layoutEmptyState();
}

void MainWindow::hideEmptyFolderHint()
{
    if (m_emptyFolderTimer)
        m_emptyFolderTimer->stop();
    if (m_emptyFolderLabel)
        m_emptyFolderLabel->hide();
    if (m_emptyFolderClear)
        m_emptyFolderClear->hide();
}

void MainWindow::layoutEmptyFolderHint()
{
    if (!m_emptyFolderLabel || !m_thumbnailPanel)
        return;
    const QRect area = m_thumbnailPanel->rect();
    if (m_emptyFolderClear && !m_emptyFolderClear->isHidden())
    {
        m_emptyFolderClear->adjustSize();
        const int buttonW = qMax(m_emptyFolderClear->sizeHint().width(), 160);
        const int buttonH = m_emptyFolderClear->height();
        const int textH = qMin(area.height(), m_emptyFolderLabel->heightForWidth(area.width()));
        const int groupH = textH + 8 + buttonH;
        const int top = area.top() + qMax(0, (area.height() - groupH) / 2);
        m_emptyFolderLabel->setGeometry(area.left(), top, area.width(), qMax(textH, 1));
        m_emptyFolderClear->setGeometry(area.left() + (area.width() - buttonW) / 2, top + textH + 8,
                                        buttonW, buttonH);
        m_emptyFolderClear->raise();
    }
    else
    {
        m_emptyFolderLabel->setGeometry(area);
    }
}

bool MainWindow::hasActiveTransientFilters() const
{
    if (m_searchEdit && !m_searchEdit->text().trimmed().isEmpty())
        return true;
    if (m_searchRecursive && m_searchRecursive->isChecked())
        return true;
    if (m_searchMeta && m_searchMeta->isChecked())
        return true;
    if (m_recentFilter && m_recentFilter->isChecked())
        return true;
    const auto *camera = findChild<QLineEdit *>(QStringLiteral("cameraFilterEdit"));
    if (camera && !camera->text().trimmed().isEmpty())
        return true;
    const auto *lens = findChild<QLineEdit *>(QStringLiteral("lensFilterEdit"));
    if (lens && !lens->text().trimmed().isEmpty())
        return true;
    const auto *iso = findChild<QSpinBox *>(QStringLiteral("isoFilterSpin"));
    return iso && iso->value() > 0;
}

void MainWindow::updateEmptyFolderState()
{
    if (!m_emptyFolderLabel || !m_thumbnailPanel)
        return;
    const bool showHint = !currentDir().isEmpty() && m_thumbnailPanel->pathList().isEmpty() &&
                          m_thumbnailPanel->typeHiddenCount() == 0;
    const bool showButton = showHint && hasActiveTransientFilters();
    m_emptyFolderLabel->setVisible(showHint);
    if (m_emptyFolderClear)
        m_emptyFolderClear->setVisible(showButton);
    if (showHint)
        layoutEmptyFolderHint();
}
