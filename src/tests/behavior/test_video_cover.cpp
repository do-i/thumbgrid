#include "support/thumbgrid_test_support.h"

#include <QProcess>
#include "components/thumbnailer/thumbnailer.h"

class VideoCoverTest : public QObject {
    Q_OBJECT
private slots:
    void cover_data() {
        QTest::addColumn<QString>("suffix");
        QTest::addColumn<QString>("art");
        QTest::newRow("unrelated attachment") << QString("mkv") << QString("unrelated");
        for(const QString &ext : {QString("mp4"), QString("mkv")}) {
            for(const QString &kind : QStringList{"png", "jpg", "missing", "damaged"})
                QTest::newRow(qPrintable(ext + "-" + kind)) << ext << kind;
        }
    }

    void cover() {
        QFETCH(QString, suffix);
        QFETCH(QString, art);
        if(QStandardPaths::findExecutable("ffmpeg").isEmpty())
            QSKIP("FFmpeg CLI required to build video fixtures");
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString clip = dir.filePath("a clip." + suffix);
        const QString picture = dir.filePath(art == "unrelated" ? "diagram.png" :
                                             art == "jpg" ? "cover.jpg" : "cover.png");
        QImage blue(96, 48, QImage::Format_RGB32);
        blue.fill(Qt::blue);
        QVERIFY(blue.save(picture));
        QStringList args{"-loglevel", "error", "-f", "lavfi", "-i", "color=red:s=160x120:d=1"};
        if(art != "missing" && suffix == "mp4")
            args << "-i" << picture << "-map" << "0:v" << "-map" << "1:v"
                 << "-c:v:1" << "copy" << "-disposition:v:1" << "attached_pic";
        if(art != "missing" && suffix == "mkv")
            args << "-attach" << picture << "-metadata:s:t" <<
                    (art == "jpg" ? "mimetype=image/jpeg" : "mimetype=image/png");
        args << "-c:v:0" << "mpeg4" << clip;
        QCOMPARE(QProcess::execute("ffmpeg", args), 0);
        if(art == "damaged") {
            QFile video(clip);
            QVERIFY(video.open(QIODevice::ReadWrite));
            const auto offset = video.readAll().indexOf("\x89PNG");
            QVERIFY(offset > 0);
            QVERIFY(video.seek(offset));
            QCOMPARE(video.write("junk"), 4);
        }

        // The fallback leaves evidence even if it fails to produce a frame.
        const QString mpv = dir.filePath("mpv");
        QFile script(mpv);
        QVERIFY(script.open(QIODevice::WriteOnly));
        script.write("#!/bin/sh\ntouch \"$0.called\"\n"
                     "for a in \"$@\"; do case \"$a\" in --o=*) cp \"$0.png\" \"${a#--o=}\";; esac; done\n");
        script.close();
        QVERIFY(script.setPermissions(QFile::ReadOwner | QFile::ExeOwner));
        QVERIFY(tgtest::writeImage(mpv + ".png", Qt::red));
        settings->setMpvBinary(mpv);
        settings->setVideoPlayback(true);
        settings->setUseThumbnailCache(true);
        const bool covered = art == "png" || art == "jpg";
        Thumbnailer worker;
        QSignalSpy ready(&worker, &Thumbnailer::thumbnailReady);
        worker.getThumbnailAsync(clip, 16, false, false);
        QTRY_COMPARE(ready.count(), 1);
        auto thumb = ready.first().first().value<std::shared_ptr<Thumbnail>>();
        const QImage image = thumb->pixmap()->toImage();
        QVERIFY(!image.isNull());
        QCOMPARE(QFile::exists(mpv + ".called"), !covered);
        const QColor pixel = image.pixelColor(5, 5);
        QVERIFY(covered ? pixel.blue() > 220 : pixel.red() > 220);
        worker.getThumbnailAsync(clip, 16, false, false);
        QCOMPARE(ready.count(), 2); // synchronous memory hit
        if(covered) {
            QCOMPARE(image.size(), QSize(16, 8));
            QVERIFY(thumb->info() == "160x120 [v]" || thumb->info() == "[v]");
            worker.getThumbnailAsync(clip, 16, true, false);
            QTRY_COMPARE(ready.count(), 3);
            QCOMPARE(ready.last().first().value<std::shared_ptr<Thumbnail>>()->pixmap()->size(), QSize(16, 16));
        }

        // Replace just the cached pixels, retaining the cache metadata. A new
        // worker must show those pixels even with a usable cover in the file.
        QDir cache(settings->thumbnailCacheDir());
        bool found = false;
        for(const auto &name : cache.entryList({"*.png"}, QDir::Files)) {
            QImage cached(cache.filePath(name));
            if(cached.size() != image.size() ||
               cached.text("sourceVersion") != ThumbnailCache::sourceVersion(QFileInfo(clip)))
                continue;
            cached.fill(Qt::green);
            QVERIFY(cached.save(cache.filePath(name)));
            found = true;
            break;
        }
        QVERIFY(found);
        Thumbnailer fresh;
        QSignalSpy hit(&fresh, &Thumbnailer::thumbnailReady);
        fresh.getThumbnailAsync(clip, 16, false, false);
        QTRY_COMPARE(hit.count(), 1);
        QCOMPARE(hit.first().first().value<std::shared_ptr<Thumbnail>>()->pixmap()->toImage().pixelColor(5, 5),
                 QColor(Qt::green));
    }
};

TG_BEHAVIOR_TEST_MAIN(VideoCoverTest)
#include "test_video_cover.moc"
