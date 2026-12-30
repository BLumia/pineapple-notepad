#pragma once

#include <QList>
#include <QObject>
#include <QPointer>
#include <QStringList>

class DocumentManager;
class MainWindow;

/*
 * Knows the windows of the application and which one the user works in.
 *
 * For now there is only one window: the one created at startup, which is
 * also the one taking part in the session.
 */
class ApplicationController : public QObject
{
    Q_OBJECT

public:
    explicit ApplicationController(DocumentManager *documentManager, QObject *parent = nullptr);

    // Creates the window the application starts with and restores the
    // session into it (a new document when there is none). Only this window
    // takes part in the session; windows opened later do not.
    MainWindow *createSessionWindow();

    // The window that was activated last, or any of them when none has been
    // activated yet (the application may not have the focus at startup).
    // Nullptr once all windows are gone.
    MainWindow *activeWindow() const;

    // Opens the files in the active window. Returns that window, or nullptr
    // when there is none left.
    MainWindow *openFilesInActiveWindow(const QStringList &paths);

    // Whether window is the only one left.
    bool isLastWindow(const MainWindow *window) const;

private:
    void trackWindow(MainWindow *window);

    DocumentManager *m_documentManager;
    // Guarded: a window can be closed (and with it destroyed) at any time.
    QList<QPointer<MainWindow>> m_windows;
    QPointer<MainWindow> m_activeWindow;
    QPointer<MainWindow> m_sessionWindow;
};
