#pragma once

#include "KeyBinding.h"

#include <QElapsedTimer>
#include <QPoint>
#include <QQuickItem>
#include <QString>
#include <QtQml/qqmlregistration.h>

#include <optional>

namespace gs::app {

class KeyCapture : public QQuickItem
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(int holdThreshold READ holdThreshold WRITE setHoldThreshold NOTIFY holdThresholdChanged FINAL)

public:
    explicit KeyCapture(QQuickItem* parent = nullptr);

    [[nodiscard]] int holdThreshold() const { return m_holdMs; }
    void setHoldThreshold(int milliseconds);

signals:
    void captured(const QString& keys);
    void cancelled();
    void cleared();
    void holdThresholdChanged();

protected:
    bool event(QEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;

private:
    struct Held {
        Qt::MouseButton button = Qt::NoButton;
        Qt::KeyboardModifiers modifiers;
        QPoint position;
        QElapsedTimer clock;
    };

    std::optional<Held> m_held;
    int m_holdMs = kHoldDefaultMs;
};

}
