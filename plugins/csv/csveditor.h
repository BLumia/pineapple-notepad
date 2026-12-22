// CSV column operations on an editor: column at the caret, sort by column,
// select a column (one selection per record).

#pragma once

#include "csvutil.h"

#include <QStringList>

namespace Pn { class Editor; }

namespace CsvEditor
{
// The delimiter in use: the CSV lexer's forced delimiter if set, otherwise
// the one detected from the document.
char delimiter(Pn::Editor *editor);

// Column index of the field at the caret, or -1 (empty document).
int currentColumn(Pn::Editor *editor);

// Values of the first record, used to label columns.
QStringList firstRecordValues(Pn::Editor *editor);

// Number of columns in the widest of the first records.
int columnCount(Pn::Editor *editor);

bool guessHasHeader(Pn::Editor *editor);

// Whether a sort would apply to the selected lines rather than the whole
// document (the selection spans more than one line).
bool sortsSelection(Pn::Editor *editor);

// Sort the records by options.column as one undo step. With a selection over
// several lines only those lines are sorted, and options.hasHeader is
// ignored. Returns false if nothing was changed.
bool sortByColumn(Pn::Editor *editor, const Csv::SortOptions &options);

// Whether the editor uses the CSV lexer (needed to hide columns).
bool isCsvLexer(Pn::Editor *editor);

// 0-based indices of the columns hidden in this editor (view only, the text
// is unchanged). Requires the CSV lexer.
QList<int> hiddenColumns(Pn::Editor *editor);
void setHiddenColumns(Pn::Editor *editor, const QList<int> &columns);

// Select the given column in every record (multiple selections). The record
// at the caret becomes the main selection. Returns the number of selections.
int selectColumn(Pn::Editor *editor, int column, bool skipHeader = false);
}
