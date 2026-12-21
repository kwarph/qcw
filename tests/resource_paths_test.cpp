// Checks QcwResourcePaths: the default portable/installed sources, the modern prefix layout,
// explicit directories on both sides of the defaults, and the de-duplication between them.

#include "QcwResourcePaths.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QLibraryInfo>
#include <QTemporaryDir>
#include <algorithm>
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

QString path(const QString& root, const QString& relative)
{
    return QDir(root).absoluteFilePath(relative);
}

bool hasNoDuplicates(const QStringList& values)
{
    QStringList sorted = values;
    sorted.sort();
    const auto end = std::unique(sorted.begin(), sorted.end());
    return !values.contains(QString()) && end == sorted.end() && sorted.size() == values.size();
}
} // namespace

int main(int argc, char* argv[])
{
    QCoreApplication app(argc, argv);
    QCoreApplication::setApplicationName(QStringLiteral("resource_paths_test_app"));

    const QDir applicationDir(QCoreApplication::applicationDirPath());
    const QString appLocalPlugins = applicationDir.absoluteFilePath(QStringLiteral("plugins"));
    const QString appLocalThemes = applicationDir.absoluteFilePath(QStringLiteral("themes/ui"));
    const QString appLocalTranslations = applicationDir.absoluteFilePath(QStringLiteral("translations"));
    const QString detectedPrefix = QDir::cleanPath(applicationDir.absoluteFilePath(QStringLiteral("..")));

    // --------------------------------------------------------------------- defaults

    {
        QcwResourcePaths paths;
        const QStringList plugins = paths.pluginDirectories();
        const QStringList themes = paths.themeRoots();
        const QStringList translations = paths.translationDirectories();

        check(!plugins.isEmpty() && plugins.first() == appLocalPlugins,
              "the app-local plugin directory is the first default");
        check(plugins.contains(path(detectedPrefix, QStringLiteral("plugins"))),
              "the legacy PREFIX/plugins directory is a default candidate");
        check(hasNoDuplicates(plugins), "the default plugin directories are unique and non-empty");

        check(!themes.isEmpty() && themes.first() == appLocalThemes, "the app-local theme root is the first default");
        check(themes.contains(path(detectedPrefix, QStringLiteral("themes/ui"))),
              "the legacy PREFIX/themes/ui root is a default candidate");
        check(hasNoDuplicates(themes), "the default theme roots are unique and non-empty");

        check(!translations.isEmpty() && translations.first() == appLocalTranslations,
              "the app-local translation directory is the first default");
        check(translations.contains(path(detectedPrefix, QStringLiteral("translations"))),
              "the legacy PREFIX/translations directory is a default candidate");
        check(hasNoDuplicates(translations), "the default translation directories are unique and non-empty");
        check(!translations.contains(QLibraryInfo::path(QLibraryInfo::TranslationsPath)),
              "Qt's translations directory is not part of the resource list");
    }

    // --------------------------------------------------------------- prefix layout

    QTemporaryDir temporary;
    check(temporary.isValid(), "the temporary prefix exists");
    const QString prefix = QDir::cleanPath(temporary.path());

    {
        QcwResourcePaths paths;
        paths.setPrefix(prefix);
        paths.setComponent(QStringLiteral("gusu"));
        paths.setPluginBuckets({ QStringLiteral("gusucommon"), QStringLiteral("gusucpp") });

        const QString finalCommon = path(prefix, QStringLiteral("lib/gusu/plugins/gusucommon"));
        const QString finalCpp = path(prefix, QStringLiteral("lib/gusu/plugins/gusucpp"));
        const QString legacyCommon = path(prefix, QStringLiteral("plugins/gusucommon"));
        const QString legacyCpp = path(prefix, QStringLiteral("plugins/gusucpp"));
        const QString legacyFlat = path(prefix, QStringLiteral("plugins"));

        const QStringList plugins = paths.pluginDirectories();
        check(plugins.contains(finalCommon), "the modern plugin layout uses the component and bucket");
        check(plugins.contains(finalCpp), "every configured bucket is a modern plugin directory");
        check(plugins.contains(legacyCommon) && plugins.contains(legacyCpp),
              "the legacy root layout expands the same buckets");
        check(plugins.contains(legacyFlat), "the legacy flat plugins directory is a fallback");
        check(plugins.indexOf(finalCommon) < plugins.indexOf(legacyCommon),
              "the modern plugin layout precedes the legacy layout");
        check(plugins.indexOf(legacyCommon) < plugins.indexOf(legacyFlat),
              "bucket directories precede the flat legacy directory");

        const QStringList themes = paths.themeRoots();
        const QString modernThemes = path(prefix, QStringLiteral("share/gusu/themes/ui"));
        const QString legacyThemes = path(prefix, QStringLiteral("themes/ui"));
        check(themes.contains(modernThemes), "the modern theme root is generated");
        check(themes.contains(legacyThemes), "the legacy theme root is generated");
        check(themes.indexOf(modernThemes) < themes.indexOf(legacyThemes),
              "the modern theme root precedes the legacy root");

        const QStringList translations = paths.translationDirectories();
        const QString modernTranslations = path(prefix, QStringLiteral("share/gusu/translations"));
        const QString legacyTranslations = path(prefix, QStringLiteral("translations"));
        check(translations.contains(modernTranslations), "the modern translation directory is generated");
        check(translations.contains(legacyTranslations), "the legacy translation directory is generated");
        check(translations.indexOf(modernTranslations) < translations.indexOf(legacyTranslations),
              "the modern translation directory precedes the legacy directory");
    }

    // -------------------------------------------------------- buckets and component

    {
        QcwResourcePaths paths;
        paths.setPrefix(prefix);
        paths.setComponent(QStringLiteral("gusu"));

        const QStringList plugins = paths.pluginDirectories();
        check(!plugins.contains(path(prefix, QStringLiteral("lib/gusu/plugins"))),
              "the modern plugin root is never loaded as one directory");
        check(paths.themeRoots().contains(path(prefix, QStringLiteral("share/gusu/themes/ui"))),
              "a component without buckets still enables the modern theme root");
        check(paths.translationDirectories().contains(path(prefix, QStringLiteral("share/gusu/translations"))),
              "a component without buckets still enables the modern translation directory");
    }

    {
        QcwResourcePaths paths;
        paths.setPrefix(prefix);
        paths.setPluginBuckets({ QStringLiteral("gusucommon") });

        check(!paths.pluginDirectories().contains(path(prefix, QStringLiteral("lib/gusu/plugins/gusucommon"))),
              "the modern plugin layout needs a component");
        check(!paths.themeRoots().contains(path(prefix, QStringLiteral("share/gusu/themes/ui"))),
              "the modern theme layout needs a component");
        check(paths.pluginDirectories().contains(path(prefix, QStringLiteral("plugins/gusucommon"))),
              "the legacy plugin layout needs no component");
    }

    // ------------------------------------------------------- explicit directories

    {
        QcwResourcePaths paths;
        paths.setPrefix(prefix);
        paths.setComponent(QStringLiteral("gusu"));
        paths.setPluginBuckets({ QStringLiteral("gusucommon") });

        const QString highPlugin = path(prefix, QStringLiteral("custom-plugins"));
        const QString lowPlugin = path(prefix, QStringLiteral("fallback-plugins"));
        const QString highThemes = path(prefix, QStringLiteral("custom/themes/ui"));
        const QString lowThemes = path(prefix, QStringLiteral("fallback/themes/ui"));
        const QString highTranslations = path(prefix, QStringLiteral("custom/translations"));
        const QString lowTranslations = path(prefix, QStringLiteral("fallback/translations"));

        paths.addPluginDirectory(highPlugin);
        paths.addPluginDirectory(lowPlugin, QcwResourcePaths::Position::AfterDefaults);
        paths.addThemeRoot(highThemes);
        paths.addThemeRoot(lowThemes, QcwResourcePaths::Position::AfterDefaults);
        paths.addTranslationDirectory(highTranslations);
        paths.addTranslationDirectory(lowTranslations, QcwResourcePaths::Position::AfterDefaults);

        const QStringList plugins = paths.pluginDirectories();
        const QStringList themes = paths.themeRoots();
        const QStringList translations = paths.translationDirectories();

        check(plugins.first() == highPlugin, "an explicit plugin directory is searched before all defaults");
        check(plugins.last() == lowPlugin, "an explicitly deferred plugin directory is searched last");
        check(themes.first() == highThemes, "an explicit theme root is searched before all defaults");
        check(themes.last() == lowThemes, "an explicitly deferred theme root is searched last");
        check(translations.first() == highTranslations,
              "an explicit translation directory is searched before all defaults");
        check(translations.last() == lowTranslations, "an explicitly deferred translation directory is searched last");
    }

    // ------------------------------------------------------------------- de-duplication

    {
        QcwResourcePaths paths;
        paths.setPrefix(prefix);
        paths.setComponent(QStringLiteral("gusu"));
        paths.setPluginBuckets({ QStringLiteral("gusucommon"), QStringLiteral("gusucommon") });

        const QString modern = path(prefix, QStringLiteral("lib/gusu/plugins/gusucommon"));
        const QString legacy = path(prefix, QStringLiteral("plugins/gusucommon"));
        paths.addPluginDirectory(modern, QcwResourcePaths::Position::AfterDefaults);
        paths.addThemeRoot(path(prefix, QStringLiteral("themes/ui")));

        const QStringList plugins = paths.pluginDirectories();
        const QStringList themes = paths.themeRoots();
        check(plugins.count(modern) == 1, "a directory added on both sides is kept once");
        check(plugins.count(legacy) == 1, "a duplicate bucket is kept once");
        check(themes.count(path(prefix, QStringLiteral("themes/ui"))) == 1,
              "an explicit theme root that is also a default is kept once");
    }

    if (failures != 0)
    {
        std::fprintf(stderr, "%d check(s) failed\n", failures);
        return 1;
    }

    std::printf("all checks passed\n");
    return 0;
}
