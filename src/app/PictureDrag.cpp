#include "PictureDrag.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>

#include <algorithm>
#include <cmath>

namespace gs::app {

QImage pictureOf(const QImage& grab, const QRectF& picture, qreal ratio)
{
    if (grab.isNull() || picture.width() <= 0.0 || picture.height() <= 0.0) {
        return {};
    }
    // The grab is in device pixels while the picture is in window coordinates, so one scale turns
    // one into the other. The grab's own ratio is what the window was drawn at.
    const qreal scale = ratio > 0.0 ? ratio : grab.devicePixelRatio() > 0.0 ? grab.devicePixelRatio() : 1.0;
    const QRect wanted(static_cast<int>(std::lround(picture.x() * scale)),
                       static_cast<int>(std::lround(picture.y() * scale)),
                       static_cast<int>(std::lround(picture.width() * scale)),
                       static_cast<int>(std::lround(picture.height() * scale)));
    const QRect inside = wanted.intersected(grab.rect());
    if (inside.isEmpty()) {
        return {};
    }
    return grab.copy(inside);
}

QString dragFileName(const QString& serial, qint64 stamp)
{
    QString safe;
    safe.reserve(serial.size());
    for (const QChar each : serial) {
        const bool kept = (each >= QLatin1Char('a') && each <= QLatin1Char('z'))
                          || (each >= QLatin1Char('A') && each <= QLatin1Char('Z'))
                          || (each >= QLatin1Char('0') && each <= QLatin1Char('9'))
                          || each == QLatin1Char('-') || each == QLatin1Char('_') || each == QLatin1Char('.');
        safe.append(kept ? each : QLatin1Char('_'));
    }
    if (safe.isEmpty()) {
        safe = QStringLiteral("phone");
    }
    return QStringLiteral("%1-%2.png").arg(safe, QString::number(stamp));
}

int sweepDrags(const QString& folder, qint64 nowMs, qint64 olderThanMs)
{
    const QDir directory(folder);
    if (!directory.exists()) {
        return 0;
    }
    int swept = 0;
    const QFileInfoList entries =
        directory.entryInfoList({QStringLiteral("*.png")}, QDir::Files | QDir::NoSymLinks, QDir::Time);
    for (const QFileInfo& entry : entries) {
        if (nowMs - entry.lastModified().toMSecsSinceEpoch() < olderThanMs) {
            continue;
        }
        if (QFile::remove(entry.absoluteFilePath())) {
            ++swept;
        }
    }
    return swept;
}

}
