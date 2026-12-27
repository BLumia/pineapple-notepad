#include "csvplugin.h"
#include "csvcolumnaligner.h"
#include "csvcolumnoutline.h"
#include "csveditor.h"
#include "csvlexer.h"
#include "csvcolumnsdialog.h"
#include "csvdelimiterdialog.h"
#include "csvsortdialog.h"

#include <KActionCollection>
#include <KConfigGroup>
#include <KSharedConfig>
#include <KXMLGUIClient>

#include <QAction>
#include <QCoreApplication>
#include <QIcon>
#include <QInputDialog>
#include <QJsonArray>
#include <QTranslator>

using namespace Qt::StringLiterals;

namespace {
class CsvGuiClient : public KXMLGUIClient
{
public:
    explicit CsvGuiClient(const QString &displayName)
    {
        setComponentName(u"pineapple-notepad"_s, displayName);
    }
    void loadXml() { setXMLFile(u":/pineapple-notepad-csv/csvpluginui.rc"_s); }
};
}

CsvPlugin::CsvPlugin() = default;
CsvPlugin::~CsvPlugin() = default;

QJsonObject CsvPlugin::languages()
{
    QJsonObject styles;
    styles.insert(QString::number(CsvLexer::kDelimiterStyle), QJsonObject{ { u"textStyle"_s, u"Operator"_s } });
    for (int i = 0; i < CsvLexer::kColumnStyleCount; ++i) {
        styles.insert(QString::number(CsvLexer::kFirstColumnStyle + i), QJsonObject{ { u"textStyle"_s, u"Normal"_s } });
    }
    styles.insert(QString::number(CsvLexer::kHiddenStyle), QJsonObject{ { u"textStyle"_s, u"Normal"_s } });
    styles.insert(QString::number(CsvLexer::kDelimiterLeadStyle), QJsonObject{ { u"textStyle"_s, u"Operator"_s } });
    return QJsonObject{
        { u"csv"_s, QJsonObject{
            { u"displayName"_s, u"CSV"_s },
            { u"lexer"_s, QString::fromLatin1(CsvLexer::kLexerName) },
            { u"extensions"_s, QJsonArray{ u"csv"_s, u"tsv"_s, u"psv"_s } },
            { u"styles"_s, styles },
        } },
    };
}

Pn::LexerRegistration CsvPlugin::lexer()
{
    Pn::LexerRegistration reg;
    reg.name = QString::fromLatin1(CsvLexer::kLexerName);
    reg.create = []() { return createCsvLexer(); };
    reg.styleBackground = [](int style, const QColor &editorBackground) -> QColor {
        const int column = style - CsvLexer::kFirstColumnStyle;
        if (column < 0 || column >= CsvLexer::kColumnStyleCount) {
            return {};
        }
        return CsvLexer::columnBackground(column, editorBackground);
    };
    reg.hiddenStyles = { CsvLexer::kHiddenStyle };
    return reg;
}

bool CsvPlugin::initialize(Pn::Host *host)
{
    m_host = host;

    // Before any tr() call below.
    auto translator = std::make_unique<QTranslator>();
    if (translator->load(Pn::uiLocale(), u"pn-csv"_s, u"_"_s, u":/pn-csv/i18n"_s)) {
        QCoreApplication::installTranslator(translator.get());
        m_translator = std::move(translator);
    }

    host->registerLexer(lexer());
    host->registerLanguages(languages());

    auto gui = std::make_unique<CsvGuiClient>(tr("CSV Tools"));
    CsvGuiClient *client = gui.get();
    m_gui = std::move(gui);
    KActionCollection *ac = m_gui->actionCollection();

    QAction *sortAsc = ac->addAction(u"csv_sort_column_asc"_s);
    sortAsc->setText(tr("Sort Ascending by Current Column"));
    sortAsc->setIcon(QIcon::fromTheme(u"view-sort-ascending"_s));
    connect(sortAsc, &QAction::triggered, this, [this]() { quickSort(false); });

    QAction *sortDesc = ac->addAction(u"csv_sort_column_desc"_s);
    sortDesc->setText(tr("Sort Descending by Current Column"));
    sortDesc->setIcon(QIcon::fromTheme(u"view-sort-descending"_s));
    connect(sortDesc, &QAction::triggered, this, [this]() { quickSort(true); });

    QAction *sortDialog = ac->addAction(u"csv_sort_column_dialog"_s);
    sortDialog->setText(tr("Sort by Column..."));
    sortDialog->setIcon(QIcon::fromTheme(u"view-sort"_s));
    connect(sortDialog, &QAction::triggered, this, &CsvPlugin::showSortDialog);

    QAction *select = ac->addAction(u"csv_select_column"_s);
    select->setText(tr("Select Current Column"));
    select->setIcon(QIcon::fromTheme(u"edit-select-all"_s));
    connect(select, &QAction::triggered, this, [this]() { selectColumn(false); });

    QAction *selectNoHeader = ac->addAction(u"csv_select_column_no_header"_s);
    selectNoHeader->setText(tr("Select Current Column (Without Header)"));
    connect(selectNoHeader, &QAction::triggered, this, [this]() { selectColumn(true); });

    QAction *showColumns = ac->addAction(u"csv_show_columns"_s);
    showColumns->setText(tr("Show Columns..."));
    showColumns->setIcon(QIcon::fromTheme(u"view-file-columns"_s));
    connect(showColumns, &QAction::triggered, this, &CsvPlugin::showColumnsDialog);

    QAction *showAllColumns = ac->addAction(u"csv_show_all_columns"_s);
    showAllColumns->setText(tr("Show All Columns"));
    connect(showAllColumns, &QAction::triggered, this, [this]() {
        if (Pn::Editor *e = m_host ? m_host->currentEditor() : nullptr) {
            CsvEditor::setHiddenColumns(e, {});
            updateState(e);
            m_host->showStatusMessage(tr("All columns shown."), 4000);
        }
    });

    // Outline the sides of the caret's column.
    m_outline = std::make_unique<CsvColumnOutline>();
    m_outlineAction = ac->addAction(u"csv_outline_column"_s);
    m_outlineAction->setText(tr("Outline Current Column"));
    m_outlineAction->setCheckable(true);
    m_outlineAction->setChecked(KSharedConfig::openConfig()->group(u"CsvPlugin"_s).readEntry("OutlineCurrentColumn", true));
    connect(m_outlineAction, &QAction::toggled, this, [this](bool on) {
        KConfigGroup group = KSharedConfig::openConfig()->group(u"CsvPlugin"_s);
        group.writeEntry("OutlineCurrentColumn", on); // saved on quit
        if (m_outline && m_host) {
            m_outline->update(m_host->currentEditor(), on, true);
        }
    });

    // Line up columns on screen (the text is unchanged).
    m_aligner = std::make_unique<CsvColumnAligner>();
    const KConfigGroup settings = KSharedConfig::openConfig()->group(u"CsvPlugin"_s);
    m_alignWidthLimit = qBound(1, settings.readEntry("AlignWidthLimit", 40), 1000);
    m_alignAction = ac->addAction(u"csv_align_columns"_s);
    m_alignAction->setText(tr("Align Columns"));
    m_alignAction->setIcon(QIcon::fromTheme(u"format-justify-left"_s));
    m_alignAction->setCheckable(true);
    m_alignAction->setChecked(settings.readEntry("AlignColumns", false));
    connect(m_alignAction, &QAction::toggled, this, [this](bool on) {
        KSharedConfig::openConfig()->group(u"CsvPlugin"_s).writeEntry("AlignColumns", on); // saved on quit
        if (m_host) {
            updateAlignment(m_host->currentEditor());
            if (m_outline) {
                m_outline->update(m_host->currentEditor(), m_outlineAction && m_outlineAction->isChecked(), true);
            }
        }
    });

    QAction *alignLimit = ac->addAction(u"csv_align_width_limit"_s);
    alignLimit->setText(tr("Column Width Limit..."));
    connect(alignLimit, &QAction::triggered, this, &CsvPlugin::chooseAlignWidthLimit);

    m_setDelimiterAction = ac->addAction(u"csv_set_delimiter"_s);
    m_setDelimiterAction->setText(tr("Set Delimiter..."));
    connect(m_setDelimiterAction, &QAction::triggered, this, &CsvPlugin::showDelimiterDialog);

    m_editActions = { sortAsc, sortDesc, sortDialog };
    m_viewActions = { select, selectNoHeader };
    m_showColumnsAction = showColumns;
    m_showAllColumnsAction = showAllColumns;

    client->loadXml();
    host->addGuiClient(m_gui.get());
    return true;
}

void CsvPlugin::updateState(Pn::Editor *editor)
{
    const bool writable = editor && !editor->isReadOnly();
    for (QAction *a : std::as_const(m_editActions)) {
        a->setEnabled(writable);
    }
    for (QAction *a : std::as_const(m_viewActions)) {
        a->setEnabled(editor != nullptr);
    }
    // Hiding columns needs the CSV lexer (Language > CSV).
    const bool csv = editor && CsvEditor::isCsvLexer(editor);
    if (m_showColumnsAction) {
        m_showColumnsAction->setEnabled(csv);
    }
    if (m_setDelimiterAction) {
        m_setDelimiterAction->setEnabled(csv);
    }
    if (m_showAllColumnsAction) {
        m_showAllColumnsAction->setEnabled(csv && !CsvEditor::hiddenColumns(editor).isEmpty());
    }
    updateAlignment(editor);
    if (m_outline && editor) {
        m_outline->update(editor, m_outlineAction && m_outlineAction->isChecked(), true);
    }
}

void CsvPlugin::showDelimiterDialog()
{
    Pn::Editor *e = m_host ? m_host->currentEditor() : nullptr;
    if (!e || !CsvEditor::isCsvLexer(e)) {
        return;
    }
    const QByteArray forced = CsvEditor::forcedDelimiter(e);
    CsvEditor::setForcedDelimiter(e, {});
    const QByteArray detected = CsvEditor::delimiter(e);
    CsvEditor::setForcedDelimiter(e, forced);

    CsvDelimiterDialog dialog(forced, detected, m_host->mainWindow());
    if (dialog.exec() != QDialog::Accepted) {
        return;
    }
    Pn::Editor *current = m_host->currentEditor();
    if (!current || !CsvEditor::isCsvLexer(current)) {
        return;
    }
    const QByteArray chosen = dialog.delimiter();
    // Column indices change with the delimiter: hidden columns no longer apply.
    if (chosen != CsvEditor::forcedDelimiter(current)) {
        CsvEditor::setHiddenColumns(current, {});
    }
    CsvEditor::setForcedDelimiter(current, chosen);
    updateState(current);
    m_host->showStatusMessage(chosen.isEmpty()
        ? tr("Delimiter: detected (%1).").arg(CsvDelimiterDialog::describe(CsvEditor::delimiter(current)))
        : tr("Delimiter: %1.").arg(CsvDelimiterDialog::describe(chosen)), 4000);
}

void CsvPlugin::showColumnsDialog()
{
    Pn::Editor *e = m_host ? m_host->currentEditor() : nullptr;
    if (!e || !CsvEditor::isCsvLexer(e)) {
        return;
    }
    const int count = CsvEditor::columnCount(e);
    // The first row labels the columns: header names, or sample values.
    CsvColumnsDialog dialog(CsvEditor::firstRecordValues(e), count, CsvEditor::hiddenColumns(e),
                            m_host->mainWindow());
    if (dialog.exec() != QDialog::Accepted) {
        return;
    }
    Pn::Editor *current = m_host->currentEditor();
    if (!current || !CsvEditor::isCsvLexer(current)) {
        return;
    }
    const QList<int> hidden = dialog.hiddenColumns();
    CsvEditor::setHiddenColumns(current, hidden);
    updateState(current);
    m_host->showStatusMessage(hidden.isEmpty()
        ? tr("All columns shown.")
        : tr("Showing %1 of %2 columns.").arg(count - hidden.size()).arg(count), 4000);
}

void CsvPlugin::editorUpdated(Pn::Editor *editor, int updated)
{
    if (!(updated & (SC_UPDATE_SELECTION | SC_UPDATE_TEXT | SC_UPDATE_V_SCROLL | SC_UPDATE_H_SCROLL))) {
        return;
    }
    updateAlignment(editor, updated & SC_UPDATE_TEXT);
    if (m_outline) {
        m_outline->update(editor, m_outlineAction && m_outlineAction->isChecked(), updated & SC_UPDATE_TEXT);
    }
}

void CsvPlugin::updateAlignment(Pn::Editor *editor, bool textChanged)
{
    if (m_aligner && editor) {
        m_aligner->update(editor, m_alignAction && m_alignAction->isChecked(), m_alignWidthLimit, textChanged);
    }
}

void CsvPlugin::chooseAlignWidthLimit()
{
    bool ok = false;
    const int limit = QInputDialog::getInt(m_host ? m_host->mainWindow() : nullptr, tr("Column Width Limit"),
                                           tr("When aligning, make columns at most this many characters wide.\n"
                                              "Longer cells push the rest of their row to the right."),
                                           m_alignWidthLimit, 1, 1000, 1, &ok);
    if (!ok) {
        return;
    }
    m_alignWidthLimit = limit;
    KSharedConfig::openConfig()->group(u"CsvPlugin"_s).writeEntry("AlignWidthLimit", limit); // saved on quit
    if (m_host) {
        updateAlignment(m_host->currentEditor());
    }
}

void CsvPlugin::shutdown()
{
    m_outline.reset();
    m_outlineAction = nullptr;
    m_aligner.reset();
    m_alignAction = nullptr;
    m_editActions.clear();
    m_viewActions.clear();
    m_showColumnsAction = nullptr;
    m_showAllColumnsAction = nullptr;
    m_setDelimiterAction = nullptr;
    m_gui.reset();
    if (m_translator) {
        QCoreApplication::removeTranslator(m_translator.get());
        m_translator.reset();
    }
    m_host = nullptr;
}

void CsvPlugin::quickSort(bool descending)
{
    Pn::Editor *e = m_host ? m_host->currentEditor() : nullptr;
    if (!e) {
        return;
    }
    const int column = CsvEditor::currentColumn(e);
    if (column < 0) {
        return;
    }
    Csv::SortOptions options;
    options.column = column;
    options.descending = descending;
    options.hasHeader = !CsvEditor::sortsSelection(e) && CsvEditor::guessHasHeader(e);
    if (CsvEditor::sortByColumn(e, options)) {
        m_host->showStatusMessage(options.hasHeader
            ? tr("Sorted by column %1 (header row kept on top).").arg(column + 1)
            : tr("Sorted by column %1.").arg(column + 1), 4000);
    }
}

void CsvPlugin::showSortDialog()
{
    Pn::Editor *e = m_host ? m_host->currentEditor() : nullptr;
    if (!e) {
        return;
    }
    CsvSortDialog dialog(CsvEditor::firstRecordValues(e), CsvEditor::columnCount(e),
                         CsvEditor::currentColumn(e), CsvEditor::guessHasHeader(e),
                         CsvEditor::sortsSelection(e), m_host->mainWindow());
    if (dialog.exec() == QDialog::Accepted) {
        // The editor may have changed while the dialog was open.
        if (Pn::Editor *current = m_host->currentEditor()) {
            CsvEditor::sortByColumn(current, dialog.options());
        }
    }
}

void CsvPlugin::selectColumn(bool skipHeader)
{
    Pn::Editor *e = m_host ? m_host->currentEditor() : nullptr;
    if (!e) {
        return;
    }
    const int n = CsvEditor::selectColumn(e, CsvEditor::currentColumn(e), skipHeader);
    m_host->showStatusMessage(tr("%n cell(s) selected.", nullptr, n), 4000);
}
