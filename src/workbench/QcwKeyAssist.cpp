// SPDX-FileCopyrightText: 2026 Cheng Lei <kwarph@users.noreply.github.com>
// SPDX-License-Identifier: BSD-3-Clause

#include "QcwKeyAssist.h"

#include "QcwSettings.h"

#include <QApplication>
#include <QEvent>
#include <QLabel>
#include <QSettings>
#include <QTimer>

QT_BEGIN_NAMESPACE

namespace
{

constexpr QLatin1String keyboardSettingKey { "general/keys/keyAssist/keyboard" };
constexpr QLatin1String mouseSettingKey { "general/keys/keyAssist/mouse" };
constexpr int overlayLifetimeMs = 1800;

QString keyText(const QKeySequence& sequence)
{
    return sequence.toString(QKeySequence::NativeText);
}

} // namespace

class QcwKeyAssistPrivate
{
public:
    explicit QcwKeyAssistPrivate(QcwKeyAssist* interface) :
        owner { interface }
    {
    }

    void ensureInstalled();
    bool enabledFor(QcwKeyAssist::Source source) const;

public:
    QcwKeyAssist* owner;
    QLabel* overlay { nullptr };
    QTimer* hideTimer { nullptr };
    bool keyboardEnabled { false };
    bool mouseEnabled { false };
    bool installed { false };
    QcwKeyAssist::Source lastSource { QcwKeyAssist::Source::Unknown };
};

void QcwKeyAssistPrivate::ensureInstalled()
{
    if (!installed && qApp)
    {
        qApp->installEventFilter(owner);
        installed = true;
    }
}

bool QcwKeyAssistPrivate::enabledFor(QcwKeyAssist::Source source) const
{
    switch (source)
    {
    case QcwKeyAssist::Source::Keyboard:
        return keyboardEnabled;
    case QcwKeyAssist::Source::Mouse:
        return mouseEnabled;
    case QcwKeyAssist::Source::Unknown:
        break;
    }

    return false;
}

// -----------------------------------------------------------------------------

Q_GLOBAL_STATIC(QcwKeyAssist, keyAssistInstance)

QcwKeyAssist::QcwKeyAssist(QObject* parent) :
    QObject { parent }, impl { new QcwKeyAssistPrivate { this } }
{
    impl->hideTimer = new QTimer { this };
    impl->hideTimer->setSingleShot(true);
    QObject::connect(impl->hideTimer, &QTimer::timeout, this, [this]
    {
        hide();
    });

    impl->ensureInstalled();
}

QcwKeyAssist::~QcwKeyAssist()
{
    if (impl->installed && qApp)
    {
        qApp->removeEventFilter(this);
    }
    delete impl->overlay;
    delete impl;
}

QcwKeyAssist* QcwKeyAssist::instance()
{
    return keyAssistInstance;
}

void QcwKeyAssist::reload()
{
    QSettings settings = QcwSettings::get();
    impl->keyboardEnabled = settings.value(QString(keyboardSettingKey), false).toBool();
    impl->mouseEnabled = settings.value(QString(mouseSettingKey), false).toBool();
    impl->ensureInstalled();
}

bool QcwKeyAssist::keyboardEnabled() const
{
    return impl->keyboardEnabled;
}

bool QcwKeyAssist::mouseEnabled() const
{
    return impl->mouseEnabled;
}

void QcwKeyAssist::setKeyboardEnabled(bool enabled)
{
    if (impl->keyboardEnabled == enabled)
    {
        return;
    }

    impl->keyboardEnabled = enabled;
    QSettings settings = QcwSettings::get();
    settings.setValue(QString(keyboardSettingKey), enabled);
    emit settingsChanged();
}

void QcwKeyAssist::setMouseEnabled(bool enabled)
{
    if (impl->mouseEnabled == enabled)
    {
        return;
    }

    impl->mouseEnabled = enabled;
    QSettings settings = QcwSettings::get();
    settings.setValue(QString(mouseSettingKey), enabled);
    emit settingsChanged();
}

void QcwKeyAssist::showFor(const QString& label,
                           const QString& description,
                           const QList<QKeySequence>& shortcuts,
                           QWidget* window)
{
    impl->ensureInstalled();

    const auto source = impl->lastSource;
    impl->lastSource = Source::Unknown;

    if (!window || shortcuts.isEmpty() || !impl->enabledFor(source))
    {
        return;
    }

    if (!impl->overlay)
    {
        impl->overlay = new QLabel { nullptr, Qt::ToolTip | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint |
                                                  Qt::WindowDoesNotAcceptFocus };
        impl->overlay->setObjectName(QStringLiteral("keyAssistOverlay"));
        impl->overlay->setAttribute(Qt::WA_ShowWithoutActivating);
        impl->overlay->setAttribute(Qt::WA_TransparentForMouseEvents);
        impl->overlay->setTextFormat(Qt::RichText);
        impl->overlay->setWordWrap(true);
        impl->overlay->setMargin(10);
        impl->overlay->setMaximumWidth(420);
        impl->overlay->setStyleSheet(QStringLiteral(
            "QLabel { background: #ffffe1; color: #202020; border: 1px solid #a0a0a0; border-radius: 4px; }"));
    }

    QStringList keys;
    keys.reserve(shortcuts.size());
    for (const auto& shortcut : shortcuts)
    {
        keys.append(keyText(shortcut));
    }

    QString html = QStringLiteral("<div><b>%1</b></div>").arg(label.toHtmlEscaped());
    if (!description.isEmpty())
    {
        html += QStringLiteral("<div style='color: #606060;'>%1</div>").arg(description.toHtmlEscaped());
    }
    html += QStringLiteral("<div style='margin-top: 4px;'><b>%1</b></div>")
                .arg(keys.join(QStringLiteral("  ")).toHtmlEscaped());

    impl->overlay->setText(html);
    impl->overlay->adjustSize();

    const QPoint topLeft = window->mapToGlobal(
        QPoint(window->width() - impl->overlay->width() - 24, window->height() - impl->overlay->height() - 32));
    impl->overlay->move(topLeft);
    impl->overlay->show();
    impl->overlay->raise();
    impl->hideTimer->start(overlayLifetimeMs);
}

void QcwKeyAssist::hide()
{
    impl->hideTimer->stop();
    if (impl->overlay)
    {
        impl->overlay->hide();
    }
}

bool QcwKeyAssist::isVisible() const
{
    return impl->overlay && impl->overlay->isVisible();
}

QString QcwKeyAssist::currentText() const
{
    return isVisible() ? impl->overlay->text() : QString();
}

bool QcwKeyAssist::eventFilter(QObject* watched, QEvent* event)
{
    switch (event->type())
    {
    case QEvent::KeyPress:
        impl->lastSource = Source::Keyboard;
        break;
    case QEvent::MouseButtonPress:
    case QEvent::MouseButtonDblClick:
        impl->lastSource = Source::Mouse;
        break;
    default:
        break;
    }

    return QObject::eventFilter(watched, event);
}

QT_END_NAMESPACE
