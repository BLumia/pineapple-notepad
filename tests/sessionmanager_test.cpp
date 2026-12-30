/*
 * Tests for the session ownership rule: one window per application takes
 * part in the session (it restores and saves it, and keeps backup snapshots
 * of unsaved documents). The session manager of any other window leaves all
 * of that alone.
 */
#include "document.h"
#include "documentmanager.h"
#include "editorviewmanager.h"
#include "sciedit.h"
#include "sessionmanager.h"

#include <KConfigGroup>
#include <KSharedConfig>

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QStandardPaths>

#include <QtTest/QtTest>

using namespace Qt::StringLiterals;

namespace {

// What SessionManager needs from the views of a window: the documents shown
// there, and an editor for each of them.
class ViewStub : public EditorViewManager
{
public:
    ~ViewStub() override
    {
        qDeleteAll(m_editors);
    }

    // Shows a new untitled document which has some text in it.
    void addUntitledDocument(DocumentManager *documentManager)
    {
        const int docId = documentManager->createNewDocument();
        auto *editor = new SciEdit;
        documentManager->getDocument(docId)->addEditorReference(editor);
        editor->setText("some unsaved text");
        m_editors.insert(docId, editor);
    }

    SciEdit *editorForDocId(int docId) const override
    {
        return m_editors.value(docId, nullptr);
    }

    QVector<int> documentIds() const override
    {
        return m_editors.keys().toVector();
    }

    SciEdit *currentEditor() const override { return nullptr; }
    int currentDocumentId() const override { return -1; }
    int docIdForEditor(SciEdit *editor) const override { return m_editors.key(editor, -1); }
    QVector<SciEdit *> editorsForDocId(int docId) const override
    {
        if (SciEdit *editor = editorForDocId(docId)) {
            return {editor};
        }
        return {};
    }
    int count() const override { return m_editors.size(); }
    QVector<SciEdit *> editors() const override { return m_editors.values().toVector(); }
    QWidget *viewWidget() const override { return nullptr; }
    void addEditor(int, SciEdit *, bool, NewTabPlacement) override {}
    void removeEditor(SciEdit *) override {}
    void removeAllEditorsForDoc(int) override {}
    void switchToEditor(SciEdit *) override {}
    QVector<SciEdit *> editorsInSameTabGroup(SciEdit *) const override { return {}; }
    void refreshEditor(SciEdit *) override {}
    void activateNextTab() override {}
    void activatePreviousTab() override {}
    void activateTabAtIndex(int) override {}
    int tabGroupCount() const override { return 1; }
    QVector<int> documentIdsInGroup(int group) const override
    {
        return (group == 0) ? documentIds() : QVector<int>();
    }
    int activeIndexInGroup(int) const override { return -1; }
    SciEdit *currentEditorInGroup(int) const override { return nullptr; }
    SciEdit *editorInGroup(int group, int docId) const override
    {
        return (group == 0) ? editorForDocId(docId) : nullptr;
    }
    int groupOfEditor(SciEdit *editor) const override { return (docIdForEditor(editor) >= 0) ? 0 : -1; }

private:
    QHash<int, SciEdit *> m_editors;
};

KConfigGroup sessionGroup()
{
    return KConfigGroup(KSharedConfig::openConfig(), u"Session"_s);
}

bool sessionWasWritten()
{
    // The session window writes the number of its documents; a cleared (or
    // never written) session has none.
    return sessionGroup().readEntry("count", -1) >= 0;
}

// Starts from no session at all: nothing in the settings, no snapshot file.
void removeSession()
{
    sessionGroup().deleteGroup();
    KSharedConfig::openConfig()->sync();

    QDir dir(SessionManager::sessionDirectoryPath());
    dir.mkpath(u"."_s);
    const QFileInfoList entries = dir.entryInfoList(QDir::Files | QDir::NoDotAndDotDot);
    for (const QFileInfo &fi : entries) {
        QFile::remove(fi.absoluteFilePath());
    }
}

QStringList snapshotFileNames()
{
    return QDir(SessionManager::sessionDirectoryPath()).entryList(QDir::Files | QDir::NoDotAndDotDot);
}

} // namespace

class SessionManagerTest : public QObject
{
    Q_OBJECT

private slots:
    void init();
    void cleanup();

    void sessionWindowWritesAndClearsTheSession();
    void otherWindowLeavesTheSessionAlone();
};

void SessionManagerTest::init()
{
    // Keeps the settings and the snapshots away from the real ones: on Windows
    // the test mode puts the config under %LOCALAPPDATA%/qttest and the app
    // data under %APPDATA%/qttest/<application name>.
    QStandardPaths::setTestModeEnabled(true);
    removeSession();
}

void SessionManagerTest::cleanup()
{
    removeSession();
}

void SessionManagerTest::sessionWindowWritesAndClearsTheSession()
{
    DocumentManager documentManager;
    ViewStub views;
    views.addUntitledDocument(&documentManager);

    SessionManager manager(&documentManager); // the session window's manager
    manager.saveSession(&views);

    QVERIFY(sessionWasWritten());
    QCOMPARE(sessionGroup().readEntry("count", -1), 1);
    QVERIFY(sessionGroup().readEntry("doc0_isUntitled", false));

    // The unsaved text is kept as a snapshot to restore it from
    const QString snapshot = sessionGroup().readEntry("doc0_snapshotFile", QString());
    QVERIFY(!snapshot.isEmpty());
    QVERIFY(QFileInfo::exists(snapshot));

    manager.clearSession();

    QVERIFY(!sessionWasWritten());
}

void SessionManagerTest::otherWindowLeavesTheSessionAlone()
{
    DocumentManager documentManager;
    ViewStub views;
    views.addUntitledDocument(&documentManager);

    SessionManager otherWindow(&documentManager, /*persistsSession=*/false);
    QVERIFY(!sessionWasWritten());

    // Nothing to save into: no session is created
    otherWindow.saveSession(&views);
    QVERIFY(!sessionWasWritten());
    QVERIFY(snapshotFileNames().isEmpty());

    // The session as the session window left it
    SessionManager sessionWindow(&documentManager);
    sessionWindow.saveSession(&views);
    const QString snapshot = sessionGroup().readEntry("doc0_snapshotFile", QString());
    QVERIFY(QFileInfo::exists(snapshot));

    // Neither overwritten by this window's documents nor wiped on its close
    otherWindow.saveSession(&views);
    otherWindow.clearSession();

    QCOMPARE(sessionGroup().readEntry("count", -1), 1);
    QVERIFY(QFileInfo::exists(snapshot));
}

QTEST_MAIN(SessionManagerTest)
#include "sessionmanager_test.moc"
