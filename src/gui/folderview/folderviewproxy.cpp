#include "folderviewproxy.h"

#include <QLabel>
#include <QProgressBar>
#include <QTimer>

class ThumbnailProgress final : public QWidget {
public:
    ThumbnailProgress() {
        auto *row = new QHBoxLayout(this);
        row->setContentsMargins(0, 0, 6, 0);
        row->setSpacing(8);
        label.setObjectName("thumbnailProgressLabel");
        setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Preferred);
        label.setAlignment(Qt::AlignRight | Qt::AlignVCenter);
        bar.setObjectName("thumbnailProgressBar");
        bar.setTextVisible(false);
        bar.setFixedSize(84, 3);
        row->addWidget(&label);
        row->addWidget(&bar, 0, Qt::AlignVCenter);
        hide();

        delay.setSingleShot(true);
        delay.setTimerType(Qt::PreciseTimer);
        connect(&delay, &QTimer::timeout, this, [this]() {
            setVisible(percent < 100);
        });
    }

    void setProgress(int value) {
        if(value == percent)
            return;
        percent = value;
        if(value < 0) {
            delay.stop();
            hide();
            return;
        }
        if(value == 100) {
            delay.stop();
            if(isHidden())
                return;
            delay.start(350);
        } else if(isHidden()) {
            // Fast batches should never flash the indicator.
            if(!delay.isActive())
                delay.start(500);
        } else {
            delay.stop();
        }
        label.setText(FolderViewProxy::tr("Thumbnails %1%").arg(value));
        bar.setValue(value);
    }

private:
    QLabel label;
    QProgressBar bar;
    QTimer delay;
    int percent = -1;
};

FolderViewProxy::FolderViewProxy(QWidget *parent)
    : QWidget(parent),
      folderView(nullptr)
{
    stateBuf.sortingMode = settings->sortingMode();
    statusFooter.reset(new InfoBarProxy(this));
    statusFooter->setProperty("styleClass", QStringLiteral("FolderViewStatusFooter"));
    layout.setContentsMargins(0,0,0,0);
    layout.setSpacing(0);
}

void FolderViewProxy::init() {
    // re-entrancy hazard: processEvents (see backlog)
    qApp->processEvents(); // chew through events in case we have something that alters stateBuf in queue
    QMutexLocker ml(&m);
    if(folderView)
        return;
    folderView.reset(new FolderView());
    folderView->setParent(this);
    ml.unlock();
    layout.addWidget(folderView.get());
    layout.addWidget(statusFooter.get());
    thumbnailProgress = new ThumbnailProgress;
    statusFooter->init(thumbnailProgress);
    statusFooter->setStatusText(statusText);
    statusFooter->setVisible(statusFooterVisible);
    this->setFocusProxy(folderView.get());
    this->setLayout(&layout);

    connect(folderView.get(), &FolderView::itemActivated, this, &FolderViewProxy::itemActivated);
    connect(folderView.get(), &FolderView::thumbnailsRequested, this, &FolderViewProxy::thumbnailsRequested);
    connect(folderView.get(), &FolderView::sortingSelected, this, &FolderViewProxy::sortingSelected);
    connect(folderView.get(), &FolderView::showFoldersChanged, this, &FolderViewProxy::showFoldersChanged);
    connect(folderView.get(), &FolderView::directorySelected, this, &FolderViewProxy::directorySelected);
    connect(folderView.get(), &FolderView::draggedOut, this, &FolderViewProxy::draggedOut);
    connect(folderView.get(), &FolderView::copyUrlsRequested, this, &FolderViewProxy::copyUrlsRequested);
    connect(folderView.get(), &FolderView::moveUrlsRequested, this, &FolderViewProxy::moveUrlsRequested);
    connect(folderView.get(), &FolderView::droppedInto, this, &FolderViewProxy::droppedInto);
    connect(folderView.get(), &FolderView::draggedOver, this, &FolderViewProxy::draggedOver);
    connect(folderView.get(), &FolderView::selectionChanged, this, &FolderViewProxy::selectionChanged);
    connect(folderView.get(), &FolderView::convertFormatRequested, this, &FolderViewProxy::convertFormatRequested);
    connect(folderView.get(), &FolderView::renameRequested, this, &FolderViewProxy::renameRequested);
    connect(folderView.get(), &FolderView::searchQueryChanged, this, &FolderViewProxy::searchQueryChanged);
    connect(folderView.get(), &FolderView::folderOperationRequested, this, &FolderViewProxy::folderOperationRequested);

    folderView->show();

    // apply buffer
    if(!stateBuf.directory.isEmpty())
        folderView->setDirectoryPath(stateBuf.directory);
    folderView->onFullscreenModeChanged(stateBuf.fullscreenMode);
    folderView->populate(stateBuf.itemCount);
    folderView->select(stateBuf.selection);
    // wait till layout stuff happens
    // before calling focusOn()
    // re-entrancy hazard: processEvents (see backlog)
    qApp->processEvents();
    folderView->focusOnSelection();
    folderView->onSortingChanged(stateBuf.sortingMode);
    if(selectionInfoProvider)
        folderView->setSelectionInfoProvider(selectionInfoProvider);
}

void FolderViewProxy::populate(int count) {
    QMutexLocker ml(&m);
    stateBuf.itemCount = count;
    if(folderView) {
        ml.unlock();
        folderView->populate(stateBuf.itemCount);
    } else {
        stateBuf.selection.clear();
    }
}

void FolderViewProxy::setThumbnail(int pos, std::shared_ptr<Thumbnail> thumb) {
    if(folderView) {
        folderView->setThumbnail(pos, thumb);
    }
}

void FolderViewProxy::select(QList<int> indices) {
    if(folderView) {
        folderView->select(indices);
    } else {
        stateBuf.selection = indices;
    }
}

void FolderViewProxy::select(int index) {
    if(folderView) {
        folderView->select(index);
    } else {
        stateBuf.selection.clear();
        stateBuf.selection << index;
    }
}

QList<int> FolderViewProxy::selection() {
    if(folderView) {
        return folderView->selection();
    } else {
        return stateBuf.selection;
    }
}

void FolderViewProxy::focusOn(int index) {
    if(folderView) {
        folderView->focusOn(index);
    }
}

void FolderViewProxy::focusOnSelection() {
    if(folderView) {
        folderView->focusOnSelection();
    }
}

void FolderViewProxy::setDirectoryPath(QString path) {
    if(folderView) {
        folderView->setDirectoryPath(path);
    } else {
        stateBuf.directory = path;
    }
}

void FolderViewProxy::insertItem(int index) {
    if(folderView) {
        folderView->insertItem(index);
    } else {
        stateBuf.itemCount++;
    }
}

void FolderViewProxy::removeItem(int index) {
    if(folderView) {
        folderView->removeItem(index);
    } else {
        stateBuf.itemCount--;
        stateBuf.selection.removeAll(index);
        for(int i=0; i < stateBuf.selection.count(); i++) {
            if(stateBuf.selection[i] > index)
                stateBuf.selection[i]--;
        }
        if(!stateBuf.selection.count())
            stateBuf.selection << ((index >= stateBuf.itemCount) ? stateBuf.itemCount - 1 : index);
    }
}

void FolderViewProxy::reloadItem(int index) {
    if(folderView)
        folderView->reloadItem(index);
}

void FolderViewProxy::setDragHover(int index) {
    if(folderView)
        folderView->setDragHover(index);
}

void FolderViewProxy::setSelectionInfoProvider(std::function<SelectionInfo()> provider) {
    if(folderView) {
        folderView->setSelectionInfoProvider(std::move(provider));
    } else {
        selectionInfoProvider = std::move(provider);
    }
}

void FolderViewProxy::addItem() {
    if(folderView) {
        folderView->addItem();
    } else {
        stateBuf.itemCount++;
    }
}

void FolderViewProxy::onFullscreenModeChanged(bool mode) {
    if(folderView) {
        folderView->onFullscreenModeChanged(mode);
    } else {
        stateBuf.fullscreenMode = mode;
    }
}

void FolderViewProxy::onSortingChanged(SortingMode mode) {
    if(folderView) {
        folderView->onSortingChanged(mode);
    } else {
        stateBuf.sortingMode = mode;
    }
}

void FolderViewProxy::setStatusText(const QString& text) {
    statusText = text;
    if(statusFooter)
        statusFooter->setStatusText(text);
}

void FolderViewProxy::setThumbnailProgress(int percent) {
    if(thumbnailProgress)
        thumbnailProgress->setProgress(percent);
}

void FolderViewProxy::setStatusFooterVisible(bool mode) {
    statusFooterVisible = mode;
    if(statusFooter)
        statusFooter->setVisible(mode);
}

void FolderViewProxy::startRename(const QString& name) {
    if(folderView)
        folderView->startRename(name);
}

void FolderViewProxy::startSearch() {
    if(folderView)
        folderView->startSearch();
}

void FolderViewProxy::navigate(GridNavigation direction) {
    if(folderView)
        folderView->navigate(direction);
}

void FolderViewProxy::zoomThumbnails(int steps) {
    if(folderView)
        folderView->zoomThumbnails(steps);
}

void FolderViewProxy::toggleTreeFocus() {
    if(folderView)
        folderView->toggleTreeFocus();
}

void FolderViewProxy::saveState() {
    // never built this session: the stored state stays as it was
    if(folderView)
        folderView->saveTreeState();
}

void FolderViewProxy::setSearchMatched(bool matched) {
    if(folderView)
        folderView->setSearchMatched(matched);
}

void FolderViewProxy::showEvent(QShowEvent *event) {
    init();
    QWidget::showEvent(event);
}
