#include "applicationcontroller.h"

#include "mainwindow.h"

ApplicationController::ApplicationController(DocumentManager *documentManager, QObject *parent)
    : QObject(parent)
    , m_documentManager(documentManager)
{
}

MainWindow *ApplicationController::createSessionWindow()
{
    if (m_sessionWindow) {
        return m_sessionWindow;
    }

    MainWindow *window = new MainWindow(m_documentManager, this, /*sessionWindow=*/true);
    m_sessionWindow = window;
    trackWindow(window);

    if (!window->restorePreviousSession()) {
        window->newFile();
    }
    return window;
}

MainWindow *ApplicationController::createWindow()
{
    MainWindow *window = new MainWindow(m_documentManager, this);
    trackWindow(window);
    return window;
}

bool ApplicationController::isLastWindow(const MainWindow *window) const
{
    for (const QPointer<MainWindow> &other : m_windows) {
        if (other && other.data() != window) {
            return false;
        }
    }
    return true;
}

MainWindow *ApplicationController::activeWindow() const
{
    if (m_activeWindow) {
        return m_activeWindow;
    }
    for (const QPointer<MainWindow> &window : m_windows) {
        if (window) {
            return window;
        }
    }
    return nullptr;
}

MainWindow *ApplicationController::openFilesInActiveWindow(const QStringList &paths)
{
    if (MainWindow *window = activeWindow()) {
        window->openFiles(paths);
        return window;
    }
    return nullptr;
}

void ApplicationController::trackWindow(MainWindow *window)
{
    m_windows.append(window);

    connect(window, &MainWindow::windowActivated, this, [this, window]() {
        m_activeWindow = window;
    });
    connect(window, &QObject::destroyed, this, [this]() {
        m_windows.removeIf([](const QPointer<MainWindow> &w) { return w.isNull(); });
    });
}
