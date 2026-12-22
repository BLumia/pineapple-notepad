// Finds, loads and hosts plugins (see plugin-sdk/pineapple-notepad/plugin.h).

#pragma once

#include <pineapple-notepad/plugin.h>

#include <QList>
#include <QObject>
#include <QStringList>

#include <functional>

class QPluginLoader;
class SciEdit;

class PluginManager : public QObject, public Pn::Host
{
    Q_OBJECT
public:
    struct PluginInfo {
        QString id;
        QString name;
        QString description;
        QString version;
        QString filePath;
        int apiVersion = 0;
        bool enabledByDefault = true;
        bool userPlugin = false; // from the per-user plugin folder
        bool loaded = false;
        QString error;           // why it is not loaded, if it should be
    };

    explicit PluginManager(QObject *parent = nullptr);
    ~PluginManager() override;

    // Folders searched, highest priority first: $PINEAPPLE_NOTEPAD_PLUGIN_PATH
    // entries, the per-user folder, then the application's own folders. A
    // plugin id found in more than one folder is taken from the first.
    static QStringList searchPaths();
    static QString userPluginPath();

    // Whether a plugin is on, given the user's explicit choices.
    static bool isEnabled(const PluginInfo &info, const QStringList &enabledIds,
                          const QStringList &disabledIds);

    // Scan searchPaths() (or the given folders) and load every enabled
    // plugin. Call once, before documents are opened.
    void loadPlugins(const QStringList &enabledIds, const QStringList &disabledIds,
                     const QStringList &paths = searchPaths());

    // Every plugin found, loaded or not.
    QList<PluginInfo> plugins() const { return m_infos; }
    QList<KXMLGUIClient *> guiClients() const { return m_guiClients; }

    void setMainWindow(QWidget *window) { m_mainWindow = window; }
    void setCurrentEditorProvider(std::function<SciEdit *()> provider) { m_currentEditor = std::move(provider); }
    void setStatusMessageHandler(std::function<void(const QString &, int)> handler) { m_statusHandler = std::move(handler); }

    // Forward the current editor state to every loaded plugin.
    void updateState();
    // Forward an editor update (SC_UPDATE_* flags) to every loaded plugin.
    void editorUpdated(SciEdit *editor, int updated);

    // Indicators handed out by allocateIndicator().
    static constexpr int kFirstPluginIndicator = 12;
    static constexpr int kLastPluginIndicator = 19;

    // Let every plugin release its resources. Called by the destructor too.
    void shutdown();

    // Pn::Host
    int apiVersion() const override;
    QWidget *mainWindow() const override;
    Pn::Editor *currentEditor() override;
    void showStatusMessage(const QString &message, int timeoutMs = 0) override;
    void registerLexer(const Pn::LexerRegistration &lexer) override;
    void registerLanguages(const QJsonObject &languages) override;
    int allocateIndicator() override;
    void addGuiClient(KXMLGUIClient *client) override;

private:
    QList<PluginInfo> m_infos;
    QList<Pn::Plugin *> m_plugins;
    QList<QPluginLoader *> m_loaders;
    QList<KXMLGUIClient *> m_guiClients;
    QWidget *m_mainWindow = nullptr;
    std::function<SciEdit *()> m_currentEditor;
    std::function<void(const QString &, int)> m_statusHandler;
    bool m_shutDown = false;
    int m_nextIndicator = kFirstPluginIndicator;
};
