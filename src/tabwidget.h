#pragma once

#include <QTabWidget>
#include <QVector>
#include <QStringList>

#include "editorviewmanager.h"

class SciEdit;
class DocumentManager;

class TabWidget : public QTabWidget, public EditorViewManager
{
    Q_OBJECT

public:
    explicit TabWidget(DocumentManager *documentManager, QWidget *parent = nullptr);
    ~TabWidget();

    // EditorViewManager interface
    SciEdit *currentEditor() const override;
    int currentDocumentId() const override;
    int docIdForEditor(SciEdit *editor) const override;
    SciEdit *editorForDocId(int docId) const override;
    QVector<SciEdit *> editorsForDocId(int docId) const override;
    int count() const override;
    QVector<SciEdit *> editors() const override;
    QVector<int> documentIds() const override;
    QWidget *viewWidget() const override;

    void addEditor(int docId, SciEdit *editor, bool activate = true, NewTabPlacement placement = NewTabPlacement::AppendToEnd) override;
    void removeEditor(SciEdit *editor) override;
    void removeAllEditorsForDoc(int docId) override;
    void switchToEditor(SciEdit *editor) override;
    void refreshEditor(SciEdit *editor) override;
    QVector<SciEdit *> editorsInSameTabGroup(SciEdit *editor) const override;

    void activateNextTab() override;
    void activatePreviousTab() override;
    void activateTabAtIndex(int index) override;

    int tabGroupCount() const override;
    QVector<int> documentIdsInGroup(int group) const override;
    int activeIndexInGroup(int group) const override;
    SciEdit *currentEditorInGroup(int group) const override;
    SciEdit *editorInGroup(int group, int docId) const override;
    int groupOfEditor(SciEdit *editor) const override;

    // Tab-specific (for SessionManager)
    SciEdit *editorAt(int index) const;
    int documentIdAt(int index) const;
    int findTabByDocumentId(int docId) const;

    void updateTabTitle(int tabIndex);

    // MIME format carried by a tab dragged with QDrag (the document id, as
    // bytes): what the drop targets recognize a tab drag by.
    static QString tabDragMimeType();

signals:
    void currentEditorChanged(SciEdit *editor);
    void filesDropped(const QStringList &paths);
    void editorCloseRequested(SciEdit *editor, int docId);
    void contextMenuRequested(SciEdit *editor, int docId);
    void newDocumentRequested();
    void bookmarkMarginContextMenuRequested(SciEdit *editor, const QPoint &globalPos);
    // A drag of a tab of this tab bar is running: tabDragStarted() right
    // before QDrag::exec(), tabDragEnded() once it has returned. On macOS
    // and X11 exec() keeps delivering events, so in between nothing may
    // destroy this window (the drag code is on the stack, and the QDrag is
    // a child of this widget).
    void tabDragStarted();
    void tabDragEnded();
    // A tab drag ended with no widget of the application taking the drop,
    // neither on a view nor elsewhere in a window, and not cancelled: the
    // cursor was at globalPos and clone says whether Ctrl was held, as for a
    // drop on a view. Whether the tab becomes a window of its own is for
    // the owner of the windows to decide.
    void tabDroppedNowhere(int docId, const QPoint &globalPos, bool clone);

private slots:
    void onCurrentChanged(int index);
    void onDocumentModified(int docId, bool modified);
    void onDocumentTitleChanged(int docId, const QString &title);
    void onQuickOpenTriggered();

private:
    DocumentManager *m_documentManager;
    QHash<int, SciEdit*> m_editors;
    // The editor of the tab under the current press; identified by object
    // (not by tab index) because QTabBar's built-in reorder may shuffle the
    // indices while the tab is being dragged out.
    SciEdit *m_dragPressedEditor = nullptr;

    int removeTabAt(int index);
    // Starts a QDrag for the pressed tab once the cursor has left the tab
    // bar with it; returns when the drag has ended.
    void startTabDrag(QMouseEvent *trigger);

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;
};
