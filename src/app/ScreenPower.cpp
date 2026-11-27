#include "ScreenPower.h"

namespace gs::app::screen {

bool autoOffWanted(bool streaming, bool wasStreaming, bool wasReconnecting, bool done, bool enabled) noexcept
{
    return enabled && streaming && !wasStreaming && !wasReconnecting && !done;
}

bool doubleTapToggles(settings::ScreenToggle mode, bool onContent, bool ctrlHeld, bool cooling) noexcept
{
    if (cooling) {
        return false;
    }
    switch (mode) {
    case settings::ScreenToggle::Frame:
        return onContent;
    case settings::ScreenToggle::Letterbox:
        return !onContent;
    case settings::ScreenToggle::Ctrl:
        return ctrlHeld;
    case settings::ScreenToggle::Off:
        break;
    }
    return false;
}

}
