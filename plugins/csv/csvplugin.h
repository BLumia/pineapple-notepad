#pragma once

#include <pineapple-notepad/plugin.h>

#include <QObject>

#include <memory>

class QAction;
class QTranslator;

class CsvPlugin : public QObject, public Pn::Plugin
{
    Q_OBJECT
    Q_PLUGIN_METADATA(IID PineappleNotepadPlugin_iid FILE "csvplugin.json")
    Q_INTERFACES(Pn::Plugin)

public:
    CsvPlugin();
    ~CsvPlugin() override;

    bool initialize(Pn::Host *host) override;
    void updateState(Pn::Editor *editor) override;
    void editorUpdated(Pn::Editor *editor, int updated) override;
    void shutdown() override;

    // The language entry registered for CSV files (exposed for tests).
    static QJsonObject languages();
    static Pn::LexerRegistration lexer();

private:
    void quickSort(bool descending);
    void showSortDialog();
    void selectColumn(bool skipHeader);
    void showColumnsDialog();
    void showDelimiterDialog();

    Pn::Host *m_host = nullptr;
    std::unique_ptr<KXMLGUIClient> m_gui;
    std::unique_ptr<QTranslator> m_translator;
    QList<QAction *> m_editActions;   // need a writable document
    QList<QAction *> m_viewActions;   // need any document
    QAction *m_showColumnsAction = nullptr;
    QAction *m_showAllColumnsAction = nullptr;
    QAction *m_setDelimiterAction = nullptr;
    QAction *m_outlineAction = nullptr;
    std::unique_ptr<class CsvColumnOutline> m_outline;
    std::unique_ptr<class CsvColumnAligner> m_aligner;
    QAction *m_alignAction = nullptr;
    int m_alignWidthLimit = 40;

    void updateAlignment(Pn::Editor *editor, bool textChanged = false);
    void chooseAlignWidthLimit();
};
