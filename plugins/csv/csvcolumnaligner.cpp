#include "csvcolumnaligner.h"

#include "csveditor.h"
#include "csvlexer.h"

#include <pineapple-notepad/plugin.h>

#include <QWidget>

namespace {
int textWidth(Pn::Editor *editor, int style, const QByteArray &text)
{
    return int(editor->send(SCI_TEXTWIDTH, style, reinterpret_cast<sptr_t>(text.constData())));
}
}

CsvColumnAligner::CsvColumnAligner(QObject *parent)
    : QObject(parent)
{
    m_recomputeTimer.setSingleShot(true);
    m_recomputeTimer.setInterval(300);
    connect(&m_recomputeTimer, &QTimer::timeout, this, [this]() {
        if (!m_pendingWidget || !m_pendingEditor) {
            return;
        }
        State &st = state(m_pendingEditor);
        st.widthsValid = false;
        update(m_pendingEditor, m_pendingEnabled, m_pendingLimit);
    });
}

CsvColumnAligner::State &CsvColumnAligner::state(Pn::Editor *editor)
{
    QWidget *widget = editor->widget();
    if (!m_states.contains(widget)) {
        connect(widget, &QObject::destroyed, this, [this, widget]() {
            m_states.remove(widget);
        });
    }
    return m_states[widget];
}

QList<int> CsvColumnAligner::columnStarts(Pn::Editor *editor) const
{
    return editor ? m_states.value(editor->widget()).columnStarts : QList<int>();
}

void CsvColumnAligner::clear(Pn::Editor *editor)
{
    if (!editor || !m_states.contains(editor->widget())) {
        return;
    }
    State &st = state(editor);
    // Lines may have moved since (insertions above); tab stops move with
    // their lines, so clear every line to be sure.
    const sptr_t lineCount = editor->send(SCI_GETLINECOUNT);
    for (sptr_t line = 0; line < lineCount; ++line) {
        editor->send(SCI_CLEARTABSTOPS, line);
    }
    st.linesWithStops.clear();
    if (editor->send(SCI_STYLEGETTABSTOPADVANCE, CsvLexer::kDelimiterStyle)) {
        editor->send(SCI_STYLESETTABSTOPADVANCE, CsvLexer::kDelimiterStyle, 0);
    }
    m_states.remove(editor->widget());
}

void CsvColumnAligner::computeWidths(Pn::Editor *editor, State &st, int widthLimitChars)
{
    const char delimiter = CsvEditor::delimiter(editor);
    const QList<int> hidden = CsvEditor::hiddenColumns(editor);
    const sptr_t lineCount = editor->send(SCI_GETLINECOUNT);
    const sptr_t lines = qMin<sptr_t>(lineCount, kMaxMeasuredLines);
    // Line states (quoted fields spanning lines) need styling.
    editor->send(SCI_COLOURISE, 0, editor->send(SCI_GETLINEENDPOSITION, lines - 1));

    // Widest cell per column, in pixels.
    QList<int> widths;
    for (sptr_t line = 0; line < lines; ++line) {
        sptr_t lineStart = 0;
        const QList<Csv::LineField> fields = CsvEditor::fieldsOnLine(editor, line, delimiter, &lineStart);
        for (const Csv::LineField &f : fields) {
            if (f.end <= f.start || hidden.contains(f.column)) {
                continue;
            }
            if (widths.size() <= f.column) {
                widths.resize(f.column + 1, 0);
            }
            const QByteArray text = editor->textRange(lineStart + f.start, lineStart + f.end);
            const int style = CsvLexer::kFirstColumnStyle + f.column % CsvLexer::kColumnStyleCount;
            widths[f.column] = qMax(widths[f.column], textWidth(editor, style, text));
        }
    }

    const QByteArray sample = "abcdefghijklmnopqrstuvwxyz0123456789";
    const double averageChar = textWidth(editor, CsvLexer::kFirstColumnStyle, sample) / double(sample.size());
    const int limit = int(widthLimitChars * averageChar);
    const int delimiterWidth = textWidth(editor, CsvLexer::kDelimiterStyle, QByteArray(1, delimiter));
    const int gap = textWidth(editor, CsvLexer::kFirstColumnStyle, " ");

    // Start x of each shown column: after the previous shown column, its
    // delimiter and a space.
    st.columnStarts = QList<int>(widths.size(), -1);
    int x = 0;
    bool first = true;
    for (int c = 0; c < widths.size(); ++c) {
        if (hidden.contains(c)) {
            continue;
        }
        if (!first) {
            x += delimiterWidth + gap;
        }
        st.columnStarts[c] = x;
        x += qMin(widths[c], limit);
        first = false;
    }
    st.widthsValid = true;
}

void CsvColumnAligner::applyToLines(Pn::Editor *editor, State &st, qint64 firstLine, qint64 lastLine)
{
    const char delimiter = CsvEditor::delimiter(editor);
    editor->send(SCI_COLOURISE, 0, editor->send(SCI_GETLINEENDPOSITION, lastLine));
    for (qint64 line = firstLine; line <= lastLine; ++line) {
        if (st.linesWithStops.contains(line)) {
            continue;
        }
        st.linesWithStops.insert(line);
        editor->send(SCI_CLEARTABSTOPS, line);
        // One stop per shown delimiter, in order: the start of the column
        // after it. Stops must increase, as Scintilla keeps them sorted.
        sptr_t lineStart = 0;
        int lastStop = 0;
        for (const Csv::LineField &f : CsvEditor::fieldsOnLine(editor, line, delimiter, &lineStart)) {
            if (f.start == 0) {
                continue; // first field on the line: no delimiter before it
            }
            const sptr_t delimiterPos = lineStart + f.start - 1;
            if (editor->send(SCI_GETSTYLEAT, delimiterPos) != CsvLexer::kDelimiterStyle) {
                continue; // hidden delimiter
            }
            int stop = f.column < st.columnStarts.size() ? st.columnStarts[f.column] : -1;
            if (stop <= lastStop) {
                // Unknown column (beyond the measured lines) or not further
                // right: keep the order with a stop that changes nothing.
                stop = lastStop + 1;
            }
            editor->send(SCI_ADDTABSTOP, line, stop);
            lastStop = stop;
        }
    }
}

void CsvColumnAligner::update(Pn::Editor *editor, bool enabled, int widthLimitChars, bool textChanged)
{
    if (!editor) {
        return;
    }
    if (!enabled || !CsvEditor::isCsvLexer(editor)) {
        clear(editor);
        return;
    }
    State &st = state(editor);

    const QByteArray key = QByteArray(1, CsvEditor::delimiter(editor)) + '|'
        + editor->lexerProperty(CsvLexer::kHiddenColumnsProperty) + '|' + QByteArray::number(widthLimitChars);
    if (key != st.key) {
        st.key = key;
        st.widthsValid = false;
    }
    if (textChanged) {
        // Keep the current stops while typing; recompute when it pauses.
        m_pendingWidget = editor->widget();
        m_pendingEditor = editor;
        m_pendingEnabled = enabled;
        m_pendingLimit = widthLimitChars;
        m_recomputeTimer.start();
        // Edited lines may hold stale stops; redo them with the next pass.
        const sptr_t caretLine = editor->send(SCI_LINEFROMPOSITION, editor->send(SCI_GETCURRENTPOS));
        st.linesWithStops.remove(caretLine);
    }
    if (!st.widthsValid) {
        // Lines may have moved since their stops were set (lines inserted
        // above), so clear every line rather than the remembered ones.
        const sptr_t lineCount = editor->send(SCI_GETLINECOUNT);
        for (sptr_t line = 0; line < lineCount; ++line) {
            editor->send(SCI_CLEARTABSTOPS, line);
        }
        st.linesWithStops.clear();
        computeWidths(editor, st, widthLimitChars);
    }

    // The delimiter style's flag is reset by theme changes (style clear).
    if (!editor->send(SCI_STYLEGETTABSTOPADVANCE, CsvLexer::kDelimiterStyle)) {
        editor->send(SCI_STYLESETTABSTOPADVANCE, CsvLexer::kDelimiterStyle, 1);
    }

    // Lines on screen, plus a screenful either side.
    const sptr_t lineCount = editor->send(SCI_GETLINECOUNT);
    const sptr_t firstVisible = editor->send(SCI_GETFIRSTVISIBLELINE);
    const sptr_t onScreen = editor->send(SCI_LINESONSCREEN);
    const sptr_t firstLine = editor->send(SCI_DOCLINEFROMVISIBLE, qMax<sptr_t>(0, firstVisible - onScreen));
    const sptr_t lastLine = qMin(lineCount - 1, editor->send(SCI_DOCLINEFROMVISIBLE, firstVisible + 2 * onScreen + 1));
    applyToLines(editor, st, firstLine, lastLine);
}
