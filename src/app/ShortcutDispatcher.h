#pragma once

#include "KeyBinding.h"

#include <QElapsedTimer>
#include <QKeyEvent>
#include <QObject>
#include <QPoint>
#include <QSet>
#include <QString>

#include <functional>
#include <optional>
#include <utility>

class QQuickWindow;

namespace gs::app {

class Commands;

class ShortcutDispatcher final : public QObject
{
    Q_OBJECT

public:
    using MirrorOf = std::function<std::optional<QString>(const QQuickWindow&)>;
    using Blocked = std::function<bool(const QString& serial, const QKeyEvent& key)>;
    using MouseBlocked = std::function<bool(const QString& serial, Qt::MouseButton button)>;
    using TopicOf = std::function<QString(const QQuickWindow&)>;

    ShortcutDispatcher(Commands& commands, MirrorOf mirrorOf, QObject* parent = nullptr);

    void setBlocked(Blocked blocked) { m_blocked = std::move(blocked); }
    void setMouseBlocked(MouseBlocked blocked) { m_mouseBlocked = std::move(blocked); }
    void setHelpTopic(TopicOf topicOf) { m_topicOf = std::move(topicOf); }
    void setHoldThreshold(int milliseconds) { m_holdMs = clampHoldMs(milliseconds); }

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    struct Press {
        Qt::MouseButton button = Qt::NoButton;
        Qt::KeyboardModifiers modifiers;
        QString clickId;
        QString holdId;
        QString target;
        QPoint position;
        QElapsedTimer clock;
    };

    [[nodiscard]] bool mouseEvent(QQuickWindow& window, QEvent* event);

    Commands& m_commands;
    MirrorOf m_mirrorOf;
    Blocked m_blocked;
    MouseBlocked m_mouseBlocked;
    TopicOf m_topicOf;
    QSet<quint32> m_held;
    std::optional<Press> m_press;
    int m_holdMs = kHoldDefaultMs;
};

}
