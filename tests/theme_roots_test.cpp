// Checks QcwThemeManager::setThemeRoots(): roots are scanned in the configured order, the first
// root owning a theme name wins, and themes saved in settings only fill the names no current root
// provides.

#include "QcwSettings.h"
#include "QcwThemeManager.h"

#include <QApplication>
#include <QDataStream>
#include <QDir>
#include <QFile>
#include <QMap>
#include <QSettings>
#include <QStringList>
#include <QTemporaryDir>
#include <cstdio>

namespace
{
int failures = 0;

void check(bool condition, const char* message)
{
    std::fprintf(stderr, "%s %s\n", condition ? "ok  " : "FAIL", message);
    if (!condition)
    {
        ++failures;
    }
}

QString writeTheme(const QString& themeRoot, const QString& name)
{
    const QDir directory(QDir(themeRoot).absoluteFilePath(name));
    if (!QDir().mkpath(directory.path()))
    {
        return {};
    }

    QFile palette(directory.filePath(QString::fromLatin1(QcwThemeManager::PaletteFileName)));
    if (!palette.open(QIODevice::WriteOnly))
    {
        return {};
    }
    palette.write(R"({"style":"Fusion","colors":{"Window":"#ffffff"}})");
    palette.close();
    return directory.absolutePath();
}
} // namespace

int main(int argc, char* argv[])
{
    QApplication app(argc, argv);

    QTemporaryDir temporary;
    if (!temporary.isValid())
    {
        std::fprintf(stderr, "cannot create the temporary directory\n");
        return 1;
    }

    const QString rootA = QDir(temporary.path()).absoluteFilePath(QStringLiteral("themes-a"));
    const QString rootB = QDir(temporary.path()).absoluteFilePath(QStringLiteral("themes-b"));
    const QString sharedA = writeTheme(rootA, QStringLiteral("Shared"));
    const QString sharedB = writeTheme(rootB, QStringLiteral("Shared"));
    const QString onlyA = writeTheme(rootA, QStringLiteral("OnlyA"));
    const QString onlyB = writeTheme(rootB, QStringLiteral("OnlyB"));
    const QString savedOnly =
        writeTheme(QDir(temporary.path()).absoluteFilePath(QStringLiteral("saved")), QStringLiteral("SavedOnly"));
    if (sharedA.isEmpty() || sharedB.isEmpty() || onlyA.isEmpty() || onlyB.isEmpty() || savedOnly.isEmpty())
    {
        std::fprintf(stderr, "cannot write the test themes\n");
        return 1;
    }

    const QString settingsPath = QDir(temporary.path()).absoluteFilePath(QStringLiteral("QcwSettings.ini"));
    {
        QMap<QString, QString> savedThemes;
        savedThemes.insert(QStringLiteral("Shared"), sharedB);
        savedThemes.insert(QStringLiteral("SavedOnly"), savedOnly);

        QByteArray serialized;
        QDataStream stream(&serialized, QIODevice::WriteOnly);
        stream << savedThemes;

        QSettings settings(settingsPath, QSettings::IniFormat);
        settings.setValue(QStringLiteral("appearance/themes/themeInfos"), serialized);
        settings.setValue(QStringLiteral("appearance/themes/currentTheme"), QStringLiteral("Shared"));
    }

    QcwSettings::initialize([settingsPath]()
    {
        return QSettings(settingsPath, QSettings::IniFormat);
    });

    themeManager->setThemeRoots({ rootA, rootB });
    themeManager->initialize();

    const QMap<QString, QString>& themes = themeManager->allThemes();
    check(themes.value(QStringLiteral("Shared")) == sharedA,
          "the first configured root owns a theme name that another root and the settings also contain");
    check(themes.value(QStringLiteral("OnlyA")) == onlyA, "a theme from the first root is registered");
    check(themes.value(QStringLiteral("OnlyB")) == onlyB, "a theme from the second root is registered");
    check(themes.value(QStringLiteral("SavedOnly")) == savedOnly,
          "a saved theme absent from the current roots is restored");
    check(themeManager->currentTheme() == QStringLiteral("Shared"), "the saved current theme is kept");
    check(themeManager->currentThemeDirectory() == sharedA,
          "the current theme follows the winning root rather than the saved path");

    if (failures != 0)
    {
        std::fprintf(stderr, "%d check(s) failed\n", failures);
        return 1;
    }

    std::printf("all checks passed\n");
    return 0;
}
