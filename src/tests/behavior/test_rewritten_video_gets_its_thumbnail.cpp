#include "support/thumbgrid_test_support.h"

#include <QFile>
#include <QSignalSpy>
#include <QTemporaryDir>

#include "components/thumbnailer/thumbnailer.h"

// A video that is still being written when the grid first asks for its
// thumbnail fails to grab a frame. When the write finishes, the folder watcher
// asks again with force: that request must not be swallowed by the frame grab
// still running on the unfinished file, or the video keeps no thumbnail.
class RewrittenVideoGetsItsThumbnailTest : public QObject {
    Q_OBJECT
private slots:
    void forcedRequestDuringARunningGrabIsRedone();
};

namespace {
    const int thumbSize = 200;

    bool writeText(const QString &path, const QByteArray &text) {
        QFile f(path);
        return f.open(QIODevice::WriteOnly | QIODevice::Truncate) && f.write(text) == text.size();
    }

    // Stand-in for the mpv binary: slow enough to still be running when the
    // file changes, and only produces a frame once the file is "complete".
    bool writeFakeMpv(const QString &path, const QString &framePng) {
        const QByteArray script =
            "#!/bin/sh\n"
            "out=''; src=''\n"
            "for a in \"$@\"; do case \"$a\" in --o=*) out=\"${a#--o=}\";; esac; src=\"$a\"; done\n"
            "grep -q complete \"$src\"; ok=$?\n" // reads the file as it is now, like mpv opening it
            "sleep 1\n"
            "[ $ok -eq 0 ] || exit 1\n"
            "cp '" + framePng.toUtf8() + "' \"$out\"\n";
        if(!writeText(path, script))
            return false;
        return QFile::setPermissions(path, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
    }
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
    QTest::qWait(300); // the grab of the unfinished file is now running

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

TG_BEHAVIOR_TEST_MAIN(RewrittenVideoGetsItsThumbnailTest)

#include "test_rewritten_video_gets_its_thumbnail.moc"
