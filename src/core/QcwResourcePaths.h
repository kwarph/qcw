// SPDX-FileCopyrightText: 2026 Cheng Lei <kwarph@users.noreply.github.com>
// SPDX-License-Identifier: BSD-3-Clause

#pragma once

#include "QcwGlobal.h"
#include <QString>
#include <QStringList>

QT_BEGIN_NAMESPACE

class QcwResourcePathsPrivate;

/**
 * @class QcwResourcePaths
 * @brief Resolves the directories that hold an application's plugins, themes and catalogs.
 *
 * @details QCW consumes three kinds of resource directories: plugin directories (the loader
 * scans their files), theme roots (their immediate subdirectories are named themes), and
 * translation directories (flat @c <i>base</i>_<i>locale</i>.qm directories). This class turns
 * the application's location and identity into ordered candidate lists for them. The first
 * directory in a list has the highest precedence: a plugin type, theme name or catalog found
 * there wins over a later copy.
 *
 * @par Default sources
 * Without any configuration the list contains, from most to least preferred:
 * - the application-local directories next to the executable
 *   (<tt>applicationDirPath()/plugins</tt>, <tt>.../themes/ui</tt>, <tt>.../translations</tt>,
 *   and on macOS the bundle's <tt>Contents/PlugIns</tt> for plugins);
 * - the legacy portable-root layout below the executable's installation prefix
 *   (<tt>PREFIX/plugins</tt>, <tt>PREFIX/themes/ui</tt>, <tt>PREFIX/translations</tt>);
 * - the platform's installed locations: QCW's own
 *   <tt>QStandardPaths::GenericDataLocation/qcw</tt> data directory, and on Unix the
 *   <tt>PREFIX/lib/NAME/plugins</tt> (and lib64/multiarch) directories.
 *
 * Setting a prefix (setPrefix()) and a component (setComponent()) adds the modern prefix layout
 * between the application-local and legacy sources:
 * - plugins: <tt>PREFIX/lib/COMPONENT/plugins/BUCKET</tt> for every bucket in
 *   setPluginBuckets();
 * - themes: <tt>PREFIX/share/COMPONENT/themes/ui</tt>;
 * - translations: <tt>PREFIX/share/COMPONENT/translations</tt>.
 *
 * The legacy portable-root layout is always available when a prefix can be derived. The
 * modern layout needs both a component and, for plugin directories, at least one bucket. A
 * bucket is a directory name below the plugin directory and is selected by the application;
 * this class never enumerates the directory's other subdirectories.
 *
 * The component is a resource namespace, not an application name. Applications whose
 * executable names differ but share resources (for example @c gusu_cpp and @c gusu_rust sharing
 * the @c gusu namespace) set it explicitly with setComponent().
 *
 * @par Configuration
 * QcwWorkbench::initialize() creates one instance, calls
 * QcwWorkbench::configureResourcePaths() with it, and feeds the resulting lists to the theme
 * manager, the translation subsystem and the plugin loader. An application changes the lists in
 * that hook. Callers that create a QcwResourcePaths themselves for a single lookup get the
 * default sources unless they add their own.
 *
 * @par Precedence
 * addPluginDirectory(), addThemeRoot() and addTranslationDirectory() add an explicit directory.
 * By default it is searched before all default sources; passing
 * @ref Position::AfterDefaults places it after them. Entries are cleaned and de-duplicated while
 * keeping their first occurrence. Directories need not exist: consumers skip missing ones.
 *
 * @note QCW does not manage Qt's plugin directory, and Qt's published plugin directory is not
 * part of these lists. QcwTranslations::catalogDirectories() appends Qt's own translation
 * directory after the translation directories resolved here.
 * @see QcwWorkbench::configureResourcePaths(), QcwPluginLoader, QcwThemeManager,
 *      QcwTranslations
 */
class QCW_EXPORT QcwResourcePaths
{
public:
    /// Where an explicitly added directory is placed relative to the default sources.
    enum class Position
    {
        BeforeDefaults, ///< Search the explicit directory before the default sources.
        AfterDefaults   ///< Search the explicit directory after the default sources.
    };

    /// Builds an empty configuration that resolves the default sources.
    QcwResourcePaths();
    ~QcwResourcePaths();
    Q_DISABLE_COPY_MOVE(QcwResourcePaths)

    /**
     * @brief Sets the installation prefix used by the prefix layouts.
     * @param prefix Absolute or relative directory; empty selects the prefix derived from the
     *               executable.
     *
     * @details The derived prefix is the parent of the nearest ancestor directory named
     * @c bin. A QCoreApplication must exist to derive it; without one, no prefix layouts are
     * produced. The prefix is also the root of the legacy <tt>plugins/</tt>,
     * <tt>themes/</tt> and <tt>translations/</tt> layout.
     */
    void setPrefix(const QString& prefix);

    /**
     * @brief Sets the resource namespace used by the modern prefix layouts.
     * @param component Directory name such as @c gusu, or empty to disable the modern layout.
     * @details The component is not the application name and is never derived from it.
     */
    void setComponent(const QString& component);

    /**
     * @brief Sets the plugin bucket names expanded by the modern and legacy prefix layouts.
     * @param buckets Directory names directly below the plugin directory, e.g. @c gusucommon.
     *
     * @details The names are used in order and are never discovered by scanning the plugin
     * directory. An empty list suppresses the bucket directories, leaving only the legacy flat
     * <tt>PREFIX/plugins</tt> directory.
     */
    void setPluginBuckets(const QStringList& buckets);

    /**
     * @brief Adds an explicit plugin directory.
     * @param directory Directory holding plugin binaries.
     * @param position Whether it precedes or follows the default sources.
     */
    void addPluginDirectory(const QString& directory, Position position = Position::BeforeDefaults);

    /**
     * @brief Adds an explicit theme root.
     * @param themeRoot Directory whose immediate subdirectories are named theme directories,
     *                  normally a @c themes/ui path rather than one theme directory itself.
     * @param position Whether it precedes or follows the default sources.
     */
    void addThemeRoot(const QString& themeRoot, Position position = Position::BeforeDefaults);

    /**
     * @brief Adds an explicit translation directory.
     * @param directory Directory holding flat <tt><i>base</i>_<i>locale</i>.qm</tt> files.
     * @param position Whether it precedes or follows the default sources.
     */
    void addTranslationDirectory(const QString& directory, Position position = Position::BeforeDefaults);

    /// Every plugin directory, in load order. Directories may not exist.
    QStringList pluginDirectories() const;

    /// Every theme root, in scan order. Directories may not exist.
    QStringList themeRoots() const;

    /**
     * @brief Every application translation directory, in search order.
     * @details Qt's own translations directory is not included; QcwTranslations appends it.
     */
    QStringList translationDirectories() const;

private:
    QcwResourcePathsPrivate* impl;
};

QT_END_NAMESPACE
