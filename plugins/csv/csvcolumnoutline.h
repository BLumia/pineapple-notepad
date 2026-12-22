#pragma once

#include <QPointer>
#include <QWidget>

namespace Pn { class Editor; }

// Draws an outline around every cell of the caret's column on the visible
// lines of a CSV document, using one Scintilla indicator.
class CsvColumnOutline
{
public:
    explicit CsvColumnOutline(int indicator) : m_indicator(indicator) {}

    int indicator() const { return m_indicator; }

    // Redraw for the editor's caret and scroll position. force redraws even
    // if column and visible lines did not change (e.g. after an edit).
    void update(Pn::Editor *editor, bool enabled, bool force = false);
    // Remove the outline from the editor.
    void clear(Pn::Editor *editor);

private:
    void setStyle(Pn::Editor *editor);

    int m_indicator = -1;
    // What was last drawn, to skip redundant redraws while typing/moving.
    QPointer<QWidget> m_lastWidget;
    int m_lastColumn = -1;
    qint64 m_lastFirstLine = -1;
    qint64 m_lastLastLine = -1;
};
