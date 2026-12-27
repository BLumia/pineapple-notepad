#pragma once

#include <QHash>
#include <QPointer>

class QWidget;
class CsvOutlineOverlay;
namespace Pn { class Editor; }

// Outlines the left and right sides of the caret's column on the visible
// lines of a CSV document. Where neighbouring rows' cells start or end at
// different x, short steps join the sides into one line per side.
//
// Drawn by a transparent widget stacked over the editor's text area (not a
// child of it: Scintilla scrolls the text area by moving its pixels, which
// would move a child's drawing along).
class CsvColumnOutline
{
public:
    CsvColumnOutline() = default;
    ~CsvColumnOutline();

    // Redraw for the editor's caret and scroll position. force recomputes even
    // if column and visible lines did not change (e.g. after an edit).
    void update(Pn::Editor *editor, bool enabled, bool force = false);
    // Remove the outline from the editor.
    void clear(Pn::Editor *editor);

    // The outlined cells' document ranges in the editor (for tests).
    QList<QPair<qint64, qint64>> outlinedCells(Pn::Editor *editor) const;

private:
    CsvOutlineOverlay *overlay(Pn::Editor *editor, bool create);

    QHash<QWidget *, QPointer<CsvOutlineOverlay>> m_overlays;
};
