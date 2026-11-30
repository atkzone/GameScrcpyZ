#pragma once

#include <QList>
#include <QUrl>

namespace gs::app {

// What a person copied on Windows, as local files that can be pushed to the phone: regular files and
// folders pass through, an image (a screenshot, say) is written to a temporary PNG first.
class ClipboardFiles {
public:
    // The local file URLs to push; empty when the clipboard holds nothing a phone can take.
    [[nodiscard]] static QList<QUrl> take();
};

}
