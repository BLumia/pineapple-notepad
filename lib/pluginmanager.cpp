#include "pluginmanager.h"
#include "apppaths.h"
#include "languageconfigstore.h"
#include "lexerregistry.h"
#include "plugineditor.h"
#include "sciedit.h"

#include <QCoreApplication>
#include <QDir>
#include <QJsonObject>
#include <QLibrary>
#include <QLoggingCategory>
#include <QPluginLoader>
#include <QSet>

Q_LOGGING_CATEGORY(lcPlugins, "pnotepad.plugins")

using namespace Qt::StringLiterals;

namespace {
// Metadata value in the user's language: "Key[sv_SE]", then "Key[sv]", then
// "Key" (the KDE plugin metadata convention).
QString localizedValue(const QJsonObject &data, const QString &key, const QString &fallback = QString())
{
    for (QString lang : Pn::uiLocale().uiLanguages()) {
        lang.replace(u'-', u'_');
        for (const QString &candidate : { lang, lang.section(u'_', 0, 0) }) {
            const QJsonValue v = data.value(key + u'[' + candidate + u']');
            if (v.isString() && !v.toString().isEmpty()) {
                return v.toString();
            }
        }
    }
    return data.value(key).toString(fallback);
}
}

PluginManager::PluginManager(QObject *parent)
    : QObject(parent)
{
}

PluginManager::~PluginManager()
{
    shutdown();
}

QString PluginManager::userPluginPath()
{
    return AppPaths::appDataPath().filePath(u"plugins"_s);
}

QStringList PluginManager::searchPaths()
{
    QStringList paths;
    const QString env = qEnvironmentVariable("PINEAPPLE_NOTEPAD_PLUGIN_PATH");
    for (const QString &p : env.split(QDir::listSeparator(), Qt::SkipEmptyParts)) {
        paths.append(p);
    }
    paths.append(userPluginPath());
    const QDir appDir(QCoreApplication::applicationDirPath());
    paths.append(appDir.filePath(u"pnplugins"_s)); // build tree, Windows, macOS
#ifdef PN_PLUGIN_RELATIVE_DIR
    paths.append(QDir::cleanPath(appDir.filePath(QStringLiteral(PN_PLUGIN_RELATIVE_DIR))));
#endif
    paths.removeDuplicates();
    return paths;
}

bool PluginManager::isEnabled(const PluginInfo &info, const QStringList &enabledIds,
                              const QStringList &disabledIds)
{
    if (disabledIds.contains(info.id)) {
        return false;
    }
    return info.enabledByDefault || enabledIds.contains(info.id);
}

void PluginManager::loadPlugins(const QStringList &enabledIds, const QStringList &disabledIds,
                                const QStringList &paths)
{
    QSet<QString> seenIds;
    const QString userPath = QDir::cleanPath(userPluginPath());

    for (const QString &path : paths) {
        const QDir dir(path);
        if (!dir.exists()) {
            continue;
        }
        const bool isUserDir = QDir::cleanPath(dir.absolutePath()) == userPath;
        const QStringList files = dir.entryList(QDir::Files, QDir::Name);
        for (const QString &fileName : files) {
            const QString filePath = dir.absoluteFilePath(fileName);
            if (!QLibrary::isLibrary(filePath)) {
                continue;
            }

            auto *loader = new QPluginLoader(filePath, this);
            const QJsonObject meta = loader->metaData();
            if (meta.value(u"IID"_s).toString() != QLatin1StringView(PineappleNotepadPlugin_iid)) {
                delete loader;
                continue;
            }
            const QJsonObject data = meta.value(u"MetaData"_s).toObject();

            PluginInfo info;
            info.id = data.value(u"Id"_s).toString();
            info.name = localizedValue(data, u"Name"_s, info.id);
            info.description = localizedValue(data, u"Description"_s);
            info.version = data.value(u"Version"_s).toString();
            info.apiVersion = data.value(u"ApiVersion"_s).toInt();
            info.enabledByDefault = data.value(u"EnabledByDefault"_s).toBool(true);
            info.filePath = filePath;
            info.userPlugin = isUserDir;

            if (info.id.isEmpty()) {
                qCWarning(lcPlugins) << "Plugin without an Id ignored:" << filePath;
                delete loader;
                continue;
            }
            if (seenIds.contains(info.id)) {
                qCInfo(lcPlugins) << "Plugin" << info.id << "already found, skipping" << filePath;
                delete loader;
                continue;
            }
            seenIds.insert(info.id);

            if (!isEnabled(info, enabledIds, disabledIds)) {
                m_infos.append(info);
                delete loader;
                continue;
            }
            if (info.apiVersion != Pn::kPluginApiVersion) {
                info.error = tr("Built for plugin API %1, this version needs %2.")
                                 .arg(info.apiVersion).arg(Pn::kPluginApiVersion);
                qCWarning(lcPlugins) << info.id << info.error;
                m_infos.append(info);
                delete loader;
                continue;
            }

            QObject *instance = loader->instance();
            auto *plugin = qobject_cast<Pn::Plugin *>(instance);
            if (!plugin) {
                info.error = instance ? tr("Not a Pineapple Notepad plugin.") : loader->errorString();
                qCWarning(lcPlugins) << "Failed to load" << filePath << info.error;
                m_infos.append(info);
                loader->unload();
                delete loader;
                continue;
            }
            if (!plugin->initialize(this)) {
                info.error = tr("The plugin failed to start.");
                qCWarning(lcPlugins) << info.id << info.error;
                m_infos.append(info);
                continue; // keep it loaded: it may have registered things
            }

            info.loaded = true;
            qCInfo(lcPlugins) << "Loaded plugin" << info.id << info.version << "from" << filePath;
            m_infos.append(info);
            m_plugins.append(plugin);
            m_loaders.append(loader);
        }
    }
}

void PluginManager::updateState()
{
    Pn::Editor *editor = currentEditor();
    for (Pn::Plugin *plugin : std::as_const(m_plugins)) {
        plugin->updateState(editor);
    }
}

void PluginManager::editorUpdated(SciEdit *editor, int updated)
{
    if (!editor || m_shutDown) {
        return;
    }
    Pn::Editor *pluginEditor = editor->pluginEditor();
    for (Pn::Plugin *plugin : std::as_const(m_plugins)) {
        plugin->editorUpdated(pluginEditor, updated);
    }
}

int PluginManager::allocateIndicator()
{
    if (m_nextIndicator > kLastPluginIndicator) {
        return -1;
    }
    return m_nextIndicator++;
}

void PluginManager::shutdown()
{
    if (m_shutDown) {
        return;
    }
    m_shutDown = true;
    for (Pn::Plugin *plugin : std::as_const(m_plugins)) {
        plugin->shutdown();
    }
    m_guiClients.clear();
    // Libraries stay loaded: lexer instances may still be alive in editors.
}

int PluginManager::apiVersion() const
{
    return Pn::kPluginApiVersion;
}

QWidget *PluginManager::mainWindow() const
{
    return m_mainWindow;
}

Pn::Editor *PluginManager::currentEditor()
{
    SciEdit *editor = m_currentEditor ? m_currentEditor() : nullptr;
    return editor ? editor->pluginEditor() : nullptr;
}

void PluginManager::showStatusMessage(const QString &message, int timeoutMs)
{
    if (m_statusHandler) {
        m_statusHandler(message, timeoutMs);
    }
}

void PluginManager::registerLexer(const Pn::LexerRegistration &lexer)
{
    LexerRegistry::registerLexer(lexer);
}

void PluginManager::registerLanguages(const QJsonObject &languages)
{
    LanguageConfigStore::registerPluginLanguages(languages);
}

void PluginManager::addGuiClient(KXMLGUIClient *client)
{
    if (client && !m_guiClients.contains(client)) {
        m_guiClients.append(client);
    }
}
