#pragma once

#include <QImage>
#include <QPointer>
#include <QString>

#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>

class QLabel;

namespace mviewer::ui
{

// Runs a decode on a worker thread and shows the result in a QLabel. A new
// request cancels the previous one by generation; the QLabel is only touched
// on the GUI thread.
class ParamsPreview
{
  public:
    void attach(QLabel *label);
    void request(std::function<QImage()> work);
    void setPlaceholder(const QString &text);

  private:
    QPointer<QLabel> m_label;
    std::shared_ptr<std::atomic<std::uint64_t>> m_generation;
};

} // namespace mviewer::ui
