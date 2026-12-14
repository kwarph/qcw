// SPDX-FileCopyrightText: 2026 Cheng Lei <kwarph@users.noreply.github.com>
// SPDX-License-Identifier: BSD-3-Clause

// Lazy view restore: only current tabs of visible folders in the current perspective are built;
// hidden tabs, hidden perspectives and pending saves keep their saved metadata until needed.

#include "QcwPerspective.h"
#include "QcwPerspectiveCreator.h"
#include "QcwPluginManager.h"
#include "QcwTabFolder.h"
#include "QcwTabFolderContainer.h"
#include "QcwView.h"
#include "QcwViewCreator.h"
#include "QcwWindow.h"

#include <QApplication>
#include <QDir>
#include <QFile>
#include <QPointer>
#include <QTemporaryDir>
#include <QThread>
#include <QVBoxLayout>
#include <cstdio>

namespace
{

constexpr QLatin1String LazyType { "LazyRestoreTestView" };
constexpr QLatin1String ProjectType { "LazyRestoreTestProject" };
constexpr QLatin1String FocusType { "LazyRestoreTestFocus" };
constexpr QLatin1String WindowId { "lazy-restore-test" };

int gFailures = 0;
int gCreateCount = 0;
QStringList gCreatedMarkers;

void check(bool ok, const char* what, const QString& detail = {})
{
    std::fprintf(stderr, "%s %s%s%s\n", ok ? "ok  " : "FAIL", what, detail.isEmpty() ? "" : " - ",
                 detail.isEmpty() ? "" : qUtf8Printable(detail));
    if (!ok)
    {
        ++gFailures;
    }
}

void settle()
{
    for (int i = 0; i < 10; ++i)
    {
        QCoreApplication::processEvents();
        QThread::msleep(10);
    }
}

class LazyTestView : public QcwView
{
    Q_OBJECT
public:
    explicit LazyTestView(QWidget* parent, const QString& marker) :
        QcwView { parent }, m_marker { marker }
    {
        auto layout = new QVBoxLayout(this);
        layout->setContentsMargins(0, 0, 0, 0);
    }

    QString marker() const
    {
        return m_marker;
    }

    void saveExtraState(QVariantMap& state) const override
    {
        state.insert(QStringLiteral("marker"), m_marker);
    }

    void restoreExtraState(const QVariantMap& state) override
    {
        m_marker = state.value(QStringLiteral("marker")).toString();
    }

private:
    QString m_marker;
};

class LazyViewCreator : public QcwViewCreator
{
    Q_OBJECT
    Q_INTERFACES(QcwViewCreator)
public:
    QString type() const override
    {
        return LazyType;
    }
    QString version() const override
    {
        return QStringLiteral("1.0.0");
    }
    QString provider() const override
    {
        return QStringLiteral("test");
    }
    QString updateTime() const override
    {
        return {};
    }
    QString description() const override
    {
        return QStringLiteral("lazy view");
    }
    QString details() const override
    {
        return {};
    }
    QString defaultWindowTitle() const override
    {
        return QStringLiteral("Lazy View");
    }
    QIcon defaultViewIcon() const override
    {
        return {};
    }
    bool restoreLazily(const QList<QVariant>& args) const override
    {
        Q_UNUSED(args)
        return true;
    }

protected:
    QcwView* doCreate(QWidget* parent, const QList<QVariant>& args) override
    {
        ++gCreateCount;
        const QString marker = args.value(0).toString();
        gCreatedMarkers.append(marker);
        return new LazyTestView { parent, marker };
    }
};

class LazyPerspective : public QcwPerspective
{
public:
    LazyPerspective(QcwWindow* window, bool withBottom) :
        QcwPerspective { window }, mWithBottom { withBottom }
    {
    }

    void createInitialLayout() override
    {
        auto container = folderContainer();
        auto central = window()->sharedFolder();
        if (central)
        {
            container->addSharedFolder(central, nullptr, qcw::RightDockArea);
        }
        else
        {
            central = container->createFolder(nullptr, qcw::LeftDockArea);
        }
        container->setCentralFolder(central);

        mLeft = container->createFolder(central, qcw::LeftDockArea);
        container->setEmptyFolderAction(mLeft, qcw::EmptyFolderAction::Keep);
        if (mWithBottom)
        {
            mBottom = container->createFolder(central, qcw::BottomDockArea);
            container->setEmptyFolderAction(mBottom, qcw::EmptyFolderAction::Keep);
        }
    }

    QcwTabFolder* leftFolder() const
    {
        return mLeft;
    }

    QcwTabFolder* bottomFolder() const
    {
        return mBottom;
    }

private:
    bool mWithBottom { false };
    QcwTabFolder* mLeft { nullptr };
    QcwTabFolder* mBottom { nullptr };
};

class LazyPerspectiveCreator : public QcwPerspectiveCreator
{
    Q_OBJECT
    Q_INTERFACES(QcwPerspectiveCreator)
public:
    LazyPerspectiveCreator(const QString& type, const QString& name, bool withBottom) :
        mType { type }, mName { name }, mWithBottom { withBottom }
    {
    }

    QString type() const override
    {
        return mType;
    }
    QString version() const override
    {
        return QStringLiteral("1.0.0");
    }
    QString provider() const override
    {
        return QStringLiteral("test");
    }
    QString updateTime() const override
    {
        return {};
    }
    QString description() const override
    {
        return mName;
    }
    QString details() const override
    {
        return {};
    }
    QString defaultName() const override
    {
        return mName;
    }
    QIcon defaultPerspectiveIcon() const override
    {
        return {};
    }

protected:
    QcwPerspective* doCreate(QcwWindow* window) override
    {
        return new LazyPerspective { window, mWithBottom };
    }

private:
    QString mType;
    QString mName;
    bool mWithBottom { false };
};

class TestWindow : public QcwWindow
{
public:
    QcwTabFolder* createSharedFolder() override
    {
        return new QcwTabFolder { this };
    }
};

QcwPerspective* perspectiveOfType(QcwWindow& window, const QString& type)
{
    for (auto perspective : window.allPerspectives())
    {
        if (perspective && perspective->type() == type)
        {
            return perspective;
        }
    }
    return nullptr;
}

QcwView* paneAt(QcwTabFolder* folder, int index)
{
    return folder ? qobject_cast<QcwView*>(folder->tabPane(index)) : nullptr;
}

LazyTestView* lazyViewAt(QcwTabFolder* folder, int index)
{
    return qobject_cast<LazyTestView*>(folder ? folder->tabPane(index) : nullptr);
}

QcwTabFolder* folderWithTab(QcwPerspective* perspective, const QString& title)
{
    if (!perspective)
    {
        return nullptr;
    }
    for (QcwTabFolder* folder : perspective->folderContainer()->folders())
    {
        if (!folder)
        {
            continue;
        }
        for (int index = 0; index < folder->count(); ++index)
        {
            if (folder->tabText(index) == title)
            {
                return folder;
            }
        }
    }
    return nullptr;
}

void addLazyTab(QcwTabFolder* folder, const QString& title, const QString& marker)
{
    auto* creator = pluginManager->getPluginT<QcwViewCreator>(QString(LazyType));
    if (!folder || !creator)
    {
        return;
    }
    const QList<QVariant> args { marker };
    if (auto* view = creator->create(folder, true, args))
    {
        folder->addTab(view, title, creator->defaultViewIcon());
    }
}

} // namespace

int main(int argc, char* argv[])
{
    QApplication app(argc, argv);
    QCoreApplication::setApplicationName(QStringLiteral("lazy-restore-test"));

    QTemporaryDir tempDir;
    if (!tempDir.isValid())
    {
        std::fprintf(stderr, "cannot create the temporary directory\n");
        return 1;
    }

    pluginManager->registerPlugin(new LazyViewCreator);
    pluginManager->registerPlugin(new LazyPerspectiveCreator(ProjectType, QStringLiteral("Project"), true));
    pluginManager->registerPlugin(new LazyPerspectiveCreator(FocusType, QStringLiteral("Focus"), false));

    const auto removePlugins = []()
    {
        delete pluginManager->removePlugin(QString(LazyType));
        delete pluginManager->removePlugin(QString(ProjectType));
        delete pluginManager->removePlugin(QString(FocusType));
    };

    const QString stateFile = tempDir.filePath(QStringLiteral("window.xml"));
    int projectId = 0;

    {
        TestWindow window;
        window.setId(WindowId);
        window.setupUi();
        window.resize(1000, 720);
        window.show();
        settle();

        auto* projectCreator = pluginManager->getPluginT<QcwPerspectiveCreator>(QString(ProjectType));
        auto* project = projectCreator ? projectCreator->create(&window) : nullptr;
        check(project != nullptr, "source project perspective exists");
        if (!project)
        {
            removePlugins();
            return 1;
        }
        project->createInitialLayout();
        window.openPerspective(project);
        settle();

        auto* shared = window.sharedFolder();
        auto* projectView = static_cast<LazyPerspective*>(project);
        auto* left = projectView->leftFolder();
        auto* bottom = projectView->bottomFolder();

        addLazyTab(shared, QStringLiteral("A"), QStringLiteral("A"));
        addLazyTab(shared, QStringLiteral("B"), QStringLiteral("B"));
        addLazyTab(shared, QStringLiteral("C"), QStringLiteral("C"));
        shared->setCurrentIndex(1);

        addLazyTab(left, QStringLiteral("L1"), QStringLiteral("L1"));
        addLazyTab(left, QStringLiteral("L2"), QStringLiteral("L2"));
        left->setCurrentIndex(0);

        addLazyTab(bottom, QStringLiteral("D1"), QStringLiteral("D1"));
        addLazyTab(bottom, QStringLiteral("D2"), QStringLiteral("D2"));
        bottom->setCurrentIndex(1);
        project->activateFolder(shared);
        projectId = project->id();

        auto* focusCreator = pluginManager->getPluginT<QcwPerspectiveCreator>(QString(FocusType));
        auto* focus = focusCreator ? focusCreator->create(&window) : nullptr;
        check(focus != nullptr, "source focus perspective exists");
        if (focus)
        {
            focus->createInitialLayout();
            window.openPerspective(focus);
            settle();
            auto* focusLeft = static_cast<LazyPerspective*>(focus)->leftFolder();
            addLazyTab(focusLeft, QStringLiteral("F1"), QStringLiteral("F1"));
            addLazyTab(focusLeft, QStringLiteral("F2"), QStringLiteral("F2"));
            focusLeft->setCurrentIndex(0);
            focus->activateFolder(focusLeft);
        }

        window.setCurrentPerspective(projectId);
        settle();
        project->activateFolder(shared);
        settle();
        check(window.saveStateToFile(stateFile), "source state file written");
    }

    gCreateCount = 0;
    gCreatedMarkers.clear();
    {
        TestWindow window;
        const bool restored = window.restoreStateFromFile(stateFile);
        window.resize(1000, 720);
        window.show();
        settle();

        check(restored, "lazy state file restores");
        auto* project = perspectiveOfType(window, ProjectType);
        auto* focus = perspectiveOfType(window, FocusType);
        check(project && focus, "both perspectives restored");
        if (!restored || !project || !focus)
        {
            removePlugins();
            return 1;
        }

        auto* shared = window.sharedFolder();
        auto* left = folderWithTab(project, QStringLiteral("L1"));
        auto* bottom = folderWithTab(project, QStringLiteral("D1"));
        auto* focusLeft = folderWithTab(focus, QStringLiteral("F1"));
        check(shared && left && bottom && focusLeft, "all folders restored");
        if (!shared || !left || !bottom || !focusLeft)
        {
            removePlugins();
            return 1;
        }

        check(gCreateCount == 3, "restore creates only the current tabs of visible folders",
              QStringLiteral("created=%1 markers=%2").arg(gCreateCount).arg(gCreatedMarkers.join(',')));
        check(window.currentPerspective() == project, "the saved current perspective is current");
        check(window.currentView() && !window.isViewDeferred(window.currentView()),
              "the restored current view is live");
        project->activateFolder(shared);
        settle();
        check(window.currentView() == paneAt(shared, 1), "the current shared tab becomes the live current view");

        auto* sharedB = lazyViewAt(shared, 1);
        check(sharedB && sharedB->marker() == QStringLiteral("B") && !window.isViewDeferred(sharedB),
              "the current shared tab is materialized with its marker");
        check(window.isViewDeferred(paneAt(shared, 0)) && window.isViewDeferred(paneAt(shared, 2)),
              "hidden shared tabs stay deferred");
        auto* leftL1 = lazyViewAt(left, 0);
        check(leftL1 && leftL1->marker() == QStringLiteral("L1") && !window.isViewDeferred(leftL1),
              "the current left tab is materialized");
        check(window.isViewDeferred(paneAt(left, 1)), "the hidden left tab stays deferred");
        auto* bottomD2 = lazyViewAt(bottom, 1);
        check(bottomD2 && bottomD2->marker() == QStringLiteral("D2") && !window.isViewDeferred(bottomD2),
              "the current bottom tab is materialized");
        check(window.isViewDeferred(paneAt(bottom, 0)), "the hidden bottom tab stays deferred");
        check(window.isViewDeferred(paneAt(focusLeft, 0)) && window.isViewDeferred(paneAt(focusLeft, 1)),
              "a hidden perspective keeps its current tabs deferred");
        check(window.allViews().size() == 9, "deferred views still count as the window's views",
              QString::number(window.allViews().size()));

        // Selecting a deferred tab materializes it through the normal folder activation path.
        gCreateCount = 0;
        shared->setCurrentIndex(0);
        settle();
        auto* sharedA = lazyViewAt(shared, 0);
        check(sharedA && sharedA->marker() == QStringLiteral("A") && !window.isViewDeferred(sharedA),
              "switching to a deferred shared tab materializes it");
        check(gCreateCount == 1, "the tab switch creates only that view", QString::number(gCreateCount));
        check(window.currentView() == sharedA, "the materialized tab becomes the current view");
        check(window.isViewDeferred(paneAt(shared, 2)), "the other hidden tab remains deferred");

        // Switching perspective materializes that perspective's current tabs only.
        gCreateCount = 0;
        window.setCurrentPerspective(focus->id());
        settle();
        check(window.currentPerspective() == focus, "switching to focus shows it");
        auto* focusF1 = lazyViewAt(focusLeft, 0);
        check(focusF1 && focusF1->marker() == QStringLiteral("F1") && !window.isViewDeferred(focusF1),
              "the current tab of the newly visible perspective is materialized");
        check(gCreateCount == 1, "perspective switch creates only the current tab of its visible folder",
              QString::number(gCreateCount));
        check(window.isViewDeferred(paneAt(focusLeft, 1)), "the hidden tab in focus stays deferred");

        // Saving while tabs are deferred preserves their metadata and extra state; the restored
        // window materializes the tab later from that saved state.
        window.setCurrentPerspective(projectId);
        settle();
        const QString secondFile = tempDir.filePath(QStringLiteral("window-second.xml"));
        check(window.saveStateToFile(secondFile), "state with deferred tabs is saved");

        gCreateCount = 0;
        TestWindow second;
        const bool secondRestored = second.restoreStateFromFile(secondFile);
        second.resize(1000, 720);
        second.show();
        settle();
        check(secondRestored, "the second lazy state file restores");
        auto* secondShared = second.sharedFolder();
        check(secondShared != nullptr, "the second window has its shared folder");
        if (secondShared)
        {
            check(gCreateCount == 3, "the second restore builds only current tabs",
                  QStringLiteral("created=%1").arg(gCreateCount));
            secondShared->setCurrentIndex(1);
            settle();
            auto* secondB = lazyViewAt(secondShared, 1);
            check(secondB && secondB->marker() == QStringLiteral("B") && !second.isViewDeferred(secondB),
                  "a deferred tab materializes with its saved extra state");
        }

        // materializeView() builds a deferred view on direct request and leaves a live view alone.
        check(second.isViewDeferred(paneAt(secondShared, 2)), "the third shared tab is still deferred");
        check(second.updateDeferredViewArguments(paneAt(secondShared, 2),
                                                 QList<QVariant> { QStringLiteral("C-renamed") }),
              "a deferred view's creating arguments can be updated");
        check(!second.updateDeferredViewArguments(lazyViewAt(secondShared, 1), QList<QVariant> {}),
              "a live view's creating arguments are not replaceable");
        QcwView* materialized = second.materializeView(paneAt(secondShared, 2));
        auto* secondC = qobject_cast<LazyTestView*>(materialized);
        check(secondC && secondC->marker() == QStringLiteral("C") && !second.isViewDeferred(secondC),
              "materializeView builds a deferred view and returns the live one");
        check(!gCreatedMarkers.isEmpty() && gCreatedMarkers.constLast() == QStringLiteral("C-renamed"),
              "the materialized view receives the updated creating arguments");
        check(second.materializeView(secondC) == secondC, "materializing a live view is a no-op");

        auto* secondFocus = perspectiveOfType(second, FocusType);
        auto* secondFocusLeft = folderWithTab(secondFocus, QStringLiteral("F1"));
        check(secondFocusLeft && secondFocusLeft->count() == 2, "the hidden perspective still has both tabs");
        if (secondFocusLeft)
        {
            check(second.discardDeferredView(paneAt(secondFocusLeft, 1)),
                  "a deferred view can be discarded without materializing it");
            check(secondFocusLeft->count() == 1, "discarding a deferred view removes its tab");
        }
    }

    removePlugins();
    std::fprintf(stderr, "%s (%d failure(s))\n", gFailures == 0 ? "PASS" : "FAIL", gFailures);
    return gFailures == 0 ? 0 : 1;
}

#include "lazy_restore_test.moc"
