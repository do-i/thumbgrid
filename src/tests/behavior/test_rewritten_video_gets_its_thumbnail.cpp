#include "support/thumbgrid_test_support.h"

#include <QDir>
#include <QFile>
#include <QHash>
#include <QLabel>
#include <QProgressBar>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <cstdio>
#include <filesystem>

#include "core.h"
#include "components/directorymodel.h"
#include "components/directorypresenter.h"
#include "components/thumbnailer/thumbnailer.h"
#include "gui/folderview/foldergridview.h"
#include "gui/idirectoryview.h"

// A video that is still being written when the grid first asks for its
// thumbnail fails to grab a frame. When the write finishes, the folder watcher
// asks again with force: that request must not be swallowed by the frame grab
// still running on the unfinished file, or the video keeps no thumbnail.
class RewrittenVideoGetsItsThumbnailTest : public QObject {
    Q_OBJECT
private slots:
    void init() { settings->setUseThumbnailCache(false); }
    void forcedRequestDuringARunningGrabIsRedone();
    void changedFileDoesNotCancelTheOtherThumbnails();
    void severalRewrittenVideosAllGetTheirThumbnails();
    void videoReplacedByAMoveFromAnotherFolderIsReloaded();
    void listedVideoRenamedOverARunningGrab();
    void offscreenReplacementWithPreservedTimestamp_data();
    void offscreenReplacementWithPreservedTimestamp();
    void videoGetsItsThumbnailAfterTheCacheFolderWasDeleted();
    void scrollingAwayDoesNotForgetARewrittenVideo();
    void rewrittenOffscreenVideoIsRedoneWithoutANewRequest();
    void memoryCacheNeverPairsAnOldFrameWithTheNewFile();
    void onlyCellsNearTheViewportReloadAtOnce();
    void folderFooterTracksSlowThumbnailsIncludingFailures();
};

// Minimal grid: records which cells ended up with a picture.
class FakeGrid : public QObject, public IDirectoryView {
    Q_OBJECT
    Q_INTERFACES(IDirectoryView)
public:
    QHash<int, bool> hasFrame;
    int reloads = 0;
    bool cellsOffscreen = false; // like the real grid, off-screen cells do not ask at once

    void populate(int) override {}
    void setThumbnail(int pos, std::shared_ptr<Thumbnail> thumb) override {
        hasFrame[pos] = thumb && thumb->pixmap() && !thumb->pixmap()->isNull();
    }
    void select(QList<int>) override {}
    void select(int) override {}
    void focusOn(int) override {}
    void focusOnSelection() override {}
    QList<int> selection() override { return {}; }
    void setDirectoryPath(QString) override {}
    void insertItem(int) override {}
    void removeItem(int) override {}
    void reloadItem(int index) override; // same request as ThumbnailView::reloadItem
    void setDragHover(int) override {}

    int framesShown() const { return static_cast<int>(hasFrame.values().count(true)); }

signals:
    void itemActivated(int) override;
    void thumbnailsRequested(QList<int>, int, bool, bool) override;
    void draggedOut() override;
    void draggedOver(int) override;
    void droppedInto(const QMimeData*, QObject*, int) override;
    void selectionChanged();
};

namespace {
    const int thumbSize = 200;

    bool writeText(const QString &path, const QByteArray &text) {
        QFile f(path);
        return f.open(QIODevice::WriteOnly | QIODevice::Truncate) && f.write(text) == text.size();
    }

    // Stand-in for the mpv binary: slow enough to still be running when the
    // file changes, and only produces a frame once the file is "complete". Logs a
    // line to <path>.log once it has read the source, so tests need not guess.
    bool writeFakeMpv(const QString &path, const QString &framePng) {
        const QByteArray script =
            "#!/bin/sh\n"
            "out=''; src=''\n"
            "for a in \"$@\"; do case \"$a\" in --o=*) out=\"${a#--o=}\";; esac; src=\"$a\"; done\n"
            "grep -q complete \"$src\"; ok=$?\n" // reads the file as it is now, like mpv opening it
            "echo started >> '" + path.toUtf8() + ".log'\n"
            "sleep 1\n"
            "[ $ok -eq 0 ] || exit 1\n"
            "cp '" + framePng.toUtf8() + "' \"$out\"\n";
        if(!writeText(path, script))
            return false;
        return QFile::setPermissions(path, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
    }
}

namespace {
    int grabsStarted(const QString &fakeMpv) {
        QFile log(fakeMpv + ".log");
        return log.open(QIODevice::ReadOnly) ? static_cast<int>(log.readAll().count('\n')) : 0;
    }
}

void FakeGrid::reloadItem(int index) {
    reloads++;
    hasFrame.remove(index);
    if(cellsOffscreen)
        return;
    emit thumbnailsRequested({index}, thumbSize, false, true);
}

namespace {
    // A folder of clips shown through the real model and presenter.
    struct GridFixture {
        QTemporaryDir dir;
        QTemporaryDir tools;
        std::shared_ptr<DirectoryModel> model = std::make_shared<DirectoryModel>();
        std::shared_ptr<FakeGrid> grid = std::make_shared<FakeGrid>();
        DirectoryPresenter presenter;
        QList<int> all;

        int grabs() const { return grabsStarted(tools.filePath("fake-mpv")); }
        QString clip(int i) const { return dir.filePath(QString("clip%1.mp4").arg(i, 2, 10, QChar('0'))); }

        bool open(int count, const QByteArray &content, const QByteArray &second = {}) {
            const QString frame = tools.filePath("frame-source.png");
            const QString fakeMpv = tools.filePath("fake-mpv");
            if(!tgtest::writeImage(frame, Qt::magenta) || !writeFakeMpv(fakeMpv, frame))
                return false;
            settings->setMpvBinary(fakeMpv);
            settings->setVideoPlayback(true);
            settings->setUseThumbnailCache(false);
            for(int i = 0; i < count; i++) {
                if(!writeText(clip(i), i == 1 && !second.isEmpty() ? second : content))
                    return false;
                all << i;
            }
            presenter.setShowDirs(false);
            presenter.setView(grid);
            if(!model->setDirectory(dir.path()))
                return false;
            presenter.setModel(model);
            return model->fileCount() == count;
        }
    };
}

// The grid does not ask again for cells it already requested, so a reload of
// one changed file must leave the queued thumbnails of all others alone.
void RewrittenVideoGetsItsThumbnailTest::changedFileDoesNotCancelTheOtherThumbnails() {
    GridFixture f;
    const int count = settings->thumbnailerThreadCount() * 2 + 2; // more than can run at once
    QVERIFY(f.open(count, "complete"));
    emit f.grid->thumbnailsRequested(f.all, thumbSize, false, false);
    QTRY_VERIFY(f.grabs() > 0);
    f.presenter.onFileModified(f.clip(0));
    QTRY_COMPARE_WITH_TIMEOUT(f.grid->framesShown(), count, 20000);
}

void RewrittenVideoGetsItsThumbnailTest::severalRewrittenVideosAllGetTheirThumbnails() {
    GridFixture f;
    QVERIFY(f.open(2, "partial"));
    emit f.grid->thumbnailsRequested(f.all, thumbSize, false, false);
    QTRY_COMPARE(f.grabs(), 2); // both are now running on unfinished files
    for(int i : f.all)
        QVERIFY(writeText(f.clip(i), "complete")); // the folder watcher reports these
    QTRY_COMPARE_WITH_TIMEOUT(f.grid->framesShown(), 2, 10000);
}

// Moving a file over a listed one arrives from the watcher as "created".
void RewrittenVideoGetsItsThumbnailTest::videoReplacedByAMoveFromAnotherFolderIsReloaded() {
    GridFixture f;
    QVERIFY(f.open(1, "partial"));
    emit f.grid->thumbnailsRequested(f.all, thumbSize, false, false);
    QTRY_VERIFY_WITH_TIMEOUT(f.grid->hasFrame.contains(0), 5000);
    QCOMPARE(f.grid->framesShown(), 0);
    const QString finished = f.tools.filePath("finished.mp4");
    QVERIFY(writeText(finished, "complete"));
    QCOMPARE(::rename(QFile::encodeName(finished).constData(), QFile::encodeName(f.clip(0)).constData()), 0);
    QTRY_COMPARE_WITH_TIMEOUT(f.grid->framesShown(), 1, 10000);
}

// A move between two listed clips is a rename on Linux. The newly inserted
// cell asks normally while the failed grab for its old contents is still running.
void RewrittenVideoGetsItsThumbnailTest::listedVideoRenamedOverARunningGrab() {
    GridFixture f;
    QVERIFY(f.open(2, "partial", "complete"));
    const int target = f.model->indexOfFile(f.clip(0));
    emit f.grid->thumbnailsRequested({target}, thumbSize, false, false);
    QTRY_COMPARE(f.grabs(), 1);
    QCOMPARE(::rename(QFile::encodeName(f.clip(1)).constData(), QFile::encodeName(f.clip(0)).constData()), 0);
    QTRY_COMPARE(f.model->fileCount(), 1);
    emit f.grid->thumbnailsRequested({0}, thumbSize, false, false);
    QTRY_VERIFY(f.grid->hasFrame.contains(0));
    QVERIFY(f.grid->hasFrame.value(0));
    QCOMPARE(f.grabs(), 2);
}

void RewrittenVideoGetsItsThumbnailTest::offscreenReplacementWithPreservedTimestamp_data() {
    QTest::addColumn<bool>("sameSize");
    QTest::newRow("different size") << false;
    QTest::newRow("same size") << true;
}

void RewrittenVideoGetsItsThumbnailTest::offscreenReplacementWithPreservedTimestamp() {
    QFETCH(bool, sameSize);
    GridFixture f;
    QVERIFY(f.open(1, "complete A"));
    settings->setUseThumbnailCache(true);
    settings->sendChangeNotification();
    const QString path = f.clip(0);
    const auto originalTime = std::filesystem::last_write_time(path.toStdString());
    // Small enough to persist the result as well as keep it in memory.
    emit f.grid->thumbnailsRequested({0}, 16, false, false);
    QTRY_VERIFY(f.grid->hasFrame.value(0));
    QCOMPARE(f.grabs(), 1);

    f.grid->cellsOffscreen = true;
    const QString replacement = f.tools.filePath("replacement.mp4");
    QVERIFY(writeText(replacement, sameSize ? "complete B" : "complete longer"));
    std::filesystem::last_write_time(replacement.toStdString(), originalTime);
    QCOMPARE(::rename(QFile::encodeName(replacement).constData(), QFile::encodeName(path).constData()), 0);
    QCOMPARE(std::filesystem::last_write_time(path.toStdString()), originalTime);
    QTRY_COMPARE(f.grid->reloads, 1);
    QCOMPARE(f.grabs(), 1); // still off screen
    emit f.grid->thumbnailsRequested({0}, 16, false, false);
    QTRY_VERIFY(f.grid->hasFrame.value(0));
    QCOMPARE(f.grabs(), 2); // neither cache could answer with the previous frame

    // A fresh thumbnailer should reuse the replacement's disk entry.
    Thumbnailer fresh;
    QSignalSpy ready(&fresh, &Thumbnailer::thumbnailReady);
    fresh.getThumbnailAsync(path, 16, false, false);
    QTRY_COMPARE(ready.count(), 1);
    QCOMPARE(f.grabs(), 2);
}

// Cache cleaners remove ~/.cache/<app> while the app runs; frames are grabbed there.
void RewrittenVideoGetsItsThumbnailTest::videoGetsItsThumbnailAfterTheCacheFolderWasDeleted() {
    GridFixture f;
    QVERIFY(f.open(1, "complete"));
    settings->setUseThumbnailCache(true);
    settings->sendChangeNotification(); // the thumbnailer keeps its own copy
    QDir cacheDir(settings->tmpDir());
    const QString home = QDir::homePath();
    QVERIFY(home.startsWith(QDir::cleanPath(QDir::tempPath()) + u'/'));
    QVERIFY(cacheDir.absolutePath().startsWith(home + u'/'));
    QVERIFY(cacheDir.removeRecursively());
    // smaller than the frame, so the thumbnail is also worth saving to disk
    emit f.grid->thumbnailsRequested(f.all, 16, false, false);
    QTRY_COMPARE_WITH_TIMEOUT(f.grid->framesShown(), 1, 5000);
    QCOMPARE(QDir(settings->thumbnailCacheDir()).entryList({"*.png"}, QDir::Files).count(), 1);
}

// The redo mark must outlive a scroll that no longer lists the cell: the failed
// result still lands in it, and a cell holding a result is never asked for again.
void RewrittenVideoGetsItsThumbnailTest::scrollingAwayDoesNotForgetARewrittenVideo() {
    GridFixture f;
    QVERIFY(f.open(2, "partial"));
    QSignalSpy progress(&f.presenter, &DirectoryPresenter::thumbnailProgressChanged);
    emit f.grid->thumbnailsRequested({0}, thumbSize, false, false);
    QTRY_COMPARE(f.grabs(), 1);
    QVERIFY(writeText(f.clip(0), "complete"));
    QTRY_COMPARE(f.grid->reloads, 1);
    emit f.grid->thumbnailsRequested({1}, thumbSize, false, false); // scrolled: only the other cell
    QTRY_VERIFY_WITH_TIMEOUT(f.grid->hasFrame.value(0), 5000);
    QTRY_VERIFY(f.grid->hasFrame.contains(1));
    // The old cell's retry must not complete the new batch a second time.
    QCOMPARE(progress.last().first().toInt(), 100);
    QCOMPARE(progress.count({100}), 1);
}

void RewrittenVideoGetsItsThumbnailTest::rewrittenOffscreenVideoIsRedoneWithoutANewRequest() {
    GridFixture f;
    QVERIFY(f.open(1, "partial"));
    emit f.grid->thumbnailsRequested(f.all, thumbSize, false, false);
    QTRY_COMPARE(f.grabs(), 1);
    f.grid->cellsOffscreen = true;
    QVERIFY(writeText(f.clip(0), "complete"));
    QTRY_VERIFY_WITH_TIMEOUT(f.grid->hasFrame.value(0), 5000);
}

// A file changed mid-grab yields a frame of the old content; asking again must
// not find that frame in the memory cache under the new modification time.
void RewrittenVideoGetsItsThumbnailTest::memoryCacheNeverPairsAnOldFrameWithTheNewFile() {
    QTemporaryDir dir;
    const QString frame = dir.filePath("frame-source.png");
    const QString fakeMpv = dir.filePath("fake-mpv");
    const QString video = dir.filePath("clip.mp4");
    QVERIFY(tgtest::writeImage(frame, Qt::magenta));
    QVERIFY(writeFakeMpv(fakeMpv, frame));
    QVERIFY(writeText(video, "complete"));
    settings->setMpvBinary(fakeMpv);
    settings->setVideoPlayback(true);
    settings->setUseThumbnailCache(false);

    Thumbnailer thumbnailer;
    QSignalSpy ready(&thumbnailer, &Thumbnailer::thumbnailReady);
    thumbnailer.getThumbnailAsync(video, thumbSize, false, false);
    QTRY_COMPARE(grabsStarted(fakeMpv), 1);
    QVERIFY(writeText(video, "complete, second cut"));
    QTRY_COMPARE_WITH_TIMEOUT(ready.count(), 1, 5000);

    thumbnailer.getThumbnailAsync(video, thumbSize, false, false);
    QTRY_COMPARE_WITH_TIMEOUT(ready.count(), 2, 5000);
    QCOMPARE(grabsStarted(fakeMpv), 2);
    // unchanged since: now it is served from memory
    thumbnailer.getThumbnailAsync(video, thumbSize, false, false);
    QCOMPARE(ready.count(), 3);
    QCOMPARE(grabsStarted(fakeMpv), 2);
}

// A bulk change must not queue a job for every file of a huge folder.
void RewrittenVideoGetsItsThumbnailTest::onlyCellsNearTheViewportReloadAtOnce() {
    FolderGridView grid;
    grid.resize(600, 400);
    grid.show();
    grid.populate(3000);
    QSignalSpy requested(&grid, &FolderGridView::thumbnailsRequested);
    QTRY_VERIFY(!requested.isEmpty()); // layout settled
    QTest::qWait(100);
    requested.clear();
    grid.reloadItem(2999);
    QCOMPARE(requested.count(), 0);
    grid.reloadItem(0);
    QCOMPARE(requested.count(), 1);
    QCOMPARE(requested.at(0).at(0).value<QList<int>>(), QList<int>{0});
    QCOMPARE(requested.at(0).at(3).toBool(), true);
}

void RewrittenVideoGetsItsThumbnailTest::forcedRequestDuringARunningGrabIsRedone() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString frame = dir.filePath("frame-source.png");
    QVERIFY(tgtest::writeImage(frame, Qt::magenta));
    const QString fakeMpv = dir.filePath("fake-mpv");
    QVERIFY(writeFakeMpv(fakeMpv, frame));
    settings->setMpvBinary(fakeMpv);
    QCOMPARE(settings->mpvBinary(), fakeMpv);
    settings->setVideoPlayback(true);
    settings->setUseThumbnailCache(false);

    const QString video = dir.filePath("clip.mp4");
    QVERIFY(writeText(video, "partial"));

    Thumbnailer thumbnailer;
    QSignalSpy ready(&thumbnailer, &Thumbnailer::thumbnailReady);

    thumbnailer.getThumbnailAsync(video, thumbSize, false, false);
    QTRY_COMPARE(grabsStarted(fakeMpv), 1); // the grab of the unfinished file is now running

    QVERIFY(writeText(video, "complete"));
    thumbnailer.getThumbnailAsync(video, thumbSize, false, true);

    auto lastHasFrame = [&]() {
        if(ready.isEmpty())
            return false;
        auto thumb = ready.last().at(0).value<std::shared_ptr<Thumbnail>>();
        return thumb && thumb->pixmap() && !thumb->pixmap()->isNull();
    };
    QTRY_VERIFY_WITH_TIMEOUT(lastHasFrame(), 10000);
    // nothing stale may arrive afterwards and replace the good thumbnail
    QTest::qWait(1500);
    QVERIFY(lastHasFrame());
}

void RewrittenVideoGetsItsThumbnailTest::folderFooterTracksSlowThumbnailsIncludingFailures() {
    QTemporaryDir dir;
    QTemporaryDir tools;
    const QString frame = tools.filePath("frame.png");
    const QString fakeMpv = tools.filePath("fake-mpv");
    QVERIFY(tgtest::writeImage(frame, Qt::magenta));
    QVERIFY(writeFakeMpv(fakeMpv, frame));
    // Serial grabs keep the halfway point observable even on a single-core machine.
    settings->setThumbnailerThreadCount(1);
    QVERIFY(writeText(dir.filePath("a.mp4"), "partial"));
    QVERIFY(writeText(dir.filePath("b.mp4"), "complete"));
    settings->setMpvBinary(fakeMpv);
    settings->setVideoPlayback(true);
    settings->setInfoBarWindowed(true);

    Core core;
    QVERIFY(core.loadPath(dir.path()));
    core.showGui();
    auto *window = tgtest::mainWindow();
    QVERIFY(window);
    auto *bar = window->findChild<QProgressBar *>("thumbnailProgressBar");
    auto *label = window->findChild<QLabel *>("thumbnailProgressLabel");
    QVERIFY(bar && label);
    QVERIFY(!bar->isVisible());
    QTRY_VERIFY(bar->isVisible());
    QTRY_COMPARE(bar->value(), 50);
    QVERIFY(label->text().contains("50%"));
    QCOMPARE(bar->height(), 3);
    QTRY_COMPARE(bar->value(), 100);
    QTRY_VERIFY(!bar->isVisible());

    // An immediate hit must not leave a pending timer that flashes later.
    auto view = window->getFolderView();
    view->setThumbnailProgress(0);
    view->setThumbnailProgress(100);
    QTest::qWait(600);
    QVERIFY(!bar->isVisible());
}

TG_BEHAVIOR_TEST_MAIN(RewrittenVideoGetsItsThumbnailTest)

#include "test_rewritten_video_gets_its_thumbnail.moc"
