#pragma once

#include <KXmlGuiWindow>

#include "editorviewmanager.h"
#include "ui_generalsettings.h"
#include "ui_fontsettings.h"
#include "ui_indentationsettings.h"
#include "ui_editingsettings.h"
#include "ui_highlightssettings.h"
#include "ui_searchsettings.h"
#include "ui_autocompletionsettings.h"
#include "ui_marginsettings.h"
#include "ui_backupsettings.h"
#include "ui_filewatchsettings.h"

#include <QHash>
#include <QMetaObject>
#include <QString>
#include <QStringList>
#include <memory>
#include <optional>
#include <vector>

class QLabel;
class SciEdit;
class EditorArea;
class ApplicationController;
class TabWidget;
class DocumentManager;
class SessionManager;
class FindReplaceController;
class SearchResultsDock;
class FolderWorkspaceDock;
class FolderWorkspaceManager;
class DocumentMap;
class DocumentListDock;
class QuickSwitcher;
class StatusLabel;
class QDragEnterEvent;
class QDropEvent;
class QMenu;
class Macro;
class MacroRecorder;
class KRecentFilesAction;
class KToolBarPopupAction;
class KHamburgerMenu;
class FileChangeWatcher;
class GoToDialog;
class RunDialog;
class QDialog;
class QTimer;
class Exporter;
class FavoritesStore;

class MainWindow : public KXmlGuiWindow
{
    Q_OBJECT

public:
    // sessionWindow: the window restores the session at startup and is the
    // only one to save it and its backup snapshots. There is one per
    // application (see ApplicationController); every other window leaves
    // both alone. controller: knows all windows of the application; whether
    // others remain decides what closing this one means (see queryClose()).
    explicit MainWindow(DocumentManager *documentManager, ApplicationController *controller,
                        bool sessionWindow = false, QWidget *parent = nullptr);
    ~MainWindow();
    void openFiles(const QStringList &paths);
    void newFile();
    bool restorePreviousSession();
    // Shows the document, open in another window, in a tab of the view
    // group (the active one for -1) and activates it. The editor is created
    // after source, an editor of the document there, mirrors its view state
    // (zoom, folds, caret, top line) and shares the Scintilla document. With
    // clone the source keeps its tab; without, the source tab goes away
    // afterwards and its window closes when it has no tab left. Returns the
    // editor, or nullptr when there is no source.
    SciEdit *takeDocument(int docId, SciEdit *source, int group, bool clone);

signals:
    // The window became the active one.
    void windowActivated();

private slots:
    void toggleMonitoring(bool checked);
    void openFile();
    void saveFile();
    void saveAsFile();
    void saveAllFiles();
    void closeFile();
    void closeAllFiles();
    void onCurrentEditorChanged(SciEdit *editor);
    void onDocumentModified(int docIndex, bool modified);
    void onContextMenuRequested(SciEdit *editor, int docId);

protected:
    bool event(QEvent *event) override;
    void changeEvent(QEvent *event) override;
    bool queryClose() override;
    void dragEnterEvent(QDragEnterEvent *event) override;
    void dropEvent(QDropEvent *event) override;
    // A tab dragged out of a tab bar was dropped on a place of this window
    // that is not a view.
    void dropTab(QDropEvent *event);
    void showEvent(QShowEvent *event) override;
    void saveNewToolbarConfig() override;

private:
    void setupActions();
    void addRecentFile(const QString &filePath);
    void showSettings();
    void onColorSchemeChanged(Qt::ColorScheme scheme);
    void showGoToDialog();
    void showRunDialog();
    void showSummaryDialog();
    void applyLexer(const QString & lexer);
    void openLanguageSelector(bool defaultCustomOnly);
    void openUserLanguageEditor();
    void openLanguageManager();
    void rebuildLanguageMenu();
    bool saveDocument(int docId);
    bool saveDocumentAs(int docId);
    bool saveAllDocuments();
    bool closeDocument(int docId, bool createNewIfEmpty = true);
    bool closeAllDocuments();
    // Closes a single tab of one view. If the document is also open in
    // another view, only that tab is removed and the document stays open.
    void closeTabRequested(SciEdit *editor, int docId);
    // Removes the document's tabs from this window without asking about
    // unsaved changes: the document stays open where other editors show it
    // and, when none does, leaves the document manager (so that opening its
    // file later loads it anew). Returns whether the document left the
    // document manager.
    bool removeDocumentTabs(int docId);
    void removeAllDocumentTabs();
    // Whether an editor showing the document belongs to another window.
    bool isDocumentShownInAnotherWindow(int docId) const;
    // Moves or clones the document's tab of the (active) source view into
    // targetGroup (0 or 1), creating the sub view on demand. The editor is
    // recreated in the target view and shares the Scintilla document.
    bool moveDocumentToView(int docId, int targetGroup, bool clone);
    void moveDocumentToOtherView(int docId, bool clone = false);
    // Moves (clone: copies) the document's tab into a new window, which shows
    // it the way it was shown here. A move then removes the tab here and
    // closes this window when it has none left. With a position the window
    // opens there, otherwise the system places it.
    void moveDocumentToNewWindow(int docId, bool clone, std::optional<QPoint> position = std::nullopt);
    // A tab drag from this window was released outside every window of the
    // application (each of them takes drops of tabs): the tab becomes a
    // window of its own at the release point.
    void onTabDroppedNowhere(int docId, const QPoint &globalPos, bool clone);
    // A tab dragged out of a tab bar was dropped on one of this window's
    // views (targetGroup): from this window's other view, from the view it
    // came from (offering the split actions) or from another window.
    void onTabDropped(TabWidget *sourceTab, int docId, int targetGroup, bool clone);
    // The document's tab (editor) left this window for another one: drop it
    // and close this window when no tab is left.
    void releaseMovedTab(SciEdit *editor);
    // A drag of a tab of this window is running (see tabDragStarted() of
    // EditorArea): the window stays alive until it ends, whatever happens
    // to its tabs in between.
    void onTabDragStarted();
    void onTabDragEnded();
    // Opens (or activates) a file's tab in a specific view group.
    int openFileInView(const QString &filePath, int group, bool activate = true);
    QMenu *buildDocumentContextMenu(int docId, SciEdit *editor, QWidget *parent);
    void applySettingsToEditor(SciEdit *editor);
    void applySettingsToAllEditors();
    void applyAppFont();
    void updateWindowTitle();
    void updateStatusBar();
    void updateCursorStatusLabel(SciEdit *editor);
    void updateDocumentStatsLabel(SciEdit *editor);
    void updateActions();
    void updateEditActions();
    void showFindReplaceDialog(bool showReplace);
    bool findNextInCurrentEditor(bool forward, bool showErrorMessage);
    bool replaceOneInCurrentEditor(bool showErrorMessage);
    int replaceAllInCurrentEditor(bool showErrorMessage);
    void ensureSearchResultsDock();
    // Wires navigation and Find-in-Finder signals of a search results dock
    // (the main one and any volatile "Find in these search results" docks).
    void connectSearchResultsDock(SearchResultsDock *dock);
    // "Find in these search results": re-runs a search on the files listed in
    // the emitting dock (sender()) into a new volatile results dock.
    void findInSearchResults();
    void ensureFolderWorkspaceDock();
    void ensureDocumentMapDock();
    void ensureDocumentListDock();
    void ensureQuickSwitcher();
    void openFolderWorkspace();
    bool hasUnsavedOrTempDocuments() const;
    bool saveAllUnsavedOrTempDocuments();
    void saveSession();
    void clearSession();
    void openCurrentDocumentWithEncoding(const QString &codecName, bool withBom, const QString &displayName);
    void convertCurrentDocumentToEncoding(const QString &codecName, bool withBom, const QString &displayName);
    void showCharacterSelector();
    void exportAsRtf();
    void exportAsHtml();
    bool exportCurrentDocument(Exporter *exporter, const QString &nameFilter, const QString &defaultSuffix);
    void copyAsHtml();
    void copyAsRtf();
    void copyAsAllFormats();
    void copySelectionAs(bool includePlain, bool includeHtml, bool includeRtf);
    void loadSavedMacros();
    void saveSavedMacros();
    void updateSavedMacroActions();
    void toggleFavorite();
    void openManageFavoritesDialog();
    void rebuildFavoriteActions();
    void replugActionLists();
    void restoreRecentlyClosedFile();
    void updateBackupTimer();
    void toggleMenuBar(bool visible);

    SciEdit *createEditor(int docId);
    // Brings an editor created for an already-open document (a tab moved or
    // cloned into another view) to the state of its sibling editor: what
    // lives on the editor widget rather than on the shared document.
    void initEditorForExistingDocument(int docId, SciEdit *editor, SciEdit *source);
    int openFileInternal(const QString &filePath, bool activate = true, bool skipLexerApply = false);
    int newFileInternal(NewTabPlacement placement = NewTabPlacement::AppendToEnd, bool activate = true,
                        int group = -1);
    void recomputeDocumentModified(int docId);

    DocumentManager *m_documentManager;
    ApplicationController *m_controller;
    const bool m_sessionWindow;
    EditorArea *m_viewManager;
    SessionManager *m_sessionManager;
    StatusLabel *m_cursorPosStatusLabel;
    StatusLabel *m_docStatsStatusLabel;
    StatusLabel *m_indentStatusLabel;
    QLabel *m_eolStatusLabel;
    QLabel *m_encodingStatusLabel;
    StatusLabel *m_languageStatusLabel;
    StatusLabel *m_overTypeStatusLabel;
    QMetaObject::Connection m_cursorPosConnection;
    QMetaObject::Connection m_textChangedConnection;
    FindReplaceController *m_findReplaceController = nullptr;
    SearchResultsDock *m_searchResultsDock = nullptr;
    FolderWorkspaceDock *m_folderWorkspaceDock = nullptr;
    FolderWorkspaceManager *m_folderWorkspaceManager = nullptr;
    DocumentMap *m_documentMap = nullptr;
    DocumentListDock *m_documentListDock = nullptr;
    QuickSwitcher *m_quickSwitcher = nullptr;
    GoToDialog *m_goToDialog = nullptr;
    RunDialog *m_runDialog = nullptr;
    KRecentFilesAction *m_recentFilesAction = nullptr;
    KHamburgerMenu *m_hamburgerMenu = nullptr;

    FavoritesStore *m_favoritesStore = nullptr;
    KToolBarPopupAction *m_favoriteToggleAction = nullptr;
    QList<QAction *> m_favoriteEntryActions;
    QList<QAction *> m_openWithEncodingListActions;
    QList<QAction *> m_convertToEncodingListActions;

    FileChangeWatcher *m_fileChangeWatcher = nullptr;
    QTimer *m_backupTimer = nullptr;

    std::unique_ptr<Macro> m_currentMacro;
    std::vector<std::unique_ptr<Macro>> m_savedMacros;
    QList<QAction *> m_savedMacroActions;
    MacroRecorder *m_macroRecorder = nullptr;
    QDialog *m_charSelectDialog = nullptr;
    QStringList m_closedTabHistory;
    bool m_tabDragActive = false;
    bool m_closeAfterTabDrag = false;
};

// plainly for KConfigDialog
// void setupUi(QWidget *GeneralSettings)
template <typename T>
class SettingsPage : public QWidget
{
public:
    SettingsPage(QWidget *parent)
        : QWidget(parent)
    {
        ui.setupUi(this);
    }

protected:
    T ui;
};
