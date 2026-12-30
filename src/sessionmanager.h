#pragma once

#include <KConfigGroup>
#include <KSharedConfig>

#include <QObject>
#include <QHash>
#include <functional>

class DocumentManager;
class EditorViewManager;

class SessionManager : public QObject
{
    Q_OBJECT

public:
    // persistsSession: whether this manager may write the session and its
    // backup snapshots. The session belongs to one window per application;
    // the manager of any other window leaves both alone.
    explicit SessionManager(DocumentManager *documentManager, bool persistsSession = true, QObject *parent = nullptr);

    void saveSession(EditorViewManager *viewManager, bool writeKConfig = true);
    bool restoreSession(EditorViewManager *viewManager, QWidget *parentWidget,
                        std::function<int(const QString &)> openFunc,
                        std::function<int()> newFunc);
    void clearSession();
    void removeBackupForDoc(int docId);

    static QString sessionDirectoryPath();

signals:
    void recentFileOpened(const QString &filePath);

private:
    static void clearBackupDirectoryFiles();
    static KConfigGroup sessionConfigGroup();
    QString backupFilePathForDoc(int docId, const QString &baseName);
    void backupSnapshots(EditorViewManager *viewManager);
    void writeSessionToKConfig(EditorViewManager *viewManager);

    DocumentManager *m_documentManager;
    const bool m_persistsSession;
    QHash<int, QString> m_backupFileNames;
};
