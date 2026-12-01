#pragma once

// Subjective A/B blind test (report feature 8).
//
// Two images are compared without the observer knowing which is which: the
// order is shuffled from a recorded seed, only one image is visible at a time,
// and the identity is revealed only after both MOS scores are in. The result
// (seed, per-side score, which side was A) is exported so the session is
// reproducible.

#include "core/async/AsyncLifetimeToken.h"
#include "core/image/ImageLoadingFacade.h"

#include <QDialog>
#include <QImage>
#include <QString>

#include <memory>

class QComboBox;
class QLabel;
class QPushButton;
class QSlider;
class RawImageView;

class BlindTestDialog : public QDialog
{
    Q_OBJECT

  public:
    explicit BlindTestDialog(QWidget *parent = nullptr);
    ~BlindTestDialog() override;

    /// Test hook: set both sources without a file dialog.
    void setSources(const QString &a, const QString &b);

    /// True when the reveal is showing (identities no longer hidden).
    bool revealed() const;

    /// Currently resolved source paths (after combo edits).
    QString sourceA() const
    {
        return m_sourceA;
    }
    QString sourceB() const
    {
        return m_sourceB;
    }

  private slots:
    void chooseSourceA();
    void chooseSourceB();
    void toggleSide();
    void finish();

  private:
    struct CachedFrame
    {
        QString path;
        QImage image;
        QSize sourceSize;
        bool failed = false;
        quint64 generation = 0;
    };

    void applyRandomization();
    void refreshView();
    void exportResults();
    void onPathAEdited(const QString &text);
    void onPathBEdited(const QString &text);
    bool setSourcePath(QString &target, CachedFrame &cache, const QString &text, bool reroll);
    void requestDecode(CachedFrame &cache, const QString &path);
    void applyDecodedFrame(CachedFrame &cache, quint64 generation,
                           const mviewer::core::ImageLoadResult &result);
    QString currentVisiblePath() const;
    void showCached(const CachedFrame &cache, bool preserveView);

    QComboBox *m_pathA = nullptr;
    QComboBox *m_pathB = nullptr;
    RawImageView *m_view = nullptr;
    QLabel *m_sideLabel = nullptr;
    QSlider *m_mos = nullptr;
    QLabel *m_mosValue = nullptr;
    QPushButton *m_toggle = nullptr;
    QPushButton *m_finish = nullptr;

    QString m_sourceA;
    QString m_sourceB;
    CachedFrame m_cacheA;
    CachedFrame m_cacheB;
    std::shared_ptr<mviewer::core::AsyncLifetimeToken> m_lifetime;
    quint64 m_decodeGeneration = 0;
    // Side 0/1 as presented to the observer; the mapping to A/B is hidden.
    int m_firstSide = 0;
    int m_secondSide = 1;
    int m_currentSide = 0;
    int m_score[2] = {0, 0};
    unsigned int m_seed = 0;
    bool m_done = false;
    bool m_hadView = false;
};
