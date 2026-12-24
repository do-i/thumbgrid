#include "thumbnailcache.h"

#include <QDateTime>
#include <QFileInfo>
#include <utility>

ThumbnailCache::ThumbnailCache() {
    cacheDirPath = settings->thumbnailCacheDir();
}

// A copied or moved file can retain the original mtime. Use the same
// pre-decode snapshot for memory and disk, including every size/crop variant.
QString ThumbnailCache::sourceVersion(const QFileInfo &source) {
    const auto modified = source.lastModified();
    if(!modified.isValid())
        return {};
    const QString time = QString::number(modified.toMSecsSinceEpoch());
    if(source.isDir())
        return time;
    return time + u'/' + QString::number(source.size()) + u'/' +
           QString::number(source.metadataChangeTime().toMSecsSinceEpoch());
}

QString ThumbnailCache::thumbnailPath(const QString& id) {
    return QString(cacheDirPath + id + ".png");
}

bool ThumbnailCache::exists(QString id) {
    QString filePath = thumbnailPath(std::move(id));
    QFileInfo file(filePath);
    return file.exists() && file.isReadable();
}

void ThumbnailCache::saveThumbnail(QImage *image, QString id) {
    if(image) {
        QString filePath = thumbnailPath(std::move(id));
        QDir().mkpath(cacheDirPath); // may have been cleaned away since startup
        image->save(filePath, "PNG", 15);
    }
}

std::unique_ptr<QImage> ThumbnailCache::readThumbnail(QString id) {
    QString filePath = thumbnailPath(std::move(id));
    QFileInfo file(filePath);
    if(file.exists() && file.isReadable()) {
        auto thumb = std::make_unique<QImage>();
        if(thumb->load(filePath))
            return thumb;
    }
    return nullptr;
}
