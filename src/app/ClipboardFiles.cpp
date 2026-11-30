#include "ClipboardFiles.h"

#include <QClipboard>
#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QGuiApplication>
#include <QImage>
#include <QMimeData>
#include <QStandardPaths>
#include <QUuid>

namespace gs::app {

namespace {

QString clipboardImageFolder()
{
    const QString base = QStandardPaths::writableLocation(QStandardPaths::TempLocation);
    return QDir(base).filePath(QStringLiteral("gamescrcpy-clipboard"));
}

}

QList<QUrl> ClipboardFiles::take()
{
    // The clipboard only exists under a QGuiApplication; under a bare QCoreApplication (the tests,
    // the command line) there is nothing to paste and asking for one would crash.
    if (qobject_cast<QGuiApplication*>(QCoreApplication::instance()) == nullptr) {
        return {};
    }
    QClipboard* const clipboard = QGuiApplication::clipboard();
    const QMimeData* const mime = clipboard != nullptr ? clipboard->mimeData() : nullptr;
    if (mime == nullptr) {
        return {};
    }

    QList<QUrl> files;
    if (mime->hasUrls()) {
        for (const QUrl& url : mime->urls()) {
            if (url.isLocalFile() && QFileInfo::exists(url.toLocalFile())) {
                files.append(url);
            }
        }
        if (!files.isEmpty()) {
            return files;
        }
    }

    // A screenshot sits in the clipboard as an image, not a file: write it once so the normal
    // "push a local file" path can carry it, and let the system temp folder clean it up later.
    if (mime->hasImage()) {
        const QImage image = clipboard->image();
        if (image.isNull()) {
            return {};
        }
        QDir().mkpath(clipboardImageFolder());
        const QString path =
            QDir(clipboardImageFolder())
                .filePath(QStringLiteral("clipboard-%1.png").arg(QUuid::createUuid().toString(QUuid::WithoutBraces)));
        if (image.save(path, "PNG")) {
            files.append(QUrl::fromLocalFile(path));
        }
    }
    return files;
}

}
