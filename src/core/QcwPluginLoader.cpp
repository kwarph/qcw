// SPDX-FileCopyrightText: 2026 Cheng Lei <kwarph@users.noreply.github.com>
// SPDX-License-Identifier: BSD-3-Clause

#include "QcwPluginLoader.h"
#include "QcwPlugin.h"
#include "QcwPluginManager.h"
#include "QcwResourcePaths.h"
#include <QDir>
#include <QLibrary>
#include <QMessageBox>
#include <QPluginLoader>

QT_BEGIN_NAMESPACE

bool QcwPluginLoader::loadPlugin(const QString& filePath)
{
    if (!QLibrary::isLibrary(filePath))
    {
        qWarning() << filePath << "is not a library file";
        return false;
    }

    // A local loader: its destructor leaves the plugin in memory, which is what lets the
    // manager keep the instance below. See the note about unload() in the header.
    QPluginLoader pluginLoader(filePath);

    QObject* plugin = pluginLoader.instance();
    if (!plugin)
    {
        QMessageBox::warning(nullptr, QObject::tr("Loading Plugin Failed"), pluginLoader.errorString());
        return false;
    }

    auto* creator = qobject_cast<QcwPlugin*>(plugin);
    if (!creator)
    {
        QMessageBox::warning(nullptr, QObject::tr("Loading Plugin Failed"),
                             QObject::tr("The type of the loaded plugin is not \"QcwPlugin\""));
        return false;
    }

    if (!pluginManager->registerPlugin(creator))
    {
        // Some other file already claimed this type. The object stays as it is: it cannot be
        // deleted here, and the file may well be the very library the registered instance came
        // from, so unloading would take that one with it.
        qWarning() << "Plugin" << creator->type() << "is already registered, ignoring" << filePath;
        return true;
    }

    creator->registerContributions();

    qInfo().noquote()
        << QStringLiteral("Loaded plugin \"%1\" %2 from %3").arg(creator->type(), creator->version(), filePath);
    return true;
}

QStringList QcwPluginLoader::defaultPluginDirectories()
{
    return QcwResourcePaths().pluginDirectories();
}

bool QcwPluginLoader::loadPlugins(const QString& pluginsDir)
{
    QDir dir(pluginsDir);
    if (!dir.exists())
    {
        QMessageBox::critical(nullptr, QObject::tr("Loading Plugins Failed"),
                              QObject::tr("No such directory '%1'.").arg(pluginsDir));
        return false;
    }

    int loaded = 0;
    int failed = 0;

    for (const auto& fileName : dir.entryList(QDir::Files))
    {
        // The directory also holds whatever the build dropped there, so a file that cannot be
        // a library is passed over instead of reported.
        if (!QLibrary::isLibrary(fileName))
        {
            continue;
        }

        if (loadPlugin(dir.absoluteFilePath(fileName)))
        {
            ++loaded;
        }
        else
        {
            ++failed;
        }
    }

    // One line rather than the item-per-argument form, so the counts read as a sentence in
    // the log file.
    qInfo().noquote()
        << QStringLiteral("Loaded %1 plugin(s) from %2, %3 failed").arg(loaded).arg(pluginsDir).arg(failed);

    // At least one failure is what the caller wants to hear about; loading nothing is not.
    return failed == 0;
}

bool QcwPluginLoader::loadPlugins(const QStringList& pluginsDirectories)
{
    bool success = true;

    for (const QString& pluginsDir : pluginsDirectories)
    {
        // The default list names layouts that most applications do not use, so a missing
        // directory is expected and not reported.
        if (!QDir(pluginsDir).exists())
        {
            continue;
        }

        if (!loadPlugins(pluginsDir))
        {
            success = false;
        }
    }

    return success;
}

QT_END_NAMESPACE
