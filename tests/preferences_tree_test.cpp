// SPDX-FileCopyrightText: 2026 Cheng Lei <kwarph@users.noreply.github.com>
// SPDX-License-Identifier: BSD-3-Clause

// Checks the preferences tree: category labels for intermediate groups and the sibling
// order registered through QcwPreferencesManager.

#include "QcwPreferencesManager.h"
#include "QcwPreferencesPage.h"
#include "QcwPreferencesWidget.h"

#include <QApplication>
#include <QStandardItemModel>
#include <QString>
#include <QTreeView>

#include <cstdio>

namespace
{

int failures = 0;

void check(bool ok, const QString& what)
{
    std::fprintf(stderr, "%s %s\n", ok ? "ok  " : "FAIL", qUtf8Printable(what));
    if (!ok)
    {
        ++failures;
    }
}

void settle()
{
    for (int i = 0; i < 5; ++i)
    {
        QCoreApplication::processEvents();
    }
}

class TestPage : public QcwPreferencesPage
{
public:
    TestPage(QString group, QString label) :
        QcwPreferencesPage { nullptr }, mGroup { std::move(group) }, mLabel { std::move(label) }
    {
    }

    QString settingsGroup() const override
    {
        return mGroup;
    }

    QString name() const override
    {
        return mLabel;
    }

    bool matchesFilter(const QString&) const override
    {
        return true;
    }

    void restoreDefaults() override
    {
    }

    void loadSettings() override
    {
    }

private:
    QString mGroup;
    QString mLabel;
};

QString entryText(const QAbstractItemModel* model, const QModelIndex& parent, int row)
{
    return model->index(row, 0, parent).data().toString();
}

int rowOf(const QAbstractItemModel* model, const QModelIndex& parent, const QString& text)
{
    for (int row = 0; row < model->rowCount(parent); ++row)
    {
        if (entryText(model, parent, row) == text)
        {
            return row;
        }
    }
    return -1;
}

void checkOrder(const QAbstractItemModel* model,
                const QModelIndex& parent,
                const QStringList& expected,
                const QString& what)
{
    QStringList actual;
    for (int row = 0; row < model->rowCount(parent); ++row)
    {
        actual.append(entryText(model, parent, row));
    }
    check(actual == expected, QStringLiteral("%1: %2").arg(what, actual.join(QLatin1String(", "))));
}

} // namespace

int main(int argc, char* argv[])
{
    QApplication application { argc, argv };

    // Intermediate categories carry the titles that a raw group segment cannot express.
    preferencesManager->registerCategory(QStringLiteral("global"), QStringLiteral("Category Global"), 10);
    preferencesManager->registerCategory(QStringLiteral("cpp"), QStringLiteral("C/C++"), 30);
    preferencesManager->registerCategory(QStringLiteral("lsp"), QStringLiteral("Language Service"), 60);
    preferencesManager->registerCategory(QStringLiteral("vcs"), QStringLiteral("Version Control"), 80);
    preferencesManager->registerCategory(QStringLiteral("cpp/build"), QStringLiteral("Build & Run"), 10);
    preferencesManager->registerCategory(QStringLiteral("cpp/build/systems"), QStringLiteral("Build Systems"), 20);
    preferencesManager->registerCategory(QStringLiteral("cpp/build/toolchains"), QString(), 10);
    preferencesManager->registerCategory(QStringLiteral("cpp/build/systems/cmake"), QString(), 10);
    preferencesManager->registerCategory(QStringLiteral("cpp/build/debugger"), QString(), 30);
    preferencesManager->registerCategory(QStringLiteral("lsp/cpp"), QStringLiteral("C/C++"), 10);
    preferencesManager->registerCategory(QStringLiteral("lsp/cpp/clangd"), QString(), 10);
    preferencesManager->registerCategory(QStringLiteral("vcs/git"), QString(), 10);

    for (auto* page : { new TestPage { QStringLiteral("global"), QStringLiteral("Global") },
                        new TestPage { QStringLiteral("cpp/build/toolchains"), QStringLiteral("Tool Chains") },
                        new TestPage { QStringLiteral("cpp/build/systems/cmake"), QStringLiteral("CMake") },
                        new TestPage { QStringLiteral("cpp/build/debugger"), QStringLiteral("Debugger") },
                        new TestPage { QStringLiteral("lsp/cpp/clangd"), QStringLiteral("clangd") },
                        new TestPage { QStringLiteral("vcs/git"), QStringLiteral("Git") } })
    {
        if (!preferencesManager->registerPage(page))
        {
            delete page;
        }
    }

    QcwPreferencesWidget widget { preferencesManager->allPages(), {} };
    widget.resize(800, 600);
    widget.show();
    settle();

    auto* tree = widget.findChild<QTreeView*>();
    check(tree != nullptr, QStringLiteral("the preferences widget has a tree"));
    if (!tree)
    {
        return 1;
    }

    const QAbstractItemModel* model = tree->model();
    const QModelIndex root;

    check(tree->isExpanded(model->index(rowOf(model, root, QStringLiteral("Global")), 0, root)),
          QStringLiteral("the tree is expanded after it is shown"));

    checkOrder(model, root,
               { QStringLiteral("Global"), QStringLiteral("C/C++"), QStringLiteral("Language Service"),
                 QStringLiteral("Version Control") },
               QStringLiteral("top-level groups follow category order"));

    const int cppRow = rowOf(model, root, QStringLiteral("C/C++"));
    const QModelIndex cpp = model->index(cppRow, 0, root);
    checkOrder(model, cpp, { QStringLiteral("Build & Run") },
               QStringLiteral("a category key becomes its registered title"));

    const QModelIndex build = model->index(rowOf(model, cpp, QStringLiteral("Build & Run")), 0, cpp);
    checkOrder(model, build,
               { QStringLiteral("Tool Chains"), QStringLiteral("Build Systems"), QStringLiteral("Debugger") },
               QStringLiteral("Build & Run children follow category order"));

    const QModelIndex systems =
        model->index(rowOf(model, build, QStringLiteral("Build Systems")), 0, build);
    checkOrder(model, systems, { QStringLiteral("CMake") },
               QStringLiteral("the build systems category keeps its page"));

    const int lspRow = rowOf(model, root, QStringLiteral("Language Service"));
    const QModelIndex lsp = model->index(lspRow, 0, root);
    const QModelIndex cppLanguage = model->index(rowOf(model, lsp, QStringLiteral("C/C++")), 0, lsp);
    checkOrder(model, cppLanguage, { QStringLiteral("clangd") },
               QStringLiteral("language servers are grouped by language"));

    const int vcsRow = rowOf(model, root, QStringLiteral("Version Control"));
    const QModelIndex vcs = model->index(vcsRow, 0, root);
    checkOrder(model, vcs, { QStringLiteral("Git") },
               QStringLiteral("version control has a Git child"));

    // A page keeps its own name even when the same group has a category label.
    check(rowOf(model, root, QStringLiteral("Global")) >= 0 &&
              rowOf(model, root, QStringLiteral("Category Global")) < 0,
          QStringLiteral("a page label wins over the category label"));

    // A category overview links to another row through selectGroup(), including one behind
    // the active filter.
    tree->setCurrentIndex(cpp);
    check(widget.selectGroup(QStringLiteral("cpp/build/toolchains")),
          QStringLiteral("selectGroup finds a nested page"));
    check(tree->currentIndex().data().toString() == QStringLiteral("Tool Chains"),
          QStringLiteral("selectGroup makes the nested page current"));
    check(!widget.selectGroup(QStringLiteral("missing/group")),
          QStringLiteral("selectGroup rejects an unknown group"));

    widget.close();
    settle();
    return failures == 0 ? 0 : 1;
}
