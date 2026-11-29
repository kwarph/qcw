// SPDX-FileCopyrightText: 2026 Cheng Lei <kwarph@users.noreply.github.com>
// SPDX-License-Identifier: BSD-3-Clause

#include "QcwShortcutRegistry.h"

#include "QcwCommandRegistry.h"
#include "QcwIdUtils.h"
#include "QcwSettings.h"

#include <QCoreApplication>
#include <QDebug>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonValue>
#include <QSettings>
#include <QUrl>

#include <algorithm>
#include <utility>

QT_BEGIN_NAMESPACE

namespace
{

constexpr QLatin1String schemeSettingKey { "general/keys/scheme" };
constexpr QLatin1String schemesGroup { "general/keys/schemes" };
constexpr QLatin1String defaultSchemeId { "default" };

QString encodedBindingKey(const QString& commandId, const QString& contextId)
{
    return QString::fromLatin1(QUrl::toPercentEncoding(commandId)) + QLatin1Char('@') +
           QString::fromLatin1(QUrl::toPercentEncoding(contextId));
}

void splitBindingKey(const QString& key, QString* commandId, QString* contextId)
{
    const int separator = key.indexOf(QLatin1Char('@'));
    if (separator < 0)
    {
        *commandId = QString();
        *contextId = QString();
        return;
    }

    *commandId = QString::fromUtf8(QByteArray::fromPercentEncoding(key.left(separator).toLatin1()));
    *contextId = QString::fromUtf8(QByteArray::fromPercentEncoding(key.mid(separator + 1).toLatin1()));
}

bool isValidContextId(const QString& id)
{
    if (id.isEmpty())
    {
        return false;
    }

    for (const auto character : id)
    {
        if (character.isSpace() || character.category() == QChar::Other_Control || character == QLatin1Char('@'))
        {
            return false;
        }
    }

    return true;
}

QString schemeGroup(const QString& schemeId)
{
    return QStringLiteral("general/keys/schemes/") + schemeId;
}

} // namespace

Q_GLOBAL_STATIC(QcwShortcutRegistry, shortcutRegistryInstance)

QcwShortcutRegistry::QcwShortcutRegistry(QObject* parent) :
    QObject { parent }
{
    insertBuiltinContexts();
    mSchemes.insert(QString(defaultSchemeId), QcwKeyScheme { QString(defaultSchemeId), QString() });
}

QcwShortcutRegistry* QcwShortcutRegistry::instance()
{
    return shortcutRegistryInstance;
}

void QcwShortcutRegistry::insertBuiltinContexts()
{
    mContexts.insert(QStringLiteral("window"), QcwShortcutContext { QStringLiteral("window"), {}, {} });
    mContexts.insert(QStringLiteral("view"),
                     QcwShortcutContext { QStringLiteral("view"), {}, QStringLiteral("window") });
}

bool QcwShortcutRegistry::registerContext(const QcwShortcutContext& context)
{
    if (!isValidContextId(context.id))
    {
        qWarning() << "QcwShortcutRegistry: rejecting invalid context id" << context.id;
        return false;
    }

    if (!context.parentId.isEmpty() && !mContexts.contains(context.parentId))
    {
        qWarning() << "QcwShortcutRegistry: rejecting context" << context.id << "with unknown parent"
                   << context.parentId;
        return false;
    }

    if (context.parentId.isEmpty() && context.id != QLatin1String("window"))
    {
        qWarning() << "QcwShortcutRegistry: rejecting context" << context.id << "without a parent";
        return false;
    }

    // Reject a cycle: walking up from the requested parent must not reach the context itself.
    for (QString parent = context.parentId; !parent.isEmpty(); parent = contextParent(parent))
    {
        if (parent == context.id)
        {
            qWarning() << "QcwShortcutRegistry: rejecting context cycle at" << context.id;
            return false;
        }
    }

    const auto existing = mContexts.constFind(context.id);
    if (existing != mContexts.constEnd() && existing->label == context.label && existing->parentId == context.parentId)
    {
        return true;
    }

    mContexts.insert(context.id, context);
    emit contextsChanged();
    return true;
}

QList<QcwShortcutContext> QcwShortcutRegistry::contexts() const
{
    auto result = mContexts.values();
    std::sort(result.begin(), result.end(), [this](const QcwShortcutContext& left, const QcwShortcutContext& right)
    {
        const int leftDepth = contextDepth(left.id);
        const int rightDepth = contextDepth(right.id);
        if (leftDepth != rightDepth)
        {
            return leftDepth < rightDepth;
        }

        const int labelCompare = QString::compare(contextLabel(left.id), contextLabel(right.id), Qt::CaseInsensitive);
        return labelCompare != 0 ? labelCompare < 0 : left.id < right.id;
    });

    return result;
}

QString QcwShortcutRegistry::contextLabel(const QString& contextId) const
{
    if (contextId == QLatin1String("window"))
    {
        return tr("Window");
    }

    if (contextId == QLatin1String("view"))
    {
        return tr("View");
    }

    const auto it = mContexts.constFind(contextId);
    if (it != mContexts.constEnd() && !it->label.isEmpty())
    {
        return it->label;
    }

    return contextId;
}

QString QcwShortcutRegistry::contextParent(const QString& contextId) const
{
    const auto it = mContexts.constFind(contextId);
    if (it != mContexts.constEnd())
    {
        return it->parentId;
    }

    // A view type is activated by QcwWindow whether or not an application registered a label,
    // so its implicit parent is the generic "view" context.
    if (contextId.startsWith(QLatin1String("view:")))
    {
        return QStringLiteral("view");
    }

    // Action sets are activated by the current perspective whether or not a label was
    // registered; their implicit parent is the always-active window context.
    if (contextId.startsWith(QLatin1String("actionSet:")))
    {
        return QStringLiteral("window");
    }

    return {};
}

int QcwShortcutRegistry::contextDepth(const QString& contextId) const
{
    if (contextId.isEmpty())
    {
        return 0;
    }

    int depth = 0;
    QSet<QString> visited;
    for (QString current = contextId; !current.isEmpty(); current = contextParent(current))
    {
        if (visited.contains(current))
        {
            break;
        }

        visited.insert(current);
        if (current != contextId)
        {
            ++depth;
        }
    }

    // An unregistered view context still has an implicit depth of two (window -> view -> type).
    if (!mContexts.contains(contextId) && contextId.startsWith(QLatin1String("view:")))
    {
        return 2;
    }

    return depth;
}

bool QcwShortcutRegistry::isContextAncestor(const QString& ancestor, const QString& descendant) const
{
    if (ancestor == descendant)
    {
        return true;
    }

    QSet<QString> visited;
    for (QString current = contextParent(descendant); !current.isEmpty(); current = contextParent(current))
    {
        if (current == ancestor)
        {
            return true;
        }

        if (visited.contains(current))
        {
            break;
        }

        visited.insert(current);
    }

    return false;
}

QString QcwShortcutRegistry::viewContextId(const QString& viewType)
{
    return QStringLiteral("view:") + viewType;
}

QString QcwShortcutRegistry::actionSetContextId(const QString& actionSetId)
{
    return QStringLiteral("actionSet:") + actionSetId;
}

QList<QcwKeyScheme> QcwShortcutRegistry::schemes() const
{
    QList<QcwKeyScheme> result;

    auto defaultScheme = mSchemes.value(QString(defaultSchemeId));
    defaultScheme.name = tr("Default");
    result.append(defaultScheme);

    QList<QcwKeyScheme> userSchemes;
    for (auto it = mSchemes.cbegin(); it != mSchemes.cend(); ++it)
    {
        if (it.key() != QLatin1String("default"))
        {
            userSchemes.append(it.value());
        }
    }

    std::sort(userSchemes.begin(), userSchemes.end(), [](const QcwKeyScheme& left, const QcwKeyScheme& right)
    {
        const int compare = QString::compare(left.name, right.name, Qt::CaseInsensitive);
        return compare != 0 ? compare < 0 : left.id < right.id;
    });

    result.append(userSchemes);
    return result;
}

QString QcwShortcutRegistry::activeScheme() const
{
    return mActiveScheme;
}

bool QcwShortcutRegistry::setActiveScheme(const QString& schemeId)
{
    if (!mSchemes.contains(schemeId))
    {
        return false;
    }

    if (mActiveScheme == schemeId)
    {
        return true;
    }

    mActiveScheme = schemeId;
    mWarnedConflicts.clear();
    QSettings settings = QcwSettings::get();
    settings.setValue(QString(schemeSettingKey), schemeId);

    emit schemesChanged();
    emit shortcutsChanged();
    return true;
}

QString QcwShortcutRegistry::makeSchemeId(const QString& name) const
{
    QString slug;
    for (const auto character : name.toLower())
    {
        if (character.isLetterOrNumber())
        {
            slug.append(character);
        }
        else if (!slug.isEmpty() && !slug.endsWith(QLatin1Char('-')))
        {
            slug.append(QLatin1Char('-'));
        }
    }

    while (slug.endsWith(QLatin1Char('-')))
    {
        slug.chop(1);
    }

    if (slug.isEmpty())
    {
        slug = QStringLiteral("keys");
    }

    QString candidate = QStringLiteral("scheme-") + slug;
    int suffix = 2;
    while (mSchemes.contains(candidate))
    {
        candidate = QStringLiteral("scheme-%1-%2").arg(slug).arg(suffix++);
    }

    return candidate;
}

bool QcwShortcutRegistry::schemeNameExists(const QString& name, const QString& excludeId) const
{
    for (auto it = mSchemes.cbegin(); it != mSchemes.cend(); ++it)
    {
        if (it.key() == excludeId)
        {
            continue;
        }

        const QString displayName = it.key() == QLatin1String("default") ? tr("Default") : it->name;
        if (QString::compare(displayName, name, Qt::CaseInsensitive) == 0)
        {
            return true;
        }
    }

    return false;
}

QString QcwShortcutRegistry::copyScheme(const QString& sourceId, const QString& name)
{
    if (!mSchemes.contains(sourceId) || name.trimmed().isEmpty() || schemeNameExists(name))
    {
        return {};
    }

    const QString newId = makeSchemeId(name);
    // A copy is a child of the scheme it was taken from, so Reset Command in the copy falls
    // back to the source instead of jumping straight to the command defaults.
    const QString parentId = sourceId;
    mSchemes.insert(newId, QcwKeyScheme { newId, name, parentId });
    mSchemeBindings.insert(newId, mSchemeBindings.value(sourceId));

    persistSchemeName(newId, name);
    persistSchemeParent(newId, parentId);
    const auto copiedBindings = mSchemeBindings.value(newId);
    for (auto it = copiedBindings.cbegin(); it != copiedBindings.cend(); ++it)
    {
        QString commandId;
        QString contextId;
        splitBindingKey(it.key(), &commandId, &contextId);
        if (!commandId.isEmpty() && !contextId.isEmpty())
        {
            persistBindings(newId, commandId, contextId, it.value(), false);
        }
    }

    emit schemesChanged();
    return newId;
}

bool QcwShortcutRegistry::renameScheme(const QString& schemeId, const QString& name)
{
    if (schemeId == QLatin1String("default") || !mSchemes.contains(schemeId) || isPluginScheme(schemeId) ||
        name.trimmed().isEmpty() || schemeNameExists(name, schemeId))
    {
        return false;
    }

    mSchemes[schemeId].name = name;
    persistSchemeName(schemeId, name);
    emit schemesChanged();
    return true;
}

bool QcwShortcutRegistry::removeScheme(const QString& schemeId)
{
    if (schemeId == QLatin1String("default") || !mSchemes.contains(schemeId) || isPluginScheme(schemeId))
    {
        return false;
    }

    const QString inheritedParent = schemeParent(schemeId);
    mSchemes.remove(schemeId);
    mSchemeBindings.remove(schemeId);
    removeSchemeGroup(schemeId);

    // A copied scheme points at its source. Do not leave that child with a dangling parent when
    // the source is deleted; it moves up to the source's parent (or becomes independent).
    for (auto it = mSchemes.begin(); it != mSchemes.end(); ++it)
    {
        if (it->parentId != schemeId)
        {
            continue;
        }
        it->parentId = inheritedParent;
        if (!isPluginScheme(it.key()))
        {
            persistSchemeParent(it.key(), inheritedParent);
        }
        else
        {
            mPluginSchemes[it.key()].parentId = inheritedParent;
        }
    }

    const bool wasActive = mActiveScheme == schemeId;
    if (wasActive)
    {
        mActiveScheme = QString(defaultSchemeId);
        QSettings settings = QcwSettings::get();
        settings.setValue(QString(schemeSettingKey), mActiveScheme);
    }

    emit schemesChanged();
    if (wasActive)
    {
        emit shortcutsChanged();
    }

    return true;
}

bool QcwShortcutRegistry::registerScheme(const QcwKeyScheme& scheme, const QList<QcwKeyBinding>& bindings)
{
    if (!isValidContextId(scheme.id) || scheme.id == QLatin1String("default"))
    {
        qWarning() << "QcwShortcutRegistry: rejecting invalid plugin scheme id" << scheme.id;
        return false;
    }

    if (mSchemes.contains(scheme.id) && !isPluginScheme(scheme.id))
    {
        qWarning() << "QcwShortcutRegistry: refusing to replace user scheme" << scheme.id << "with a plugin scheme";
        return false;
    }

    if (!scheme.parentId.isEmpty())
    {
        if (!mSchemes.contains(scheme.parentId) || scheme.parentId == scheme.id)
        {
            qWarning() << "QcwShortcutRegistry: rejecting plugin scheme" << scheme.id << "with unknown parent"
                       << scheme.parentId;
            return false;
        }

        for (QString parent = schemeParent(scheme.parentId); !parent.isEmpty(); parent = schemeParent(parent))
        {
            if (parent == scheme.id)
            {
                qWarning() << "QcwShortcutRegistry: rejecting cyclic plugin scheme" << scheme.id;
                return false;
            }
        }
    }

    QMap<QString, QList<QKeySequence>> schemeBindings;
    for (const auto& binding : bindings)
    {
        if (binding.commandId.isEmpty() || !mContexts.contains(binding.contextId) || binding.sequence.isEmpty())
        {
            qWarning() << "QcwShortcutRegistry: ignoring invalid binding in plugin scheme" << scheme.id;
            continue;
        }

        auto& sequences = schemeBindings[bindingKey(binding.commandId, binding.contextId)];
        if (!sequences.contains(binding.sequence))
        {
            sequences.append(binding.sequence);
        }
    }

    QcwKeyScheme stored = scheme;
    if (stored.name.trimmed().isEmpty())
    {
        stored.name = stored.id;
    }

    mPluginSchemes.insert(stored.id, stored);
    mPluginBindings.insert(stored.id, schemeBindings);
    mSchemes.insert(stored.id, stored);
    mSchemeBindings.insert(stored.id, schemeBindings);

    emit schemesChanged();
    return true;
}

bool QcwShortcutRegistry::unregisterScheme(const QString& schemeId)
{
    if (!isPluginScheme(schemeId))
    {
        return false;
    }

    const QString inheritedParent = schemeParent(schemeId);
    mPluginSchemes.remove(schemeId);
    mPluginBindings.remove(schemeId);
    mSchemes.remove(schemeId);
    mSchemeBindings.remove(schemeId);

    for (auto it = mSchemes.begin(); it != mSchemes.end(); ++it)
    {
        if (it->parentId != schemeId)
        {
            continue;
        }
        it->parentId = inheritedParent;
        if (!isPluginScheme(it.key()))
        {
            persistSchemeParent(it.key(), inheritedParent);
        }
        else
        {
            mPluginSchemes[it.key()].parentId = inheritedParent;
        }
    }

    const bool wasActive = mActiveScheme == schemeId;
    if (wasActive)
    {
        mActiveScheme = QString(defaultSchemeId);
        QSettings settings = QcwSettings::get();
        settings.setValue(QString(schemeSettingKey), mActiveScheme);
    }

    emit schemesChanged();
    if (wasActive)
    {
        emit shortcutsChanged();
    }

    return true;
}

bool QcwShortcutRegistry::isPluginScheme(const QString& schemeId) const
{
    return mPluginSchemes.contains(schemeId);
}

QString QcwShortcutRegistry::schemeParent(const QString& schemeId) const
{
    const auto it = mSchemes.constFind(schemeId);
    return it != mSchemes.constEnd() ? it->parentId : QString();
}

QString QcwShortcutRegistry::bindingKey(const QString& commandId, const QString& contextId)
{
    return encodedBindingKey(commandId, contextId);
}

QList<QKeySequence> QcwShortcutRegistry::declaredDefaultList(const QString& commandId) const
{
    const auto info = commandRegistry->command(commandId);
    if (!info || info->defaultShortcut.isEmpty())
    {
        return {};
    }

    return { info->defaultShortcut };
}

QKeySequence QcwShortcutRegistry::defaultShortcut(const QString& commandId) const
{
    const auto info = commandRegistry->command(commandId);
    return info ? info->defaultShortcut : QKeySequence();
}

QList<QKeySequence> QcwShortcutRegistry::effectiveBindings(const QString& commandId, const QString& contextId) const
{
    return effectiveBindingsForScheme(commandId, contextId, mActiveScheme);
}

QList<QKeySequence> QcwShortcutRegistry::effectiveBindingsForScheme(const QString& commandId,
                                                                    const QString& contextId,
                                                                    const QString& schemeId) const
{
    // Walk the scheme's inheritance chain. The nearest scheme with an entry for the cell wins;
    // an empty entry is a tombstone and stops the walk.
    const auto key = bindingKey(commandId, contextId);
    QSet<QString> visited;
    for (QString current = schemeId; !current.isEmpty(); current = schemeParent(current))
    {
        if (visited.contains(current))
        {
            break;
        }
        visited.insert(current);

        const auto schemeIt = mSchemeBindings.constFind(current);
        if (schemeIt == mSchemeBindings.constEnd())
        {
            continue;
        }

        const auto bindingIt = schemeIt->constFind(key);
        if (bindingIt != schemeIt->constEnd())
        {
            return bindingIt.value();
        }
    }

    if (contextId == QLatin1String("window"))
    {
        return declaredDefaultList(commandId);
    }

    return {};
}

QList<QKeySequence> QcwShortcutRegistry::bindings(const QString& commandId, const QString& contextId) const
{
    return effectiveBindings(commandId, contextId);
}

QList<QcwKeyBinding> QcwShortcutRegistry::bindings(const QString& commandId) const
{
    QList<QcwKeyBinding> rows;
    QMap<QString, QList<QKeySequence>> overridesByContext;
    QSet<QString> activeOverrides;

    // The nearest entry in the inheritance chain wins for a context; a child entry is marked as
    // an override of the active scheme, a parent entry is shown as inherited.
    QSet<QString> visited;
    for (QString schemeId = mActiveScheme; !schemeId.isEmpty(); schemeId = schemeParent(schemeId))
    {
        if (visited.contains(schemeId))
        {
            break;
        }
        visited.insert(schemeId);

        const auto schemeIt = mSchemeBindings.constFind(schemeId);
        if (schemeIt == mSchemeBindings.constEnd())
        {
            continue;
        }

        for (auto it = schemeIt->cbegin(); it != schemeIt->cend(); ++it)
        {
            QString candidateCommand;
            QString candidateContext;
            splitBindingKey(it.key(), &candidateCommand, &candidateContext);
            if (candidateCommand != commandId || candidateContext.isEmpty() ||
                overridesByContext.contains(candidateContext))
            {
                continue;
            }

            overridesByContext.insert(candidateContext, it.value());
            if (schemeId == mActiveScheme)
            {
                activeOverrides.insert(candidateContext);
            }
        }
    }

    const auto defaultList = declaredDefaultList(commandId);
    if (!defaultList.isEmpty() && !overridesByContext.contains(QStringLiteral("window")))
    {
        overridesByContext.insert(QStringLiteral("window"), defaultList);
    }

    QList<QString> contexts = overridesByContext.keys();
    std::sort(contexts.begin(), contexts.end(), [this](const QString& left, const QString& right)
    {
        const int leftDepth = contextDepth(left);
        const int rightDepth = contextDepth(right);
        return leftDepth != rightDepth ? leftDepth < rightDepth : left < right;
    });

    for (const auto& contextId : contexts)
    {
        const bool isOverride = activeOverrides.contains(contextId);
        const auto sequences = overridesByContext.value(contextId);

        if (sequences.isEmpty())
        {
            if (isOverride)
            {
                rows.append(QcwKeyBinding { commandId, contextId, QKeySequence(), true });
            }
            continue;
        }

        for (const auto& sequence : sequences)
        {
            rows.append(QcwKeyBinding { commandId, contextId, sequence, isOverride });
        }
    }

    if (rows.isEmpty())
    {
        rows.append(QcwKeyBinding { commandId, QStringLiteral("window"), QKeySequence(), false });
    }

    return rows;
}

bool QcwShortcutRegistry::hasOverride(const QString& commandId, const QString& contextId) const
{
    const auto schemeIt = mSchemeBindings.constFind(mActiveScheme);
    return schemeIt != mSchemeBindings.constEnd() && schemeIt->contains(bindingKey(commandId, contextId));
}

QStringList QcwShortcutRegistry::commandsUsing(const QKeySequence& sequence,
                                               const QString& contextId,
                                               const QString& excludeCommandId) const
{
    QStringList commands;
    for (const auto& info : commandRegistry->commands())
    {
        if (info.id == excludeCommandId)
        {
            continue;
        }

        if (effectiveBindings(info.id, contextId).contains(sequence))
        {
            commands.append(info.id);
        }
    }

    return commands;
}

bool QcwShortcutRegistry::setBindings(const QString& commandId,
                                      const QString& contextId,
                                      const QList<QKeySequence>& sequences)
{
    if (!qcw::isValidId(commandId))
    {
        qWarning() << "QcwShortcutRegistry: rejecting invalid command id" << commandId;
        return false;
    }

    if (isPluginScheme(mActiveScheme))
    {
        qWarning() << "QcwShortcutRegistry: plugin scheme" << mActiveScheme << "is read-only; copy it before editing";
        return false;
    }

    if (!mContexts.contains(contextId))
    {
        qWarning() << "QcwShortcutRegistry: rejecting unknown context" << contextId;
        return false;
    }

    QList<QKeySequence> normalized;
    for (const auto& sequence : sequences)
    {
        if (!sequence.isEmpty() && !normalized.contains(sequence))
        {
            normalized.append(sequence);
        }
    }

    for (const auto& sequence : normalized)
    {
        const auto otherCommands = commandsUsing(sequence, contextId, commandId);
        if (!otherCommands.isEmpty())
        {
            qWarning() << "QcwShortcutRegistry: rejecting conflict of" << commandId << "with"
                       << otherCommands.join(QLatin1Char(','));
            return false;
        }
    }

    const bool hadOverride = hasOverride(commandId, contextId);
    const auto previousEffective = effectiveBindings(commandId, contextId);

    // The inherited value is what the cell would answer without the active scheme's entry.
    // Comparing against it (rather than the declared default) makes "set it back to what I
    // inherited" remove the active entry, and makes an explicit default in a child scheme
    // override a different parent value.
    const auto inheritedEffective = effectiveBindingsForScheme(commandId, contextId, schemeParent(mActiveScheme));
    const bool storeOverride = normalized != inheritedEffective;

    QList<QKeySequence> nextEffective;
    if (storeOverride)
    {
        nextEffective = normalized;
    }
    else
    {
        nextEffective = inheritedEffective;
    }

    if (storeOverride)
    {
        mSchemeBindings[mActiveScheme].insert(bindingKey(commandId, contextId), nextEffective);
        persistBindings(mActiveScheme, commandId, contextId, nextEffective, false);
    }
    else if (hadOverride)
    {
        mSchemeBindings[mActiveScheme].remove(bindingKey(commandId, contextId));
        persistBindings(mActiveScheme, commandId, contextId, {}, true);
    }

    if (hadOverride != hasOverride(commandId, contextId) || previousEffective != nextEffective)
    {
        emit shortcutsChanged();
    }

    return true;
}

bool QcwShortcutRegistry::resetBinding(const QString& commandId, const QString& contextId)
{
    if (isPluginScheme(mActiveScheme) || !hasOverride(commandId, contextId))
    {
        return false;
    }

    mSchemeBindings[mActiveScheme].remove(bindingKey(commandId, contextId));
    persistBindings(mActiveScheme, commandId, contextId, {}, true);
    emit shortcutsChanged();
    return true;
}

bool QcwShortcutRegistry::resetCommand(const QString& commandId)
{
    if (isPluginScheme(mActiveScheme))
    {
        return false;
    }

    auto schemeIt = mSchemeBindings.find(mActiveScheme);
    if (schemeIt == mSchemeBindings.end())
    {
        return false;
    }

    bool removed = false;
    for (auto it = schemeIt->begin(); it != schemeIt->end();)
    {
        QString candidateCommand;
        QString candidateContext;
        splitBindingKey(it.key(), &candidateCommand, &candidateContext);
        if (candidateCommand == commandId)
        {
            persistBindings(mActiveScheme, candidateCommand, candidateContext, {}, true);
            it = schemeIt->erase(it);
            removed = true;
        }
        else
        {
            ++it;
        }
    }

    if (removed)
    {
        emit shortcutsChanged();
    }

    return removed;
}

void QcwShortcutRegistry::resetAll()
{
    if (isPluginScheme(mActiveScheme))
    {
        return;
    }

    auto schemeIt = mSchemeBindings.find(mActiveScheme);
    if (schemeIt == mSchemeBindings.end() || schemeIt->isEmpty())
    {
        return;
    }

    schemeIt->clear();
    QSettings settings = QcwSettings::get();
    settings.beginGroup(schemeGroup(mActiveScheme) + QStringLiteral("/bindings"));
    const auto keys = settings.childKeys();
    for (const auto& key : keys)
    {
        settings.remove(key);
    }
    settings.endGroup();
    emit shortcutsChanged();
}

QHash<QString, QList<QKeySequence>> QcwShortcutRegistry::resolvedShortcuts(const QStringList& activeContextIds) const
{
    QSet<QString> activeContexts;
    for (const auto& activeId : activeContextIds)
    {
        for (QString current = activeId; !current.isEmpty(); current = contextParent(current))
        {
            if (activeContexts.contains(current))
            {
                break;
            }
            activeContexts.insert(current);
        }
    }

    QHash<QString, QList<QKeySequence>> result;
    QMap<QString, QMap<QString, QPair<QKeySequence, int>>> candidates;
    QMap<QString, QList<QPair<QString, int>>> contenders;

    for (const auto& info : commandRegistry->commands())
    {
        result.insert(info.id, {});
        QMap<QString, QPair<QKeySequence, int>>& commandCandidates = candidates[info.id];
        for (const auto& contextId : std::as_const(activeContexts))
        {
            const int depth = contextDepth(contextId);
            for (const auto& sequence : effectiveBindings(info.id, contextId))
            {
                if (sequence.isEmpty())
                {
                    continue;
                }

                const auto key = sequence.toString(QKeySequence::PortableText);
                const auto existing = commandCandidates.constFind(key);
                if (existing == commandCandidates.constEnd() || depth > existing->second)
                {
                    commandCandidates.insert(key, { sequence, depth });
                }
            }
        }

        for (auto it = commandCandidates.cbegin(); it != commandCandidates.cend(); ++it)
        {
            contenders[it.key()].append({ info.id, it.value().second });
        }
    }

    for (auto it = contenders.cbegin(); it != contenders.cend(); ++it)
    {
        int maxDepth = -1;
        for (const auto& contender : it.value())
        {
            maxDepth = std::max(maxDepth, contender.second);
        }

        QStringList winningCommands;
        for (const auto& contender : it.value())
        {
            if (contender.second == maxDepth)
            {
                winningCommands.append(contender.first);
            }
        }

        if (winningCommands.size() == 1)
        {
            const auto& commandId = winningCommands.first();
            result[commandId].append(candidates.value(commandId).value(it.key()).first);
            continue;
        }

        winningCommands.sort();
        const auto warningKey = it.key() + QLatin1Char('|') + winningCommands.join(QLatin1Char(','));
        if (!mWarnedConflicts.contains(warningKey))
        {
            mWarnedConflicts.insert(warningKey);
            qWarning().noquote() << "QcwShortcutRegistry: ambiguous shortcut" << it.key() << "for"
                                 << winningCommands.join(QLatin1Char(','));
        }
    }

    return result;
}

QList<QcwKeyBinding> QcwShortcutRegistry::conflictsFor(const QcwKeyBinding& binding) const
{
    QList<QcwKeyBinding> conflicts;
    if (binding.sequence.isEmpty())
    {
        return conflicts;
    }

    QSet<QString> seen;
    for (const auto& info : commandRegistry->commands())
    {
        if (info.id == binding.commandId)
        {
            continue;
        }

        for (const auto& candidate : bindings(info.id))
        {
            if (candidate.sequence != binding.sequence)
            {
                continue;
            }

            // actionSet:* is a second axis: it can be active together with the view chain and
            // with another action set, even though neither is an ancestor of the other.
            const bool actionSetAxis = candidate.contextId.startsWith(QLatin1String("actionSet:")) ||
                                       binding.contextId.startsWith(QLatin1String("actionSet:"));
            const bool comparable = actionSetAxis || isContextAncestor(candidate.contextId, binding.contextId) ||
                                    isContextAncestor(binding.contextId, candidate.contextId);
            if (!comparable)
            {
                continue;
            }

            const auto key = candidate.commandId + QLatin1Char('|') + candidate.contextId + QLatin1Char('|') +
                             candidate.sequence.toString(QKeySequence::PortableText);
            if (!seen.contains(key))
            {
                seen.insert(key);
                conflicts.append(candidate);
            }
        }
    }

    return conflicts;
}

void QcwShortcutRegistry::persistBindings(const QString& schemeId,
                                          const QString& commandId,
                                          const QString& contextId,
                                          const QList<QKeySequence>& sequences,
                                          bool remove)
{
    QSettings settings = QcwSettings::get();
    const auto key = schemeGroup(schemeId) + QStringLiteral("/bindings/") + bindingKey(commandId, contextId);

    if (remove)
    {
        settings.remove(key);
        return;
    }

    QJsonArray array;
    for (const auto& sequence : sequences)
    {
        array.append(sequence.toString(QKeySequence::PortableText));
    }

    settings.setValue(key, QString::fromUtf8(QJsonDocument { array }.toJson(QJsonDocument::Compact)));
}

void QcwShortcutRegistry::persistSchemeName(const QString& schemeId, const QString& name)
{
    QSettings settings = QcwSettings::get();
    settings.setValue(schemeGroup(schemeId) + QStringLiteral("/name"), name);
}

void QcwShortcutRegistry::persistSchemeParent(const QString& schemeId, const QString& parentId)
{
    QSettings settings = QcwSettings::get();
    const auto key = schemeGroup(schemeId) + QStringLiteral("/parent");
    if (parentId.isEmpty())
    {
        settings.remove(key);
    }
    else
    {
        settings.setValue(key, parentId);
    }
}

void QcwShortcutRegistry::removeSchemeGroup(const QString& schemeId)
{
    QSettings settings = QcwSettings::get();
    settings.beginGroup(QString(schemesGroup));
    settings.remove(schemeId);
    settings.endGroup();
}

void QcwShortcutRegistry::reload()
{
    QSettings settings = QcwSettings::get();

    mSchemes.clear();
    mSchemeBindings.clear();
    mWarnedConflicts.clear();
    mSchemes.insert(QString(defaultSchemeId), QcwKeyScheme { QString(defaultSchemeId), QString() });

    settings.beginGroup(QString(schemesGroup));
    const auto schemeIds = settings.childGroups();
    for (const auto& schemeId : schemeIds)
    {
        QString name = settings.value(schemeId + QStringLiteral("/name")).toString();
        if (schemeId == QLatin1String("default"))
        {
            name.clear();
        }
        else if (name.isEmpty())
        {
            name = schemeId;
        }

        QString parentId = settings.value(schemeId + QStringLiteral("/parent")).toString();
        if (schemeId == QLatin1String("default") || (parentId == schemeId))
        {
            parentId.clear();
        }

        mSchemes.insert(schemeId, QcwKeyScheme { schemeId, name, parentId });

        settings.beginGroup(schemeId + QStringLiteral("/bindings"));
        const auto keys = settings.childKeys();
        for (const auto& key : keys)
        {
            QString commandId;
            QString contextId;
            splitBindingKey(key, &commandId, &contextId);
            if (commandId.isEmpty() || contextId.isEmpty())
            {
                qWarning() << "QcwShortcutRegistry: ignoring malformed binding key" << key;
                continue;
            }

            const auto text = settings.value(key).toString();
            const auto document = QJsonDocument::fromJson(text.toUtf8());
            if (!document.isArray())
            {
                qWarning() << "QcwShortcutRegistry: ignoring invalid binding array for" << key;
                continue;
            }

            QList<QKeySequence> sequences;
            for (const auto& value : document.array())
            {
                if (!value.isString())
                {
                    qWarning() << "QcwShortcutRegistry: ignoring non-string binding in" << key;
                    continue;
                }

                const auto sequence = QKeySequence::fromString(value.toString(), QKeySequence::PortableText);
                if (sequence.isEmpty())
                {
                    qWarning() << "QcwShortcutRegistry: ignoring invalid sequence in" << key;
                    continue;
                }

                sequences.append(sequence);
            }

            mSchemeBindings[schemeId].insert(bindingKey(commandId, contextId), sequences);
        }
        settings.endGroup();
    }
    settings.endGroup();

    // Plugin schemes live only in memory; keep them across a reload. The persisted snapshot is
    // the user layer, and registerScheme() refused ids that collide with a user scheme.
    for (auto it = mPluginSchemes.cbegin(); it != mPluginSchemes.cend(); ++it)
    {
        mSchemes.insert(it.key(), it.value());
    }
    for (auto it = mPluginBindings.cbegin(); it != mPluginBindings.cend(); ++it)
    {
        mSchemeBindings.insert(it.key(), it.value());
    }

    const auto storedActive = settings.value(QString(schemeSettingKey)).toString();
    mActiveScheme = mSchemes.contains(storedActive) ? storedActive : QString(defaultSchemeId);
    if (mActiveScheme != storedActive)
    {
        settings.setValue(QString(schemeSettingKey), mActiveScheme);
    }

    emit schemesChanged();
    emit shortcutsChanged();
}

QT_END_NAMESPACE
