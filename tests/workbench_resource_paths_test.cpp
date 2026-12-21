// Checks the QcwWorkbench resource-path hook: configureResourcePaths() runs after QcwSettings is
// available and before the theme manager initializes, and the paths it configures reach both the
// theme manager and the translation search list.

#include "QcwPathUtils.h"
#include "QcwResourcePaths.h"
#include "QcwSettings.h"
#include "QcwThemeManager.h"
#include "QcwTranslations.h"
#include "QcwWindow.h"
#include "QcwWorkbench.h"

#include <QApplication>
#include <QDir>
#include <QFile>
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

class ResourceWorkbench : public QcwWorkbench
{
public:
    QString prefix;
    QString configDirectory;
    QString themeRoot;
    bool hookCalled { false };
    QString settingValue;

    QcwWindow* createWindow() override
    {
        return new QcwWindow;
    }

protected:
    bool setConfigDirectory() override
    {
        return QcwAppDirectories::setConfigDirectory(configDirectory);
    }

    void configureResourcePaths(QcwResourcePaths& paths) override
    {
        hookCalled = true;
        settingValue = QcwSettings::get().value(QStringLiteral("resourceTest/customTranslations")).toString();

        paths.setPrefix(prefix);
        paths.setComponent(QStringLiteral("gusu"));
        paths.setPluginBuckets({ QStringLiteral("gusucommon"), QStringLiteral("gusucpp") });
        paths.addThemeRoot(themeRoot);
        if (!settingValue.isEmpty())
        {
            paths.addTranslationDirectory(settingValue);
        }
    }
};
} // namespace

int main(int argc, char* argv[])
{
    QTemporaryDir temporary;
    if (!temporary.isValid())
    {
        std::fprintf(stderr, "cannot create the temporary directory\n");
        return 1;
    }

    const QString xdgData = QDir(temporary.path()).absoluteFilePath(QStringLiteral("xdg-data"));
    const QString xdgConfig = QDir(temporary.path()).absoluteFilePath(QStringLiteral("xdg-config"));
    qputenv("XDG_DATA_HOME", xdgData.toUtf8());
    qputenv("XDG_CONFIG_HOME", xdgConfig.toUtf8());

    QApplication app(argc, argv);

    const QString prefix = QDir(temporary.path()).absoluteFilePath(QStringLiteral("prefix"));
    const QString themeDirectory = writeTheme(QDir(prefix).absoluteFilePath(QStringLiteral("share/gusu/themes/ui")),
                                              QStringLiteral("GusuTestTheme"));
    const QString configuredThemeRoot = QDir(prefix).absoluteFilePath(QStringLiteral("custom/themes/ui"));
    const QString configuredThemeDirectory = writeTheme(configuredThemeRoot, QStringLiteral("CustomTestTheme"));
    const QString customTranslations = QDir(prefix).absoluteFilePath(QStringLiteral("custom/translations"));
    if (themeDirectory.isEmpty() || configuredThemeDirectory.isEmpty())
    {
        std::fprintf(stderr, "cannot write the test themes\n");
        return 1;
    }

    const QString configDirectory = QDir(temporary.path()).absoluteFilePath(QStringLiteral("config"));
    QDir().mkpath(configDirectory);
    const QString settingsPath = QDir(configDirectory).filePath(QStringLiteral("QcwSettings.ini"));
    {
        QSettings settings(settingsPath, QSettings::IniFormat);
        settings.setValue(QStringLiteral("resourceTest/customTranslations"), customTranslations);
    }

    ResourceWorkbench workbench;
    workbench.prefix = prefix;
    workbench.configDirectory = configDirectory;
    workbench.themeRoot = configuredThemeRoot;

    check(workbench.initialize(QStringLiteral("resource_paths_workbench_test_app"),
                               QStringLiteral("Resource Paths Workbench Test"), QStringLiteral("qcw.org"),
                               QStringLiteral("qcw"), QStringLiteral("1.0.0"), true, false),
          "the workbench initializes");
    check(workbench.hookCalled, "configureResourcePaths() runs during initialize()");
    check(workbench.settingValue == customTranslations, "the hook can read the workbench settings");

    const QMap<QString, QString>& themes = themeManager->allThemes();
    check(themes.contains(QStringLiteral("GusuTestTheme")),
          "the configured prefix theme root is scanned before the initial theme is chosen");
    check(themes.contains(QStringLiteral("CustomTestTheme")),
          "an explicit theme root from the hook reaches the theme manager");

    const QStringList translationDirectories = QcwTranslations::catalogDirectories();
    const QString modernTranslations = QDir(prefix).absoluteFilePath(QStringLiteral("share/gusu/translations"));
    check(translationDirectories.contains(modernTranslations),
          "the configured modern translation directory reaches QcwTranslations");
    check(translationDirectories.contains(customTranslations),
          "a custom translation directory read from settings reaches QcwTranslations");

    if (failures != 0)
    {
        std::fprintf(stderr, "%d check(s) failed\n", failures);
        return 1;
    }

    std::printf("all checks passed\n");
    return 0;
}
