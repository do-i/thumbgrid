#pragma once

#include <QObject>
#include <QDir>
#include <QMutex>
#include <QDebug>
#include <memory>
#include "settings.h"
#include "sourcecontainers/thumbnail.h"

class ThumbnailCache : public QObject
{
    Q_OBJECT
public:
    explicit ThumbnailCache();

    static QString sourceVersion(const QFileInfo &source);
    void saveThumbnail(QImage *image, QString id);
    // returns nullptr when no valid cached thumbnail exists
    std::unique_ptr<QImage> readThumbnail(QString id);
    QString thumbnailPath(const QString& id);
    bool exists(QString id);

signals:

public slots:

private:
    // we are still bottlenecked by disk access anyway
    QMutex mutex;
    QString cacheDirPath;
};
