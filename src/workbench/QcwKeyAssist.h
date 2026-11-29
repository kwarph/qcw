// SPDX-FileCopyrightText: 2026 Cheng Lei <kwarph@users.noreply.github.com>
// SPDX-License-Identifier: BSD-3-Clause

#pragma once

#include "QcwGlobal.h"

#include <QKeySequence>
#include <QList>
#include <QObject>
#include <QString>

QT_BEGIN_NAMESPACE

class QWidget;
class QcwKeyAssistPrivate;

/**
 * @class QcwKeyAssist
 * @brief The optional keyboard-learning overlay.
 *
 * @details When enabled, the window calls showFor() after a command runs from the keyboard or the
 * mouse and the overlay names the command and its active sequences for a short time. The
 * keyboard/mouse switches live under @c general/keys/keyAssist and default to off; the Keys page
 * edits them. The class records the last input source with an application event filter, because
 * QAction::triggered() does not say whether a key or the mouse caused it.
 *
 * The overlay is a frameless, non-activating label owned by this singleton. The class is
 * GUI-thread only and stores no command or action; a second instance would never be seen because
 * call sites use the @c keyAssist macro.
 */
class QCW_EXPORT QcwKeyAssist : public QObject
{
    Q_OBJECT

public:
    /// Where the last command invocation came from.
    enum class Source
    {
        Unknown,
        Keyboard,
        Mouse
    };

    /// Builds the assistant; @c instance() is the intended access.
    explicit QcwKeyAssist(QObject* parent = nullptr);
    ~QcwKeyAssist() override;

    /// The process-wide instance.
    static QcwKeyAssist* instance();

    /// Re-reads both settings from QcwSettings; call at startup and after a preferences import.
    void reload();

    /// True when keyboard-triggered commands show the overlay.
    bool keyboardEnabled() const;

    /// True when mouse-triggered commands show the overlay.
    bool mouseEnabled() const;

    /// Persists and applies the keyboard switch.
    void setKeyboardEnabled(bool enabled);

    /// Persists and applies the mouse switch.
    void setMouseEnabled(bool enabled);

    /**
     * @brief Shows the overlay near @p window when the last input source is enabled.
     * @param label The command label.
     * @param description The command description; may be empty.
     * @param shortcuts Every active sequence of the command; an empty list is ignored.
     * @param window The window to anchor the overlay to.
     */
    void
    showFor(const QString& label, const QString& description, const QList<QKeySequence>& shortcuts, QWidget* window);

    /// Hides the overlay immediately.
    void hide();

    /// True while the overlay is visible.
    bool isVisible() const;

    /// The overlay's current text; empty while hidden.
    QString currentText() const;

signals:
    /// One of the two settings changed.
    void settingsChanged();

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    QcwKeyAssistPrivate* impl;
};

/// Shorthand for QcwKeyAssist::instance().
#ifndef keyAssist
#define keyAssist QcwKeyAssist::instance()
#endif

QT_END_NAMESPACE
