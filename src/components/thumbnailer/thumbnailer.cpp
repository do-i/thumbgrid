#include "thumbnailer.h"

#include <QDebug>
#include <QFileInfo>
#include <QPainter>
#include <utility>
#include "utils/logging.h"

namespace {
    const int thumbnailerShutdownWaitMs = 3000;
    const QString directoryThumbnailIconVersion = "folder-icon-v2";
}

Thumbnailer::Thumbnailer() {
    cache = new ThumbnailCache();
    pool = new QThreadPool(this);
    int threads = settings->thumbnailerThreadCount();
    int globalThreads = QThreadPool::globalInstance()->maxThreadCount();
    if(threads > globalThreads)
        threads = globalThreads;
    pool->setMaxThreadCount(threads);
    applyMemCacheLimit();
    mThumbColorSignature = settings->colorScheme().bakedThumbnailSignature();
    mUseThumbnailCache = settings->useThumbnailCache();
    mShowHiddenFiles = settings->showHiddenFiles();
    connect(settings, &Settings::settingsChanged, this, &Thumbnailer::onSettingsChanged);
}

void Thumbnailer::onSettingsChanged() {
    // GUI thread only; the runnables get these values by copy
    mUseThumbnailCache = settings->useThumbnailCache();
    mShowHiddenFiles = settings->showHiddenFiles();
    applyMemCacheLimit();
    // A theme change invalidates the recolored file-type icons cached in memory.
    // Dropping them here forces a fresh render with the new colors on re-request;
    // image/video thumbnails simply fall back to the (color-independent) disk cache.
    QString signature = settings->colorScheme().bakedThumbnailSignature();
    if(signature != mThumbColorSignature) {
        mThumbColorSignature = signature;
        qCDebug(logThumbnailer) << "color scheme changed, dropping mem cache";
        memCache.clear();
    }
}

// QCache cost unit is KB; a limit of 0 disables the memory cache entirely
// (inserts are rejected, lookups miss).
void Thumbnailer::applyMemCacheLimit() {
    memCache.setMaxCost(static_cast<qsizetype>(settings->thumbnailerMemCacheLimit()) * 1024);
}

QString Thumbnailer::memKey(const QString &path, int size, bool crop) {
    return QString::number(size) + (crop ? "c" : "") + QChar(0x1f) + path;
}

QString Thumbnailer::dirMemKey(const QString &path, int size, bool previewFit, const QString &colorId) {
    return QString::number(size) + "d" + (previewFit ? "f" : "") + colorId +
           directoryThumbnailIconVersion + QChar(0x1f) + path;
}

std::shared_ptr<Thumbnail> Thumbnailer::memCacheLookup(const QString &key, const QString &path) {
    MemCacheEntry *entry = memCache.object(key);
    if(!entry)
        return nullptr;
    if(entry->sourceVersion != ThumbnailCache::sourceVersion(QFileInfo(path))) {
        memCache.remove(key);
        return nullptr;
    }
    return entry->thumbnail;
}

void Thumbnailer::memCacheInsert(const QString &key, const std::shared_ptr<Thumbnail>& thumbnail, const QString &sourceVersion) {
    if(!thumbnail || !thumbnail->pixmap() || thumbnail->pixmap()->isNull())
        return;
    if(sourceVersion.isEmpty())
        return;
    auto entry = new MemCacheEntry{thumbnail, sourceVersion};
    QPixmap *pixmap = thumbnail->pixmap().get();
    qsizetype costKB = qMax(qsizetype(1), qsizetype(pixmap->width()) * pixmap->height() * pixmap->depth() / 8 / 1024);
    // on rejection (cost > maxCost) QCache deletes the entry itself
    memCache.insert(key, entry, costKB);
}

Thumbnailer::~Thumbnailer() {
    clearTasks();
    if(!pool->waitForDone(thumbnailerShutdownWaitMs)) {
        qCWarning(logThumbnailer) << "timed out waiting for thumbnail workers; leaking remaining tasks to avoid hanging exit";
        // Running tasks may still touch the pool and cache; intentionally leave
        // both alive on this rare timeout path instead of blocking shutdown.
        pool->setParent(nullptr);
        queuedTasks.clear();
        return;
    }

    qDeleteAll(queuedTasks);
    queuedTasks.clear();
    delete cache;
}

void Thumbnailer::waitForDone() {
    pool->waitForDone();
}

void Thumbnailer::clearTasks() {
    keepOnlyQueuedTasks({});
    pendingRefreshes.clear();
}

void Thumbnailer::keepOnlyQueuedTasks(const QList<QPair<QString, int>> &tasks) {
    QSet<QString> keep;
    for(const auto &task : tasks)
        keep.insert(taskKey(task.first, task.second));
    // Running tasks cannot be taken back and still deliver, so they keep their stale mark.
    auto it = queuedTasks.begin();
    while(it != queuedTasks.end()) {
        ThumbnailerRunnable *runnable = it.value();
        if(!keep.contains(it.key()) && pool->tryTake(runnable)) {
            runningTasks.remove(runnable->taskPath(), runnable->taskSize());
            staleTasks.remove(it.key());
            delete runnable;
            it = queuedTasks.erase(it);
        } else {
            ++it;
        }
    }
}

void Thumbnailer::forgetFile(const QString &path) {
    pendingRefreshes.remove(path);
}

void Thumbnailer::invalidateFile(const QString &path) {
    pendingRefreshes.insert(path);
    const auto sizes = runningTasks.values(path);
    for(int size : sizes)
        staleTasks.insert(taskKey(path, size));
}

void Thumbnailer::getThumbnailAsync(const QString& path, int size, bool crop, bool force) {
    const bool refresh = force || pendingRefreshes.contains(path);
    if(!refresh) {
        if(auto thumbnail = memCacheLookup(memKey(path, size, crop), path)) {
            emit thumbnailReady(thumbnail, path);
            return;
        }
    }
    // Track at enqueue time: a job can sit queued before its worker starts, and
    // repeated requests for the same visible cell must not queue duplicates.
    if(runningTasks.contains(path, size)) {
        if(!force)
            return;
        // A forced request means the file changed (e.g. a video still being written
        // when its first thumbnail was tried); a worker on the old content must not
        // swallow it, or the failed thumbnail sticks.
        const QString key = taskKey(path, size);
        ThumbnailerRunnable *queued = queuedTasks.value(key);
        if(!queued || !pool->tryTake(queued)) {
            staleTasks.insert(key);
            return;
        }
        // not started yet: replace it with the forced one
        queuedTasks.remove(key);
        staleTasks.remove(key);
        runningTasks.remove(path, size);
        delete queued;
    }
    runningTasks.insert(path, size);
    startThumbnailerThread(path, size, crop, refresh);
}

void Thumbnailer::getDirThumbnailAsync(const QString& path, int size, bool previewFit, bool crop, bool force) {
    if(!force) {
        QString colorId = settings->colorScheme().folderview_parent_icon.name();
        if(auto thumbnail = memCacheLookup(dirMemKey(path, size, previewFit, colorId), path)) {
            emit dirThumbnailReady(thumbnail, path);
            return;
        }
    }
    if(!runningTasks.contains(path, size)) {
        runningTasks.insert(path, size);
        startDirThumbnailerThread(path, size, previewFit, crop, force);
    }
}

void Thumbnailer::startThumbnailerThread(QString filePath, int size, bool crop, bool force) {
    auto runnable = new ThumbnailerRunnable(mUseThumbnailCache ? cache : nullptr, std::move(filePath), size, crop, force);
    connect(runnable, &ThumbnailerRunnable::taskEnd, this, &Thumbnailer::onTaskEnd);
    startTask(runnable);
}

// Builds the recolored, pre-scaled folder icon on the GUI thread (QPixmap and
// ImageLib::recolor are not safe off-thread); the worker only composites onto it.
QImage Thumbnailer::dirIconBase(int size) {
    size = qMax(1, size);
    QString color = settings->colorScheme().folderview_parent_icon.name();
    if(size == cachedIconSize && color == cachedIconColor && !cachedIconBase.isNull())
        return cachedIconBase;

    QPixmap source(":/res/icons/common/other/folder.png");
    if(source.isNull())
        source = QPixmap(":/res/icons/common/other/folder96.png");

    int pixmapWidth = qMax(1, qRound(size * 1.10f));
    int pixmapHeight = qMax(1, qRound(size * 0.85f));
    if(!source.isNull() && source.width() > 0 && source.height() > 0)
        pixmapHeight = qMax(1, qRound(pixmapWidth * source.height() / static_cast<qreal>(source.width())));
    else {
        source = QPixmap(pixmapWidth, pixmapHeight);
        source.fill(Qt::transparent);
        QPainter painter(&source);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(Qt::NoPen);
        painter.setBrush(Qt::black);
        painter.drawRoundedRect(source.rect().adjusted(1, 1, -1, -1), 8, 8);
    }

    QSize pixmapSize(pixmapWidth, pixmapHeight);
    QPixmap scaled = source.scaled(pixmapSize, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
    ImageLib::recolor(scaled, settings->colorScheme().folderview_parent_icon);

    cachedIconBase = scaled.toImage();
    cachedIconSize = size;
    cachedIconColor = color;
    return cachedIconBase;
}

void Thumbnailer::startDirThumbnailerThread(QString dirPath, int size, bool previewFit, bool crop, bool force) {
    auto runnable = new ThumbnailerRunnable(mUseThumbnailCache ? cache : nullptr, std::move(dirPath), size, crop, force,
                                            previewFit, mShowHiddenFiles, dirIconBase(size),
                                            settings->colorScheme().folderview_parent_icon.name());
    connect(runnable, &ThumbnailerRunnable::dirTaskEnd, this, &Thumbnailer::onDirTaskEnd);
    startTask(runnable);
}

void Thumbnailer::startTask(ThumbnailerRunnable *runnable) {
    qCDebug(logThumbnailer) << "queue" << runnable->taskPath() << runnable->taskSize();
    runnable->setAutoDelete(false);
    queuedTasks.insert(taskKey(runnable->taskPath(), runnable->taskSize()), runnable);
    pool->start(runnable);
}

QString Thumbnailer::taskKey(const QString &path, int size) const {
    return QString::number(size) + QChar(0x1f) + path;
}

void Thumbnailer::onTaskEnd(const std::shared_ptr<Thumbnail>& thumbnail, const QString& filePath) {
    runningTasks.remove(filePath, thumbnail->size());
    const QString key = taskKey(filePath, thumbnail->size());
    ThumbnailerRunnable *runnable = queuedTasks.take(key);
    if(runnable && staleTasks.remove(key)) {
        const bool crop = runnable->taskCrop();
        delete runnable;
        getThumbnailAsync(filePath, thumbnail->size(), crop, true);
        return;
    }
    if(runnable) {
        if(thumbnail->pixmap() && !thumbnail->pixmap()->isNull())
            pendingRefreshes.remove(filePath);
        memCacheInsert(memKey(filePath, thumbnail->size(), runnable->taskCrop()), thumbnail, runnable->sourceVersion());
        delete runnable;
    }
    emit thumbnailReady(thumbnail, filePath);
}

void Thumbnailer::onDirTaskEnd(const std::shared_ptr<Thumbnail>& thumbnail, const QString& dirPath) {
    runningTasks.remove(dirPath, thumbnail->size());
    ThumbnailerRunnable *runnable = queuedTasks.take(taskKey(dirPath, thumbnail->size()));
    if(runnable) {
        memCacheInsert(dirMemKey(dirPath, thumbnail->size(), runnable->taskPreviewFit(), runnable->taskColorId()),
                       thumbnail, runnable->sourceVersion());
        delete runnable;
    }
    emit dirThumbnailReady(thumbnail, dirPath);
}
