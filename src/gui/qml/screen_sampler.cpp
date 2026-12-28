#include "screen_sampler.h"
#include <QGuiApplication>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QtConcurrent/QtConcurrentRun>
#include <windows.h>

namespace {
// GetCursorPos and the desktop DC use the same coordinates across monitors,
// including displays with negative origins and different scale factors.
std::optional<QPoint> desktopPosition()
{
    POINT point;
    if (!GetCursorPos(&point)) return std::nullopt;
    return QPoint(point.x, point.y);
}

QColor desktopPixel(QPoint point)
{
    HDC dc = GetDC(nullptr);
    if (!dc) return {};
    const COLORREF value = GetPixel(dc, point.x(), point.y());
    ReleaseDC(nullptr, dc);
    if (value == CLR_INVALID) return {};
    return QColor(GetRValue(value), GetGValue(value), GetBValue(value));
}
}

ScreenSampler::ScreenSampler(QObject *parent)
    : ScreenSampler({[](QWindow *w, bool on) { return w->setMouseGrabEnabled(on); },
                     desktopPosition, desktopPixel}, parent)
{
}

ScreenSampler::ScreenSampler(Desktop desktop, QObject *parent)
    : QObject(parent), desktop_(desktop)
{
    timeout_.setSingleShot(true);
    connect(&timeout_, &QTimer::timeout, this, [this] {
        fail(QStringLiteral("取色超时，请重试"));
    });
    connect(qApp, &QCoreApplication::aboutToQuit, this, &ScreenSampler::cancel);
    connect(&previewTimer_, &QTimer::timeout, this, [this] {
        if (!window_ || !window_->isVisible()) return cancel();
        if (!tracking_ || reading_) return;
        const auto pos = desktop_.cursor();
        if (pos && pos != lastPos_) {
            lastPos_ = pos;
            sample(*pos, false);
        }
    });
    connect(&reader_, &QFutureWatcher<QColor>::finished, this, [this] {
        reading_ = false;
        if (!active()) return;
        // Only the latest selection can commit. Ignore a slow preview from
        // an earlier session, even if the dialog has already been reopened.
        if (finalPos_ && (!readingFinal_ || readingSession_ != session_))
            return sample(*finalPos_, true);
        if (readingSession_ != session_) return;
        const QColor color = reader_.result();
        if (readingFinal_) {
            if (!color.isValid()) return fail(QStringLiteral("无法读取此处颜色，请重新取色"));
            cancel();
            emit picked(color);
        } else if (color.isValid()) {
            emit preview(color);
        }
    });
}

ScreenSampler::~ScreenSampler()
{
    cancel();
}

void ScreenSampler::start(QWindow *window)
{
    if (active()) return;
    if (!window || !window->isVisible() || !desktop_.grab(window, true)) {
        emit failed(QStringLiteral("无法开始取色，请激活窗口后重试"));
        return;
    }
    ++session_;
    window_ = window;
    tracking_ = true;
    lastPos_.reset();
    QGuiApplication::setOverrideCursor(Qt::CrossCursor);
    qApp->installEventFilter(this);
    previewTimer_.start(50);
    timeout_.start(30000);
    emit activeChanged();
}

void ScreenSampler::sample(QPoint pos, bool final)
{
    reading_ = true;
    readingFinal_ = final;
    readingSession_ = session_;
    reader_.setFuture(QtConcurrent::run(desktop_.pixel, pos));
}

void ScreenSampler::releaseMouse()
{
    if (!tracking_) return;
    tracking_ = false;
    previewTimer_.stop();
    if (window_) desktop_.grab(window_, false);
    QGuiApplication::restoreOverrideCursor();
}

void ScreenSampler::commit()
{
    finalPos_ = desktop_.cursor();
    if (!finalPos_) return fail(QStringLiteral("无法获取光标位置，请重试"));
    // Do not hold the mouse while the final pixel is being read.
    releaseMouse();
    timeout_.start(2000);
    if (!reading_) sample(*finalPos_, true);
    emit activeChanged();
}

void ScreenSampler::cancel()
{
    if (!active()) return;
    qApp->removeEventFilter(this);
    timeout_.stop();
    releaseMouse();
    finalPos_.reset();
    window_.clear();
    emit activeChanged();
}

void ScreenSampler::fail(const QString &message)
{
    cancel();
    emit failed(message);
}

bool ScreenSampler::eventFilter(QObject *watched, QEvent *event)
{
    if (!active()) return false;
    if (event->type() == QEvent::ApplicationDeactivate || !window_) {
        cancel();
        return false;
    }
    if (watched != window_) return false;
    switch (event->type()) {
    case QEvent::Hide:
    case QEvent::Close:
    case QEvent::WindowDeactivate:
        cancel();
        return false;
    case QEvent::ShortcutOverride:
        event->accept();
        return true;
    case QEvent::KeyPress: {
        const int key = static_cast<QKeyEvent *>(event)->key();
        if (key == Qt::Key_Escape) cancel();
        else if (tracking_ && (key == Qt::Key_Enter || key == Qt::Key_Return)) commit();
        return true;
    }
    case QEvent::MouseButtonRelease:
        if (!tracking_) return false;
        if (static_cast<QMouseEvent *>(event)->button() == Qt::LeftButton) commit();
        else cancel();
        return true;
    case QEvent::MouseMove:
    case QEvent::MouseButtonPress:
    case QEvent::MouseButtonDblClick:
    case QEvent::Wheel:
        return tracking_;
    default:
        return false;
    }
}
