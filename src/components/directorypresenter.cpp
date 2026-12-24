#include "directorypresenter.h"
#include "sourcecontainers/documentinfo.h"
#include "utils/bytesize.h"
#include <QDir>
#include <QFileInfo>
#include <QImageReader>
#include <utility>

namespace {
    QRect visibleAlphaBounds(const QImage &image) {
        if(image.isNull())
            return QRect();

        int left = image.width();
        int top = image.height();
        int right = -1;
        int bottom = -1;
        for(int y = 0; y < image.height(); y++) {
            for(int x = 0; x < image.width(); x++) {
                if(image.pixelColor(x, y).alpha() == 0)
                    continue;
                left = qMin(left, x);
                top = qMin(top, y);
                right = qMax(right, x);
                bottom = qMax(bottom, y);
            }
        }
        if(right < left || bottom < top)
            return QRect();
        return QRect(QPoint(left, top), QPoint(right, bottom));
    }
}

DirectoryPresenter::DirectoryPresenter(QObject *parent) : QObject(parent), mShowDirs(false) {
    connect(&thumbnailer, &Thumbnailer::thumbnailReady, this, &DirectoryPresenter::onThumbnailReady);
    connect(&thumbnailer, &Thumbnailer::dirThumbnailReady, this, &DirectoryPresenter::onDirThumbnailReady);
}

void DirectoryPresenter::unsetModel() {
    disconnect(model.get(), &DirectoryModel::fileRemoved,  this, &DirectoryPresenter::onFileRemoved);
    disconnect(model.get(), &DirectoryModel::fileAdded,    this, &DirectoryPresenter::onFileAdded);
    disconnect(model.get(), &DirectoryModel::fileRenamed,  this, &DirectoryPresenter::onFileRenamed);
    disconnect(model.get(), &DirectoryModel::fileModified, this, &DirectoryPresenter::onFileModified);
    disconnect(model.get(), &DirectoryModel::dirRemoved,   this, &DirectoryPresenter::onDirRemoved);
    disconnect(model.get(), &DirectoryModel::dirAdded,     this, &DirectoryPresenter::onDirAdded);
    disconnect(model.get(), &DirectoryModel::dirRenamed,   this, &DirectoryPresenter::onDirRenamed);
    model = nullptr;
}

void DirectoryPresenter::setView(std::shared_ptr<IDirectoryView> _view) {
    if(view)
        return;
    view = std::move(_view);
    if(model)
        view->populate(parentOffset() + (mShowDirs ? model->totalCount() : model->fileCount()));
    connect(dynamic_cast<QObject *>(view.get()), SIGNAL(itemActivated(int)),
            this, SLOT(onItemActivated(int)));
    connect(dynamic_cast<QObject *>(view.get()), SIGNAL(thumbnailsRequested(QList<int>, int, bool, bool)),
            this, SLOT(generateThumbnails(QList<int>, int, bool, bool)));
    connect(dynamic_cast<QObject *>(view.get()), SIGNAL(draggedOut()),
            this, SLOT(onDraggedOut()));
    connect(dynamic_cast<QObject *>(view.get()), SIGNAL(draggedOver(int)),
            this, SLOT(onDraggedOver(int)));
    connect(dynamic_cast<QObject *>(view.get()), SIGNAL(droppedInto(const QMimeData*,QObject*,int)),
            this, SLOT(onDroppedInto(const QMimeData*,QObject*,int)));
    connect(dynamic_cast<QObject *>(view.get()), SIGNAL(selectionChanged()),
            this, SLOT(onSelectionChanged()));
    view->setSelectionInfoProvider([this]() { return selectionInfo(); });
}

void DirectoryPresenter::setModel(const std::shared_ptr<DirectoryModel>& newModel) {
    if(model)
        unsetModel();
    if(!newModel)
        return;
    model = newModel;
    populateView();

    // filesystem changes
    connect(model.get(), &DirectoryModel::fileRemoved,  this, &DirectoryPresenter::onFileRemoved);
    connect(model.get(), &DirectoryModel::fileAdded,    this, &DirectoryPresenter::onFileAdded);
    connect(model.get(), &DirectoryModel::fileRenamed,  this, &DirectoryPresenter::onFileRenamed);
    connect(model.get(), &DirectoryModel::fileModified, this, &DirectoryPresenter::onFileModified);
    connect(model.get(), &DirectoryModel::dirRemoved,   this, &DirectoryPresenter::onDirRemoved);
    connect(model.get(), &DirectoryModel::dirAdded,     this, &DirectoryPresenter::onDirAdded);
    connect(model.get(), &DirectoryModel::dirRenamed,   this, &DirectoryPresenter::onDirRenamed);
}

void DirectoryPresenter::reloadModel() {
    // drop thumbnail jobs for the previous contents once per load, not per request
    thumbnailer.clearTasks();
    populateView();
}

void DirectoryPresenter::populateView() {
    if(!model || !view)
        return;
    pendingThumbnails.clear();
    completedThumbnails = 0;
    emit thumbnailProgressChanged(-1);
    view->populate(parentOffset() + (mShowDirs ? model->totalCount() : model->fileCount()));
    selectAndFocus(0);
    emitStatusText();
}

//------------------------------------------------------------------------------

void DirectoryPresenter::onFileRemoved(const QString& filePath, int index) {
    thumbnailer.forgetFile(filePath);
    if(!view)
        return;
    view->removeItem(parentOffset() + (mShowDirs ? index + model->dirCount() : index));
    emitStatusText();
}

// moves a view item, keeping it selected if it was
void DirectoryPresenter::moveItem(int indexFrom, int indexTo) {
    auto oldSelection = view->selection();
    view->removeItem(indexFrom);
    view->insertItem(indexTo);
    if(oldSelection.contains(indexFrom)) {
        if(oldSelection.count() == 1) {
            view->select(indexTo);
            view->focusOn(indexTo);
        } else if(oldSelection.count() > 1) {
            view->select(view->selection() << indexTo);
        }
    }
    emitStatusText();
}

void DirectoryPresenter::onFileRenamed(const QString& fromPath, int indexFrom, const QString& toPath, int indexTo) {
    thumbnailer.forgetFile(fromPath);
    // Inserting the renamed cell requests its thumbnail synchronously. A grab
    // still reading the overwritten destination must not satisfy that request.
    thumbnailer.invalidateFile(toPath);
    if(!view)
        return;
    if(mShowDirs) {
        indexFrom += parentOffset() + model->dirCount();
        indexTo += parentOffset() + model->dirCount();
    } else {
        indexFrom += parentOffset();
        indexTo += parentOffset();
    }
    moveItem(indexFrom, indexTo);
}

void DirectoryPresenter::onFileAdded(QString filePath) {
    // A delete followed by a create can also reuse a path before its worker ends.
    thumbnailer.invalidateFile(filePath);
    if(!view)
        return;
    int index = model->indexOfFile(std::move(filePath));
    view->insertItem(parentOffset() + (mShowDirs ? model->dirCount() + index : index));
    emitStatusText();
}

void DirectoryPresenter::onFileModified(QString filePath) {
    if(!view)
        return;
    // also covers cells that are off screen, which the view only reloads when scrolled to
    thumbnailer.invalidateFile(filePath);
    int index = model->indexOfFile(std::move(filePath));
    view->reloadItem(parentOffset() + (mShowDirs ? model->dirCount() + index : index));
}

void DirectoryPresenter::onDirRemoved(const QString& dirPath, int index) {
    Q_UNUSED(dirPath)
    if(!view || !mShowDirs)
        return;
    view->removeItem(parentOffset() + index);
    emitStatusText();
}

void DirectoryPresenter::onDirRenamed(const QString& fromPath, int indexFrom, const QString& toPath, int indexTo) {
    Q_UNUSED(fromPath)
    Q_UNUSED(toPath)
    if(!view || !mShowDirs)
        return;
    indexFrom += parentOffset();
    indexTo += parentOffset();
    moveItem(indexFrom, indexTo);
}

void DirectoryPresenter::onDirAdded(QString dirPath) {
    if(!view || !mShowDirs)
        return;
    int index = model->indexOfDir(std::move(dirPath));
    view->insertItem(parentOffset() + index);
    emitStatusText();
}

bool DirectoryPresenter::showDirs() {
    return mShowDirs;
}

void DirectoryPresenter::setShowDirs(bool mode) {
    if(mode == mShowDirs)
        return;
    mShowDirs = mode;
    populateView();
    emitStatusText();
}

void DirectoryPresenter::setShowParentDir(bool mode) {
    if(mode == mShowParentDir)
        return;
    mShowParentDir = mode;
    populateView();
    emitStatusText();
}

QStringList DirectoryPresenter::selectedPaths() const {
    QStringList paths;
    if(!view || !model)
        return paths;
    int offset = parentOffset();
    if(mShowDirs) {
        for(auto i : view->selection()) {
            if(i < offset)
                continue;
            i -= offset;
            if(i < model->dirCount())
                paths << model->dirPathAt(i);
            else
                paths << model->filePathAt(i - model->dirCount());
        }
    } else {
        for(auto i : view->selection()) {
            if(i < offset)
                continue;
            i -= offset;
            paths << model->filePathAt(i);
        }
    }
    return paths;
}

SelectionInfo DirectoryPresenter::selectionInfo() const {
    SelectionInfo info;
    if(!view || !model)
        return info;
    int offset = parentOffset();
    bool allConvertible = true;
    for(auto i : view->selection()) {
        if(i < offset)
            continue;
        i -= offset;
        if(mShowDirs && i < model->dirCount()) {
            info.dirCount++;
            // skip the (disk-touching) folder scan once the selection can no
            // longer be all-convertible
            if(allConvertible && !DocumentInfo::dirContainsConvertibleImage(model->dirPathAt(i)))
                allConvertible = false;
        } else {
            QString path = mShowDirs ? model->filePathAt(i - model->dirCount())
                                     : model->filePathAt(i);
            info.fileCount++;
            if(allConvertible && !DocumentInfo::isConvertibleImageFile(path))
                allConvertible = false;
        }
    }
    info.allConvertible = allConvertible && info.total() > 0;
    return info;
}

void DirectoryPresenter::openSelected() {
    if(!view)
        return;
    const QList<int> selected = view->selection();
    if(!selected.isEmpty())
        onItemActivated(selected.last());
}

void DirectoryPresenter::selectAll() {
    if(!model || !view)
        return;
    const int offset = parentOffset();
    const int count = mShowDirs ? model->totalCount() : model->fileCount();
    QList<int> list;
    for(int i = offset; i < offset + count; i++)
        list << i;
    // keep the most recently selected entry last, so it stays the focus
    const QList<int> current = view->selection();
    if(!current.isEmpty() && list.contains(current.last()))
        list.move(list.indexOf(current.last()), list.count() - 1);
    view->select(list);
}

bool DirectoryPresenter::selectByNameContaining(const QString& query) {
    if(!model || !view || query.isEmpty())
        return false;
    // The parent ".." tile is not a directory entry and is not searchable, so
    // matching runs over the model in view order: dirs first, then files.
    int offset = parentOffset();
    if(mShowDirs) {
        for(int i = 0; i < model->dirCount(); i++) {
            if(model->dirNameAt(i).contains(query, Qt::CaseInsensitive)) {
                selectAndFocus(offset + i);
                return true;
            }
        }
    }
    for(int i = 0; i < model->fileCount(); i++) {
        if(model->fileNameAt(i).contains(query, Qt::CaseInsensitive)) {
            selectAndFocus(offset + (mShowDirs ? model->dirCount() + i : i));
            return true;
        }
    }
    return false;
}

QString DirectoryPresenter::statusText() const {
    if(!view || !model)
        return "";

    QStringList paths = selectedPaths();
    qint64 selectedBytes = 0;
    QStringList selectedNames;
    QStringList selectedDetails;

    for(const QString &path : paths) {
        QFileInfo info(path);
        selectedBytes += info.size();
        selectedNames << info.fileName();
        selectedDetails << info.fileName() + " " + tg::bytesize::format(info.size());
    }

    QString text = QString::number(realObjectCount()) + " object(s) / " +
                   QString::number(paths.count()) + " object(s) selected";
    if(paths.count())
        text += " [" + tg::bytesize::format(selectedBytes) + "]";

    if(paths.count() == 1)
        text += "  " + selectedDetails.first();
    else if(paths.count() > 1)
        text += "  " + selectedNames.join(", ");

    return text;
}

void DirectoryPresenter::emitStatusText() {
    emit statusTextChanged(statusText());
}

void DirectoryPresenter::generateThumbnails(const QList<int>& indexes, int size, bool crop, bool force) {
    if(!view || !model)
        return;
    int offset = parentOffset();
    for(int i : indexes) {
        if(i == 0 && offset) {
            view->setThumbnail(i, createParentDirThumbnail(size));
        }
    }

    QList<ThumbnailTask> requestedTasks;
    const int dirs = mShowDirs ? model->dirCount() : 0;
    for(int i : indexes) {
        i -= offset;
        if(i < 0)
            continue;
        requestedTasks.append({i < dirs ? model->dirPathAt(i) : model->filePathAt(i - dirs), size});
    }

    // Register the whole batch first because memory hits deliver synchronously.
    // Scrolling replaces the outstanding set, a forced reload adds just one cell.
    QSet<ThumbnailTask> requested(requestedTasks.cbegin(), requestedTasks.cend());
    if(!force) {
        thumbnailer.keepOnlyQueuedTasks(requestedTasks);
        if(!requested.intersects(pendingThumbnails))
            completedThumbnails = 0;
        pendingThumbnails = std::move(requested);
    } else {
        pendingThumbnails.unite(requested);
    }
    reportThumbnailProgress();

    const bool previewFit = settings->folderViewPreviewFit();
    for(const auto &task : requestedTasks) {
        if(mShowDirs && model->indexOfDir(task.first) != -1)
            thumbnailer.getDirThumbnailAsync(task.first, size, previewFit, crop, force);
        else
            thumbnailer.getThumbnailAsync(task.first, size, crop, force);
    }
}

void DirectoryPresenter::reportThumbnailProgress() {
    const qint64 total = completedThumbnails + pendingThumbnails.size();
    emit thumbnailProgressChanged(total ? int(100LL * completedThumbnails / total) : -1);
}

void DirectoryPresenter::finishThumbnail(const QString &path, int size) {
    // A cancelled worker can still deliver. Only count current requests, including errors.
    if(!pendingThumbnails.remove({path, size}))
        return;
    ++completedThumbnails;
    reportThumbnailProgress();
    if(pendingThumbnails.isEmpty())
        completedThumbnails = 0;
}

void DirectoryPresenter::onThumbnailReady(std::shared_ptr<Thumbnail> thumb, QString filePath) {
    finishThumbnail(filePath, thumb->size());
    if(!view || !model)
        return;
    int index = model->indexOfFile(std::move(filePath));
    if(index == -1)
        return;
    view->setThumbnail(parentOffset() + (mShowDirs ? model->dirCount() + index : index), std::move(thumb));
}

void DirectoryPresenter::onDirThumbnailReady(std::shared_ptr<Thumbnail> thumb, QString dirPath) {
    finishThumbnail(dirPath, thumb->size());
    if(!view || !model)
        return;
    int index = model->indexOfDir(std::move(dirPath));
    if(index == -1)
        return;
    view->setThumbnail(parentOffset() + index, std::move(thumb));
}

void DirectoryPresenter::onItemActivated(int absoluteIndex) {
    if(!model)
        return;
    int offset = parentOffset();
    if(absoluteIndex == 0 && offset) {
        QString parentPath = parentDirPath();
        if(parentPath.isEmpty() || parentPath == model->directoryPath())
            return;
        // the "go up" path selects the folder we came from
        emit parentDirActivated();
        return;
    }
    absoluteIndex -= offset;
    if(absoluteIndex < 0)
        return;
    if(!mShowDirs) {
        emit fileActivated(model->filePathAt(absoluteIndex));
        return;
    }
    if(absoluteIndex < model->dirCount())
        emit dirActivated(model->dirPathAt(absoluteIndex));
    else
        emit fileActivated(model->filePathAt(absoluteIndex - model->dirCount()));
}

void DirectoryPresenter::onDraggedOut() {
    emit draggedOut(selectedPaths());
}

void DirectoryPresenter::onDraggedOver(int index) {
    if(!model || view->selection().contains(index))
        return;
    int viewIndex = index;
    int offset = parentOffset();
    if(index == 0 && offset) {
        view->setDragHover(viewIndex);
        return;
    }
    index -= offset;
    if(showDirs() && index >= 0 && index < model->dirCount())
        view->setDragHover(viewIndex);

}

void DirectoryPresenter::onSelectionChanged() {
    emitStatusText();
}

void DirectoryPresenter::onDroppedInto(const QMimeData *data, QObject *source, int targetIndex) {
    if(!data->hasUrls() || model->source() != SOURCE_DIRECTORY)
        return;

    // ignore drops into selected / current folder when we are the source of dropEvent
    if(source && (view->selection().contains(targetIndex) || targetIndex == -1) )
        return;
    // ignore drops into a file
    int offset = parentOffset();
    int modelIndex = targetIndex - offset;
    if(targetIndex == 0 && offset) {
        // parent dir is a valid drop target
    } else if(showDirs() && modelIndex >= model->dirCount()) {
        return;
    } else if(!showDirs() && targetIndex >= 0) {
        return;
    }

    QStringList pathList;
    QList<QUrl> urlList = data->urls();
    for(int i = 0; i < urlList.size(); ++i)
        pathList.append(urlList.at(i).toLocalFile());

    QString destDir;
    if(targetIndex == 0 && offset)
        destDir = parentDirPath();
    else if(showDirs() && modelIndex >= 0 && modelIndex < model->dirCount())
        destDir = model->dirPathAt(modelIndex);
    if(destDir.isEmpty()) // fallback to the current dir
        destDir = model->directoryPath();
    pathList.removeAll(destDir); // remove target dir from source list

    emit droppedInto(pathList, destDir);
}

void DirectoryPresenter::selectAndFocus(const QString& path) {
    if(!model || !view || path.isEmpty())
        return;
    if(model->containsDir(path) && showDirs()) {
        int dirIndex = model->indexOfDir(path);
        view->select(parentOffset() + dirIndex);
        view->focusOn(parentOffset() + dirIndex);
    } else if(model->containsFile(path)) {
        int fileIndex = parentOffset() + (showDirs() ? model->indexOfFile(path) + model->dirCount() : model->indexOfFile(path));
        view->select(fileIndex);
        view->focusOn(fileIndex);
    }
}

void DirectoryPresenter::selectAndFocus(int absoluteIndex) {
    if(!model || !view)
        return;
    view->select(absoluteIndex);
    view->focusOn(absoluteIndex);
}

bool DirectoryPresenter::hasParentDir() const {
    if(!mShowParentDir || !model || model->source() != SOURCE_DIRECTORY)
        return false;
    QDir dir(model->directoryPath());
    if(QDir::cleanPath(dir.absolutePath()) == QDir::cleanPath(QDir::rootPath()))
        return false;
    if(!dir.cdUp())
        return false;
    // With root browsing disabled the parent (now in dir) may be the unviewable
    // root - in that case there is no reachable parent to show a tile for.
    if(!settings->allowBrowseRoot() &&
       QDir::cleanPath(dir.absolutePath()) == QDir::cleanPath(QDir::rootPath()))
        return false;
    return true;
}

int DirectoryPresenter::parentOffset() const {
    return hasParentDir() ? 1 : 0;
}

QString DirectoryPresenter::parentDirPath() const {
    if(!model)
        return "";
    QDir dir(model->directoryPath());
    if(QDir::cleanPath(dir.absolutePath()) == QDir::cleanPath(QDir::rootPath()))
        return "";
    if(!dir.cdUp())
        return "";
    if(!settings->allowBrowseRoot() &&
       QDir::cleanPath(dir.absolutePath()) == QDir::cleanPath(QDir::rootPath()))
        return "";
    return dir.absolutePath();
}

int DirectoryPresenter::realObjectCount() const {
    if(!model)
        return 0;
    return mShowDirs ? model->totalCount() : model->fileCount();
}

std::shared_ptr<Thumbnail> DirectoryPresenter::createParentDirThumbnail(int size) {
    QPixmap source(":/res/icons/common/other/go-to-parent-dir.png");
    if(source.isNull())
        source = QPixmap(":/res/icons/common/buttons/panel/up16.png");
    source.setDevicePixelRatio(1.0);
    ImageLib::recolor(source, settings->folderViewParentIconColor());

    QPixmap *pixmap = new QPixmap(qRound(size * 1.10f), qRound(size * 1.10f));
    pixmap->fill(Qt::transparent);

    constexpr int kParentIconAnchorSize = 30;
    QSize iconSize(kParentIconAnchorSize, kParentIconAnchorSize);
    QPixmap scaled = source.scaled(iconSize, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    scaled.setDevicePixelRatio(1.0);
    QRect visibleBounds = visibleAlphaBounds(scaled.toImage());
    QRectF bounds = visibleBounds.isValid() ? QRectF(visibleBounds) : QRectF(scaled.rect());
    QPointF drawPos = QRectF(pixmap->rect()).center() - bounds.center();
    QPainter painter(pixmap);
    painter.drawPixmap(drawPos, scaled);
    painter.end();

    return std::shared_ptr<Thumbnail>(new Thumbnail("..", "Parent folder", size, std::shared_ptr<QPixmap>(pixmap), false));
}
