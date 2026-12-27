// CSV parsing, delimiter detection and column sorting helpers.
//
// Everything here works on UTF-8 bytes: delimiters, quotes and line breaks
// are all ASCII, so byte offsets map directly onto Scintilla positions.

#pragma once

#include <QByteArray>
#include <QByteArrayView>
#include <QList>
#include <QString>
#include <QStringList>

#include <optional>

namespace Csv
{

// Byte range [start, end) of one raw field, quotes included.
struct Field {
    qsizetype start = 0;
    qsizetype end = 0;
};

// One record (row). [start, end) excludes the line break that terminates it;
// a quoted field may contain line breaks, so a record can span lines.
struct Record {
    qsizetype start = 0;
    qsizetype end = 0;
    QList<Field> fields;
};

// Delimiters considered by detectDelimiter().
inline constexpr char kCandidateDelimiters[] = { ',', ';', '\t', '|' };

// Guess the delimiter from the first lines of text. Picks the candidate that
// appears the same, non-zero number of times on most of the sampled lines
// (outside quotes); falls back to ','.
char detectDelimiter(QByteArrayView text);

// A delimiter as stored in the CSV lexer's "lexer.csv.delimiter" property:
// the characters themselves, with "\t" for tab and "\\" for a backslash
// ("tab" is accepted too). Line breaks are dropped. Empty: detect it.
QByteArray delimiterFromProperty(QByteArrayView value);
QByteArray delimiterToProperty(QByteArrayView delimiter);

// Whether delimiter (non-empty) starts at text[i].
inline bool delimiterAt(QByteArrayView text, qsizetype i, QByteArrayView delimiter)
{
    return !delimiter.isEmpty() && i + delimiter.size() <= text.size()
        && text.sliced(i, delimiter.size()) == delimiter;
}

// Parse text into records. If text ends with a line break no empty trailing
// record is produced. The delimiter may be several characters long.
QList<Record> parseRecords(QByteArrayView text, QByteArrayView delimiter);

// Field value with surrounding quotes removed and "" unescaped.
QString fieldValue(QByteArrayView text, const Field &field);

// A field, or the part of it, on one line. [start, end) is relative to the
// line, quotes included.
struct LineField {
    int column = 0;
    qsizetype start = 0;
    qsizetype end = 0;
};

// Split one line (without its line break) into fields. startInQuotes and
// startColumn describe the state at the start of the line, for a quoted field
// continued from the previous line.
QList<LineField> fieldsInLine(QByteArrayView line, QByteArrayView delimiter, bool startInQuotes = false,
                              int startColumn = 0);

// Index of the field containing offset (a delimiter belongs to the field
// before it), or -1 when offset lies outside the record.
int columnAtOffset(const Record &record, qsizetype offset);

// Index of the record containing offset (or ending right before the line
// break at offset), or -1.
int recordAtOffset(const QList<Record> &records, qsizetype offset);

enum class SortType {
    Auto,
    Text,                // case sensitive, code point order
    TextCaseInsensitive, // locale aware, case insensitive
    Natural,             // locale aware, "file2" < "file10"
    Number,
    DateTime,
};

struct SortOptions {
    int column = 0;
    SortType type = SortType::Auto;
    bool descending = false;
    bool hasHeader = false;
};

std::optional<double> parseNumber(QStringView value);

// Index into the internal date/time format list that parses every non-empty
// value, or -1. Use the result with parseDateTime().
int detectDateTimeFormat(const QStringList &values);
// Milliseconds since epoch (UTC) for value parsed with the given format.
std::optional<qint64> parseDateTime(QStringView value, int formatIndex);

// Resolve SortType::Auto for the given values: Number, then DateTime, else
// Natural. Empty values are ignored.
SortType detectSortType(const QStringList &values);

// Whether the first record looks like a header: some column holds numbers or
// dates in every later record but not in the first one.
bool guessHasHeader(QByteArrayView text, const QList<Record> &records);

// Sort the records of text by a column. Records keep their own bytes; they
// are joined with eol. A trailing line break is kept if text had one. Empty
// values always go last. The sort is stable.
QByteArray sortRecords(QByteArrayView text, QByteArrayView delimiter, const SortOptions &options,
                       QByteArrayView eol);

} // namespace Csv
