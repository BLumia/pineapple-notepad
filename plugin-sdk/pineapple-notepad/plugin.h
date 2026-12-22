// Pineapple Notepad plugin interface.
//
// A plugin is a Qt plugin (QPluginLoader) whose root object implements
// Pn::Plugin:
//
//     class MyPlugin : public QObject, public Pn::Plugin
//     {
//         Q_OBJECT
//         Q_PLUGIN_METADATA(IID PineappleNotepadPlugin_iid FILE "myplugin.json")
//         Q_INTERFACES(Pn::Plugin)
//     public:
//         bool initialize(Pn::Host *host) override;
//     };
//
// The JSON metadata file must contain:
//     "Id"               unique id, e.g. "csv"
//     "Name"             display name; "Name[sv]" etc. for translations
//     "Description"      one line; "Description[sv]" etc. for translations
//     "Version"          plugin version string
//     "ApiVersion"       Pn::kPluginApiVersion the plugin was built against
//     "EnabledByDefault" bool, optional (default true)
//
// Everything here is an abstract interface or plain data, so a plugin links
// only Qt and KF6, never the application's own code. Build plugins with the
// same Qt, KF6 and compiler as the application.

#pragma once

#include <ILexer.h>
#include <Scintilla.h>

#include <QByteArray>
#include <QColor>
#include <QJsonObject>
#include <QList>
#include <QLocale>
#include <QString>
#include <QtPlugin>

#include <functional>

class KXMLGUIClient;
class QWidget;

namespace Pn
{

// The language the user chose for the user interface. Plugins load their
// QTranslator with this, so they follow the same language as the application
// (including Settings > Configure Language, which sets LANGUAGE). Matches
// getLocale() in src/main.cpp.
inline QLocale uiLocale()
{
#ifndef Q_OS_LINUX
    const QStringList languages = qEnvironmentVariable("LANGUAGE").split(u':', Qt::SkipEmptyParts);
    if (!languages.isEmpty()) {
        return QLocale(languages.first());
    }
#endif
    return QLocale::system();
}

// Bumped whenever an interface below changes incompatibly. Plugins whose
// metadata names another version are not loaded.
inline constexpr int kPluginApiVersion = 1;

// One editor view. Valid only for the duration of the call that handed it to
// the plugin: do not store it.
class Editor
{
public:
    // Send a Scintilla message (SCI_*) to the editor; see Scintilla.h.
    virtual sptr_t send(unsigned int message, uptr_t wParam = 0, sptr_t lParam = 0) = 0;
    // The editor widget, e.g. as a dialog parent.
    virtual QWidget *widget() = 0;
    // Language id of the document ("cpp", "csv", ...), empty for plain text.
    virtual QString languageId() const = 0;

    // Convenience wrappers around send().
    sptr_t length() { return send(SCI_GETTEXTLENGTH); }
    bool isReadOnly() { return send(SCI_GETREADONLY) != 0; }
    QByteArray textRange(sptr_t start, sptr_t end)
    {
        if (end <= start) {
            return {};
        }
        QByteArray buffer(end - start + 1, '\0');
        Sci_TextRangeFull range { { start, end }, buffer.data() };
        send(SCI_GETTEXTRANGEFULL, 0, reinterpret_cast<sptr_t>(&range));
        buffer.chop(1);
        return buffer;
    }
    QByteArray text() { return textRange(0, length()); }
    QByteArray eolString()
    {
        switch (send(SCI_GETEOLMODE)) {
        case SC_EOL_CRLF: return QByteArrayLiteral("\r\n");
        case SC_EOL_CR: return QByteArrayLiteral("\r");
        default: return QByteArrayLiteral("\n");
        }
    }
    QByteArray lexerName()
    {
        const sptr_t len = send(SCI_GETLEXERLANGUAGE);
        QByteArray buffer(len + 1, '\0');
        send(SCI_GETLEXERLANGUAGE, 0, reinterpret_cast<sptr_t>(buffer.data()));
        buffer.truncate(len);
        return buffer;
    }
    QByteArray lexerProperty(const char *key)
    {
        const sptr_t len = send(SCI_GETPROPERTY, reinterpret_cast<uptr_t>(key));
        QByteArray buffer(len + 1, '\0');
        send(SCI_GETPROPERTY, reinterpret_cast<uptr_t>(key), reinterpret_cast<sptr_t>(buffer.data()));
        buffer.truncate(len);
        return buffer;
    }

protected:
    ~Editor() = default;
};

// A Scintilla lexer provided by a plugin.
struct LexerRegistration {
    // Name used in a language entry's "lexer" field.
    QString name;
    // Returns a new lexer instance; the editor takes ownership (Release()).
    std::function<Scintilla::ILexer5 *()> create;
    // Optional: background colour for a style, given the theme's editor
    // background. Return an invalid QColor to keep the theme default.
    std::function<QColor(int style, const QColor &editorBackground)> styleBackground;
    // Optional: styles the editor draws invisible and zero width, e.g. to hide
    // parts of the text without changing it.
    QList<int> hiddenStyles;
};

// What the application offers to plugins.
class Host
{
public:
    virtual int apiVersion() const = 0;
    // The main window, e.g. as a dialog parent.
    virtual QWidget *mainWindow() const = 0;
    // The editor with focus, or nullptr.
    virtual Editor *currentEditor() = 0;
    virtual void showStatusMessage(const QString &message, int timeoutMs = 0) = 0;
    virtual void registerLexer(const LexerRegistration &lexer) = 0;
    // Languages, in the schema of language-config.json's "languages" object:
    // { "<id>": { "displayName", "lexer", "extensions", "filenames",
    //             "styles": { "<styleId>": { "textStyle": "Normal", ... } } } }
    // They are added to the default Language menu.
    virtual void registerLanguages(const QJsonObject &languages) = 0;
    // A Scintilla indicator number (SCI_INDICSETSTYLE, SCI_INDICATORFILLRANGE,
    // ...) for this plugin's own use, distinct from the application's and
    // other plugins' indicators. Returns -1 when none is left.
    virtual int allocateIndicator() = 0;
    // Merge the client's actions and menus (KXMLGUI rc) into the main window.
    // The plugin keeps ownership and must delete the client in shutdown().
    virtual void addGuiClient(KXMLGUIClient *client) = 0;

protected:
    ~Host() = default;
};

class Plugin
{
public:
    virtual ~Plugin() = default;
    // Called once after loading, before any document is opened. Register
    // lexers, languages and GUI clients here. Return false to stay inactive.
    virtual bool initialize(Host *host) = 0;
    // Called when the current editor changes or its state may have changed
    // (read-only, language, selection...): update action states here.
    // editor is nullptr when no document is open.
    virtual void updateState(Editor *editor) { Q_UNUSED(editor) }
    // Called for the current editor after the caret, selection, text or
    // scroll position changed (Scintilla's SCN_UPDATEUI), and when another
    // editor becomes current. updated holds SC_UPDATE_* flags. Called often:
    // keep it fast. SC_UPDATE_CONTENT is also raised by style and indicator
    // changes, including a plugin's own: react to SC_UPDATE_SELECTION,
    // SC_UPDATE_TEXT and the scroll flags instead, or changing indicators
    // here would call this again endlessly.
    virtual void editorUpdated(Editor *editor, int updated) { Q_UNUSED(editor) Q_UNUSED(updated) }
    // Called before the application quits. Delete GUI clients here.
    virtual void shutdown() {}
};

} // namespace Pn

#define PineappleNotepadPlugin_iid "net.blumia.pineapple-notepad.Plugin/1"
Q_DECLARE_INTERFACE(Pn::Plugin, PineappleNotepadPlugin_iid)
