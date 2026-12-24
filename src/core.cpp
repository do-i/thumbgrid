// Main controller: creates the components, sets up gui and actions;
// most communication between components goes through here.

#include "core.h"
#include "constants.h"

#include "platform/platformdesktop.h"
#include "utils/imagewriter.h"
#include "utils/logging.h"
#include "utils/apppaths.h"
#include "gui/dialogs/custommessagebox.h"

#include <QFile>
#include <QFileDialog>
#include <QImageReader>
#include <utility>

namespace {
// full UI is built after the first window shows; model load follows the GUI
constexpr int kSetupFullUiDelayMs = 50;
constexpr int kModelDelayLoadMs = 40;

// logs the main window's first paint once, then removes itself; only installed when perf logging is on
class PerfFirstPaintProbe : public QObject {
public:
    using QObject::QObject;
    bool eventFilter(QObject *watched, QEvent *event) override {
        if(event->type() == QEvent::Paint) {
            perfMark("startup_paint");
            watched->removeEventFilter(this);
            deleteLater();
        }
        return false;
    }
};
}

Core::Core()
    : QObject(),
      folderEndAction(FOLDER_END_NO_ACTION),
      loopSlideshow(false),
      mDrag(nullptr),
      slideshow(false),
      shuffle(false)
{
    loadTranslation();
    initGui();
    initComponents();
    connectComponents();
    initActions();
    readSettings();
    slideshowTimer.setSingleShot(true);
    connect(settings, &Settings::settingsChanged, this, &Core::readSettings);

    QVersionNumber lastVersion = settings->lastVersion();
    bool startupMessage = true;
    if(settings->firstRun())
        onFirstRun();
    else if(appVersion > lastVersion)
        onUpdate();
    else
        startupMessage = false;
    actionManager->restoreMissingPresetBindings();
    showUnboundShortcutsNotice(startupMessage ? tg::timing::kMessageLongMs * settings->messageDurationScale() / 100 : 0);
}

// one floating message at a time: wait out the welcome/update message instead of replacing it
void Core::showUnboundShortcutsNotice(int delayMs) {
    const int count = actionManager->unboundActionCount();
    if(count == 0)
        return;
    const QString text = tr("%n shortcut(s) unbound: see Settings > Controls", nullptr, count);
    QTimer::singleShot(delayMs, mw, [this, text] { mw->showWarning(text, tg::timing::kMessageLongMs); });
}

void Core::readSettings() {
    loopSlideshow = settings->loopSlideshow();
    folderEndAction = settings->folderEndAction();
    slideshowTimer.setInterval(settings->slideshowInterval());
    bool showDirs = (settings->folderViewMode() == FV_EXT_FOLDERS);
    if(folderViewPresenter.showDirs() != showDirs)
        folderViewPresenter.setShowDirs(showDirs);
    bool showOther = settings->showOtherFileTypes();
    if(showOther != mShowOtherFileTypes) {
        mShowOtherFileTypes = showOther;
        // deferred: the model's own settingsChanged slot may not have updated the filter yet
        if(model && !model->directoryPath().isEmpty()) {
            QTimer::singleShot(0, this, [this]() {
                model->setDirectory(model->directoryPath());
            });
        }
    }
    if(shuffle)
        syncRandomizer();
}

void Core::showGui() {
    if(mw && !mw->isVisible()) {
        mw->showDefault();
        perfMark("startup_show");
    }
    QTimer::singleShot(kSetupFullUiDelayMs, mw, &MW::setupFullUi);
}

void Core::initGui() {
    mw = new MW();
    mw->hide();
    if(logPerf().isDebugEnabled())
        mw->installEventFilter(new PerfFirstPaintProbe(mw));
}

void Core::attachModel(DirectoryModel *_model) {
    model.reset(_model);
    fileOps->setModel(model);
    thumbPanelPresenter.setModel(model);
    folderViewPresenter.setShowParentDir(true);
    folderViewPresenter.setModel(model);
    bool showDirs = (settings->folderViewMode() == FV_EXT_FOLDERS);
    folderViewPresenter.setShowDirs(showDirs);
    if(shuffle)
        syncRandomizer();
}

void Core::initComponents() {
    fileOps = new FileOperationsController(mw, this);
    // single-file removal goes through Core, which closes playing media first
    fileOps->setRemoveFileHandler([this](QString path, bool trash) {
        return removeFile(std::move(path), trash);
    });
    attachModel(new DirectoryModel());
}

void Core::connectComponents() {
    thumbPanelPresenter.setView(mw->getThumbnailPanel());
    connect(&thumbPanelPresenter, &DirectoryPresenter::fileActivated,
            this, &Core::onDirectoryViewFileActivated);
    connect(&thumbPanelPresenter, &DirectoryPresenter::dirActivated,
            this, &Core::loadPath);

    folderViewPresenter.setView(mw->getFolderView());
    connect(&folderViewPresenter, &DirectoryPresenter::fileActivated,
            this, &Core::onDirectoryViewFileActivated);
    connect(&folderViewPresenter, &DirectoryPresenter::dirActivated,
            this, &Core::loadPath);
    connect(&folderViewPresenter, &DirectoryPresenter::parentDirActivated,
            this, &Core::loadParentDir);

    connect(&folderViewPresenter, &DirectoryPresenter::draggedOut,
            this, qOverload<QStringList>(&Core::onDraggedOut));

    connect(&folderViewPresenter, &DirectoryPresenter::droppedInto,
            fileOps, &FileOperationsController::movePathsTo);
    connect(&folderViewPresenter, &DirectoryPresenter::statusTextChanged,
            mw, &MW::setFolderStatusText);
    connect(&folderViewPresenter, &DirectoryPresenter::thumbnailProgressChanged,
            mw->getFolderView().get(), &FolderViewProxy::setThumbnailProgress);
    // statusTextChanged fires on every grid selection change, so it retargets the File info popup
    connect(&folderViewPresenter, &DirectoryPresenter::statusTextChanged,
            this, &Core::retargetFileInfoDialog);

    connect(scriptManager, &ScriptManager::error, mw, &MW::showError);

    connect(mw, &MW::opened,                this, &Core::loadPath);
    connect(mw, &MW::droppedIn,             this, &Core::onDropIn);
    connect(mw, &MW::copyRequested,         this, &Core::copyCurrentFile);
    connect(mw, &MW::moveRequested,         this, &Core::moveCurrentFile);
    connect(mw, &MW::copyUrlsRequested,     fileOps, &FileOperationsController::copyPathsTo);
    connect(mw, &MW::moveUrlsRequested,     fileOps, &FileOperationsController::movePathsTo);
    connect(mw, &MW::convertFormatRequested, this, &Core::convertSelectionToFormat);
    connect(mw, &MW::cropRequested,         this, &Core::crop);
    connect(mw, &MW::saveAsClicked,         this, &Core::requestSavePath);
    connect(mw, &MW::saveRequested,         this, &Core::saveCurrentFile);
    connect(mw, &MW::saveAsRequested,       this, &Core::saveCurrentFileAs);
    connect(mw, &MW::resizeRequested,       this, &Core::resize);
    connect(mw, &MW::resizeCopiesRequested, this, &Core::resizeSelectionToCopies);
    connect(mw, &MW::renameRequested,       this, &Core::renameCurrentSelection);
    connect(mw, &MW::folderOperationRequested, this, &Core::onFolderOperation);
    connect(mw, &MW::searchQueryChanged,    this, &Core::searchFolderView);
    connect(mw, &MW::sortingSelected,       this, &Core::sortBy);
    connect(mw, &MW::showFoldersChanged,    this, &Core::setFoldersDisplay);
    connect(mw, &MW::discardEditsRequested, this, &Core::discardEdits);
    connect(mw, &MW::draggedOut,            this, qOverload<>(&Core::onDraggedOut));

    connect(mw, &MW::playbackFinished, this, &Core::onPlaybackFinished);

    connect(mw, &MW::scalingRequested, this, &Core::scalingRequest);
    connect(model->scaler, &Scaler::scalingFinished, this, &Core::onScalingFinished);

    connect(model.get(), &DirectoryModel::fileAdded,      this, &Core::onFileAdded);
    connect(model.get(), &DirectoryModel::fileRemoved,    this, &Core::onFileRemoved);
    connect(model.get(), &DirectoryModel::fileRenamed,    this, &Core::onFileRenamed);
    connect(model.get(), &DirectoryModel::fileModified,   this, &Core::onFileModified);
    connect(model.get(), &DirectoryModel::loaded,         this, &Core::onModelLoaded);
    connect(model.get(), &DirectoryModel::imageReady,     this, &Core::onModelItemReady);
    connect(model.get(), &DirectoryModel::imageUpdated,   this, &Core::onModelItemUpdated);
    connect(model.get(), &DirectoryModel::sortingChanged, this, &Core::onModelSortingChanged);
    connect(model.get(), &DirectoryModel::loadFailed,     this, &Core::onLoadFailed);
    connect(model.get(), &DirectoryModel::saveFinished,   this, &Core::onSaveFinished);

    connect(&slideshowTimer, &QTimer::timeout, this, &Core::nextImageSlideshow);
}

void Core::initActions() {
    connect(actionManager, &ActionManager::nextImage, this, &Core::nextImage);
    connect(actionManager, &ActionManager::prevImage, this, &Core::prevImage);
    connect(actionManager, &ActionManager::fitWindow, mw, &MW::fitWindow);
    connect(actionManager, &ActionManager::fitWidth, mw, &MW::fitWidth);
    connect(actionManager, &ActionManager::fitNormal, mw, &MW::fitOriginal);
    connect(actionManager, &ActionManager::fitWindowStretch, mw, &MW::fitWindowStretch);
    connect(actionManager, &ActionManager::toggleFitMode, mw, &MW::switchFitMode);
    connect(actionManager, &ActionManager::toggleFullscreen, mw, &MW::triggerFullScreen);
    connect(actionManager, &ActionManager::lockZoom, mw, &MW::toggleLockZoom);
    connect(actionManager, &ActionManager::lockView, mw, &MW::toggleLockView);
    // in the folder grid the zoom actions change the thumbnail size
    const QList<QPair<void (ActionManager::*)(), void (MW::*)()>> zooms{
        {&ActionManager::zoomIn, &MW::zoomIn}, {&ActionManager::zoomOut, &MW::zoomOut},
        {&ActionManager::zoomInCursor, &MW::zoomInCursor}, {&ActionManager::zoomOutCursor, &MW::zoomOutCursor}};
    for(const auto &zoom : zooms) {
        const auto viewerZoom = zoom.second;
        const int steps = (viewerZoom == &MW::zoomIn || viewerZoom == &MW::zoomInCursor) ? 1 : -1;
        connect(actionManager, zoom.first, this, [this, viewerZoom, steps]() {
            if(mw->currentViewMode() == MODE_FOLDERVIEW)
                mw->zoomFolderGrid(steps);
            else
                emit (mw->*viewerZoom)();
        });
    }
    connect(actionManager, &ActionManager::scrollUp, mw, &MW::scrollUp);
    connect(actionManager, &ActionManager::scrollDown, mw, &MW::scrollDown);
    connect(actionManager, &ActionManager::scrollLeft, mw, &MW::scrollLeft);
    connect(actionManager, &ActionManager::scrollRight, mw, &MW::scrollRight);
    connect(actionManager, &ActionManager::scrollUpFine, mw, &MW::scrollUpFine);
    connect(actionManager, &ActionManager::scrollDownFine, mw, &MW::scrollDownFine);
    connect(actionManager, &ActionManager::scrollLeftFine, mw, &MW::scrollLeftFine);
    connect(actionManager, &ActionManager::scrollRightFine, mw, &MW::scrollRightFine);
    connect(actionManager, &ActionManager::scrollOrPrevImage, mw, &MW::scrollOrPrevImage);
    connect(actionManager, &ActionManager::scrollOrNextImage, mw, &MW::scrollOrNextImage);
    const QList<void (ActionManager::*)()> sendToFolder{
        &ActionManager::sendToFolder1, &ActionManager::sendToFolder2, &ActionManager::sendToFolder3,
        &ActionManager::sendToFolder4, &ActionManager::sendToFolder5, &ActionManager::sendToFolder6,
        &ActionManager::sendToFolder7, &ActionManager::sendToFolder8, &ActionManager::sendToFolder9};
    for(int slot = 0; slot < sendToFolder.size(); slot++)
        connect(actionManager, sendToFolder.at(slot), mw, [this, slot]() { mw->sendToCopyFolder(slot); });
    connect(actionManager, &ActionManager::resize, this, &Core::showResizeDialog);
    connect(actionManager, &ActionManager::flipH, this, &Core::flipH);
    connect(actionManager, &ActionManager::flipV, this, &Core::flipV);
    connect(actionManager, &ActionManager::rotateLeft, this, &Core::rotateLeft);
    connect(actionManager, &ActionManager::rotateRight, this, &Core::rotateRight);
    connect(actionManager, &ActionManager::openSettings, mw, &MW::showSettings);
    connect(actionManager, &ActionManager::crop, this, &Core::toggleCropPanel);
    connect(actionManager, &ActionManager::setWallpaper, this, &Core::setWallpaper);
    connect(actionManager, &ActionManager::open, this, &Core::showOpenDialog);
    connect(actionManager, &ActionManager::save, this, &Core::saveCurrentFile);
    connect(actionManager, &ActionManager::saveAs, this, &Core::requestSavePath);
    connect(actionManager, &ActionManager::exit, this, &Core::close);
    connect(actionManager, &ActionManager::closeFullScreenOrExit, mw, &MW::closeFullScreenOrExit);
    connect(actionManager, &ActionManager::removeFile, this, &Core::removePermanent);
    connect(actionManager, &ActionManager::moveToTrash, this, &Core::moveToTrash);
    connect(actionManager, &ActionManager::copyFile, mw, &MW::triggerCopyOverlay);
    connect(actionManager, &ActionManager::moveFile, this, &Core::moveSelection);
    connect(actionManager, &ActionManager::jumpToFirst, this, &Core::jumpToFirst);
    connect(actionManager, &ActionManager::jumpToLast, this, &Core::jumpToLast);
    connect(actionManager, &ActionManager::runScript, this, &Core::runScript);
    connect(actionManager, &ActionManager::pauseVideo, mw, &MW::pauseVideo);
    connect(actionManager, &ActionManager::seekVideoForward, mw, &MW::seekVideoForward);
    connect(actionManager, &ActionManager::seekVideoBackward, mw, &MW::seekVideoBackward);
    connect(actionManager, &ActionManager::frameStep, mw, &MW::frameStep);
    connect(actionManager, &ActionManager::frameStepBack, mw, &MW::frameStepBack);
    connect(actionManager, &ActionManager::folderView, this, &Core::enableFolderView);
    connect(actionManager, &ActionManager::documentView, this, &Core::enableDocumentView);
    connect(actionManager, &ActionManager::toggleFolderView, this, &Core::toggleFolderView);
    connect(actionManager, &ActionManager::reloadImage, this, qOverload<>(&Core::reloadImage));
    connect(actionManager, &ActionManager::copyFileClipboard, this, &Core::copyFileClipboard);
    connect(actionManager, &ActionManager::cutFile, this, &Core::cutFileClipboard);
    connect(actionManager, &ActionManager::copyPathClipboard, this, &Core::copyPathClipboard);
    connect(actionManager, &ActionManager::renameFile, this, &Core::showRenameDialog);
    connect(actionManager, &ActionManager::createDirectory, this, &Core::createDirectory);
    connect(actionManager, &ActionManager::contextMenu, mw, &MW::showContextMenu);
    connect(actionManager, &ActionManager::toggleTransparencyGrid, mw, &MW::toggleTransparencyGrid);
    connect(actionManager, &ActionManager::sortByName, this, &Core::sortByName);
    connect(actionManager, &ActionManager::sortByTime, this, &Core::sortByTime);
    connect(actionManager, &ActionManager::sortBySize, this, &Core::sortBySize);
    connect(actionManager, &ActionManager::toggleImageInfo, this, &Core::toggleFileInfoDialog);
    connect(actionManager, &ActionManager::stripMetadata, this, &Core::stripMetadata);
    connect(actionManager, &ActionManager::findDuplicates, this, &Core::showDuplicateFinder);
    connect(actionManager, &ActionManager::toggleShuffle, this, &Core::toggleShuffle);
    connect(actionManager, &ActionManager::toggleScalingFilter, mw, &MW::toggleScalingFilter);
    connect(actionManager, &ActionManager::showInDirectory, this, &Core::showInDirectory);
    connect(actionManager, &ActionManager::toggleMute, mw, &MW::toggleMute);
    connect(actionManager, &ActionManager::toggleClip, mw, &MW::toggleClip);
    connect(actionManager, &ActionManager::clearClip, mw, &MW::clearClip);
    connect(actionManager, &ActionManager::setClipStart, mw, &MW::setClipStart);
    connect(actionManager, &ActionManager::setClipEnd, mw, &MW::setClipEnd);
    connect(actionManager, &ActionManager::toggleVideoLoop, mw, &MW::toggleVideoLoop);
    connect(actionManager, &ActionManager::volumeUp, mw, &MW::volumeUp);
    connect(actionManager, &ActionManager::volumeDown, mw, &MW::volumeDown);
    connect(actionManager, &ActionManager::toggleSlideshow, this, &Core::toggleSlideshow);
    connect(actionManager, &ActionManager::goUp, this, &Core::loadParentDir);
    connect(actionManager, &ActionManager::discardEdits, this, &Core::discardEdits);
    connect(actionManager, &ActionManager::nextDirectory, this, &Core::nextDirectory);
    connect(actionManager, &ActionManager::prevDirectory, this, qOverload<>(&Core::prevDirectory));
    connect(actionManager, &ActionManager::print, this, &Core::print);
    connect(actionManager, &ActionManager::toggleFullscreenInfoBar, this, &Core::toggleFullscreenInfoBar);
    connect(actionManager, &ActionManager::toggleStatusFooter, this, &Core::toggleStatusFooter);
    connect(actionManager, &ActionManager::pasteFile, this, &Core::pasteFile);
    connect(actionManager, &ActionManager::toggleFolderViewTopBar, this, &Core::toggleFolderViewTopBar);
    connect(actionManager, &ActionManager::openSelected, this, &Core::openSelected);
    connect(actionManager, &ActionManager::selectAll, this, &Core::selectAll);
    connect(actionManager, &ActionManager::startSearch, this, &Core::startSearch);
    const QList<QPair<void (ActionManager::*)(), GridNavigation>> gridMoves{
        {&ActionManager::selectPrevious, GridNavigation::Previous},
        {&ActionManager::selectNext,     GridNavigation::Next},
        {&ActionManager::selectAbove,    GridNavigation::Above},
        {&ActionManager::selectBelow,    GridNavigation::Below},
        {&ActionManager::selectPageUp,   GridNavigation::PageUp},
        {&ActionManager::selectPageDown, GridNavigation::PageDown},
        {&ActionManager::selectFirst,    GridNavigation::First},
        {&ActionManager::selectLast,     GridNavigation::Last}};
    for(const auto &move : gridMoves) {
        const GridNavigation direction = move.second;
        connect(actionManager, move.first, this, [this, direction]() { navigateGrid(direction); });
    }
    connect(actionManager, &ActionManager::togglePlacesPanel, this, &Core::togglePlacesPanel);
    connect(actionManager, &ActionManager::focusFolderTree, this, &Core::focusFolderTree);
}

void Core::loadTranslation() {
    if(!translator)
        translator = new QTranslator;
    QString localeName = settings->language();
    if(localeName == "system")
        localeName = QLocale::system().name();
    if(localeName.isEmpty() || localeName == "en_US") {
        QApplication::removeTranslator(translator);
        return;
    }
    // XDG data dirs, then the compiled-in path, then the build tree for uninstalled runs
#ifdef TRANSLATIONS_PATH
    QStringList trDirs = AppPaths::dataDirs(QStringLiteral("translations"), QStringLiteral(TRANSLATIONS_PATH));
#else
    QStringList trDirs = AppPaths::dataDirs(QStringLiteral("translations"));
#endif
    trDirs << QCoreApplication::applicationDirPath() + QStringLiteral("/translations");
    for(const QString &dir : std::as_const(trDirs)) {
        if(translator->load(dir + QLatin1Char('/') + localeName)) {
            QApplication::installTranslator(translator);
            return;
        }
    }
    qCWarning(logCore) << "Could not load translation" << localeName << "from any of" << trDirs;
}

void Core::onUpdate() {
    QVersionNumber lastVer = settings->lastVersion();


    if(lastVer < QVersionNumber(0,9,2)) {
        actionManager->resetDefaults("print");
        actionManager->resetDefaults("openSettings");
    }

    if(lastVer < QVersionNumber(0,9,0))
        settings->setScalingFilter(QI_FILTER_HIGH_QUALITY);

    actionManager->adjustFromVersion(lastVer);

    qCDebug(logCore) << "Updated: " << settings->lastVersion().toString() << ">" << appVersion.toString();
    mw->showMessage(tr("Updated: %1 > %2").arg(settings->lastVersion().toString(), appVersion.toString()), tg::timing::kMessageLongMs);
    settings->setLastVersion(appVersion);
}

void Core::onFirstRun() {
    mw->showMessage(tr("Welcome to ThumbGrid %1!").arg(appVersion.toString()), tg::timing::kMessageLongMs);
    settings->setFirstRun(false);
    settings->setLastVersion(appVersion);
}

void Core::toggleShuffle() {
    if(shuffle) {
        mw->showMessage(tr("Shuffle mode: off"));
    } else {
        syncRandomizer();
        mw->showMessage(tr("Shuffle mode: on"));
    }
    shuffle = !shuffle;
    updateInfoString();
}

void Core::toggleSlideshow() {
    if(slideshow) {
        stopSlideshow();
        mw->showMessage(tr("Slideshow: off"));

    } else {
        startSlideshow();
        // startSlideshow() can refuse (empty folder) and posts its own message
        if(slideshow)
            mw->showMessage(tr("Slideshow: on"));
    }
}

// Also reachable from the grid menu, so it must cope with an empty folder or nothing open.
// From the grid it starts at the highlighted file, read before the view switch.
void Core::startSlideshow() {
    if(slideshow)
        return;
    if(!model || model->isEmpty()) {
        mw->showMessage(tr("Folder is empty"));
        return;
    }
    QString startAt;
    if(mw->currentViewMode() == MODE_FOLDERVIEW) {
        auto selection = folderViewPresenter.selectedPaths();
        if(!selection.isEmpty() && model->containsFile(selection.first()))
            startAt = selection.first();
    }
    slideshow = true;
    mw->setLoopPlayback(false);
    enableDocumentView();
    // enableDocumentView() usually lands on it already
    if(!startAt.isEmpty() && startAt != state.currentFilePath)
        loadPath(startAt);
    startSlideshowTimer();
    updateInfoString();
}

void Core::stopSlideshow() {
    if(slideshow) {
        slideshow = false;
        mw->setLoopPlayback(true);
        slideshowTimer.stop();
        updateInfoString();
    }
}

void Core::onPlaybackFinished() {
    if(slideshow) {
        nextImageSlideshow();
    }
}

void Core::syncRandomizer() {
    if(model) {
        randomizer.setCount(model->fileCount());
        randomizer.shuffle();
        randomizer.setCurrent(model->indexOfFile(state.currentFilePath));
    }
}

void Core::onModelLoaded() {
    thumbPanelPresenter.reloadModel();
    folderViewPresenter.reloadModel();
    thumbPanelPresenter.selectAndFocus(state.currentFilePath);
    folderViewPresenter.selectAndFocus(state.currentFilePath);
    if(shuffle)
        syncRandomizer();
}

void Core::onDirectoryViewFileActivated(const QString& filePath) {
    // unrenderable "other" files stay in the folder view with a message
    if(settings->showOtherFileTypes()) {
        DocumentInfo info(filePath);
        if(info.type() == DocumentType::NONE) {
            mw->showMessage(tr("Cannot display this file type"));
            return;
        }
    }
    loadPath(filePath);
}

void Core::rotateLeft() {
    rotateByDegrees(-90);
}

void Core::rotateRight() {
    rotateByDegrees(90);
}

void Core::close() {
    mw->close();
}

void Core::removePermanent() {
    fileOps->removePaths(currentSelection(), false);
}

void Core::moveToTrash() {
    fileOps->removePaths(currentSelection(), true);
}


void Core::reloadImage() {
    reloadImage(selectedPath());
}

void Core::reloadImage(QString filePath) {
    if(model->isEmpty())
        return;
    model->reload(std::move(filePath));
}

// Removes all Exif/Iptc/Xmp metadata from the current file on disk (privacy).
void Core::stripMetadata() {
    stripMetadataAt(selectedPath());
}

// Rewrites the file irreversibly, so every route confirms. Takes a path because the File info window targets one file.
void Core::stripMetadataAt(const QString &path) {
    if(!model || model->isEmpty() || path.isEmpty())
        return;
    auto img = model->getImage(path);
    if(!img)
        return;
    // heif is STATIC but exiv2 cannot rewrite it; don't confirm an operation that can only fail
    if((img->type() != STATIC && img->type() != ANIMATED) ||
       !DocumentInfo::supportsMetadataWriting(path)) {
        mw->showMessage(tr("Cannot strip metadata from this file type"));
        return;
    }
    // titled like the button; the action keeps its old name for shortcut compatibility
    if(!mw->showConfirmation(tr("Clear metadata"),
                             tr("Permanently remove all metadata from \"%1\"?\n"
                                "This rewrites the file and cannot be undone.")
                                 .arg(QFileInfo(path).fileName()),
                             true))
        return;
    if(img->stripMetadata()) {
        reloadImage(path);
        // the selection did not change, so nothing else refreshes the open File info window
        retargetFileInfoDialog();
        mw->showMessageSuccess(tr("Metadata removed"));
    } else {
        mw->showMessage(tr("Could not remove metadata"));
    }
}

// Scoped removals: same gate, confirmation and refresh as stripMetadataAt(); the prompt names the scope.
void Core::removeAllExifAt(const QString &path) {
    runScopedMetadataRemoval(
        path, tr("Remove all Exif"),
        tr("Permanently remove every Exif tag from \"%1\"?\n"
           "XMP and the colour profile are not affected.\n"
           "This rewrites the file and cannot be undone."),
        &DocumentInfo::clearExifMetadata, tr("Exif removed"), tr("Could not remove Exif"));
}

void Core::removeAllXmpAt(const QString &path) {
    runScopedMetadataRemoval(
        path, tr("Remove all XMP"),
        tr("Permanently remove every XMP property from \"%1\"?\n"
           "Exif and the colour profile are not affected.\n"
           "This rewrites the file and cannot be undone."),
        &DocumentInfo::clearXmpMetadata, tr("XMP removed"), tr("Could not remove XMP"));
}

void Core::removeIccProfileAt(const QString &path) {
    runScopedMetadataRemoval(
        path, tr("Remove colour profile"),
        tr("Permanently remove the embedded colour profile from \"%1\"?\n"
           "Exif and XMP are not affected, but the image may be displayed with "
           "different colours afterwards.\n"
           "This rewrites the file and cannot be undone."),
        &DocumentInfo::clearIccProfile, tr("Colour profile removed"),
        tr("Could not remove the colour profile"));
}

void Core::runScopedMetadataRemoval(const QString &path, const QString &title,
                                    const QString &prompt, MetadataRemoval removal,
                                    const QString &okMessage, const QString &failMessage) {
    if(!model || model->isEmpty() || path.isEmpty())
        return;
    auto img = model->getImage(path);
    if(!img)
        return;
    if((img->type() != STATIC && img->type() != ANIMATED) ||
       !DocumentInfo::supportsMetadataWriting(path)) {
        mw->showMessage(tr("Cannot remove metadata from this file type"));
        return;
    }
    if(!mw->showConfirmation(title, prompt.arg(QFileInfo(path).fileName()), true))
        return;
    DocumentInfo docInfo(path);
    if((docInfo.*removal)()) {
        reloadImage(path);
        // the selection did not change, so nothing else refreshes the open File info window
        retargetFileInfoDialog();
        mw->showMessageSuccess(okMessage);
    } else {
        mw->showMessage(failMessage);
    }
}

// No confirmation: the user typed over a field showing the old value and can retype it.
void Core::saveXmpTagAt(const QString &path, const QString &key, const QStringList &values) {
    if(path.isEmpty() || !DocumentInfo::supportsXmpEditing(path))
        return;
    DocumentInfo docInfo(path);
    if(!docInfo.setEditableXmpTags({{key, values}})) {
        mw->showMessage(tr("Could not save XMP"));
        retargetFileInfoDialog();
        return;
    }
    reloadImage(path);
    retargetFileInfoDialog();
    mw->showMessageSuccess(tr("XMP saved"));
}

// exiv2 has no rename: erase the old key, then write the new one
void Core::saveCustomXmpAt(const QString &path, const QString &oldKey, const QString &newKey,
                           const QString &value, const QString &namespaceUri) {
    if(path.isEmpty() || !DocumentInfo::supportsXmpEditing(path) || newKey.isEmpty())
        return;
    DocumentInfo docInfo(path);
    bool ok = true;
    if(!oldKey.isEmpty() && oldKey != newKey)
        ok = docInfo.eraseXmpKey(oldKey);
    if(ok) {
        // a new prefix must register its namespace first (addCustomXmpProperty)
        const QStringList parts = newKey.split(QLatin1Char('.'));
        const bool known = parts.size() == 3 && DocumentInfo::isKnownXmpPrefix(parts.at(1));
        if(known && namespaceUri.isEmpty())
            ok = docInfo.setCustomXmpTags({{newKey, value}});
        else if(parts.size() == 3)
            ok = docInfo.addCustomXmpProperty(parts.at(1), parts.at(2), namespaceUri, value);
        else
            ok = false;
    }
    if(!ok) {
        mw->showMessage(tr("Could not save property"));
        retargetFileInfoDialog();
        return;
    }
    reloadImage(path);
    retargetFileInfoDialog();
    mw->showMessageSuccess(tr("Property saved"));
}

// No confirmation: switching the remove toggle on is the deliberate act.
void Core::removeCustomXmpAt(const QString &path, const QString &key) {
    if(path.isEmpty() || !DocumentInfo::supportsXmpEditing(path) || key.isEmpty())
        return;
    DocumentInfo docInfo(path);
    if(!docInfo.eraseXmpKey(key)) {
        mw->showMessage(tr("Could not remove property"));
        retargetFileInfoDialog();
        return;
    }
    reloadImage(path);
    retargetFileInfoDialog();
    mw->showMessageSuccess(tr("Property removed"));
}

// No confirmation: a single field is recoverable by retyping it.
void Core::saveMetadataTagAt(const QString &path, const QString &key, const QString &value) {
    if(path.isEmpty() || !DocumentInfo::supportsMetadataEditing(path))
        return;
    DocumentInfo docInfo(path);
    if(!docInfo.setEditableTags({{key, value}})) {
        mw->showMessage(tr("Could not save metadata"));
        // restore the rejected field to what is on disk
        retargetFileInfoDialog();
        return;
    }
    // reload image and tag maps before retargeting, or the window shows pre-edit values
    reloadImage(path);
    retargetFileInfoDialog();
    mw->showMessageSuccess(tr("Metadata saved"));
}

void Core::enableFolderView() {
    if(mw->currentViewMode() == MODE_FOLDERVIEW) {
        loadParentDir();
        return;
    }
    stopSlideshow();
    mw->enableFolderView();
}

void Core::enableDocumentView() {
    if(mw->currentViewMode() == MODE_DOCUMENT)
        return;
    mw->enableDocumentView();
    if(model && model->fileCount() && state.currentFilePath == "") {
        auto selection = folderViewPresenter.selectedPaths();
        auto selected = selection.isEmpty() ? "" : selection.first();
        // if it is a directory - ignore and just open the first file
        if(model->containsFile(selected))
            loadPath(selected);
        else
            loadPath(model->firstFile());
    }
}

void Core::toggleFolderView() {
    if(mw->currentViewMode() == MODE_FOLDERVIEW)
        enableDocumentView();
    else
        enableFolderView();
}

void Core::toggleFolderViewTopBar() {
    settings->setFolderViewTopBar(!settings->folderViewTopBar());
    settings->sendChangeNotification();
}

// grid-only actions: open the selected item, select every entry, type-to-search
void Core::openSelected() {
    if(mw->currentViewMode() == MODE_FOLDERVIEW)
        folderViewPresenter.openSelected();
}

void Core::selectAll() {
    if(mw->currentViewMode() == MODE_FOLDERVIEW)
        folderViewPresenter.selectAll();
}

void Core::startSearch() {
    if(mw->currentViewMode() == MODE_FOLDERVIEW)
        mw->startFolderSearch();
}

void Core::navigateGrid(GridNavigation direction) {
    if(mw->currentViewMode() == MODE_FOLDERVIEW)
        mw->navigateFolderGrid(direction);
}

void Core::togglePlacesPanel() {
    settings->setPlacesPanel(!settings->placesPanel());
    settings->sendChangeNotification();
}

void Core::focusFolderTree() {
    if(mw->currentViewMode() == MODE_FOLDERVIEW)
        mw->toggleFolderTreeFocus();
}

void Core::copyFileClipboard() {
    // folder view copies the selection as a file list; image view also copies the pixels
    if(mw->currentViewMode() == MODE_FOLDERVIEW) {
        copySelectionToClipboard(false);
        return;
    }
    if(model->isEmpty())
        return;

    QMimeData* mimeData = getMimeDataForImage(model->getImage(selectedPath()), TARGET_CLIPBOARD);

    // mimeData->text() should already contain an url
    QByteArray gnomeFormat = QByteArray("copy\n").append(QUrl(mimeData->text()).toEncoded());
    mimeData->setData("x-special/gnome-copied-files", gnomeFormat);
    mimeData->setData("application/x-kde-cutselection", "0");

    QApplication::clipboard()->setMimeData(mimeData);
    mw->showMessage(tr("File copied"));
}

void Core::cutFileClipboard() {
    copySelectionToClipboard(true);
}

// file list plus gnome/KDE markers, so file managers (and pasteFile()) understand it
void Core::copySelectionToClipboard(bool cut) {
    QStringList paths = currentSelection();
    if(paths.isEmpty())
        return;

    QMimeData *mimeData = new QMimeData();
    QList<QUrl> urls;
    QByteArray gnomeFormat = cut ? QByteArray("cut\n") : QByteArray("copy\n");
    for(int i = 0; i < paths.size(); i++) {
        QUrl url = QUrl::fromLocalFile(paths.at(i));
        urls << url;
        if(i)
            gnomeFormat.append('\n');
        gnomeFormat.append(url.toEncoded());
    }
    mimeData->setUrls(urls);
    mimeData->setData("x-special/gnome-copied-files", gnomeFormat);
    mimeData->setData("application/x-kde-cutselection", cut ? "1" : "0");

    QApplication::clipboard()->setMimeData(mimeData);
    if(cut)
        mw->showMessage(paths.count() > 1 ? tr("%1 items cut").arg(paths.count()) : tr("Item cut"));
    else
        mw->showMessage(paths.count() > 1 ? tr("%1 items copied").arg(paths.count()) : tr("Item copied"));
}

// Copy or move (cut) per the clipboard markers; falls back to opening the clipboard content.
void Core::pasteFile() {
    auto cb = QApplication::clipboard();
    auto mimeData = cb->mimeData();
    if(!mimeData)
        return;

    // paste into the open folder even when it has no images (isEmpty() counts images only)
    QString destDirectory = model ? model->directoryPath() : "";

    // gather local file paths from the clipboard
    QStringList paths;
    if(mimeData->hasUrls()) {
        for(auto &url : mimeData->urls()) {
            QString localPath = url.toLocalFile();
            if(!localPath.isEmpty())
                paths << localPath;
        }
    }

    // nothing to paste, or no folder: open a url / save a clipboard image instead
    if(paths.isEmpty() || destDirectory.isEmpty()) {
        openFromClipboard();
        return;
    }

    // detect a "cut" operation (move) via the gnome / kde clipboard markers
    bool cut = false;
    if(mimeData->hasFormat("x-special/gnome-copied-files")) {
        QByteArray data = mimeData->data("x-special/gnome-copied-files");
        cut = data.startsWith("cut");
    } else if(mimeData->hasFormat("application/x-kde-cutselection")) {
        cut = mimeData->data("application/x-kde-cutselection").trimmed() == "1";
    }

    // drop entries that are already in the destination (nothing to do there)
    QStringList toPaste;
    QDir destDir(destDirectory);
    for(auto &path : paths) {
        QFileInfo fi(path);
        if(!fi.exists() && !fi.isSymLink())
            continue;
        if(QDir(fi.absolutePath()) == destDir)
            continue;
        toPaste << path;
    }
    if(toPaste.isEmpty()) {
        mw->showMessage(tr("Nothing to paste"));
        return;
    }

    if(cut) {
        // a cut deletes from the source, so confirm like movePathsTo; declining keeps the clipboard
        if(!fileOps->movePathsTo(toPaste, destDirectory))
            return;
        // a move across filesystems continues in the background and reports when it is done
        if(!fileOps->isMoveRunning())
            mw->showMessage(toPaste.count() > 1 ? tr("%1 items moved").arg(toPaste.count()) : tr("Item moved"));
    } else {
        // no prompt for a plain paste; on refusal keep the clipboard so it can be retried
        if(!fileOps->interactiveCopy(toPaste, destDirectory))
            return;
        mw->showMessage(toPaste.count() > 1 ? tr("%1 items pasted").arg(toPaste.count()) : tr("Item pasted"));
    }
    // one-shot paste: a second paste of moved (or copied) files would fail or duplicate
    QApplication::clipboard()->clear();
}

void Core::copyPathClipboard() {
    // guard on the selection, not isEmpty() (images only); one path per line
    copyPathsToClipboard(currentSelection());
}

void Core::copyPathsToClipboard(const QStringList& paths) {
    if(paths.isEmpty())
        return;
    QApplication::clipboard()->setText(paths.join("\n"));
    mw->showMessage(paths.count() > 1 ? tr("%1 paths copied").arg(paths.count()) : tr("Path copied"));
}

// a tree menu item: acts on the folder it was opened for, not on the grid selection
void Core::onFolderOperation(TreeFolderOp op, const QString& path, const QString& arg) {
    switch(op) {
    case TreeFolderOp::CopyPath:
        copyPathsToClipboard({path});
        break;
    case TreeFolderOp::NewFolder:
        createFolderIn(path, arg);
        break;
    case TreeFolderOp::Rename:
        renameFolder(path, arg);
        break;
    case TreeFolderOp::Trash:
    case TreeFolderOp::Delete:
        removeFolder(path, op == TreeFolderOp::Trash);
        break;
    }
}

// the folder shown in the grid is path or lies below it
bool Core::currentFolderIsWithin(const QString& path) const {
    if(!model || model->directoryPath().isEmpty())
        return false;
    const QString current = QDir::cleanPath(model->directoryPath());
    const QString folder = QDir::cleanPath(path);
    return current == folder || current.startsWith(folder + QLatin1Char('/'));
}

// the folder keeps its place in the grid's listing when it is shown there; the app follows a renamed current folder
void Core::renameFolder(const QString& path, const QString& newName) {
    if(!model || isProtectedTreeFolder(path))
        return;
    FileOpResult result;
    model->renameEntry(path, newName, false, result);
    outputError(result);
    if(result != FileOpResult::SUCCESS || !currentFolderIsWithin(path))
        return;
    const QString oldPath = QDir::cleanPath(path);
    const QString newPath = QFileInfo(oldPath).absolutePath() + "/" + newName;
    loadPath(newPath + QDir::cleanPath(model->directoryPath()).mid(oldPath.length()));
}

// the grid's confirmation, error and removal paths; if that took the current folder away, go up to one that exists
void Core::removeFolder(const QString& path, bool trash) {
    if(!model || isProtectedTreeFolder(path))
        return;
    const bool wasCurrent = currentFolderIsWithin(path);
    fileOps->removePaths({path}, trash);
    if(wasCurrent && !QFileInfo::exists(model->directoryPath()))
        loadParentDir();
}

void Core::openFromClipboard() {
    auto cb = QApplication::clipboard();
    auto mimeData = cb->mimeData();
    if(!mimeData)
        return;
    qCDebug(logCore) << "=====================================";
    qCDebug(logCore) << "hasUrls:" << mimeData->hasUrls();
    qCDebug(logCore) << "hasImage:" << mimeData->hasImage();
    qCDebug(logCore) << "hasText:" << mimeData->hasText();

    qCDebug(logCore) << "TEXT:" << cb->text();

    if(mimeData->hasUrls()) {
        auto url = mimeData->urls().first();
        QString path = url.toLocalFile();
        if(path.isEmpty()) {
            qCWarning(logCore) << "Could not load url:" << url;
            qCWarning(logCore) << "Currently only local files are supported.";
        } else if(loadPath(path)) {
            return;
        }
    }
    // try to save buffer image then open
    if(mimeData->hasImage()) {
        auto image = cb->image();
        if(image.isNull())
            return;
        QString destPath;
        if(!model->isEmpty())
            destPath = model->directoryPath() + "/";
        else
            destPath = QDir::homePath() + "/";
        destPath.append("clipboard.png");
        destPath = mw->getSaveFileName(destPath);
        if(destPath.isEmpty())
            return;

        const QString ext = QFileInfo(destPath).suffix();
        ImageWriteJob job;
        job.image = image;
        job.destPath = destPath;
        job.format = ext.toLower().toLatin1();
        job.quality = ImageWriter::qualityFor(ext);
        if(ImageWriter::write(job))
            loadPath(destPath);
    }
}

void Core::onDropIn(const QMimeData *mimeData, QObject* source) {
    if(source == this)
        return;
    // check for our needed mime type, here a file or a list of files
    if(mimeData->hasUrls()) {
        QStringList pathList;
        QList<QUrl> urlList = mimeData->urls();
        // extract the local paths of the files
        for(int i = 0; i < urlList.size(); ++i)
            pathList.append(urlList.at(i).toLocalFile());
        // try to open first file in the list
        loadPath(pathList.first());
    }
}

// drag the image out of the program
void Core::onDraggedOut() {
    onDraggedOut(currentSelection());
}

void Core::onDraggedOut(QStringList paths) {
    if(paths.isEmpty())
        return;
    QMimeData *mimeData;
    // single selection, image
    if(paths.count() == 1 && model->containsFile(paths.first())) {
        mimeData = getMimeDataForImage(model->getImage(paths.last()), TARGET_DROP);
    } else { // multi-selection, or single directory. drag urls
        mimeData = new QMimeData();
        QList<QUrl> urlList;
        for(const auto& path : paths)
            urlList << QUrl::fromLocalFile(path);
        mimeData->setUrls(urlList);
    }
    mDrag = new QDrag(this);
    mDrag->setMimeData(mimeData);
    mDrag->exec(Qt::CopyAction | Qt::MoveAction | Qt::LinkAction, Qt::CopyAction);
}

QMimeData *Core::getMimeDataForImage(const std::shared_ptr<Image>& img, MimeDataTarget target) {
    QMimeData* mimeData = new QMimeData();
    if(!img)
        return mimeData;
    QString path = img->filePath();
    if(img->type() == STATIC) {
        if(img->isEdited()) {
            // Session-lifetime export dir: receivers read the file after we return, so it lives until Core dies.
            // Settings::setupCache() sweeps leftovers from a crash.
            if(!mExportTmpDir) {
                mExportTmpDir = std::make_unique<QTemporaryDir>(settings->tmpDir() + tg::fmt::kExportDirPrefix);
                if(mExportTmpDir->isValid()) {
                    // owner-only, so nothing else can reach the exported image while it is on disk
                    QFile::setPermissions(mExportTmpDir->path(),
                                           QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
                    // held until Core dies so other instances' startup sweep skips this dir
                    mExportTmpLock = std::make_unique<QLockFile>(mExportTmpDir->filePath(QString(tg::fmt::kScratchLockName)));
                    mExportTmpLock->setStaleLockTime(0);
                    if(!mExportTmpLock->tryLock(0)) {
                        qCWarning(logCore) << "Could not lock edited-image export dir" << mExportTmpDir->path();
                        mExportTmpLock.reset();
                    }
                } else {
                    qCWarning(logCore) << "Could not create temp dir for edited-image export; using original file path";
                    mExportTmpDir.reset();
                }
            }
            if(mExportTmpDir) {
                // unique per export so overlapping exports never collide
                QString exportPath = mExportTmpDir->filePath(QStringLiteral("export-%1.png").arg(mExportFileCounter++));
                // use faster compression for drag'n'drop
                int pngQuality = (target == TARGET_DROP) ? 80 : ImageWriter::qualityFor(QStringLiteral("png"));
                if(img->getImage()->save(exportPath, nullptr, pngQuality))
                    path = exportPath;
                else
                    // never fall through silently: the consumer would get the file without the edits
                    qCWarning(logCore) << "Could not write edited-image export to" << exportPath
                                       << "- handing over the unedited original instead";
            }
        }
    }
    // !!! using setImageData() while doing drag'n'drop hangs Xorg !!!
    // clipboard only!
    if(img->type() != VIDEO && target == TARGET_CLIPBOARD)
        mimeData->setImageData(*img->getImage().get());
    mimeData->setUrls({QUrl::fromLocalFile(path)});
    return mimeData;
}

void Core::sortBy(SortingMode mode) {
    model->setSortingMode(mode);
}

void Core::setFoldersDisplay(bool mode) {
    if(folderViewPresenter.showDirs() != mode)
        folderViewPresenter.setShowDirs(mode);
}

// type-ahead: the view owns the query; resolve it against the model
void Core::searchFolderView(const QString& query) {
    mw->setFolderViewSearchMatched(folderViewPresenter.selectByNameContaining(query));
}

void Core::renameCurrentSelection(const QString& newName) {
    // the selection may be a folder in a folder with no images
    if(selectedPath().isEmpty() || newName.isEmpty())
        return;
    FileOpResult result;
    model->renameEntry(selectedPath(), newName, false, result);
    if(result == FileOpResult::DESTINATION_DIR_EXISTS || result == FileOpResult::INVALID_NAME) {
        // keep the editor open with the rejected text so it can be corrected
        mw->toggleRenameOverlay(newName);
    } else if(result == FileOpResult::DESTINATION_FILE_EXISTS) {
        if(mw->showConfirmation(tr("File exists"), tr("Overwrite file?"), true)) {
            model->renameEntry(selectedPath(), newName, true, result);
        } else {
            mw->toggleRenameOverlay(newName);
        }
    }
    outputError(result);
}

FileOpResult Core::removeFile(const QString& filePath, bool trash) {
    if(model->isEmpty())
        return FileOpResult::NOTHING_TO_DO;

    bool reopen = false;
    std::shared_ptr<Image> img;
    if(state.currentFilePath == filePath) {
        img = model->getImage(filePath);
        if(img->type() == ANIMATED || img->type() == VIDEO) {
            mw->closeImage();
            reopen = true;
        }
    }
    FileOpResult result;
    model->removeFile(filePath, trash, result);
    if(result != FileOpResult::SUCCESS && reopen)
        guiSetImage(img);
    return result;
}

void Core::onFileRemoved(const QString& filePath, int index) {
    if(model->isEmpty()) {
        mw->closeImage();
        state.hasActiveImage = false;
        state.currentFilePath = "";
    }
    // image mode && removed current file
    if(state.currentFilePath == filePath) {
        if(mw->currentViewMode() == MODE_DOCUMENT) {
            if(!loadFileIndex(index, true, settings->usePreloader()))
                loadFileIndex(--index, true, settings->usePreloader());
        } else {
            state.hasActiveImage = false;
            state.currentFilePath = "";
        }
    }
    updateInfoString();
}

void Core::onFileRenamed(const QString& fromPath, int /*indexFrom*/, const QString& /*toPath*/, int indexTo) {
    if(state.currentFilePath == fromPath) {
        loadFileIndex(indexTo, true, settings->usePreloader());
    }
}

void Core::onFileAdded(const QString& filePath) {
    Q_UNUSED(filePath)
    updateInfoString();
    if(model->fileCount() == 1 && state.currentFilePath == "")
        loadFileIndex(0, false, settings->usePreloader());
}

// intentionally empty: DirectoryModel reloads cached images and the presenters refresh thumbnails
void Core::onFileModified(const QString& filePath) {
    Q_UNUSED(filePath)
}

void Core::outputError(const FileOpResult &error) const {
    if(error == FileOpResult::SUCCESS || error == FileOpResult::NOTHING_TO_DO)
        return;
    mw->showError(FileOperations::decodeResult(error));
    qCWarning(logCore) << FileOperations::decodeResult(error);
}

void Core::showOpenDialog() {
    mw->showOpenDialog(model->directoryPath());
}

void Core::showInDirectory() {
    if(!model)
        return;
    PlatformDesktop::showInDirectory(selectedPath(), model->directoryPath());
}

// Writes a converted copy next to each selected static image; others are skipped.
void Core::convertSelectionToFormat(QString format) {
    if(!model || model->isEmpty())
        return;
    fileOps->convertToFormat(currentSelection(), std::move(format));
}

void Core::moveCurrentFile(const QString& destDirectory) {
    if(model->isEmpty())
        return;
    // pause updates to avoid flicker
    mw->setUpdatesEnabled(false);
    // move fails during file playback, so we close it temporarily
    mw->closeImage();
    FileOpResult result = fileOps->copyOrMoveFile(selectedPath(), destDirectory, true);
    if(result != FileOpResult::SUCCESS) {
        guiSetImage(model->getImage(selectedPath()));
        updateInfoString();
        if(result != FileOpResult::DESTINATION_FILE_EXISTS)
            outputError(result);
    }
    mw->setUpdatesEnabled(true);
    mw->repaint();
}

// folder view asks for a destination directly; document view uses the overlay
void Core::moveSelection() {
    if(mw->currentViewMode() == MODE_FOLDERVIEW) {
        if(!model)
            return;
        QStringList selection = currentSelection();
        if(selection.isEmpty())
            return;
        QString destDir = QFileDialog::getExistingDirectory(mw, tr("Move to"), model->directoryPath());
        if(destDir.isEmpty())
            return;
        // FileOperationsController canonicalizes and enforces containment for every route
        fileOps->movePathsTo(selection, destDir);
    } else {
        mw->triggerMoveOverlay();
    }
}

void Core::copyCurrentFile(const QString& destDirectory) {
    if(model->isEmpty())
        return;
    FileOpResult result = fileOps->copyOrMoveFile(selectedPath(), destDirectory, false);
    if(result != FileOpResult::SUCCESS && result != FileOpResult::DESTINATION_FILE_EXISTS)
        outputError(result);
}

void Core::toggleCropPanel() {
    if(model->isEmpty())
        return;
    if(mw->isCropPanelActive() || state.hasActiveImage)
        mw->triggerCropPanel();
}

void Core::toggleFullscreenInfoBar() {
    mw->toggleFullscreenInfoBar();
}

void Core::toggleStatusFooter() {
    settings->setInfoBarWindowed(!settings->infoBarWindowed());
    settings->sendChangeNotification();
}

void Core::requestSavePath() {
    if(model->isEmpty())
        return;
    mw->showSaveDialog(selectedPath());
}

void Core::showResizeDialog() {
    if(model->isEmpty())
        return;
    if(mw->currentViewMode() == MODE_FOLDERVIEW) {
        // the grid writes resized copies; an in-place edit would never be shown or saved
        QStringList images = FileOperationsController::expandSelectedFolders(currentSelection());
        QSize seed;
        // seed from the most recently selected image; header only, no decode
        for(auto it = images.crbegin(); it != images.crend() && !seed.isValid(); ++it) {
            DocumentInfo info(*it);
            if(info.type() != STATIC)
                continue;
            QSize size = QImageReader(*it).size();
            // the loader bakes exif rotation into the pixels; match it
            if(info.exifOrientation() >= 5)
                size.transpose();
            if(!size.isEmpty())
                seed = size;
        }
        if(!seed.isValid()) {
            mw->showMessage(tr("Nothing to resize"));
            return;
        }
        mw->showResizeCopiesDialog(seed, images.size());
        return;
    }
    auto img = model->getImage(selectedPath());
    if(img)
        mw->showResizeDialog(img->size());
}

// ---------------------------------------------------------------- image operations

std::shared_ptr<ImageStatic> Core::getEditableImage(const QString &filePath) {
    return std::dynamic_pointer_cast<ImageStatic>(model->getImage(filePath));
}

template<typename... Args>
void Core::edit_template(const std::function<std::unique_ptr<QImage>(std::shared_ptr<const QImage>, Args...)>& editFunc, Args&&... as) {
    if(model->isEmpty())
        return;
    // an unsaved edit of the shown image; the user saves (or discards) it
    for(const auto& path : currentSelection()) {
        auto img = getEditableImage(path);
        if(!img)
            continue;
        img->setEditedImage(std::unique_ptr<const QImage>( editFunc(img->getImage(), as...).release() ));
        model->updateImage(path, std::static_pointer_cast<Image>(img));
    }
    updateInfoString();
}

// Flip/rotate are picture-view edits saved deliberately; the grid ignores them.
void Core::flipH() {
    if(mw->currentViewMode() == MODE_FOLDERVIEW)
        return;
    edit_template({ ImageLib::flippedH });
}

void Core::flipV() {
    if(mw->currentViewMode() == MODE_FOLDERVIEW)
        return;
    edit_template({ ImageLib::flippedV });
}

void Core::rotateByDegrees(int degrees) {
    if(mw->currentViewMode() == MODE_FOLDERVIEW)
        return;
    edit_template({ ImageLib::rotated }, degrees);
}

void Core::resize(QSize size) {
    // the dialog stores its filter choice before emitting
    edit_template({ ImageLib::scaled }, size, settings->resizeFilter());
}

void Core::resizeSelectionToCopies(ResizeSpec spec) {
    if(model->isEmpty())
        return;
    fileOps->resizeToCopies(currentSelection(), spec);
}

void Core::crop(QRect rect) {
    if(mw->currentViewMode() == MODE_FOLDERVIEW)
        return;
    edit_template({ ImageLib::cropped }, rect);
}

// ---------------------------------------------------------------- image operations ^

void Core::saveCurrentFile() {
    saveCurrentFileAs(selectedPath());
}

// encoding can take seconds, so still images are written on a worker (overlay shows busy)
void Core::saveCurrentFileAs(const QString& destPath) {
    if(model->isEmpty())
        return;
    const QString filePath = selectedPath();
    // already writing this one; a second save would only repeat it
    if(model->isSaving(filePath))
        return;
    if(model->saveFileAsync(filePath, destPath)) {
        syncSaveOverlay();
        return;
    }
    // anything the worker does not take (animations, refused formats)
    onSaveFinished(filePath, destPath, model->saveFile(filePath, destPath));
}

void Core::onSaveFinished(const QString& filePath, const QString& destPath, bool success) {
    if(!success) {
        syncSaveOverlay();
        mw->showError(tr("Could not save file"));
        return;
    }
    // switch to the new file, unless the user has moved on meanwhile
    if(filePath == state.currentFilePath && model->containsFile(destPath) && filePath != destPath) {
        discardEdits();
        if(mw->currentViewMode() == MODE_DOCUMENT)
            loadPath(destPath);
    }
    syncSaveOverlay();
    mw->showMessageSuccess(tr("File saved"));
    updateInfoString();
}

void Core::discardEdits() {
    if(model->isEmpty())
        return;
    // the edit is being written; dropping it now would leave the shown image
    // disagreeing with the file
    if(model->isSaving(selectedPath()))
        return;

    std::shared_ptr<Image> img = model->getImage(selectedPath());
    if(img && img->type() == STATIC) {
        auto imgStatic = dynamic_cast<ImageStatic *>(img.get());
        imgStatic->discardEditedImage();
        model->updateImage(selectedPath(), img);
    }
    mw->hideSaveOverlay();
}

// visible while the shown image has unsaved edits, busy while it is being written
void Core::syncSaveOverlay() {
    const QString &path = state.currentFilePath;
    syncSaveOverlay(model->isLoaded(path) ? model->getImage(path) : nullptr);
}

void Core::syncSaveOverlay(const std::shared_ptr<Image>& img) {
    if(!img || !img->isEdited()) {
        mw->hideSaveOverlay();
        return;
    }
    mw->showSaveOverlay();
    mw->setSaveOverlayBusy(model->isSaving(img->filePath()));
}

QString Core::selectedPath() {
    if(!model)
        return "";
    else if(mw->currentViewMode() == MODE_FOLDERVIEW) {
        auto selection = folderViewPresenter.selectedPaths();
        return selection.isEmpty() ? "" : selection.last();
    } else
        return state.currentFilePath;
}

QStringList Core::currentSelection() {
    if(!model)
        return QStringList();
    else if(mw->currentViewMode() == MODE_FOLDERVIEW)
        return folderViewPresenter.selectedPaths();
    else
        return QStringList() << state.currentFilePath;
}

//------------------------

void Core::sortByName() {
    auto mode = SortingMode::SORT_NAME;
    if(model->sortingMode() == mode)
        mode = SortingMode::SORT_NAME_DESC;
    model->setSortingMode(mode);
}

void Core::sortByTime() {
    auto mode = SortingMode::SORT_TIME;
    if(model->sortingMode() == mode)
        mode = SortingMode::SORT_TIME_DESC;
    model->setSortingMode(mode);
}

void Core::sortBySize() {
    auto mode = SortingMode::SORT_SIZE;
    if(model->sortingMode() == mode)
        mode = SortingMode::SORT_SIZE_DESC;
    model->setSortingMode(mode);
}

void Core::showRenameDialog() {
    // gate on the selection, not isEmpty() (counts images only)
    if(selectedPath().isEmpty())
        return;
    QFileInfo fi(selectedPath());
    mw->toggleRenameOverlay(fi.fileName());
}

void Core::showDuplicateFinder() {
    if(!duplicateFinderDialog) {
        duplicateFinderDialog.reset(new DuplicateFinderDialog(mw));
        connect(duplicateFinderDialog.get(), &DuplicateFinderDialog::openFileRequested,
                this, [this](const QString &path) { loadPath(path); });
    }
    QStringList selection;
    if(mw->currentViewMode() == MODE_FOLDERVIEW)
        selection = folderViewPresenter.selectedPaths();
    else if(!selectedPath().isEmpty())
        selection << selectedPath();
    duplicateFinderDialog->presetForSelection(selection, model ? model->directoryPath() : "");
    duplicateFinderDialog->show();
    duplicateFinderDialog->raise();
    duplicateFinderDialog->activateWindow();
}

void Core::showFileInfoDialog() {
    if(!fileInfoDialog) {
        fileInfoDialog.reset(new FileInfoDialog(mw));
        connect(fileInfoDialog.get(), &FileInfoDialog::removeAllExifRequested,
                this, &Core::removeAllExifAt);
        connect(fileInfoDialog.get(), &FileInfoDialog::removeAllXmpRequested,
                this, &Core::removeAllXmpAt);
        connect(fileInfoDialog.get(), &FileInfoDialog::removeIccProfileRequested,
                this, &Core::removeIccProfileAt);
        // Queued: the write rebuilds the row whose line edit sent the signal.
        connect(fileInfoDialog.get(), &FileInfoDialog::metadataEditRequested,
                this, &Core::saveMetadataTagAt, Qt::QueuedConnection);
        connect(fileInfoDialog.get(), &FileInfoDialog::xmpEditRequested,
                this, &Core::saveXmpTagAt, Qt::QueuedConnection);
        connect(fileInfoDialog.get(), &FileInfoDialog::customXmpEditRequested,
                this, &Core::saveCustomXmpAt, Qt::QueuedConnection);
        connect(fileInfoDialog.get(), &FileInfoDialog::customXmpRemoveRequested,
                this, &Core::removeCustomXmpAt, Qt::QueuedConnection);
    }
    const QStringList selection = currentSelection();
    fileInfoDialog->setTarget(selection.isEmpty() ? QString() : selection.first());
    fileInfoDialog->show();
    fileInfoDialog->raise();
    fileInfoDialog->activateWindow();
}

void Core::toggleFileInfoDialog() {
    if(fileInfoDialog && fileInfoDialog->isVisible())
        fileInfoDialog->hide();
    else
        showFileInfoDialog();
}

void Core::retargetFileInfoDialog() {
    if(!fileInfoDialog || !fileInfoDialog->isVisible())
        return;
    const QStringList selection = currentSelection();
    fileInfoDialog->setTarget(selection.isEmpty() ? QString() : selection.first());
}

void Core::createDirectory() {
    if(!model)
        return;
    QString parentDir = model->directoryPath();
    if(parentDir.isEmpty())
        return;
    bool ok = false;
    QString name = CustomMessageBox::getText(mw, tr("New folder"), tr("Folder name:"),
                                             tr("New folder"), &ok);
    if(!ok)
        return;
    createFolderIn(parentDir, name);
}

// the folder view's current folder or any other; an empty name does nothing
void Core::createFolderIn(const QString& parentDir, QString name) {
    name = name.trimmed();
    if(!model || name.isEmpty())
        return;
    if(name.contains('/') || name.contains('\\')) {
        mw->showError(tr("Folder name cannot contain path separators"));
        return;
    }
    FileOpResult result;
    if(!FileOperations::isValidFileName(name)) {
        result = FileOpResult::INVALID_NAME;
    } else if(QDir::cleanPath(parentDir) == QDir::cleanPath(model->directoryPath())) {
        model->createDirectory(parentDir + "/" + name, result);
    } else {
        // not the listed folder: the grid must not gain an entry for it
        FileOperations::createDirectory(parentDir + "/" + name, result);
    }
    outputError(result);
}

void Core::runScript(const QString &scriptName) {
    if(model->isEmpty())
        return;
    scriptManager->runScript(scriptName, model->getImage(selectedPath()));
}

void Core::setWallpaper() {
    if(model->isEmpty() || selectedPath().isEmpty())
        return;
    auto img = model->getImage(selectedPath());
    if(img->type() != DocumentType::STATIC) {
        mw->showMessage(tr("Set wallpaper: file not supported"));
        return;
    }

    QString errorMessage;
    if(!PlatformDesktop::setWallpaper(selectedPath(), &errorMessage))
        mw->showMessage(errorMessage.isEmpty() ? "Action is not supported on this platform" : errorMessage, tg::timing::kMessageLongMs);
}

void Core::print() {
    if(model->isEmpty())
        return;
    PrintDialog p(mw);
    auto img = model->getImage(selectedPath());
    if(!img) {
        mw->showError(tr("Could not open image"));
        return;
    }
    if(img->type() != DocumentType::STATIC) {
        mw->showError(tr("Can only print static images"));
        return;
    }
    QString pdfPath = model->directoryPath() + "/" + QFileInfo(img->filePath()).completeBaseName() + ".pdf";
    p.setImage(img->getImage());
    p.setOutputPath(pdfPath);
    p.exec();
}

void Core::scalingRequest(QSize size, ScalingFilter filter) {
    // filter out an unnecessary scale request at statup
    if(mw->isVisible() && state.hasActiveImage) {
        std::shared_ptr<Image> forScale = model->getImage(state.currentFilePath);
        if(forScale) {
            model->scaler->requestScaled(ScalerRequest(forScale, size, state.currentFilePath, filter));
        }
    }
}

// takes ownership of scaled
void Core::onScalingFinished(QPixmap *scaled, const ScalerRequest& req) {
    if(state.hasActiveImage && req.path == state.currentFilePath) {
        mw->onScalingFinished(std::unique_ptr<QPixmap>(scaled));
    } else {
        delete scaled;
    }
}

void Core::reset() {
    state.hasActiveImage = false;
    state.currentFilePath = "";
    model->setDirectory("");
}

bool Core::loadPath(QString path) {
    if(path.isEmpty())
        return false;
    if(path.startsWith("file://", Qt::CaseInsensitive))
        path.remove(0, 7);

    stopSlideshow();
    state.delayModel = false;
    QFileInfo fileInfo(path);
    if(fileInfo.isDir()) {
        state.directoryPath = QDir(path).absolutePath();
        if(!settings->allowBrowseRoot() &&
           QDir::cleanPath(state.directoryPath) == QDir::cleanPath(QDir::rootPath())) {
            mw->showMessage(tr("Cannot view root folder"), tg::timing::kMessageNormalMs);
            return false;
        }
    } else if(fileInfo.isFile()) {
        state.directoryPath = fileInfo.absolutePath();
        if(model->directoryPath() != state.directoryPath)
            state.delayModel = true;
    } else {
        mw->showError(tr("Could not open path: %1").arg(path));
        qCWarning(logCore) << "Could not open path: " << path;
        return false;
    }
    if(!state.delayModel && !setDirectory(state.directoryPath))
        return false;

    // load file / folderview
    if(fileInfo.isFile()) {
        int index = model->indexOfFile(fileInfo.absoluteFilePath());
        // DirectoryManager matches extensions only; check the mimetype here
        if(index == -1) {
            QStringList types = settings->supportedMimeTypes();
            QMimeDatabase db;
            QMimeType type = db.mimeTypeForFile(fileInfo.absoluteFilePath());
            if(types.contains(type.name())) {
                if(model->forceInsert(fileInfo.absoluteFilePath())) {
                    index = model->indexOfFile(fileInfo.absoluteFilePath());
                }
            }
        }
        if(mw->currentViewMode() == MODE_FOLDERVIEW) {
            const bool loaded = loadFileIndex(index, false, settings->usePreloader());
            if(loaded)
                mw->enableDocumentView();
            return loaded;
        }
        mw->enableDocumentView();
        return loadFileIndex(index, false, settings->usePreloader());
    } else {
        mw->enableFolderView();
        return true;
    }
}

bool Core::setDirectory(const QString& path) {
    if(model->directoryPath() != path) {
        this->reset();
        if(!model->setDirectory(path)) {
            mw->showError(tr("Could not load folder: %1").arg(path));
            return false;
        }
        mw->setDirectoryPath(path);
    }
    return true;
}

// Extension-only video check, used before the file is loaded.
static bool isVideoFile(const QString &path) {
    const QString suffix = QFileInfo(path).suffix().toLower();
    if(suffix.isEmpty())
        return false;
    const auto extensions = settings->videoFormats().values();
    for(const QByteArray &ext : extensions)
        if(suffix == QString::fromLatin1(ext))
            return true;
    return false;
}

bool Core::loadFileIndex(int index, bool async, bool preload) {
    if(!model)
        return false;
    auto entry = model->fileEntryAt(index);
    if(entry.path.isEmpty())
        return false;
    // let the viewer prepare the outgoing item for the next type
    bool nextIsVideo = isVideoFile(entry.path);
    bool currentIsVideo = state.currentImg && state.currentImg->type() == DocumentType::VIDEO;
    // video -> image: load synchronously so no blank frame shows between them
    if(currentIsVideo && !nextIsVideo)
        async = false;
    mw->prepareForLoad(nextIsVideo);
    state.currentFilePath = entry.path;
    model->unloadExcept(entry.path, preload);
    model->load(entry.path, async);
    if(preload) {
        model->preload(model->nextOf(entry.path));
        model->preload(model->prevOf(entry.path));
    }
    thumbPanelPresenter.selectAndFocus(entry.path);
    folderViewPresenter.selectAndFocus(entry.path);
    updateInfoString();
    return true;
}

void Core::loadParentDir() {
    if(model->directoryPath().isEmpty() || mw->currentViewMode() != MODE_FOLDERVIEW)
        return;
    stopSlideshow();
    QFileInfo currentDir(model->directoryPath());
    if(QDir::cleanPath(currentDir.absoluteFilePath()) == QDir::cleanPath(QDir::rootPath())) {
        mw->showMessage(tr("Already at root folder"), tg::timing::kMessageNormalMs);
        return;
    }
    const QString rootPath = QDir::cleanPath(QDir::rootPath());
    const bool allowRoot = settings->allowBrowseRoot();
    // The parent (and further ancestors) may have been removed outside the app:
    // keep climbing until an existing, readable folder is found.
    QString childPath = QDir::cleanPath(currentDir.absoluteFilePath());
    QString target;
    for(QString candidate = QDir::cleanPath(currentDir.absolutePath());;) {
        // without root browsing, the root's children are the ceiling
        if(candidate == rootPath && !allowRoot)
            break;
        QFileInfo fi(candidate);
        if(fi.isDir() && fi.isReadable()) {
            target = candidate;
            break;
        }
        if(candidate == rootPath)
            break;
        childPath = candidate;
        candidate = QDir::cleanPath(QFileInfo(candidate).absolutePath());
    }
    if(target.isEmpty()) {
        // nothing on the path survived: only fall back when the current folder is gone too
        if(QFileInfo(currentDir.absoluteFilePath()).isDir())
            return;
        target = QDir::cleanPath(QDir::homePath());
        if(target == QDir::cleanPath(currentDir.absoluteFilePath()) || !QFileInfo(target).isDir())
            return;
    }
    loadPath(target);
    // populate() selects item 0 and queues layout; select the child dir after that settles
    QTimer::singleShot(0, this, [this, childPath]() {
        if(mw->currentViewMode() == MODE_FOLDERVIEW)
            folderViewPresenter.selectAndFocus(childPath);
    });
}

void Core::nextDirectory() {
    if(model->directoryPath().isEmpty() || mw->currentViewMode() != MODE_DOCUMENT)
        return;
    stopSlideshow();
    QFileInfo currentDir(model->directoryPath());
    QFileInfo parentDir(currentDir.absolutePath());
    if(parentDir.exists() && parentDir.isReadable()) {
        DirectoryManager dm;
        if(!dm.setDirectory(parentDir.absoluteFilePath()))
            return;
        QString next = dm.nextOfDir(model->directoryPath());
        if(!next.isEmpty()) {
            if(!setDirectory(next))
                return;
            QFileInfo fi(next);
            mw->showMessageDirectory(fi.fileName());
            int index = nearestViewableIndex(0, 1);
            if(index >= 0)
                loadFileIndex(index, false, true);
        }
    }
}

void Core::prevDirectory(bool selectLast) {
    if(model->directoryPath().isEmpty() || mw->currentViewMode() != MODE_DOCUMENT)
        return;
    QFileInfo currentDir(model->directoryPath());
    QFileInfo parentDir(currentDir.absolutePath());
    if(parentDir.exists() && parentDir.isReadable()) {
        DirectoryManager dm;
        dm.setDirectory(parentDir.absoluteFilePath());
        QString prev = dm.prevOfDir(model->directoryPath());
        if(!prev.isEmpty()) {
            if(!setDirectory(prev))
                return;
            QFileInfo fi(prev);
            mw->showMessageDirectory(fi.fileName());
            int index = selectLast ? nearestViewableIndex(model->fileCount() - 1, -1)
                                   : nearestViewableIndex(0, 1);
            if(index >= 0)
                loadFileIndex(index, false, true);
        }
    }
}

void Core::prevDirectory() {
    prevDirectory(false);
}

// only "other" files need the DocumentInfo probe; the rest already passed the format filter
bool Core::canDisplayFile(const QString &path) const {
    return !settings->showOtherFileTypes() || DocumentInfo(path).type() != DocumentType::NONE;
}

// nearest displayable index at/after (step 1) or at/before (step -1) `from`, or -1
int Core::nearestViewableIndex(int from, int step) const {
    for(int i = from; i >= 0 && i < model->fileCount(); i += step) {
        if(canDisplayFile(model->filePathAt(i)))
            return i;
    }
    return -1;
}

// bounded so a folder with nothing viewable left cannot spin forever
int Core::nextShuffledViewable(bool forward) {
    int index = forward ? randomizer.next() : randomizer.prev();
    for(int tries = 0; tries < model->fileCount() && !canDisplayFile(model->filePathAt(index)); tries++)
        index = forward ? randomizer.next() : randomizer.prev();
    return index;
}

void Core::nextImage() {
    if(mw->currentViewMode() == MODE_FOLDERVIEW || (model->isEmpty() && folderEndAction != FOLDER_END_GOTO_ADJACENT))
        return;
    stopSlideshow();
    if(shuffle) {
        loadFileIndex(nextShuffledViewable(true), true, false);
        return;
    }
    int newIndex = nearestViewableIndex(model->indexOfFile(state.currentFilePath) + 1, 1);
    if(newIndex < 0) {
        if(folderEndAction == FOLDER_END_LOOP) {
            newIndex = nearestViewableIndex(0, 1);
            if(newIndex < 0)
                return;
        } else if (folderEndAction == FOLDER_END_GOTO_ADJACENT) {
            nextDirectory();
            return;
        } else {
            return;
        }
    }
    loadFileIndex(newIndex, true, settings->usePreloader());
}

void Core::prevImage() {
    if(mw->currentViewMode() == MODE_FOLDERVIEW || (model->isEmpty() && folderEndAction != FOLDER_END_GOTO_ADJACENT))
        return;
    stopSlideshow();
    if(shuffle) {
        loadFileIndex(nextShuffledViewable(false), true, false);
        return;
    }

    int newIndex = nearestViewableIndex(model->indexOfFile(state.currentFilePath) - 1, -1);
    if(newIndex < 0) {
        if(folderEndAction == FOLDER_END_LOOP) {
            newIndex = nearestViewableIndex(model->fileCount() - 1, -1);
            if(newIndex < 0)
                return;
        } else if (folderEndAction == FOLDER_END_GOTO_ADJACENT) {
            prevDirectory(true);
            return;
        } else {
            return;
        }
    }
    loadFileIndex(newIndex, true, settings->usePreloader());
}

void Core::nextImageSlideshow() {
    if(model->isEmpty() || mw->currentViewMode() == MODE_FOLDERVIEW)
        return;
    if(shuffle) {
        loadFileIndex(nextShuffledViewable(true), false, false);
    } else {
        int newIndex = nearestViewableIndex(model->indexOfFile(state.currentFilePath) + 1, 1);
        if(newIndex < 0 && loopSlideshow)
            newIndex = nearestViewableIndex(0, 1);
        if(newIndex < 0) {
            stopSlideshow();
            mw->showMessage(tr("End of folder"));
            return;
        }
        loadFileIndex(newIndex, false, true);
    }
    startSlideshowTimer();
}

void Core::startSlideshowTimer() {
    // only static images and single-frame gifs; animations and video emit playbackFinished()
    auto img = model->getImage(state.currentFilePath);
    if(!img) // unviewable file (e.g. with showOtherFileTypes enabled)
        return;
    if(img->type() == STATIC) {
        slideshowTimer.start();
    } else if(img->type() == ANIMATED) {
        auto anim = dynamic_cast<ImageAnimated *>(img.get());
        if(anim && anim->frameCount() <= 1)
            slideshowTimer.start();
    }
}

void Core::jumpToFirst() {
    if(model->isEmpty())
        return;
    stopSlideshow();
    int index = nearestViewableIndex(0, 1);
    if(index < 0)
        return;
    loadFileIndex(index, true, settings->usePreloader());
}

void Core::jumpToLast() {
    if(model->isEmpty())
        return;
    stopSlideshow();
    int index = nearestViewableIndex(model->fileCount() - 1, -1);
    if(index < 0)
        return;
    loadFileIndex(index, true, settings->usePreloader());
}

void Core::onLoadFailed(const QString &path) {
    // only report failures for the file being viewed, not background preloads
    if(path != state.currentFilePath)
        return;
    mw->showMessage(tr("Cannot display file: %1").arg(path));
    mw->closeImage();
}

void Core::onModelItemReady(const std::shared_ptr<Image>& img, const QString &path) {
    if(path == state.currentFilePath) {
        state.currentImg = img;
        guiSetImage(img);
        updateInfoString();
        if(state.delayModel) {
            this->showGui();
            state.delayModel = false;
            QTimer::singleShot(kModelDelayLoadMs, this, &Core::modelDelayLoad);
        }
        model->unloadExcept(state.currentFilePath, settings->usePreloader());
    }
}

void Core::modelDelayLoad() {
    model->setDirectory(state.directoryPath);
    mw->setDirectoryPath(state.directoryPath);
    model->updateImage(state.currentFilePath, state.currentImg);
    updateInfoString();
}

void Core::onModelItemUpdated(const QString& filePath) {
    if(filePath == state.currentFilePath) {
        guiSetImage(model->getImage(filePath));
        updateInfoString();
    }
}

void Core::onModelSortingChanged(SortingMode mode) {
    mw->onSortingChanged(mode);
    thumbPanelPresenter.reloadModel();
    thumbPanelPresenter.selectAndFocus(state.currentFilePath);
    folderViewPresenter.reloadModel();
    folderViewPresenter.selectAndFocus(state.currentFilePath);
}

void Core::guiSetImage(const std::shared_ptr<Image>& img) {
    state.hasActiveImage = true;
    if(!img) {
        mw->showMessage(tr("Could not load image"));
        return;
    }
    DocumentType type = img->type();
    if(type == STATIC) {
        mw->showImage(img->getPixmap());
    } else if(type == ANIMATED) {
        auto animated = dynamic_cast<ImageAnimated *>(img.get());
        mw->showAnimation(animated->getMovie());
    } else if(type == VIDEO) {
        auto video = dynamic_cast<Video *>(img.get());
        // mpv shows black when playback starts with the window hidden (opening a video from a file manager)
        showGui();
        mw->showVideo(video->filePath());
    } else if(type == TEXT) {
        mw->showText(img->filePath());
    }
    syncSaveOverlay(img);
}

void Core::updateInfoString() {
    QSize imageSize(0,0);
    int imageDepth = 0;
    qint64 fileSize = 0;
    bool edited = false;

    if(model->isLoaded(state.currentFilePath)) {
        auto img = model->getImage(state.currentFilePath);
        imageSize = img->size();
        auto sourceImage = img->getImage();
        if(sourceImage)
            imageDepth = sourceImage->depth();
        fileSize  = img->fileSize();
        edited = img->isEdited();
    }
    int index = model->indexOfFile(state.currentFilePath);
    mw->setCurrentInfo(index,
                       model->fileCount(),
                       model->filePathAt(index),
                       model->fileNameAt(index),
                       imageSize,
                       imageDepth,
                       fileSize,
                       slideshow,
                       shuffle,
                       edited);
    // every current-image change passes here, so retarget the popup
    retargetFileInfoDialog();
}
