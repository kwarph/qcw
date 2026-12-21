// SPDX-FileCopyrightText: 2026 Cheng Lei <kwarph@users.noreply.github.com>
// SPDX-License-Identifier: BSD-3-Clause

#include "QcwResourcePaths.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QStandardPaths>

QT_BEGIN_NAMESPACE

class QcwResourcePathsPrivate
{
public:
    QString prefix;
    QString component;
    QStringList pluginBuckets;

    QStringList pluginDirectoriesBefore;
    QStringList themeRootsBefore;
    QStringList translationDirectoriesBefore;

    QStringList pluginDirectoriesAfter;
    QStringList themeRootsAfter;
    QStringList translationDirectoriesAfter;
};

namespace
{

void appendUnique(QStringList& directories, const QString& directory)
{
    if (directory.isEmpty())
    {
        return;
    }

    const QString cleaned = QDir::cleanPath(directory);
    if (!directories.contains(cleaned))
    {
        directories.append(cleaned);
    }
}

void appendUnique(QStringList& directories, const QStringList& additions)
{
    for (const QString& directory : additions)
    {
        appendUnique(directories, directory);
    }
}

QString applicationDir()
{
    return QCoreApplication::instance() ? QCoreApplication::applicationDirPath() : QString();
}

/// The parent of the nearest ancestor named "bin", or empty when the executable is not below
/// one. This is the prefix a portable install and an installed Unix layout both use.
QString prefixFromApplicationDir(const QString& applicationDirectory)
{
    if (applicationDirectory.isEmpty())
    {
        return {};
    }

    QDir directory(applicationDirectory);
    for (;;)
    {
        if (directory.dirName() == QStringLiteral("bin"))
        {
            return QDir(directory.absoluteFilePath(QStringLiteral(".."))).absolutePath();
        }

        const QString path = directory.absolutePath();
        if (!directory.cdUp() || directory.absolutePath() == path)
        {
            break;
        }
    }

    return {};
}

/// Every ancestor named "bin" contributes a prefix. The executable can sit one level below the
/// bin directory, so all candidates are kept for the installed plugin directories.
QStringList installationPrefixes(const QString& applicationDirectory)
{
    QStringList prefixes;
    if (applicationDirectory.isEmpty())
    {
        return prefixes;
    }

    QDir directory(applicationDirectory);
    for (;;)
    {
        if (directory.dirName() == QStringLiteral("bin"))
        {
            prefixes.append(QDir(directory.absoluteFilePath(QStringLiteral(".."))).absolutePath());
        }

        const QString path = directory.absolutePath();
        if (!directory.cdUp() || directory.absolutePath() == path)
        {
            break;
        }
    }

    return prefixes;
}

QStringList applicationDirectoryNames()
{
    QStringList names;
    if (!QCoreApplication::instance())
    {
        return names;
    }

    const QString executableName = QFileInfo(QCoreApplication::applicationFilePath()).completeBaseName();
    if (!executableName.isEmpty())
    {
        names.append(executableName);
    }

    const QString applicationName = QCoreApplication::applicationName();
    if (!applicationName.isEmpty() && !names.contains(applicationName))
    {
        names.append(applicationName);
    }

    return names;
}

QStringList genericDataLocations()
{
    return QStandardPaths::standardLocations(QStandardPaths::GenericDataLocation);
}

void appendApplicationLocalPlugins(QStringList& directories, const QString& applicationDirectory)
{
    if (applicationDirectory.isEmpty())
    {
        return;
    }

    const QDir applicationDir(applicationDirectory);
    appendUnique(directories, applicationDir.absoluteFilePath(QStringLiteral("plugins")));

#ifdef Q_OS_MACOS
    // A bundle keeps its plugins in Contents/PlugIns. In a build tree the bundle sits in bin/
    // with the plugin copies beside it, which is where the example projects deploy them.
    QDir contentsDir(applicationDirectory);
    if (contentsDir.dirName() == QStringLiteral("MacOS") && contentsDir.cdUp() &&
        contentsDir.dirName() == QStringLiteral("Contents"))
    {
        appendUnique(directories, contentsDir.absoluteFilePath(QStringLiteral("PlugIns")));

        QDir bundleDir(contentsDir.absolutePath());
        if (bundleDir.cdUp())
        {
            appendUnique(directories, bundleDir.absoluteFilePath(QStringLiteral("plugins")));
        }
    }
#endif
}

void appendInstalledPlugins(QStringList& directories)
{
#ifdef Q_OS_UNIX
    const QStringList names = applicationDirectoryNames();
    for (const QString& prefix : installationPrefixes(applicationDir()))
    {
        for (const QString& name : names)
        {
            appendUnique(directories, QDir(prefix).absoluteFilePath(QStringLiteral("lib/%1/plugins").arg(name)));

#ifdef Q_OS_LINUX
            appendUnique(directories, QDir(prefix).absoluteFilePath(QStringLiteral("lib64/%1/plugins").arg(name)));

            // Multiarch distributions install into PREFIX/lib/TRIPLET/NAME/plugins. The
            // triplet is chosen by the distribution, so use the directories that exist
            // instead of hard-coding one.
            const QDir libDir(QDir(prefix).absoluteFilePath(QStringLiteral("lib")));
            const auto triplets = libDir.entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name);
            for (const QString& triplet : triplets)
            {
                const QString pluginDir = libDir.absoluteFilePath(QStringLiteral("%1/%2/plugins").arg(triplet, name));
                if (QFileInfo(pluginDir).isDir())
                {
                    appendUnique(directories, pluginDir);
                }
            }
#endif
        }
    }
#else
    Q_UNUSED(directories)
#endif
}

QStringList cleanedBucketNames(const QStringList& buckets)
{
    QStringList result;
    for (const QString& bucket : buckets)
    {
        if (!bucket.isEmpty())
        {
            appendUnique(result, bucket);
        }
    }
    return result;
}

QStringList
prefixPluginDirectories(const QString& prefix, const QString& component, const QStringList& buckets, bool modernLayout)
{
    QStringList directories;
    if (prefix.isEmpty())
    {
        return directories;
    }

    if (modernLayout)
    {
        if (component.isEmpty())
        {
            return directories;
        }

        for (const QString& bucket : buckets)
        {
            appendUnique(directories,
                         QDir(prefix).absoluteFilePath(QStringLiteral("lib/%1/plugins/%2").arg(component, bucket)));
        }
        return directories;
    }

    for (const QString& bucket : buckets)
    {
        appendUnique(directories, QDir(prefix).absoluteFilePath(QStringLiteral("plugins/%1").arg(bucket)));
    }

    // The legacy root layout also allowed the plugins to sit directly in PREFIX/plugins.
    appendUnique(directories, QDir(prefix).absoluteFilePath(QStringLiteral("plugins")));
    return directories;
}

} // namespace

// -----------------------------------------------------------------------------

QcwResourcePaths::QcwResourcePaths() :
    impl { new QcwResourcePathsPrivate }
{
}

QcwResourcePaths::~QcwResourcePaths()
{
    delete impl;
}

void QcwResourcePaths::setPrefix(const QString& prefix)
{
    impl->prefix = prefix;
}

void QcwResourcePaths::setComponent(const QString& component)
{
    impl->component = component;
}

void QcwResourcePaths::setPluginBuckets(const QStringList& buckets)
{
    impl->pluginBuckets = buckets;
}

void QcwResourcePaths::addPluginDirectory(const QString& directory, Position position)
{
    appendUnique(position == Position::BeforeDefaults ? impl->pluginDirectoriesBefore : impl->pluginDirectoriesAfter,
                 directory);
}

void QcwResourcePaths::addThemeRoot(const QString& themeRoot, Position position)
{
    appendUnique(position == Position::BeforeDefaults ? impl->themeRootsBefore : impl->themeRootsAfter, themeRoot);
}

void QcwResourcePaths::addTranslationDirectory(const QString& directory, Position position)
{
    appendUnique(position == Position::BeforeDefaults ? impl->translationDirectoriesBefore :
                                                        impl->translationDirectoriesAfter,
                 directory);
}

QStringList QcwResourcePaths::pluginDirectories() const
{
    QStringList directories;
    appendUnique(directories, impl->pluginDirectoriesBefore);

    const QString applicationDirectory = applicationDir();
    appendApplicationLocalPlugins(directories, applicationDirectory);

    const QString prefix =
        impl->prefix.isEmpty() ? prefixFromApplicationDir(applicationDirectory) : QDir::cleanPath(impl->prefix);
    const QString component = QDir::cleanPath(impl->component);
    const QStringList buckets = cleanedBucketNames(impl->pluginBuckets);

    appendUnique(directories, prefixPluginDirectories(prefix, component, buckets, /*modernLayout=*/true));
    appendUnique(directories, prefixPluginDirectories(prefix, component, buckets, /*modernLayout=*/false));
    appendInstalledPlugins(directories);

    appendUnique(directories, impl->pluginDirectoriesAfter);
    return directories;
}

QStringList QcwResourcePaths::themeRoots() const
{
    QStringList roots;
    appendUnique(roots, impl->themeRootsBefore);

    const QString applicationDirectory = applicationDir();
    if (!applicationDirectory.isEmpty())
    {
        appendUnique(roots, QDir(applicationDirectory).absoluteFilePath(QStringLiteral("themes/ui")));
    }

    const QString prefix =
        impl->prefix.isEmpty() ? prefixFromApplicationDir(applicationDirectory) : QDir::cleanPath(impl->prefix);
    const QString component = QDir::cleanPath(impl->component);
    if (!prefix.isEmpty() && !component.isEmpty())
    {
        appendUnique(roots, QDir(prefix).absoluteFilePath(QStringLiteral("share/%1/themes/ui").arg(component)));
    }
    if (!prefix.isEmpty())
    {
        appendUnique(roots, QDir(prefix).absoluteFilePath(QStringLiteral("themes/ui")));
    }

    for (const QString& location : genericDataLocations())
    {
        appendUnique(roots, QDir(location).absoluteFilePath(QStringLiteral("qcw/themes/ui")));
    }

    appendUnique(roots, impl->themeRootsAfter);
    return roots;
}

QStringList QcwResourcePaths::translationDirectories() const
{
    QStringList directories;
    appendUnique(directories, impl->translationDirectoriesBefore);

    const QString applicationDirectory = applicationDir();
    if (!applicationDirectory.isEmpty())
    {
        appendUnique(directories, QDir(applicationDirectory).absoluteFilePath(QStringLiteral("translations")));
    }

    const QString prefix =
        impl->prefix.isEmpty() ? prefixFromApplicationDir(applicationDirectory) : QDir::cleanPath(impl->prefix);
    const QString component = QDir::cleanPath(impl->component);
    if (!prefix.isEmpty() && !component.isEmpty())
    {
        appendUnique(directories,
                     QDir(prefix).absoluteFilePath(QStringLiteral("share/%1/translations").arg(component)));
    }
    if (!prefix.isEmpty())
    {
        appendUnique(directories, QDir(prefix).absoluteFilePath(QStringLiteral("translations")));
    }

    for (const QString& location : genericDataLocations())
    {
        appendUnique(directories, QDir(location).absoluteFilePath(QStringLiteral("qcw/translations")));
    }

    appendUnique(directories, impl->translationDirectoriesAfter);
    return directories;
}

QT_END_NAMESPACE
