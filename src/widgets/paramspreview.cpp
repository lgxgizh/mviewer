#include "widgets/paramspreview.h"

#include "core/MainThreadDispatcher.h"
#include "core/scheduler/TaskScheduler.h"

#include <QCoreApplication>
#include <QLabel>
#include <QPixmap>

#include <atomic>

namespace mviewer::ui
{

void ParamsPreview::attach(QLabel *label)
{
    m_label = label;
    if (!m_generation)
        m_generation = std::make_shared<std::atomic<std::uint64_t>>(0);
    if (label)
    {
        label->setAlignment(Qt::AlignCenter);
        label->setMinimumSize(160, 120);
        label->setMaximumHeight(180);
        label->setScaledContents(false);
    }
}

void ParamsPreview::setPlaceholder(const QString &text)
{
    if (!m_label)
        return;
    m_label->setPixmap(QPixmap());
    m_label->setText(text);
}

void ParamsPreview::request(std::function<QImage()> work)
{
    if (!m_label || !work)
        return;
    if (!m_generation)
        m_generation = std::make_shared<std::atomic<std::uint64_t>>(0);
    const std::uint64_t generation = ++(*m_generation);
    setPlaceholder(QCoreApplication::translate("ParamsPreview", "Updating preview…"));
    const QPointer<QLabel> label = m_label;
    const auto gen = m_generation;
    TaskScheduler::instance().submit(
        TaskScheduler::Priority::Background,
        [work = std::move(work), label, gen, generation](const TaskScheduler::TaskContext &)
        {
            QImage image;
            if (gen->load() == generation)
                image = work();
            mvcore::postToMainThread(
                [label, gen, generation, image]()
                {
                    if (!label || gen->load() != generation)
                        return;
                    if (image.isNull())
                    {
                        label->setPixmap(QPixmap());
                        label->setText(
                            QCoreApplication::translate("ParamsPreview", "Preview unavailable"));
                        return;
                    }
                    label->setText(QString());
                    label->setPixmap(QPixmap::fromImage(image).scaled(
                        label->size(), Qt::KeepAspectRatio, Qt::FastTransformation));
                });
        });
}

} // namespace mviewer::ui
