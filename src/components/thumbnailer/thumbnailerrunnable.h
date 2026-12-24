#pragma once

#include <QRunnable>
#include <QProcess>
#include <QThread>
#include <QCryptographicHash>
#include <ctime>
#include "sourcecontainers/thumbnail.h"
#include "components/cache/thumbnailcache.h"
#include "utils/imagefactory.h"
#include "utils/imagelib.h"
#include "settings.h"
#include <memory>
#include <QImageWriter>

class ThumbnailerRunnable : public QObject, public QRunnable {
    Q_OBJECT
public:
    ThumbnailerRunnable(ThumbnailCache* _cache, QString _path, int _size, bool _crop, bool _force);
    // directory thumbnail variant
    ThumbnailerRunnable(ThumbnailCache* _cache, QString _path, int _size, bool _crop, bool _force,
                        bool _previewFit, bool _showHidden, QImage _iconBase, QString _colorId);
    ~ThumbnailerRunnable() override;
    QString taskPath() const;
    int taskSize() const;
    bool taskCrop() const;
    bool taskPreviewFit() const;
    QString taskColorId() const;
    QString sourceVersion() const;
    void run() override;
    static std::shared_ptr<Thumbnail> generate(ThumbnailCache *cache, const QString& path, int size, bool crop, bool force);
    static std::shared_ptr<Thumbnail> generateDir(ThumbnailCache *cache, const QString& path, int size, bool crop, bool force,
                                                  bool previewFit, bool showHidden, const QImage &iconBase, const QString &colorId);
    static std::shared_ptr<Thumbnail> generateFileTypeIcon(const DocumentInfo &imgInfo, int size);
    static QImage renderFileTypeIcon(const QString &suffix, bool viewable, int size);
private:
    static std::shared_ptr<Thumbnail> generateFile(ThumbnailCache *cache, const QString &path, int size,
                                                   bool crop, bool force, const QString &version);
    static QString generateIdString(const QString& path, int size, bool crop);
    static QString generateDirIdString(const QString& path, int size, bool previewFit, const QString &colorId);
    static std::pair<std::unique_ptr<QImage>, QSize> createThumbnail(const QString& path, const char* format, int size, bool crop);
    static std::pair<std::unique_ptr<QImage>, QSize> createVideoThumbnail(const QString& path, int size, bool crop);
    static QList<QImage> dirPreviewImages(ThumbnailCache *cache, const QString &path, int targetSize, bool crop, bool showHidden);
    static void drawDirPreview(QImage &base, const QList<QImage> &images, bool previewFit);
    QString path;
    int size;
    bool crop, force;
    ThumbnailCache* cache = nullptr;
    bool isDir = false;
    bool previewFit = false;
    bool showHidden = false;
    QImage iconBase;
    QString colorId;
    QString mSourceVersion;

signals:
    void taskEnd(std::shared_ptr<Thumbnail>, QString);
    void dirTaskEnd(std::shared_ptr<Thumbnail>, QString);
};
