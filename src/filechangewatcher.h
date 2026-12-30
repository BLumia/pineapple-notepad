#pragma once

#include <QHash>
#include <QObject>
#include <QSet>
#include <QString>

class QFileSystemWatcher;
class QTimer;
class QWidget;
class DocumentManager;
class EditorViewManager;

enum class PendingFileActionType {
    FileModified,
    FileDeleted
};

// Value assignments must match the fileStatusAutoDetection and
// fileChangeDetectionBackend entries in appsettings.kcfg.
enum class FileStatusAutoDetection {
    Disabled = 0,
    CurrentFile = 1,
    AllOpenedFiles = 2
};

enum class FileChangeDetectionBackend {
    FileSystemWatcher = 0,
    TimestampPolling = 1
};

// Watches the files of the documents a window shows and reacts to changes
// made on disk. There is one per window, responsible for the documents of
// that window's view only (setEditorViewManager()); which of them are
// watched at all is a matter of the detection settings.
class FileChangeWatcher : public QObject
{
    Q_OBJECT

public:
    explicit FileChangeWatcher(DocumentManager *documentManager, QObject *parent = nullptr);

    // The view whose documents this watcher is responsible for. Documents
    // shown in other windows only are left to the watcher of that window.
    void setEditorViewManager(EditorViewManager *viewManager);
    void setDialogParent(QWidget *parent);
    // A tab showing the document was added to the view: subscribe it (as far
    // as the settings go) and check its file right away.
    void documentShown(int docId);
    // The last tab showing the document left the view: the document is no
    // longer this watcher's business, and nothing is asked about it here.
    void documentHidden(int docId);
    void updateWatchedFileForDocument(int docId);
    void removeWatchedFileForDocument(int docId);
    bool promptAndReloadDocument(int docId, bool promptWhenUnmodified, const QString &title, const QString &modifiedMessage, const QString &unmodifiedMessage, bool defaultYes);
    bool setMonitoring(int docId, bool on);
    bool isDocumentMonitored(int docId) const;
    void setCurrentDocument(int docId);
    void refreshFromFileSettings();

signals:
    void documentReloaded(int docId);
    void closeDocumentRequested(int docId);
    void scrollToEndRequested(int docId, bool wasAtEnd);
    void monitoringChanged(int docId, bool on);

private slots:
    void onApplicationStateChanged(Qt::ApplicationState state);

private:
    void onWatchedFileChanged(const QString &path);
    void onMonitorTimeout();
    void stopMonitoring(int docId);
    void processPendingFileChanges();
    static QString watchKeyForPath(const QString &path);
    bool performReload(int docId);
    bool shouldWatchDoc(int docId) const;
    bool showsDocument(int docId) const;
    bool pollingDetectionEnabled() const;
    void checkDocumentFileState(int docId);

    DocumentManager *m_documentManager;
    EditorViewManager *m_viewManager = nullptr;
    QFileSystemWatcher *m_fileWatcher = nullptr;
    QHash<int, QString> m_docIdToWatchedPath;
    QHash<QString, int> m_watchedPathToDocId;
    QHash<int, QTimer *> m_monitorTimers;
    QHash<int, PendingFileActionType> m_pendingFileActions;
    QSet<int> m_activePromptDocs;
    QWidget *m_dialogParent = nullptr;
    int m_currentDocId = -1;
};
