// Included by test_split_browse_acceptance.cpp (inside its anonymous
// namespace): split-browse selection, folder tree, active-pane commands,
// the right address bar, and shared filters across open browse columns.

bool titleShowsFolder(QLabel *title, const QString &name)
{
    if (!title || name.isEmpty())
        return false;
    if (title->text() == name)
        return true;
    return title->toolTip().section(QLatin1Char('\n'), 0, 0) == name;
}

void pumpUi(int turns)
{
    for (int i = 0; i < turns; ++i)
    {
        QApplication::processEvents();
        QThread::msleep(25);
    }
}

// Regression: left navigation, the folder tree, active-pane commands, the
// right address bar, and filters stay on the pane they belong to.
void testSplitBrowseState(const QString &leftDir, const QString &rightDir, const QString &thirdDir)
{
    std::cout << "--- TC-SB-19: split browse pane state ---" << std::endl;
    MainWindow mw;
    mw.resize(1280, 800);
    mw.show();
    QApplication::processEvents();

    mw.openExternalTargets({leftDir});
    ThumbnailPanel *left = mw.findChild<ThumbnailPanel *>(QStringLiteral("thumbnailPanel"));
    EXPECT(waitUntil(
               [&]()
               {
                   return left && sameDirPath(left->currentDir(), leftDir) &&
                          left->pathList().size() >= 2;
               },
               200),
           "left pane listed its folder");
    if (!left)
        return;
    // An earlier case saved a split session; let its deferred restore run,
    // then start from a single pane so the split below really mirrors.
    pumpUi(10);
    if (mw.isSplitBrowseEnabled())
        mw.toggleSplitBrowse(false);

    auto *search = mw.findChild<QLineEdit *>(QStringLiteral("searchEdit"));
    EXPECT(search != nullptr, "search field exists");
    if (search)
        search->setText(QStringLiteral("_a"));
    EXPECT(waitUntil([&]() { return left->pathList().size() == 1; }, 200),
           "filename search filters the single pane");

    mw.toggleSplitBrowse(true);
    ThumbnailPanel *right = mw.secondaryThumbnailPanel();
    EXPECT(right != nullptr, "right pane exists");
    if (!right)
        return;
    EXPECT(waitUntil([&]() { return sameDirPath(right->currentDir(), leftDir); }, 200),
           "opening split mirrors the left folder");
    if (search)
        search->clear();
    mw.openRightDirectory(rightDir);
    EXPECT(waitUntil(
               [&]()
               {
                   return sameDirPath(right->currentDir(), rightDir) &&
                          right->pathList().size() >= 2 && left->pathList().size() >= 2;
               },
               200),
           "right pane lists its own folder after the search is cleared");

    auto *pathEdit = mw.findChild<QLineEdit *>(QStringLiteral("secondaryPathEdit"));
    EXPECT(pathEdit != nullptr, "right address bar exists");
    if (!pathEdit || right->pathList().isEmpty())
        return;

    const QString rightBefore = right->currentDir();
    const QString rightFile = right->pathList().value(0);
    // Record every status message: a background load finishing during the
    // event pump can replace the message before it is read (ASan nightly).
    bool sawBadPathMessage = false;
    QMetaObject::Connection statusWatch;
    if (mw.statusBar())
        statusWatch = QObject::connect(
            mw.statusBar(), &QStatusBar::messageChanged, &mw, [&](const QString &message)
            { sawBadPathMessage |= message.contains(QStringLiteral("Path does not exist")); });
    pathEdit->setText(QStringLiteral("Z:/no/such/folder"));
    QMetaObject::invokeMethod(pathEdit, "returnPressed");
    QApplication::processEvents();
    QObject::disconnect(statusWatch);
    EXPECT(sameDirPath(right->currentDir(), rightBefore), "a bad path does not change the folder");
    EXPECT(QDir::cleanPath(QDir::fromNativeSeparators(pathEdit->text())) ==
               QDir::cleanPath(rightBefore),
           "a bad path restores the address bar");
    EXPECT(sawBadPathMessage, "a bad path reports a status message");

    pathEdit->setText(rightFile);
    QMetaObject::invokeMethod(pathEdit, "returnPressed");
    QApplication::processEvents();
    EXPECT(sameDirPath(right->currentDir(), rightBefore),
           "a file path is not opened as a directory");

    pathEdit->setText(leftDir);
    QMetaObject::invokeMethod(pathEdit, "returnPressed");
    EXPECT(waitUntil([&]() { return sameDirPath(right->currentDir(), leftDir); }, 160),
           "a real directory from the right address bar opens");
    mw.openRightDirectory(rightDir);
    EXPECT(
        waitUntil(
            [&]()
            { return sameDirPath(right->currentDir(), rightDir) && right->pathList().size() >= 2; },
            200),
        "right pane restored to its folder");

    // Empty models publish selection onto the active pane. Stay on the left
    // so a filter does not wipe the right pane's slot.
    mw.setActiveBrowsePane(SelectionModel::PaneSlot::Primary);
    auto *camera = mw.findChild<QLineEdit *>(QStringLiteral("cameraFilterEdit"));
    EXPECT(camera != nullptr, "camera filter exists");
    if (camera)
    {
        camera->setText(QStringLiteral("__no_such_camera__"));
        EXPECT(waitUntil(
                   [&]() { return left->pathList().isEmpty() && right->pathList().isEmpty(); },
                   200),
               "camera filter applies to both galleries");
        camera->clear();
        EXPECT(waitUntil([&]()
                         { return left->pathList().size() >= 2 && right->pathList().size() >= 2; },
                         200),
               "clearing the camera filter restores both panes");
    }

    mw.setActiveBrowsePane(SelectionModel::PaneSlot::Secondary);
    const QString rightPick = right->pathList().value(0);
    right->selectPath(rightPick);
    QApplication::processEvents();
    SelectionModel *sel = mw.selectionModel();
    EXPECT(sel != nullptr, "selection model exists");
    if (!sel)
        return;
    const QStringList secondaryBefore = sel->paneSelection(SelectionModel::PaneSlot::Secondary);
    mw.openExternalTargets({thirdDir});
    EXPECT(sel->paneSelection(SelectionModel::PaneSlot::Secondary) == secondaryBefore,
           "changing the left folder keeps the right selection");
    EXPECT(waitUntil(
               [&]()
               {
                   const QString primary = sel->paneCurrentImage(SelectionModel::PaneSlot::Primary);
                   return sameDirPath(left->currentDir(), thirdDir) && !primary.isEmpty() &&
                          left->pathList().contains(primary) &&
                          DirectoryTree::equivalentPath(QFileInfo(primary).absolutePath(),
                                                        left->currentDir());
               },
               200),
           "auto-select after a left load targets the left pane");
    EXPECT(sel->paneSelection(SelectionModel::PaneSlot::Secondary) == secondaryBefore,
           "the right selection stays after the left scan");
    EXPECT(mw.activeBrowsePane() == SelectionModel::PaneSlot::Secondary,
           "the active pane stays on the right");

    auto *tree = mw.findChild<DirectoryTree *>();
    // This checks eventual highlight identity, not a 200 ms latency budget.
    // Navigation is deferred behind gallery readiness and can use the 1500 ms
    // fallback plus model retries. Use the harness's default bounded wait.
    EXPECT(waitUntil(
               [&]()
               {
                   return tree &&
                          DirectoryTree::equivalentPath(tree->currentPath(), left->currentDir());
               }),
           "folder tree matches the left gallery");
    QString otherRight = right->pathList().value(0);
    if (sel->currentImage() == otherRight)
        otherRight = right->pathList().value(1);
    if (!otherRight.isEmpty())
        right->selectPath(otherRight);
    pumpUi(40);
    EXPECT(tree && DirectoryTree::equivalentPath(tree->currentPath(), left->currentDir()) &&
               !DirectoryTree::equivalentPath(tree->currentPath(), right->currentDir()),
           "a right-pane image does not retarget the folder tree");

    auto *title = mw.findChild<QLabel *>(QStringLiteral("folderTitleLabel"));
    const QString rightName = QFileInfo(right->currentDir()).fileName();
    const QString leftName = QFileInfo(left->currentDir()).fileName();
    EXPECT(titleShowsFolder(title, rightName), "toolbar title follows the active right pane");
    mw.setActiveBrowsePane(SelectionModel::PaneSlot::Primary);
    EXPECT(titleShowsFolder(title, leftName), "toolbar title follows the active left pane");
    mw.setActiveBrowsePane(SelectionModel::PaneSlot::Secondary);
    EXPECT(titleShowsFolder(title, rightName), "toolbar title returns to the right pane");

    auto *focusPath = mw.findChild<QAction *>(QStringLiteral("focusPathAction"));
    auto *leftPath = mw.findChild<QLineEdit *>(QStringLiteral("pathEdit"));
    EXPECT(focusPath && leftPath, "address bars and the Alt+D action exist");
    auto fullySelected = [](const QLineEdit *edit)
    { return edit && !edit->text().isEmpty() && edit->selectedText() == edit->text(); };
    if (pathEdit)
        pathEdit->deselect();
    if (leftPath)
        leftPath->deselect();
    if (focusPath)
        focusPath->trigger();
    EXPECT(fullySelected(pathEdit) && leftPath && !leftPath->hasSelectedText(),
           "Alt+D selects the right address bar");
    mw.setActiveBrowsePane(SelectionModel::PaneSlot::Primary);
    if (pathEdit)
        pathEdit->deselect();
    if (leftPath)
        leftPath->deselect();
    if (focusPath)
        focusPath->trigger();
    EXPECT(fullySelected(leftPath) && pathEdit && !pathEdit->hasSelectedText(),
           "Alt+D selects the left address bar");

    mw.setActiveBrowsePane(SelectionModel::PaneSlot::Secondary);
    pathEdit->setFocus(Qt::OtherFocusReason);
    // The address bar selects all on a deferred timer after focus-in; let it
    // run before clearing the selection under test.
    pumpUi(3);
    pathEdit->setText(QDir::toNativeSeparators(right->currentDir()));
    pathEdit->setCursorPosition(1);
    pathEdit->deselect();
    QKeyEvent ctrlF(QEvent::KeyPress, Qt::Key_F, Qt::ControlModifier);
    QApplication::sendEvent(pathEdit, &ctrlF);
    QApplication::processEvents();
    EXPECT(!pathEdit->hasSelectedText() && QApplication::focusWidget() != leftPath,
           "Ctrl+F does not steal a focused right-pane line edit");

    if (search)
        search->setText(QStringLiteral("_a"));
    EXPECT(waitUntil([&]() { return left->pathList().size() == 1; }, 200),
           "filename search filters the left gallery while split is open");
    EXPECT(waitUntil([&]() { return right->pathList().size() == 1; }, 200),
           "filename search filters the right gallery while split is open");
    auto *refresh = mw.findChild<QAction *>(QStringLiteral("refreshDirectoryAction"));
    EXPECT(refresh && refresh->isEnabled(), "refresh is enabled for the active right folder");
    if (refresh)
        refresh->trigger();
    EXPECT(waitUntil([&]() { return right->pathList().size() == 1; }, 200),
           "refresh of the right pane keeps the active filename filter");
    pumpUi(40);
    EXPECT(sameDirPath(right->currentDir(), rightDir), "refresh keeps the right folder");
    if (search)
        search->clear();
    EXPECT(waitUntil([&]()
                     { return left->pathList().size() >= 2 && right->pathList().size() >= 2; },
                     200),
           "clearing filename search restores both panes");
}
