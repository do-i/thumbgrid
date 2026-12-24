#pragma once

#include <QCache>
#include <QHash>
#include <QList>
#include <QPair>
#include <QSet>
#include <QThreadPool>
#include "components/thumbnailer/thumbnailerrunnable.h"
#include "components/cache/thumbnailcache.h"
#include "settings.h"

class Thumbnailer : public QObject
{
    Q_OBJECT
public:
    explicit Thumbnailer();
    ~Thumbnailer() override;
    void clearTasks();
    void keepOnlyQueuedTasks(const QList<QPair<QString, int>> &tasks);
    void invalidateFile(const QString &path);
    void forgetFile(const QString &path);
    void waitForDone();

public slots:
    void getThumbnailAsync(const QString& path, int size, bool crop, bool force);
    void getDirThumbnailAsync(const QString& path, int size, bool previewFit, bool crop, bool force);

private:
    ThumbnailCache *cache;
    QThreadPool *pool;
    void startThumbnailerThread(QString filePath, int size, bool crop, bool force);
    void startDirThumbnailerThread(QString dirPath, int size, bool previewFit, bool crop, bool force);
    QImage dirIconBase(int size);
    void startTask(ThumbnailerRunnable *runnable);
    QString taskKey(const QString &path, int size) const;
    QMultiMap<QString, int> runningTasks;
    QHash<QString, ThumbnailerRunnable*> queuedTasks;
    // tasks whose file changed while a worker was already reading it: that result
    // is stale, so it is dropped and the task re-run when it ends
    QSet<QString> staleTasks;
    // A known change overrides both caches even on coarse-timestamp filesystems.
    // Keep this until the refresh actually finishes, since scrolling may cancel it.
    QSet<QString> pendingRefreshes;
    // cached recolored+scaled folder icon, keyed by size + scheme color
    QImage cachedIconBase;
    int cachedIconSize = -1;
    QString cachedIconColor;

    // LRU on top of the disk cache, validated against the source version
    struct MemCacheEntry {
        std::shared_ptr<Thumbnail> thumbnail;
        QString sourceVersion;
    };
    QCache<QString, MemCacheEntry> memCache;
    static QString memKey(const QString &path, int size, bool crop);
    static QString dirMemKey(const QString &path, int size, bool previewFit, const QString &colorId);
    std::shared_ptr<Thumbnail> memCacheLookup(const QString &key, const QString &path);
    void memCacheInsert(const QString &key, const std::shared_ptr<Thumbnail>& thumbnail, const QString &sourceVersion);
    void applyMemCacheLimit();
    // file-type icons bake theme colors but are keyed by path/size: drop them on theme change
    void onSettingsChanged();
    QString mThumbColorSignature;
    bool mUseThumbnailCache = true, mShowHiddenFiles = false;

private slots:
    void onTaskEnd(const std::shared_ptr<Thumbnail>& thumbnail, const QString& filePath);
    void onDirTaskEnd(const std::shared_ptr<Thumbnail>& thumbnail, const QString& dirPath);

signals:
    void thumbnailReady(const std::shared_ptr<Thumbnail>& thumbnail, const QString& filePath);
    void dirThumbnailReady(const std::shared_ptr<Thumbnail>& thumbnail, const QString& dirPath);
};
