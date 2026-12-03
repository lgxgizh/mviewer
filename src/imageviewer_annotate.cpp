// Review markup for ImageViewer: rectangles, arrows and text labels drawn in
// image coordinates, persisted next to the source, and burned into an exported
// review image.
#include "imageviewer.h"
#include "imageviewer_p.h"

#include "core/image/QtConvert.h"
#include "widgets/blindtestdialog.h"

#include <QFileDialog>
#include <QFileInfo>
#include <QFontMetrics>
#include <QInputDialog>
#include <QLineEdit>
#include <QLineF>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QRectF>

#include <cmath>

namespace
{
void drawArrow(QPainter &painter, const QPointF &from, const QPointF &to, double head = 14.0)
{
    painter.drawLine(from, to);
    const QLineF line(from, to);
    if (line.length() < 1.0)
        return;
    const double angle = std::atan2(line.dy(), line.dx());
    for (const double sign : {-1.0, 1.0})
    {
        const double theta = angle + sign * 2.6;
        painter.drawLine(to, to - QPointF(std::cos(theta) * head, std::sin(theta) * head));
    }
}
} // namespace

void ImageViewer::setAnnotateMode(bool on)
{
    if (d->annotate.mode == on)
        return;
    d->annotate.mode = on;
    if (on)
    {
        ensureAnnotationsForCurrentPath();
        setProfileMode(false); // one drawing tool at a time
    }
    if (!on)
        d->annotate.annotating = false;
    setCursor(on ? Qt::CrossCursor : Qt::OpenHandCursor);
    update();
}

bool ImageViewer::isAnnotateMode() const
{
    return d->annotate.mode;
}

void ImageViewer::addReviewContextActions(QMenu &menu, QAction *&annotate, QAction *&textLabel,
                                          QAction *&exportReview, QAction *&colorChecker,
                                          QAction *&blindTest, QAction *&spectrum,
                                          QAction *&cvBoxes, bool hasView)
{
    annotate = menu.addAction(tr("Annotate (A)"));
    annotate->setCheckable(true);
    annotate->setChecked(d->annotate.mode);
    annotate->setEnabled(hasView);
    textLabel = menu.addAction(tr("Add Text Label (T)"));
    textLabel->setEnabled(hasView);
    exportReview = menu.addAction(tr("Export Review Image…"));
    exportReview->setEnabled(hasView);
    colorChecker = menu.addAction(tr("Color Checker dE00…"));
    colorChecker->setEnabled(hasView);
    blindTest = menu.addAction(tr("A/B Blind Test…"));
    blindTest->setEnabled(hasView);
    spectrum = menu.addAction(tr("FFT Spectrum"));
    spectrum->setCheckable(true);
    spectrum->setChecked(d->tools.spectrumVisible);
    spectrum->setEnabled(hasView);
    cvBoxes = menu.addAction(tr("Load CV Boxes…"));
    cvBoxes->setEnabled(hasView);
}

bool ImageViewer::handleReviewContextAction(QAction *chosen, QAction *annotate, QAction *textLabel,
                                            QAction *exportReview, QAction *colorChecker,
                                            QAction *blindTest, QAction *spectrum, QAction *cvBoxes)
{
    if (chosen == annotate)
    {
        setAnnotateMode(!d->annotate.mode);
        return true;
    }
    if (chosen == textLabel)
    {
        addTextAnnotationAtCursor();
        return true;
    }
    if (chosen == exportReview)
    {
        exportAnnotatedImage();
        return true;
    }
    if (chosen == colorChecker)
    {
        measureColorChecker();
        return true;
    }
    if (chosen == blindTest)
    {
        BlindTestDialog dialog(this);
        QString sourceB;
        const int index = m_fileList.indexOf(m_currentPath);
        if (index >= 0 && index + 1 < m_fileList.size())
            sourceB = m_fileList.at(index + 1);
        dialog.setSources(m_currentPath, sourceB);
        dialog.exec();
        return true;
    }
    if (chosen == spectrum)
    {
        setSpectrumVisible(!d->tools.spectrumVisible);
        return true;
    }
    if (chosen == cvBoxes)
    {
        const QString path = QFileDialog::getOpenFileName(this, tr("Load CV Boxes"), QString(),
                                                          tr("JSON (*.json);;All files (*)"));
        if (!path.isEmpty())
            loadCvBoxes(path);
        return true;
    }
    return false;
}

void ImageViewer::drawAnnotations(QPainter &painter) const
{
    if (m_view.scale <= 0.0)
        return;
    // Markup is stored in image coordinates, so it is transformed by the same
    // view matrix as the photo.
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing, true);
    const auto toScreen = [this](const QPointF &p)
    {
        return QPointF(p.x() * m_view.scale + m_view.offsetX,
                       p.y() * m_view.scale + m_view.offsetY);
    };
    const QVector<mviewer::ui::Annotation> items = d->annotate.store.annotations();
    for (const mviewer::ui::Annotation &a : items)
    {
        painter.setPen(QPen(a.color, 2));
        painter.setBrush(Qt::NoBrush);
        if (a.kind == mviewer::ui::AnnotationKind::Arrow)
        {
            drawArrow(painter, toScreen(a.line.p1()), toScreen(a.line.p2()));
        }
        else
        {
            painter.drawRect(QRectF(toScreen(a.rect.topLeft()), toScreen(a.rect.bottomRight())));
            if (a.kind == mviewer::ui::AnnotationKind::Text && !a.text.isEmpty())
                painter.drawText(toScreen(a.rect.topLeft()), a.text);
        }
    }
    if (d->annotate.mode && d->annotate.annotating)
    {
        painter.setPen(QPen(QColor(255, 200, 40), 2));
        if (d->annotate.arrow)
            drawArrow(painter, d->annotate.start, d->annotate.end);
        else
            painter.drawRect(QRectF(d->annotate.start, d->annotate.end).normalized());
    }
    painter.restore();
    const int count = d->annotate.store.annotations().size();
    if (count > 0)
    {
        const QString badge = tr("%n annotation(s)", "", count);
        const QFontMetrics metrics(painter.font());
        const QSize text = metrics.size(0, badge);
        const QRect box(8, 8, text.width() + 10, text.height() + 6);
        painter.setPen(Qt::NoPen);
        painter.setBrush(QColor(0, 0, 0, 150));
        painter.drawRoundedRect(box, 3, 3);
        painter.setPen(Qt::white);
        painter.drawText(box, Qt::AlignCenter, badge);
    }
}

void ImageViewer::ensureAnnotationsForCurrentPath()
{
    if (d->annotate.store.sourcePath() == m_currentPath)
        return;
    d->annotate.store.setSourcePath(m_currentPath);
    d->annotate.store.load();
    refreshRawInspectBar();
}

void ImageViewer::handleAnnotateMouseEvent(QMouseEvent *event, int phase)
{
    ensureAnnotationsForCurrentPath();
    if (!d->annotate.mode)
        return;
    const QPointF imagePoint((event->pos().x() - m_view.offsetX) / m_view.scale,
                             (event->pos().y() - m_view.offsetY) / m_view.scale);

    if (phase == 0)
    {
        if (!hasDisplayImage() || m_view.scale <= 0.0)
            return;
        // Right button removes the topmost annotation under the cursor.
        if (event->button() == Qt::RightButton)
        {
            const int hit = d->annotate.store.indexAt(imagePoint);
            if (hit >= 0)
            {
                // Single-level undo for a mis-click (Ctrl+Shift+Z restores it).
                d->annotate.lastRemoved = d->annotate.store.annotations().at(hit);
                d->annotate.lastRemovedValid = true;
                d->annotate.store.removeAt(hit);
                d->annotate.store.save();
                update();
            }
            return;
        }
        if (event->button() != Qt::LeftButton)
            return;
        d->annotate.annotating = true;
        d->annotate.start = d->annotate.end = event->pos();
        d->annotate.arrow = event->modifiers().testFlag(Qt::ShiftModifier);
        update();
        return;
    }

    if (phase == 1)
    {
        if (!d->annotate.annotating)
            return;
        d->annotate.end = event->pos();
        update();
        return;
    }

    // phase == 2: release commits the primitive.
    if (!d->annotate.annotating)
        return;
    d->annotate.annotating = false;
    if (event->button() != Qt::LeftButton)
        return;
    const QLineF line(QPointF((d->annotate.start.x() - m_view.offsetX) / m_view.scale,
                              (d->annotate.start.y() - m_view.offsetY) / m_view.scale),
                      imagePoint);
    if (line.length() < 2.0)
        return;

    mviewer::ui::Annotation a;
    if (d->annotate.arrow)
    {
        a.kind = mviewer::ui::AnnotationKind::Arrow;
        a.line = line;
    }
    else
    {
        a.kind = mviewer::ui::AnnotationKind::Rect;
        a.rect = QRectF(line.p1(), line.p2()).normalized();
    }
    d->annotate.store.add(a);
    d->annotate.store.save();
    update();
}

void ImageViewer::exportAnnotatedImage()
{
    ensureAnnotationsForCurrentPath();
    if (m_currentPath.isEmpty())
        return;
    QImage canvas;
    if (m_frame && m_frame->isValid())
        canvas = mvcore::toQImageFast(m_frame->pixels());
    else
        canvas = displayRaster();
    if (canvas.isNull())
    {
        emit statusMessageRequested(tr("Nothing to export: no image is loaded"), 4000);
        return;
    }
    canvas = canvas.convertToFormat(QImage::Format_ARGB32);

    const QVector<mviewer::ui::Annotation> items = d->annotate.store.annotations();
    QPainter p(&canvas);
    p.setRenderHint(QPainter::Antialiasing, true);
    for (const mviewer::ui::Annotation &a : items)
    {
        p.setPen(QPen(a.color, 3));
        p.setBrush(Qt::NoBrush);
        if (a.kind == mviewer::ui::AnnotationKind::Arrow)
        {
            p.drawLine(a.line);
            const double angle = std::atan2(a.line.dy(), a.line.dx());
            const double head = 14.0;
            for (const double sign : {-1.0, 1.0})
            {
                const double theta = angle + sign * 2.6;
                p.drawLine(a.line.p2(),
                           a.line.p2() - QPointF(std::cos(theta) * head, std::sin(theta) * head));
            }
        }
        else if (a.kind == mviewer::ui::AnnotationKind::Rect)
        {
            p.drawRect(a.rect);
        }
        else
        {
            p.drawRect(a.rect);
            if (!a.text.isEmpty())
            {
                // A text annotation's rect is a 1x1 anchor point; drawing through
                // that rect clipped the label to a single pixel, so exported
                // text annotations were invisible.
                if (a.rect.width() <= 1.0 && a.rect.height() <= 1.0)
                    p.drawText(QPointF(a.rect.x(), a.rect.y()), a.text);
                else
                    p.drawText(a.rect.adjusted(4, 4, 0, 0), Qt::TextSingleLine, a.text);
            }
        }
    }
    p.end();

    const QFileInfo info(m_currentPath);
    const QString destination = info.absolutePath() + QLatin1Char('/') + info.completeBaseName() +
                                QStringLiteral("-review.png");
    if (!canvas.save(destination, "PNG"))
    {
        emit statusMessageRequested(
            tr("Could not write the review image") + QStringLiteral(": ") + destination, 5000);
        return;
    }
    if (!d->annotate.store.save())
    {
        emit statusMessageRequested(tr("Review image saved, but the annotation sidecar was not"),
                                    5000);
        return;
    }
    emit statusMessageRequested(
        tr("Review image: %1 (%2 annotations)").arg(destination).arg(items.size()), 5000);
}

void ImageViewer::restoreRemovedAnnotation()
{
    if (!d->annotate.lastRemovedValid)
        return;
    ensureAnnotationsForCurrentPath();
    d->annotate.store.add(d->annotate.lastRemoved);
    d->annotate.store.save();
    d->annotate.lastRemovedValid = false;
    update();
    emit statusMessageRequested(tr("Annotation restored"), 2500);
}

void ImageViewer::addTextAnnotationAtCursor()
{
    ensureAnnotationsForCurrentPath();
    if (!d->annotate.mode || !hasDisplayImage() || m_view.scale <= 0.0)
        return;
    int ix = m_lastHoverX;
    int iy = m_lastHoverY;
    if (ix < 0 || iy < 0)
    {
        ix = displaySize().width() / 2;
        iy = displaySize().height() / 2;
    }
    bool ok = false;
    const QString text =
        QInputDialog::getText(this, tr("Annotation"), tr("Label text"), QLineEdit::Normal, {}, &ok);
    if (!ok || text.trimmed().isEmpty())
        return;
    mviewer::ui::Annotation a;
    a.kind = mviewer::ui::AnnotationKind::Text;
    a.text = text.trimmed();
    a.rect = QRectF(ix, iy, 1, 1);
    d->annotate.store.add(a);
    d->annotate.store.save();
    update();
}
