#include "widgets/pythonscriptdialog.h"

#include "application/PythonScriptRunner.h"

#include <QComboBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QJsonObject>
#include <QLabel>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSettings>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>

namespace
{
const char *kProtocol = QT_TRANSLATE_NOOP(
    "PythonScriptDialog",
    "Protocol (no shell, no in-process import):\n"
    "  the runner calls   <interpreter> <script> <request.json> <response.json>\n"
    "  request  = {\"image\": \"<absolute path>\", \"args\": {…}}\n"
    "  response = {\"ok\": true, \"message\": \"...\", \"boxes\": [[x, y, w, h, \"label\"], …]}\n"
    "           or {\"ok\": false, \"message\": \"why\"}\n"
    "The script has 30 seconds and inherits a cleaned environment.");

constexpr int kMaxRecent = 12;
const char *kRecentKey = "pythonScript/recent";
} // namespace

PythonScriptDialog::PythonScriptDialog(QWidget *parent) : QDialog(parent)
{
    setWindowTitle(tr("Run Python Script"));
    resize(640, 480);
    auto *layout = new QVBoxLayout(this);

    auto *form = new QFormLayout();
    m_scripts = new QComboBox(this);
    m_scripts->setEditable(true);
    m_scripts->setMinimumWidth(320);
    form->addRow(tr("Script"), m_scripts);

    m_imageLabel = new QLabel(this);
    form->addRow(tr("Image"), m_imageLabel);

    auto *choose = new QPushButton(tr("Browse…"), this);
    form->addRow(QString(), choose);
    layout->addLayout(form);

    m_protocol = new QLabel(tr(kProtocol), this);
    m_protocol->setObjectName(QStringLiteral("pythonScriptProtocol"));
    m_protocol->setWordWrap(true);
    m_protocol->setTextInteractionFlags(Qt::TextSelectableByMouse);
    QFont protoFont = m_protocol->font();
    protoFont.setPointSizeF(std::max(8.0, protoFont.pointSizeF() - 1.0));
    m_protocol->setFont(protoFont);
    layout->addWidget(m_protocol);

    m_output = new QPlainTextEdit(this);
    m_output->setReadOnly(true);
    {
        QFont mono = m_output->font();
        mono.setFamilies({QStringLiteral("JetBrains Mono"), QStringLiteral("Cascadia Mono"),
                          QStringLiteral("Consolas"), QStringLiteral("Courier New")});
        m_output->setFont(mono);
    }
    layout->addWidget(m_output, 1);

    auto *buttons = new QHBoxLayout();
    m_applyBoxes = new QPushButton(tr("Apply boxes to viewer"), this);
    m_applyBoxes->setEnabled(false);
    m_cancel = new QPushButton(tr("Cancel"), this);
    m_cancel->setEnabled(false);
    m_run = new QPushButton(tr("Run"), this);
    m_run->setProperty("primary", true);
    buttons->addWidget(m_applyBoxes);
    buttons->addStretch(1);
    buttons->addWidget(m_cancel);
    buttons->addWidget(m_run);
    layout->addLayout(buttons);

    connect(choose, &QPushButton::clicked, this, &PythonScriptDialog::chooseScript);
    connect(m_run, &QPushButton::clicked, this, &PythonScriptDialog::runScript);
    connect(m_cancel, &QPushButton::clicked, this, &PythonScriptDialog::cancelScript);
    connect(m_applyBoxes, &QPushButton::clicked, this, &PythonScriptDialog::applyLastBoxes);
    connect(m_scripts, &QComboBox::currentTextChanged, this,
            [this](const QString &) { refreshRunState(); });
    connect(m_scripts, &QComboBox::editTextChanged, this,
            [this](const QString &) { refreshRunState(); });

    loadRecentScripts();
    appendResult(
        tr("Interpreter: %1")
            .arg(mviewer::application::PythonScriptRunner::instance().detectInterpreter().isEmpty()
                     ? tr("not found — set MVIEWER_PYTHON")
                     : mviewer::application::PythonScriptRunner::instance().detectInterpreter()));
    refreshRunState();
}

void PythonScriptDialog::setImagePath(const QString &path)
{
    m_imagePath = path;
    m_imageLabel->setText(path.isEmpty() ? tr("(no image)") : QFileInfo(path).fileName());
    refreshRunState();
}

QString PythonScriptDialog::imagePath() const
{
    return m_imagePath;
}

void PythonScriptDialog::refreshRunState()
{
    const bool scriptOk =
        mviewer::application::PythonScriptRunner::isScriptPath(m_scripts->currentText());
    m_run->setEnabled(!m_running && !m_imagePath.isEmpty() && scriptOk);
    m_cancel->setEnabled(m_running);
    m_applyBoxes->setEnabled(!m_lastBoxes.isEmpty());
}

void PythonScriptDialog::chooseScript()
{
    const QString path =
        QFileDialog::getOpenFileName(this, tr("Choose a Python script"), m_scripts->currentText(),
                                     tr("Python (*.py);;All files (*)"));
    if (path.isEmpty())
        return;
    rememberScript(path);
    m_scripts->setCurrentText(path);
    refreshRunState();
}

void PythonScriptDialog::appendResult(const QString &text)
{
    m_output->appendPlainText(text);
}

void PythonScriptDialog::rememberScript(const QString &path)
{
    if (!mviewer::application::PythonScriptRunner::isScriptPath(path))
        return;
    m_scriptsList.removeAll(path);
    m_scriptsList.prepend(path);
    while (m_scriptsList.size() > kMaxRecent)
        m_scriptsList.removeLast();
    const QSignalBlocker blocker(m_scripts);
    m_scripts->clear();
    m_scripts->addItems(m_scriptsList);
    m_scripts->setCurrentText(path);
    saveRecentScripts();
}

void PythonScriptDialog::loadRecentScripts()
{
    QSettings settings;
    m_scriptsList = settings.value(QLatin1String(kRecentKey)).toStringList();
    m_scriptsList.erase(
        std::remove_if(m_scriptsList.begin(), m_scriptsList.end(), [](const QString &path)
                       { return !mviewer::application::PythonScriptRunner::isScriptPath(path); }),
        m_scriptsList.end());
    const QSignalBlocker blocker(m_scripts);
    m_scripts->clear();
    m_scripts->addItems(m_scriptsList);
}

void PythonScriptDialog::saveRecentScripts() const
{
    QSettings settings;
    settings.setValue(QLatin1String(kRecentKey), m_scriptsList);
}

void PythonScriptDialog::cancelScript()
{
    if (!m_running)
        return;
    mviewer::application::PythonScriptRunner::instance().cancelCurrent();
    appendResult(tr("Cancelling…"));
}

void PythonScriptDialog::applyLastBoxes()
{
    if (m_lastBoxes.isEmpty())
        return;
    emit applyBoxesRequested(m_lastBoxes);
}

void PythonScriptDialog::runScript()
{
    const QString script = m_scripts->currentText();
    if (!mviewer::application::PythonScriptRunner::isScriptPath(script))
    {
        appendResult(tr("Choose a .py script first."));
        return;
    }
    rememberScript(script);
    QJsonObject request;
    request.insert(QStringLiteral("image"), m_imagePath);
    request.insert(QStringLiteral("args"), QJsonObject());

    appendResult(tr("Running %1 on %2…")
                     .arg(QFileInfo(script).fileName(), QFileInfo(m_imagePath).fileName()));
    m_running = true;
    m_lastBoxes.clear();
    refreshRunState();
    mviewer::application::PythonScriptRunner::instance().runAsync(
        script, request, this,
        [this](const mviewer::application::PythonScriptResult &result, const QString &error)
        {
            m_running = false;
            refreshRunState();
            if (!error.isEmpty())
            {
                appendResult(error == QLatin1String("cancelled") ? tr("Cancelled.")
                                                                 : tr("Failed: %1").arg(error));
                return;
            }
            appendResult(result.ok ? tr("ok: %1").arg(result.message)
                                   : tr("script reported failure: %1").arg(result.message));
            m_lastBoxes = result.boxes;
            for (const QString &box : result.boxes)
                appendResult(tr("  box %1").arg(box));
            refreshRunState();
        });
}
