#include "csveditor.h"
#include "csvlexer.h"

#include <pineapple-notepad/plugin.h>

#include <algorithm>

namespace CsvEditor
{

namespace {

constexpr int kColumnSampleRecords = 50;

sptr_t currentPos(Pn::Editor *e) { return e->send(SCI_GETCURRENTPOS); }
sptr_t selectionStart(Pn::Editor *e) { return e->send(SCI_GETSELECTIONSTART); }
sptr_t selectionEnd(Pn::Editor *e) { return e->send(SCI_GETSELECTIONEND); }
sptr_t lineFromPosition(Pn::Editor *e, sptr_t pos) { return e->send(SCI_LINEFROMPOSITION, pos); }
sptr_t positionFromLine(Pn::Editor *e, sptr_t line) { return e->send(SCI_POSITIONFROMLINE, line); }

} // namespace

QByteArray forcedDelimiter(Pn::Editor *editor)
{
    return isCsvLexer(editor) ? Csv::delimiterFromProperty(editor->lexerProperty(CsvLexer::kDelimiterProperty))
                              : QByteArray();
}

void setForcedDelimiter(Pn::Editor *editor, const QByteArray &delimiter)
{
    if (!isCsvLexer(editor)) {
        return;
    }
    const QByteArray value = Csv::delimiterToProperty(delimiter);
    editor->send(SCI_SETPROPERTY, reinterpret_cast<uptr_t>(CsvLexer::kDelimiterProperty),
                 reinterpret_cast<sptr_t>(value.constData()));
    editor->send(SCI_COLOURISE, 0, -1);
}

QByteArray delimiter(Pn::Editor *editor)
{
    const QByteArray forced = forcedDelimiter(editor);
    if (!forced.isEmpty()) {
        return forced;
    }
    constexpr sptr_t kSampleBytes = 64 * 1024;
    return QByteArray(1, Csv::detectDelimiter(editor->textRange(0, std::min<sptr_t>(editor->length(), kSampleBytes))));
}

int currentColumn(Pn::Editor *editor)
{
    const QByteArray text = editor->text();
    const QList<Csv::Record> records = Csv::parseRecords(text, delimiter(editor));
    const int recordIndex = Csv::recordAtOffset(records, currentPos(editor));
    if (recordIndex < 0) {
        return records.isEmpty() ? -1 : 0;
    }
    return Csv::columnAtOffset(records[recordIndex], currentPos(editor));
}

QStringList firstRecordValues(Pn::Editor *editor)
{
    const QByteArray text = editor->text();
    const QList<Csv::Record> records = Csv::parseRecords(text, delimiter(editor));
    QStringList values;
    if (!records.isEmpty()) {
        for (const Csv::Field &f : records.first().fields) {
            values.append(Csv::fieldValue(text, f).trimmed());
        }
    }
    return values;
}

int columnCount(Pn::Editor *editor)
{
    const QByteArray text = editor->text();
    const QList<Csv::Record> records = Csv::parseRecords(text, delimiter(editor));
    qsizetype count = 0;
    for (qsizetype i = 0; i < std::min<qsizetype>(records.size(), kColumnSampleRecords); ++i) {
        count = std::max(count, records[i].fields.size());
    }
    return int(count);
}

bool guessHasHeader(Pn::Editor *editor)
{
    const QByteArray text = editor->text();
    return Csv::guessHasHeader(text, Csv::parseRecords(text, delimiter(editor)));
}

bool sortsSelection(Pn::Editor *editor)
{
    const sptr_t selStart = selectionStart(editor);
    const sptr_t selEnd = selectionEnd(editor);
    return selStart != selEnd && lineFromPosition(editor, selStart) != lineFromPosition(editor, selEnd);
}

bool sortByColumn(Pn::Editor *editor, const Csv::SortOptions &options)
{
    if (editor->isReadOnly()) {
        return false;
    }

    sptr_t rangeStart = 0;
    sptr_t rangeEnd = editor->length();
    Csv::SortOptions effective = options;
    if (sortsSelection(editor)) {
        rangeStart = positionFromLine(editor, lineFromPosition(editor, selectionStart(editor)));
        const sptr_t selEnd = selectionEnd(editor);
        sptr_t lastLine = lineFromPosition(editor, selEnd);
        // A selection ending at the start of a line does not include that line.
        if (selEnd == positionFromLine(editor, lastLine) && lastLine > 0) {
            --lastLine;
        }
        rangeEnd = editor->send(SCI_GETLINEENDPOSITION, lastLine);
        effective.hasHeader = false;
    }

    const QByteArray delim = delimiter(editor);
    const QByteArray original = editor->textRange(rangeStart, rangeEnd);
    const QByteArray sorted = Csv::sortRecords(original, delim, effective, editor->eolString());
    if (sorted == original) {
        return false;
    }

    const sptr_t firstVisible = editor->send(SCI_GETFIRSTVISIBLELINE);
    const sptr_t caretLine = lineFromPosition(editor, currentPos(editor));

    editor->send(SCI_BEGINUNDOACTION);
    editor->send(SCI_SETTARGETRANGE, rangeStart, rangeEnd);
    editor->send(SCI_REPLACETARGET, sorted.size(), reinterpret_cast<sptr_t>(sorted.constData()));
    editor->send(SCI_ENDUNDOACTION);

    const sptr_t lastLine = editor->send(SCI_GETLINECOUNT) - 1;
    editor->send(SCI_GOTOPOS, positionFromLine(editor, std::min(caretLine, lastLine)));
    editor->send(SCI_SETFIRSTVISIBLELINE, firstVisible);
    return true;
}

QList<Csv::LineField> fieldsOnLine(Pn::Editor *editor, sptr_t line, QByteArrayView delimiter, sptr_t *lineStart)
{
    *lineStart = positionFromLine(editor, line);
    const sptr_t lineEnd = editor->send(SCI_GETLINEENDPOSITION, line);
    bool inQuotes = false;
    int column = 0;
    if (line > 0 && isCsvLexer(editor)) {
        CsvLexer::decodeLineState(int(editor->send(SCI_GETLINESTATE, line - 1)), &inQuotes, &column);
    }
    return Csv::fieldsInLine(editor->textRange(*lineStart, lineEnd), delimiter, inQuotes, column);
}

int columnAtPosition(Pn::Editor *editor, sptr_t pos, QByteArrayView delimiter)
{
    const sptr_t line = lineFromPosition(editor, pos);
    // Line states are only valid once the lexer has styled up to this line.
    editor->send(SCI_COLOURISE, 0, editor->send(SCI_GETLINEENDPOSITION, line));
    sptr_t lineStart = 0;
    const QList<Csv::LineField> fields = fieldsOnLine(editor, line, delimiter, &lineStart);
    for (const Csv::LineField &f : fields) {
        if (pos - lineStart <= f.end) {
            return f.column;
        }
    }
    return fields.isEmpty() ? -1 : fields.last().column;
}

QList<Cell> cellsInLines(Pn::Editor *editor, int column, sptr_t firstLine, sptr_t lastLine, QByteArrayView delimiter)
{
    QList<Cell> cells;
    if (column < 0) {
        return cells;
    }
    editor->send(SCI_COLOURISE, 0, editor->send(SCI_GETLINEENDPOSITION, lastLine));
    for (sptr_t line = firstLine; line <= lastLine; ++line) {
        sptr_t lineStart = 0;
        for (const Csv::LineField &f : fieldsOnLine(editor, line, delimiter, &lineStart)) {
            if (f.column == column) {
                cells.append({ lineStart + f.start, lineStart + f.end });
            }
        }
    }
    return cells;
}

bool isCsvLexer(Pn::Editor *editor)
{
    return editor->lexerName() == QByteArray(CsvLexer::kLexerName);
}

QList<int> hiddenColumns(Pn::Editor *editor)
{
    QList<int> columns;
    if (!isCsvLexer(editor)) {
        return columns;
    }
    for (const QByteArray &item : editor->lexerProperty(CsvLexer::kHiddenColumnsProperty).split(',')) {
        bool ok = false;
        const int column = item.trimmed().toInt(&ok);
        if (ok && column >= 0 && !columns.contains(column)) {
            columns.append(column);
        }
    }
    std::sort(columns.begin(), columns.end());
    return columns;
}

void setHiddenColumns(Pn::Editor *editor, const QList<int> &columns)
{
    if (!isCsvLexer(editor)) {
        return;
    }
    QList<int> sorted = columns;
    std::sort(sorted.begin(), sorted.end());
    QByteArrayList items;
    for (int column : std::as_const(sorted)) {
        if (column >= 0) {
            items.append(QByteArray::number(column));
        }
    }
    const QByteArray value = items.join(',');
    editor->send(SCI_SETPROPERTY, reinterpret_cast<uptr_t>(CsvLexer::kHiddenColumnsProperty),
                 reinterpret_cast<sptr_t>(value.constData()));
    editor->send(SCI_COLOURISE, 0, -1);
}

int selectColumn(Pn::Editor *editor, int column, bool skipHeader)
{
    if (column < 0) {
        return 0;
    }
    const QByteArray text = editor->text();
    const QList<Csv::Record> records = Csv::parseRecords(text, delimiter(editor));
    const int caretRecord = Csv::recordAtOffset(records, currentPos(editor));

    int count = 0;
    int mainSelection = 0;
    for (qsizetype i = skipHeader ? 1 : 0; i < records.size(); ++i) {
        const Csv::Record &rec = records[i];
        if (column >= rec.fields.size()) {
            continue;
        }
        const Csv::Field &f = rec.fields[column];
        // SCI_SETSELECTION / SCI_ADDSELECTION take (caret, anchor).
        editor->send(count == 0 ? SCI_SETSELECTION : SCI_ADDSELECTION, f.end, f.start);
        if (i == caretRecord) {
            mainSelection = count;
        }
        ++count;
    }
    if (count > 0) {
        editor->send(SCI_SETMAINSELECTION, mainSelection);
    }
    return count;
}

} // namespace CsvEditor
