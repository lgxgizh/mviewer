// Gallery empty states: the "no folder open" guide page and the
// "folder has nothing to show" hint. Both are overlays on the thumbnail panel.
#include "ThemeMetrics.h"
#include "mainwindow_p.h"

#include "Theme.h"

#include <QAction>
#include <QLabel>
#include <QMenu>
#include <QPoint>
#include <QPushButton>
#include <QStyle>

namespace
{

using mviewer::ui::Theme;
using mviewer::ui::ThemeRole;
namespace metrics = mviewer::ui::metrics;

// One card look for both hints, from the active theme tokens.
QString hintCardHtml(const QString &title, const QString &body)
{
    return QStringLiteral("<table align='center' cellpadding='0'><tr><td align='center' "
                          "style='padding:%1px %2px;'>"
                          "<div style='color:%3; font-size:%4px; font-weight:600; "
                          "margin-bottom:%5px;'>%6</div>"
                          "<div style='color:%7; font-size:%8px;'>%9</div>"
                          "</td></tr></table>")
        .arg(QString::number(metrics::kSpace16), QString::number(metrics::kSpace16 * 2),
             Theme::themeColor(ThemeRole::TextPrimary), QString::number(metrics::kFontTitlePx),
             QString::number(metrics::kSpace8), title, Theme::themeColor(ThemeRole::TextSecondary),
             QString::number(metrics::kFontBodyPx), body);
}

QString keyCap(const QString &key)
{
    // Key caps read as physical keys: a rounded chip, monospaced label, and
    // padding instead of non-breaking spaces (which ignored the surrounding
    // text metrics at 150% scaling).
    return QStringLiteral("<span style='background-color:%1; color:%2; border-radius:4px; "
                          "padding:1px 5px; font-family:&quot;JetBrains Mono&quot;,&quot;"
                          "Consolas&quot;,monospace;'>%3</span>")
        .arg(Theme::themeColor(ThemeRole::Bg3), Theme::themeColor(ThemeRole::TextPrimary), key);
}

QLabel *makeHintLabel(QWidget *parent, const QString &objectName, const QString &html)
{
    auto *label = new QLabel(parent);
    label->setObjectName(objectName);
    label->setAlignment(Qt::AlignCenter);
    label->setWordWrap(true);
    label->setTextFormat(Qt::RichText);
    label->setText(html);
    label->setAttribute(Qt::WA_TransparentForMouseEvents);
    return label;
}

} // namespace

void MainWindow::buildEmptyStateUi()
{
    // Guide page: shown until the first directory is opened.
    const QString guideBody =
        tr("%1 Open folder &nbsp;·&nbsp; You can also drag images or folders into the window")
            .arg(keyCap(QStringLiteral("Ctrl+O")));
    m_emptyState = makeHintLabel(m_thumbnailPanel, QStringLiteral("emptyStateLabel"),
                                 hintCardHtml(tr("Open a folder to start browsing"), guideBody));
    m_emptyState->show();

    // Clickable entry point under the guide text; it is a sibling, not a child,
    // because the label ignores the mouse so the gallery keeps drag and drop.
    m_emptyStateOpen = new QPushButton(tr("Open Folder…"), m_thumbnailPanel);
    m_emptyStateOpen->setObjectName(QStringLiteral("emptyStateOpenButton"));
    m_emptyStateOpen->setProperty("primary", true);
    m_emptyStateOpen->setCursor(Qt::PointingHandCursor);
    m_emptyStateOpen->setFixedHeight(metrics::kControlHeight + metrics::kSpace4);
    m_emptyStateOpen->setToolTip(tr("Open folder (Ctrl+O)"));
    connect(m_emptyStateOpen, &QPushButton::clicked, this,
            [this]
            {
                if (m_actOpenDir && m_actOpenDir->isEnabled())
                    m_actOpenDir->trigger();
            });

    m_emptyStateOpenFile = new QPushButton(tr("Open File…"), m_thumbnailPanel);
    m_emptyStateOpenFile->setObjectName(QStringLiteral("emptyStateOpenFileButton"));
    m_emptyStateOpenFile->setCursor(Qt::PointingHandCursor);
    m_emptyStateOpenFile->setFixedHeight(metrics::kControlHeight + metrics::kSpace4);
    m_emptyStateOpenFile->setToolTip(tr("Open file (Ctrl+Shift+O)"));
    connect(m_emptyStateOpenFile, &QPushButton::clicked, this,
            [this]
            {
                if (m_actOpenFile && m_actOpenFile->isEnabled())
                    m_actOpenFile->trigger();
            });

    m_emptyStateRecent = new QPushButton(tr("Recent Folders"), m_thumbnailPanel);
    m_emptyStateRecent->setObjectName(QStringLiteral("emptyStateRecentButton"));
    m_emptyStateRecent->setCursor(Qt::PointingHandCursor);
    m_emptyStateRecent->setFixedHeight(metrics::kControlHeight + metrics::kSpace4);
    connect(m_emptyStateRecent, &QPushButton::clicked, this,
            [this]
            {
                if (!m_recentMenu)
                    return;
                m_recentMenu->popup(
                    m_emptyStateRecent->mapToGlobal(QPoint(0, m_emptyStateRecent->height())));
            });

    // Start hidden so a visible parent cannot flash them at (0, 0).
    m_emptyStateOpenFile->hide();
    m_emptyStateRecent->hide();
    updateEmptyState();

    // Empty-folder hint: a directory is open but nothing is displayable
    // (no image files, or every entry is hidden by filters). Deferred via
    // a short timer so the transient pre-scan zero cannot flash it.
    m_emptyFolderLabel =
        makeHintLabel(m_thumbnailPanel, QStringLiteral("emptyFolderLabel"),
                      hintCardHtml(tr("No images to display in this folder"),
                                   tr("Try clearing the filter or choosing another folder")));
    m_emptyFolderLabel->hide();

    m_emptyFolderClear = new QPushButton(tr("Clear Filters"), m_thumbnailPanel);
    m_emptyFolderClear->setObjectName(QStringLiteral("emptyFolderClearFiltersButton"));
    m_emptyFolderClear->setProperty("primary", true);
    m_emptyFolderClear->setCursor(Qt::PointingHandCursor);
    m_emptyFolderClear->setFixedHeight(metrics::kControlHeight + metrics::kSpace4);
    m_emptyFolderClear->setToolTip(tr("Clear search and EXIF filters"));
    m_emptyFolderClear->hide();
    connect(m_emptyFolderClear, &QPushButton::clicked, this, &MainWindow::clearTransientFilters);
}

void MainWindow::layoutEmptyState()
{
    if (!m_emptyState || !m_thumbnailPanel)
        return;
    const QRect area = m_thumbnailPanel->rect();
    QList<QPushButton *> buttons;
    if (m_emptyStateOpen)
        buttons.append(m_emptyStateOpen);
    if (m_emptyStateOpenFile)
        buttons.append(m_emptyStateOpenFile);
    if (m_emptyStateRecent && m_recentMenu && !m_recentMenu->actions().isEmpty() &&
        m_recentMenu->actions().constFirst()->isEnabled())
        buttons.append(m_emptyStateRecent);
    else if (m_emptyStateRecent)
        m_emptyStateRecent->hide();

    if (buttons.isEmpty())
    {
        m_emptyState->setGeometry(area);
        return;
    }
    int buttonW = 160;
    int buttonH = 0;
    for (QPushButton *button : buttons)
    {
        button->adjustSize();
        buttonW = qMax(buttonW, button->sizeHint().width());
        buttonH = qMax(buttonH, button->height());
    }
    const int textH = qMin(area.height(), m_emptyState->heightForWidth(area.width()));
    const int stackH = buttons.size() * buttonH + (buttons.size() - 1) * metrics::kSpace4;
    const int groupH = textH + metrics::kSpace8 + stackH;
    const int top = area.top() + qMax(0, (area.height() - groupH) / 2);
    m_emptyState->setGeometry(area.left(), top, area.width(), qMax(textH, 1));
    int y = top + textH + metrics::kSpace8;
    const int x = area.left() + (area.width() - buttonW) / 2;
    for (QPushButton *button : buttons)
    {
        button->setGeometry(x, y, buttonW, buttonH);
        button->raise();
        button->show();
        y += buttonH + metrics::kSpace4;
    }
}
