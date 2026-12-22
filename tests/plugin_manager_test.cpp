/*
 * Loads the CSV plugin from the build tree through PluginManager and checks
 * that what it registers reaches the language catalog, the lexer registry and
 * the editor.
 */
#include "documentmanager.h"
#include "languageconfigstore.h"
#include "lexerregistry.h"
#include "pluginmanager.h"
#include "sciedit.h"

#include <KActionCollection>
#include <KXMLGUIClient>

#include <QtTest/QtTest>

using namespace Qt::StringLiterals;

class PluginManagerTest : public QObject
{
    Q_OBJECT

private:
    static const PluginManager::PluginInfo *find(const QList<PluginManager::PluginInfo> &list, const QString &id)
    {
        for (const auto &info : list) {
            if (info.id == id) {
                return &info;
            }
        }
        return nullptr;
    }

private slots:
    void initTestCase()
    {
        QStandardPaths::setTestModeEnabled(true);
    }

    void isEnabled()
    {
        PluginManager::PluginInfo info;
        info.id = u"x"_s;
        info.enabledByDefault = true;
        QVERIFY(PluginManager::isEnabled(info, {}, {}));
        QVERIFY(!PluginManager::isEnabled(info, {}, { u"x"_s }));
        info.enabledByDefault = false;
        QVERIFY(!PluginManager::isEnabled(info, {}, {}));
        QVERIFY(PluginManager::isEnabled(info, { u"x"_s }, {}));
    }

    // Runs before loadCsvPlugin: a disabled plugin is listed but not loaded.
    void disabledPluginNotLoaded()
    {
        PluginManager manager;
        manager.loadPlugins({}, { u"csv"_s }, { QStringLiteral(PN_PLUGIN_BUILD_DIR) });
        const auto *csv = find(manager.plugins(), u"csv"_s);
        QVERIFY(csv);
        QVERIFY(!csv->loaded);
        QVERIFY(csv->error.isEmpty());
        QVERIFY(!LexerRegistry::contains(u"csvrainbow"_s));
        QVERIFY(manager.guiClients().isEmpty());
    }

    void loadCsvPlugin()
    {
        PluginManager manager;
        manager.loadPlugins({}, {}, { QStringLiteral(PN_PLUGIN_BUILD_DIR) });
        const auto *csv = find(manager.plugins(), u"csv"_s);
        QVERIFY(csv);
        QVERIFY2(csv->loaded, qPrintable(csv->error));
        QCOMPARE(csv->apiVersion, Pn::kPluginApiVersion);
        QCOMPARE(manager.guiClients().size(), 1);

        QVERIFY(LexerRegistry::contains(u"csvrainbow"_s));
        QCOMPARE(LanguageConfigStore::associations().extensionToLanguage.value(u"csv"_s), u"csv"_s);
        QCOMPARE(LanguageConfigStore::associations().languageToLexer.value(u"csv"_s), u"csvrainbow"_s);
        QVERIFY(LanguageConfigStore::languageSpec(u"csv"_s));

        bool inMenu = false;
        for (const auto &entry : LanguageConfigStore::defaultMenuEntries()) {
            inMenu |= entry.languageId == u"csv"_s;
        }
        QVERIFY(inMenu);

        // The editor gets the plugin lexer and its column backgrounds.
        SciEdit editor;
        editor.setText("a,b\n1,2\n");
        DocumentManager docs;
        DocumentManager::applyLexerToEditor(&editor, u"csv"_s, &docs, false, true);
        QCOMPARE(editor.lexerLanguage(), QByteArray("csvrainbow"));
        QCOMPARE(editor.languageId(), u"csv"_s);
        QCOMPARE(editor.styleAt(0), 1);
        QCOMPARE(editor.styleAt(2), 2);
        QVERIFY(editor.styleBack(1) != editor.styleBack(2));
        QVERIFY(editor.styleBack(1) != editor.styleBack(STYLE_DEFAULT));

        // Plugin actions follow the editor state.
        manager.setCurrentEditorProvider([&editor]() { return &editor; });
        QAction *sort = manager.guiClients().first()->actionCollection()->action(u"csv_sort_column_asc"_s);
        QVERIFY(sort);
        editor.setReadOnly(true);
        manager.updateState();
        QVERIFY(!sort->isEnabled());
        editor.setReadOnly(false);
        manager.updateState();
        QVERIFY(sort->isEnabled());

        // Trigger the action: sorts the current editor through the plugin.
        editor.setText("n\n3\n1\n2\n");
        editor.gotoPos(0);
        sort->trigger();
        QCOMPARE(editor.get_text_range(0, editor.textLength()), QByteArray("n\n1\n2\n3\n"));

        // The caret's column is outlined after an editor update: an overlay
        // widget appears over the editor's text area, and goes with the
        // action.
        editor.setText("a,b\nc,d\n");
        editor.gotoPos(2);
        QAction *outline = manager.guiClients().first()->actionCollection()->action(u"csv_outline_column"_s);
        QVERIFY(outline && outline->isEnabled());
        outline->setChecked(true);
        auto overlays = [&editor]() {
            int n = 0;
            for (QWidget *w : editor.findChildren<QWidget *>(Qt::FindDirectChildrenOnly)) {
                n += w->testAttribute(Qt::WA_TransparentForMouseEvents) && w != editor.viewport();
            }
            return n;
        };
        manager.editorUpdated(&editor, SC_UPDATE_SELECTION);
        QCOMPARE(overlays(), 1);
        manager.editorUpdated(&editor, SC_UPDATE_SELECTION);
        QCOMPARE(overlays(), 1); // reused

        // Align Columns: "c" and "dddd" rows put their second column at the same x.
        editor.setText("c,x\ndddd,y\n");
        editor.resize(600, 200);
        editor.show();
        QAction *align = manager.guiClients().first()->actionCollection()->action(u"csv_align_columns"_s);
        QVERIFY(align);
        align->setChecked(true);
        manager.editorUpdated(&editor, SC_UPDATE_SELECTION);
        QCOMPARE(editor.send(SCI_STYLEGETTABSTOPADVANCE, 0), 1);
        QCOMPARE(editor.pointXFromPosition(2), editor.pointXFromPosition(editor.positionFromLine(1) + 5));
        align->setChecked(false);
        QCOMPARE(editor.send(SCI_STYLEGETTABSTOPADVANCE, 0), 0);
        QVERIFY(editor.pointXFromPosition(2) < editor.pointXFromPosition(editor.positionFromLine(1) + 5));

        // Hidden columns take no space: with columns 1-2 hidden, "dd" starts
        // right after "a,".
        {
            SciEdit hiddenEditor;
            hiddenEditor.setText("a,bb,c,dd\n");
            DocumentManager hiddenDocs;
            DocumentManager::applyLexerToEditor(&hiddenEditor, u"csv"_s, &hiddenDocs, false, true);
            hiddenEditor.resize(600, 100);
            hiddenEditor.show();
            const int ddBefore = int(hiddenEditor.pointXFromPosition(7));
            hiddenEditor.setProperty("lexer.csv.hidden.columns", "1,2");
            hiddenEditor.colourise(0, -1);
            QVERIFY(!hiddenEditor.styleVisible(11));
            const int aEnd = int(hiddenEditor.pointXFromPosition(1));
            const int ddAfter = int(hiddenEditor.pointXFromPosition(7));
            QVERIFY(ddAfter < ddBefore);
            // Only the shown "," (from position 6) lies between "a" and "dd".
            const int commaWidth = int(hiddenEditor.textWidth(STYLE_DEFAULT, ","));
            QVERIFY2(std::abs((ddAfter - aEnd) - commaWidth) <= 1,
                     qPrintable(u"a ends %1, dd starts %2, comma %3"_s.arg(aEnd).arg(ddAfter).arg(commaWidth)));

            // Show All Columns is enabled only while something is hidden.
            manager.setCurrentEditorProvider([&hiddenEditor]() { return &hiddenEditor; });
            KActionCollection *ac = manager.guiClients().first()->actionCollection();
            QAction *showAll = ac->action(u"csv_show_all_columns"_s);
            QVERIFY(showAll);
            manager.updateState();
            QVERIFY(showAll->isEnabled());
            QVERIFY(ac->action(u"csv_show_columns"_s)->isEnabled());
            showAll->trigger();
            QCOMPARE(int(hiddenEditor.pointXFromPosition(7)), ddBefore);
            QVERIFY(!showAll->isEnabled());
            manager.setCurrentEditorProvider([&editor]() { return &editor; });
        }

        manager.shutdown();
        QVERIFY(manager.guiClients().isEmpty());
    }
};

QTEST_MAIN(PluginManagerTest)
#include "plugin_manager_test.moc"
