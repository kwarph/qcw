// SPDX-FileCopyrightText: 2026 Cheng Lei <kwarph@users.noreply.github.com>
// SPDX-License-Identifier: BSD-3-Clause

// Checks the optional key-assist overlay: source tracking, the two settings, and the text.

#include "QcwCommandRegistry.h"
#include "QcwKeyAssist.h"
#include "QcwLambdaCommandHandler.h"
#include "QcwSettings.h"
#include "QcwTabFolder.h"
#include "QcwWindow.h"

#include <QApplication>
#include <QKeyEvent>
#include <QKeySequence>
#include <QMouseEvent>
#include <QSettings>
#include <QTemporaryDir>
#include <QWidget>

#include <cstdio>

namespace
{

int failures = 0;

class TestWindow : public QcwWindow
{
public:
    QcwTabFolder* createSharedFolder() override
    {
        return new QcwTabFolder { this };
    }
};

void check(bool ok, const char* what, const QString& detail = {})
{
    std::fprintf(stderr, "%s %s%s%s\n", ok ? "ok  " : "FAIL", what, detail.isEmpty() ? "" : " - ",
                 detail.isEmpty() ? "" : qUtf8Printable(detail));
    if (!ok)
    {
        ++failures;
    }
}

void sendKey(QWidget* window)
{
    QKeyEvent event { QEvent::KeyPress, Qt::Key_K, Qt::ControlModifier };
    QApplication::sendEvent(window, &event);
}

void sendMouse(QWidget* window)
{
    QMouseEvent event { QEvent::MouseButtonPress, QPointF { 10, 10 }, QPointF { 10, 10 },
                        Qt::LeftButton,           Qt::LeftButton,     Qt::NoModifier };
    QApplication::sendEvent(window, &event);
}

} // namespace

int main(int argc, char* argv[])
{
    QApplication app { argc, argv };

    QTemporaryDir directory;
    if (!directory.isValid())
    {
        std::fprintf(stderr, "FAIL no temporary directory\n");
        return 1;
    }

    const auto settingsPath = directory.filePath(QStringLiteral("QcwSettings.ini"));
    QcwSettings::initialize([settingsPath]
    {
        return QSettings { settingsPath, QSettings::IniFormat };
    });

    auto* assist = keyAssist;
    assist->setKeyboardEnabled(false);
    assist->setMouseEnabled(false);
    assist->reload();

    QWidget window;
    window.resize(480, 320);
    window.show();

    const QList<QKeySequence> shortcuts { QKeySequence { QStringLiteral("Ctrl+K") } };

    sendKey(&window);
    assist->showFor(QStringLiteral("Save"), QStringLiteral("Save the file"), shortcuts, &window);
    QApplication::processEvents();
    check(!assist->isVisible(), "keyboard assist is off by default");
    check(!assist->keyboardEnabled() && !assist->mouseEnabled(), "both switches default to off");

    assist->setKeyboardEnabled(true);
    check(assist->keyboardEnabled(), "the keyboard switch turns on");
    sendKey(&window);
    assist->showFor(QStringLiteral("Save"), QStringLiteral("Save the file"), shortcuts, &window);
    QApplication::processEvents();
    check(assist->isVisible(), "a keyboard command shows the overlay");
    check(assist->currentText().contains(QStringLiteral("Save")), "the overlay names the command");
    check(assist->currentText().contains(QStringLiteral("Ctrl+K")), "the overlay shows the sequence");
    assist->hide();
    check(!assist->isVisible(), "hide() removes the overlay");

    assist->setKeyboardEnabled(false);
    assist->setMouseEnabled(true);
    sendMouse(&window);
    assist->showFor(QStringLiteral("Open"), QStringLiteral("Open a file"), shortcuts, &window);
    QApplication::processEvents();
    check(assist->isVisible(), "a mouse command shows the overlay when mouse assist is on");
    check(assist->currentText().contains(QStringLiteral("Open")), "the mouse overlay names the command");
    assist->hide();

    assist->setMouseEnabled(false);
    sendMouse(&window);
    assist->showFor(QStringLiteral("Open"), QStringLiteral("Open a file"), shortcuts, &window);
    QApplication::processEvents();
    check(!assist->isVisible(), "disabling mouse assist hides the overlay");

    assist->setKeyboardEnabled(true);
    assist->reload();
    check(assist->keyboardEnabled() && !assist->mouseEnabled(), "reload reads the persisted switches");

    // The window hook: a keyboard-invoked command shows the overlay with its active sequence.
    QcwCommandInfo info;
    info.id = QStringLiteral("Test/KeyAssist");
    info.label = QStringLiteral("Assist");
    info.category = QStringLiteral("Test");
    info.defaultShortcut = QKeySequence { QStringLiteral("Ctrl+K") };
    commandRegistry->registerCommand(info);

    TestWindow assistWindow;
    assistWindow.setId(QStringLiteral("key-assist-test"));
    assistWindow.setupUi();
    QcwLambdaCommandHandler handler;
    assistWindow.registerHandler(info.id, &handler);
    assist->setKeyboardEnabled(true);
    sendKey(&assistWindow);
    check(assistWindow.executeCommand(info.id), "the window executes the command");
    QApplication::processEvents();
    check(assist->isVisible(), "the window shows the assistant for a keyboard command");
    check(assist->currentText().contains(QStringLiteral("Assist")), "the window assistant names the command");
    assist->hide();

    assistWindow.unregisterHandler(info.id);
    commandRegistry->unregisterCommand(info.id);
    assist->setKeyboardEnabled(false);
    assist->setMouseEnabled(false);

    std::fprintf(stderr, "%s (%d failure(s))\n", failures == 0 ? "PASS" : "FAIL", failures);
    return failures == 0 ? 0 : 1;
}
