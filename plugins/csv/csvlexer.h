#pragma once

#include <ILexer.h>

#include <QColor>

// "Rainbow" CSV lexer: every field is styled by its column index so each
// column can get its own background colour. Lexer name: "csvrainbow".
//
// Style 0 is used for delimiters and line breaks; styles
// 1..kColumnStyleCount are the column styles, repeating after the last one.
//
// Property "lexer.csv.delimiter": forces the delimiter, one or more
// characters ("\t" for tab, "\\" for a backslash, see
// Csv::delimiterFromProperty()). Empty means auto-detect from the first lines.
// The last character of a delimiter gets kDelimiterStyle, any before it
// kDelimiterLeadStyle (styled alike), so there is one kDelimiterStyle
// character per field boundary.
//
// Property "lexer.csv.hidden.columns": comma separated 0-based column indices
// to hide. Their fields get kHiddenStyle, which the editor draws invisible and
// zero width. A delimiter is hidden too unless it separates two shown fields,
// so the shown columns read like a CSV of their own. The text is unchanged.
namespace CsvLexer
{
inline constexpr char kLexerName[] = "csvrainbow";
inline constexpr int kDelimiterStyle = 0;
inline constexpr int kFirstColumnStyle = 1;
inline constexpr int kColumnStyleCount = 10;
inline constexpr int kHiddenStyle = kFirstColumnStyle + kColumnStyleCount;
inline constexpr int kDelimiterLeadStyle = kHiddenStyle + 1;
inline constexpr char kDelimiterProperty[] = "lexer.csv.delimiter";
inline constexpr char kHiddenColumnsProperty[] = "lexer.csv.hidden.columns";

// The lexer's line state (SCI_GETLINESTATE) at the end of a line, i.e. the
// state at the start of the next one: inside a quoted field, and its column.
inline void decodeLineState(int state, bool *inQuotes, int *column)
{
    *inQuotes = (state & 1) != 0;
    *column = *inQuotes ? (state >> 2) : 0;
}

// Background colour of a column style, tinted towards the given editor
// background so it fits both light and dark themes.
QColor columnBackground(int columnStyleIndex, const QColor &editorBackground);
}

Scintilla::ILexer5 *createCsvLexer();
