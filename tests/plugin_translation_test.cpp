/*
 * Loads the CSV plugin under a Swedish locale and checks that its actions and
 * metadata come out translated.
 */
#include "pluginmanager.h"

#include <KActionCollection>
#include <KXMLGUIClient>

#include <QAction>
#include <QtTest/QtTest>

using namespace Qt::StringLiterals;

class PluginTranslationTest : public QObject
{
    Q_OBJECT

private slots:
    void swedish()
    {
        QStandardPaths::setTestModeEnabled(true);
        QVERIFY(Pn::uiLocale().uiLanguages().first().startsWith(u"sv"_s));

        PluginManager manager;
        manager.loadPlugins({}, {}, { QStringLiteral(PN_PLUGIN_BUILD_DIR) });
        PluginManager::PluginInfo csv;
        for (const auto &info : manager.plugins()) {
            if (info.id == u"csv"_s) {
                csv = info;
            }
        }
        QVERIFY2(csv.loaded, qPrintable(csv.error));
        QCOMPARE(csv.name, u"CSV-verktyg"_s);
        QVERIFY(csv.description.startsWith(u"Regnbågsfärgade"_s));

        KActionCollection *ac = manager.guiClients().first()->actionCollection();
        QCOMPARE(ac->action(u"csv_sort_column_asc"_s)->text(), u"Sortera stigande efter aktuell kolumn"_s);
        QCOMPARE(ac->action(u"csv_select_column"_s)->text(), u"Markera aktuell kolumn"_s);
        QCOMPARE(ac->action(u"csv_show_columns"_s)->text(), u"Visa kolumner..."_s);

        // Plural forms and the dialog context are in the catalogue too.
        QCOMPARE(QCoreApplication::translate("CsvPlugin", "%n cell(s) selected.", nullptr, 1), u"1 cell markerad."_s);
        QCOMPARE(QCoreApplication::translate("CsvPlugin", "%n cell(s) selected.", nullptr, 3), u"3 celler markerade."_s);
        QCOMPARE(QCoreApplication::translate("CsvSortDialog", "Number"), u"Tal"_s);

        // shutdown() removes the translator again.
        manager.shutdown();
        QCOMPARE(QCoreApplication::translate("CsvSortDialog", "Number"), u"Number"_s);
    }
};

int main(int argc, char *argv[])
{
    // Before QApplication, so the system locale picks it up.
    qputenv("LANGUAGE", "sv");
    qputenv("LC_ALL", "sv_SE.UTF-8");
    QApplication app(argc, argv);
    PluginTranslationTest test;
    return QTest::qExec(&test, argc, argv);
}

#include "plugin_translation_test.moc"
