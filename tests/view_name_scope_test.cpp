// Two windows of one application each get their own view titles.
//
// A view is addressed by its type and its title inside the window whose perspective maps that
// pair to it, and every window saves that state in its own file. Counting titles across the whole
// process instead made the second window come up with "Changes 1", "Changes 2", ... for no reason
// the user could see, and a language change re-numbered them the same way. This test lays out two
// windows of one perspective type, checks that both number their tabs "Notes", "Notes 1", and
// that a language change re-resolves each window against its own tabs only.

#include "QcwPerspective.h"
#include "QcwPerspectiveCreator.h"
#include "QcwPluginManager.h"
#include "QcwTabFolder.h"
#include "QcwTabFolderContainer.h"
#include "QcwView.h"
#include "QcwViewCreator.h"
#include "QcwWindow.h"

#include <QApplication>
#include <QTranslator>
#include <cstdio>

namespace
{
constexpr QLatin1String ViewType { "ViewScopeTestView" };
constexpr QLatin1String PerspectiveType { "ViewScopeTestPerspective" };
constexpr QLatin1String FirstWindowId { "view-scope-first" };
constexpr QLatin1String SecondWindowId { "view-scope-second" };

/// Every translatable string of this test lives in one context, which is how the translator below
/// tells them from Qt's own.
constexpr const char* Context { "QcwViewScopeTest" };

int gFailures = 0;

void check(bool ok, const char* what, const QString& detail = {})
{
    std::fprintf(stderr, "%s %s%s%s\n", ok ? "ok  " : "FAIL", what, detail.isEmpty() ? "" : " - ",
                 detail.isEmpty() ? "" : qUtf8Printable(detail));
    if (!ok)
    {
        ++gFailures;
    }
}

QString caption(const char* text)
{
    return QCoreApplication::translate(Context, text);
}

/// Answers the test's own strings in capitals, so a language change is visible without a catalog.
class CapsTranslator : public QTranslator
{
public:
    // installTranslator() sends no LanguageChange at all when it believes a translator holds
    // nothing, and one with no .qm behind it is empty by default.
    bool isEmpty() const override
    {
        return false;
    }

    QString translate(const char* context, const char* sourceText, const char* = nullptr, int = -1) const override
    {
        if (!context || !sourceText || qstrcmp(context, Context) != 0)
        {
            return {}; // null: fall through to the source text
        }

        return QString::fromUtf8(sourceText).toUpper();
    }
};

/// A view with no content: the test only reads the title its creator and the window gave it.
class TestView : public QcwView
{
    Q_OBJECT
public:
    explicit TestView(QWidget* parent = nullptr) :
        QcwView { parent }
    {
    }
};

class TestViewCreator : public QcwViewCreator
{
    Q_OBJECT
    Q_INTERFACES(QcwViewCreator)
public:
    QString type() const override
    {
        return ViewType;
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
        return ViewType;
    }
    QString details() const override
    {
        return {};
    }

    QIcon defaultViewIcon() const override
    {
        return {};
    }

    QString defaultWindowTitle() const override
    {
        return caption("Notes");
    }

    bool singleInstancePerWindow() const override
    {
        return false;
    }

protected:
    QcwView* doCreate(QWidget* parent, const QList<QVariant>&) override
    {
        return new TestView { parent };
    }
};

/// Lays two tabs of one creator into the central folder: "Notes" and its ordinal "Notes 1".
class TestPerspective : public QcwPerspective
{
public:
    explicit TestPerspective(QcwWindow* window) :
        QcwPerspective { window }
    {
    }

    void createInitialLayout() override
    {
        auto* container = folderContainer();
        auto* folder = container->createFolder(nullptr, qcw::LeftDockArea);
        container->setCentralFolder(folder);

        for (int i = 0; i < 2; ++i)
        {
            auto viewInfo = getOrCreateView(QString(ViewType));
            if (viewInfo.first)
            {
                folder->addTab(viewInfo.first, viewInfo.first->windowTitle(), viewInfo.second);
            }
        }
    }
};

class TestPerspectiveCreator : public QcwPerspectiveCreator
{
    Q_OBJECT
    Q_INTERFACES(QcwPerspectiveCreator)
public:
    QString type() const override
    {
        return PerspectiveType;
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
        return PerspectiveType;
    }
    QString details() const override
    {
        return {};
    }
    QString defaultName() const override
    {
        return caption("Layout");
    }
    QIcon defaultPerspectiveIcon() const override
    {
        return {};
    }

protected:
    QcwPerspective* doCreate(QcwWindow* window) override
    {
        return new TestPerspective { window };
    }
};

QcwTabFolder* centralFolder(QcwWindow& window)
{
    auto* perspective = window.currentPerspective();
    return perspective && perspective->folderContainer() ? perspective->folderContainer()->centralFolder() : nullptr;
}

QStringList tabTitles(QcwTabFolder* folder)
{
    QStringList titles;
    for (int index = 0; folder && index < folder->count(); ++index)
    {
        titles.append(folder->tabText(index));
    }
    return titles;
}

QString joined(const QStringList& titles)
{
    return titles.join(QStringLiteral(" | "));
}

/// Opens the test perspective in @p window and returns its central folder.
QcwTabFolder* layOutPerspective(QcwWindow& window)
{
    auto* creator = pluginManager->getPluginT<QcwPerspectiveCreator>(QString(PerspectiveType));
    if (!creator)
    {
        return nullptr;
    }

    auto* perspective = creator->create(&window);
    if (!perspective)
    {
        return nullptr;
    }

    perspective->createInitialLayout();
    window.openPerspective(perspective);
    QCoreApplication::processEvents();

    return centralFolder(window);
}
} // namespace

int main(int argc, char* argv[])
{
    QApplication app(argc, argv);

    pluginManager->registerPlugin(new TestViewCreator);
    pluginManager->registerPlugin(new TestPerspectiveCreator);

    QcwWindow first;
    first.setId(FirstWindowId);
    first.setupUi();
    first.resize(800, 500);
    first.show();
    QCoreApplication::processEvents();
    auto* firstFolder = layOutPerspective(first);

    check(tabTitles(firstFolder) == QStringList { caption("Notes"), QStringLiteral("Notes 1") },
          "the first window numbers its own tabs", joined(tabTitles(firstFolder)));

    // The window that came up second used to count the first window's panes and start at "Notes 1".
    QcwWindow second;
    second.setId(SecondWindowId);
    second.setupUi();
    second.resize(800, 500);
    second.show();
    QCoreApplication::processEvents();
    auto* secondFolder = layOutPerspective(second);

    check(tabTitles(secondFolder) == QStringList { caption("Notes"), QStringLiteral("Notes 1") },
          "the second window starts at the creator's own title", joined(tabTitles(secondFolder)));
    check(tabTitles(firstFolder) == QStringList { caption("Notes"), QStringLiteral("Notes 1") },
          "the first window keeps its titles while the second one opens", joined(tabTitles(firstFolder)));

    // A language change re-resolves every tab from its creator. Each window resolves against its
    // own tabs: the first window's "NOTES" must not push the second window's tabs to "NOTES 2".
    CapsTranslator caps;
    QCoreApplication::installTranslator(&caps);
    QCoreApplication::processEvents();

    check(tabTitles(firstFolder) == QStringList { QStringLiteral("NOTES"), QStringLiteral("NOTES 1") },
          "the first window re-resolves its own titles", joined(tabTitles(firstFolder)));
    check(tabTitles(secondFolder) == QStringList { QStringLiteral("NOTES"), QStringLiteral("NOTES 1") },
          "the second window re-resolves against its own tabs only", joined(tabTitles(secondFolder)));

    QCoreApplication::removeTranslator(&caps);

    if (gFailures != 0)
    {
        std::fprintf(stderr, "%d check(s) failed\n", gFailures);
        return 1;
    }

    return 0;
}

#include "view_name_scope_test.moc"
