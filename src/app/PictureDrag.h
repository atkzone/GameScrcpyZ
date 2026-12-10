#pragma once

#include <QImage>
#include <QRectF>
#include <QString>

#include <cstdint>

namespace gs::app {

// The part of a grab of the whole window that is the phone's picture, in the grab's own pixels.
// The window draws its title bar, toolbar and key hints around the picture, and none of those
// belong in a file the user drops somewhere else.
[[nodiscard]] QImage pictureOf(const QImage& grab, const QRectF& picture, qreal ratio);

// The name a dragged picture gets. A serial can hold a colon or a slash and a name that does is not
// a name on Windows, so everything outside the safe set becomes an underscore.
[[nodiscard]] QString dragFileName(const QString& serial, qint64 stamp);

// Deletes the pictures left behind by earlier drags. A dropped file belongs to whoever took it, so
// nothing is removed right after a drop; a file that no longer serves anyone is swept on the next
// drag instead. Returns how many went.
int sweepDrags(const QString& folder, qint64 nowMs, qint64 olderThanMs);

}
