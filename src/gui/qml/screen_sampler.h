#pragma once

#include <QColor>
#include <QFutureWatcher>
#include <QPointer>
#include <QTimer>
#include <QWindow>
#include <optional>

// Only the GUI thread owns the mouse grab. The worker receives one pixel
// coordinate and never touches a window, a QML object or the event queue.
class ScreenSampler : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool active READ active NOTIFY activeChanged)
    Q_PROPERTY(bool tracking READ tracking NOTIFY activeChanged)

public:
    struct Desktop {
        bool (*grab)(QWindow *, bool);
        std::optional<QPoint> (*cursor)();
        QColor (*pixel)(QPoint);
    };
    explicit ScreenSampler(QObject *parent = nullptr);
    ScreenSampler(Desktop desktop, QObject *parent);
    ~ScreenSampler() override;
    bool active() const { return tracking_ || finalPos_.has_value(); }
    bool tracking() const { return tracking_; }
    Q_INVOKABLE void start(QWindow *window);
    Q_INVOKABLE void cancel();

signals:
    void activeChanged();
    void preview(QColor value);
    void picked(QColor value);
    void failed(QString message);

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    void releaseMouse();
    void sample(QPoint position, bool final);
    void commit();
    void fail(const QString &message);

    Desktop desktop_;
    QPointer<QWindow> window_;
    QTimer previewTimer_;
    QTimer timeout_;
    QFutureWatcher<QColor> reader_;
    std::optional<QPoint> lastPos_, finalPos_;
    bool tracking_ = false;
    bool reading_ = false;
    bool readingFinal_ = false;
    quint64 session_ = 0, readingSession_ = 0;
};
