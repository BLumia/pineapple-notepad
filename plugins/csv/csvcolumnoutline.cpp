#include "csvcolumnoutline.h"

#include "csveditor.h"

#include <pineapple-notepad/plugin.h>

void CsvColumnOutline::setStyle(Pn::Editor *editor)
{
    // A box outline in the text colour, without fill, under the text. Set
    // every time: indicator styles are per editor and themes can change.
    const sptr_t fore = editor->send(SCI_STYLEGETFORE, STYLE_DEFAULT);
    editor->send(SCI_INDICSETSTYLE, m_indicator, INDIC_STRAIGHTBOX);
    editor->send(SCI_INDICSETFORE, m_indicator, fore);
    editor->send(SCI_INDICSETALPHA, m_indicator, 0);
    editor->send(SCI_INDICSETOUTLINEALPHA, m_indicator, 200);
    editor->send(SCI_INDICSETUNDER, m_indicator, 1);
}

void CsvColumnOutline::clear(Pn::Editor *editor)
{
    if (!editor || m_indicator < 0) {
        return;
    }
    const sptr_t length = editor->length();
    // Anything drawn? (cheap check, avoids a no-op clear on every update)
    if (editor->send(SCI_INDICATORVALUEAT, m_indicator, 0) == 0
        && editor->send(SCI_INDICATOREND, m_indicator, 0) >= length) {
        return;
    }
    const sptr_t previous = editor->send(SCI_GETINDICATORCURRENT);
    editor->send(SCI_SETINDICATORCURRENT, m_indicator);
    editor->send(SCI_INDICATORCLEARRANGE, 0, length);
    editor->send(SCI_SETINDICATORCURRENT, previous);
    if (m_lastWidget == editor->widget()) {
        m_lastColumn = -1;
    }
}

void CsvColumnOutline::update(Pn::Editor *editor, bool enabled, bool force)
{
    if (!editor || m_indicator < 0) {
        return;
    }
    if (!enabled || !CsvEditor::isCsvLexer(editor)) {
        clear(editor);
        return;
    }

    const char delimiter = CsvEditor::delimiter(editor);
    const sptr_t caret = editor->send(SCI_GETCURRENTPOS);
    int column = CsvEditor::columnAtPosition(editor, caret, delimiter);
    if (CsvEditor::hiddenColumns(editor).contains(column)) {
        column = -1;
    }

    const sptr_t lineCount = editor->send(SCI_GETLINECOUNT);
    const sptr_t firstVisible = editor->send(SCI_GETFIRSTVISIBLELINE);
    const sptr_t onScreen = editor->send(SCI_LINESONSCREEN);
    const sptr_t firstLine = editor->send(SCI_DOCLINEFROMVISIBLE, firstVisible);
    const sptr_t lastLine = qMin(lineCount - 1, editor->send(SCI_DOCLINEFROMVISIBLE, firstVisible + onScreen + 1));

    if (!force && m_lastWidget == editor->widget() && m_lastColumn == column
        && m_lastFirstLine == firstLine && m_lastLastLine == lastLine) {
        return;
    }

    clear(editor);
    m_lastWidget = editor->widget();
    m_lastColumn = column;
    m_lastFirstLine = firstLine;
    m_lastLastLine = lastLine;
    if (column < 0) {
        return;
    }

    setStyle(editor);
    const sptr_t previous = editor->send(SCI_GETINDICATORCURRENT);
    editor->send(SCI_SETINDICATORCURRENT, m_indicator);
    for (const CsvEditor::Cell &cell : CsvEditor::cellsInLines(editor, column, firstLine, lastLine, delimiter)) {
        if (cell.end > cell.start) {
            editor->send(SCI_INDICATORFILLRANGE, cell.start, cell.end - cell.start);
        }
    }
    editor->send(SCI_SETINDICATORCURRENT, previous);
}
