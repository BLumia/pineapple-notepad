#pragma once

#include <QHash>
#include <QObject>
#include <QPointer>
#include <QSet>
#include <QTimer>

namespace Pn { class Editor; }

// Lines up CSV columns on screen without changing the text: each shown
// delimiter is followed by space up to the next column's start. Columns are
// as wide as their widest cell, measured in pixels, but at most
// widthLimitChars average characters; a longer cell pushes the rest of its
// row to the right, and later columns line up again where they can.
//
// Uses the Scintilla extension SCI_STYLESETTABSTOPADVANCE on the CSV
// delimiter style and per-line tab stops (only on lines that were shown).
class CsvColumnAligner : public QObject
{
    Q_OBJECT
public:
    // Column widths are measured over at most this many lines.
    static constexpr int kMaxMeasuredLines = 10000;

    explicit CsvColumnAligner(QObject *parent = nullptr);

    // Apply to the editor (call after caret/scroll/text updates and state
    // changes). textChanged recomputes the widths, after a short delay.
    void update(Pn::Editor *editor, bool enabled, int widthLimitChars, bool textChanged = false);
    // Remove the alignment from the editor.
    void clear(Pn::Editor *editor);

    // Start x of each column (-1 if hidden), as last computed (for tests).
    QList<int> columnStarts(Pn::Editor *editor) const;

private:
    struct State {
        QList<int> columnStarts;
        QSet<qint64> linesWithStops;
        QByteArray key; // delimiter, hidden columns, limit: recompute on change
        bool widthsValid = false;
    };

    State &state(Pn::Editor *editor);
    void computeWidths(Pn::Editor *editor, State &st, int widthLimitChars);
    void applyToLines(Pn::Editor *editor, State &st, qint64 firstLine, qint64 lastLine);

    QHash<QWidget *, State> m_states;
    // Text edits: recompute once typing pauses.
    QTimer m_recomputeTimer;
    QPointer<QWidget> m_pendingWidget;
    Pn::Editor *m_pendingEditor = nullptr;
    bool m_pendingEnabled = false;
    int m_pendingLimit = 0;
};
