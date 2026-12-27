#include "csvutil.h"

#include <QCollator>
#include <QDateTime>
#include <QLocale>
#include <QTimeZone>

#include <algorithm>
#include <array>
#include <cmath>
#include <numeric>

using namespace Qt::StringLiterals;

namespace Csv
{

namespace {

constexpr int kDelimiterSampleLines = 20;
constexpr int kHeaderSampleRecords = 200;

// Formats tried by detectDateTimeFormat(), in order. Index 0 and 1 are the
// Qt ISO 8601 and RFC 2822 parsers; the rest are QDateTime format strings.
// Day-first formats come before month-first ones: a column is only parsed
// month-first if some value cannot be read day-first.
enum : int { kIsoFormat = 0, kRfc2822Format = 1, kFirstPatternFormat = 2 };

const QStringList &dateTimePatterns()
{
    static const QStringList patterns = []() {
        const QStringList dates = {
            u"yyyy-MM-dd"_s, u"yyyy/MM/dd"_s, u"yyyy.MM.dd"_s,
            u"dd.MM.yyyy"_s, u"dd/MM/yyyy"_s, u"dd-MM-yyyy"_s,
            u"MM/dd/yyyy"_s, u"MM-dd-yyyy"_s,
            u"d.M.yyyy"_s, u"d/M/yyyy"_s, u"M/d/yyyy"_s,
            u"d MMM yyyy"_s, u"dd-MMM-yyyy"_s, u"MMM d, yyyy"_s, u"MMMM d, yyyy"_s,
        };
        const QStringList times = {
            QString(), u" HH:mm"_s, u" HH:mm:ss"_s, u" HH:mm:ss.zzz"_s,
            u"THH:mm"_s, u"THH:mm:ss"_s, u"THH:mm:ss.zzz"_s,
            u" h:mm AP"_s, u" h:mm:ss AP"_s,
        };
        QStringList result;
        for (const QString &d : dates) {
            for (const QString &t : times) {
                result.append(d + t);
            }
        }
        result << u"HH:mm"_s << u"HH:mm:ss"_s << u"HH:mm:ss.zzz"_s
               << u"h:mm AP"_s << u"h:mm:ss AP"_s;
        return result;
    }();
    return patterns;
}

int dateTimeFormatCount()
{
    return kFirstPatternFormat + int(dateTimePatterns().size());
}

bool endsWithLineBreak(QByteArrayView text)
{
    return !text.isEmpty() && (text.back() == '\n' || text.back() == '\r');
}

} // namespace

char detectDelimiter(QByteArrayView text)
{
    constexpr int candidateCount = int(std::size(kCandidateDelimiters));
    QList<std::array<int, candidateCount>> lineCounts;

    std::array<int, candidateCount> counts{};
    bool inQuotes = false;
    bool lineHasContent = false;
    for (qsizetype i = 0; i < text.size() && lineCounts.size() < kDelimiterSampleLines; ++i) {
        const char c = text[i];
        if (c == '"') {
            inQuotes = !inQuotes;
            lineHasContent = true;
            continue;
        }
        if (inQuotes) {
            continue;
        }
        if (c == '\n' || c == '\r') {
            if (lineHasContent) {
                lineCounts.append(counts);
            }
            counts.fill(0);
            lineHasContent = false;
            continue;
        }
        lineHasContent = true;
        for (int k = 0; k < candidateCount; ++k) {
            if (c == kCandidateDelimiters[k]) {
                ++counts[k];
            }
        }
    }
    if (lineHasContent && lineCounts.size() < kDelimiterSampleLines) {
        lineCounts.append(counts);
    }

    char best = ',';
    int bestScore = 0;
    for (int k = 0; k < candidateCount; ++k) {
        // Score: number of lines agreeing with the first line's non-zero count,
        // weighted by that count so "a;b;c" beats a stray ',' in prose.
        if (lineCounts.isEmpty() || lineCounts.first()[k] == 0) {
            continue;
        }
        const int expected = lineCounts.first()[k];
        int agreeing = 0;
        for (const auto &lc : lineCounts) {
            if (lc[k] == expected) {
                ++agreeing;
            }
        }
        const int score = agreeing * 1000 + expected;
        if (score > bestScore) {
            bestScore = score;
            best = kCandidateDelimiters[k];
        }
    }
    return best;
}

QByteArray delimiterFromProperty(QByteArrayView value)
{
    if (value == "tab") {
        return QByteArrayLiteral("\t");
    }
    QByteArray result;
    for (qsizetype i = 0; i < value.size(); ++i) {
        char c = value[i];
        if (c == '\\' && i + 1 < value.size()) {
            const char next = value[i + 1];
            if (next == 't' || next == '\\') {
                c = next == 't' ? '\t' : '\\';
                ++i;
            }
        }
        if (c != '\r' && c != '\n') {
            result.append(c);
        }
    }
    return result;
}

QByteArray delimiterToProperty(QByteArrayView delimiter)
{
    QByteArray result;
    for (char c : delimiter) {
        if (c == '\t') {
            result.append("\\t");
        } else if (c == '\\') {
            result.append("\\\\");
        } else if (c != '\r' && c != '\n') {
            result.append(c);
        }
    }
    return result;
}

QList<Record> parseRecords(QByteArrayView text, QByteArrayView delimiter)
{
    QList<Record> records;
    const qsizetype n = text.size();
    qsizetype pos = 0;
    while (pos < n) {
        Record record;
        record.start = pos;
        qsizetype fieldStart = pos;
        bool inQuotes = false;
        qsizetype i = pos;
        qsizetype eolLength = 0;
        while (i < n) {
            const char c = text[i];
            if (inQuotes) {
                if (c == '"') {
                    if (i + 1 < n && text[i + 1] == '"') {
                        i += 2;
                        continue;
                    }
                    inQuotes = false;
                }
                ++i;
                continue;
            }
            if (c == '"' && i == fieldStart) {
                inQuotes = true;
                ++i;
                continue;
            }
            if (delimiterAt(text, i, delimiter)) {
                record.fields.append({ fieldStart, i });
                i += delimiter.size();
                fieldStart = i;
                continue;
            }
            if (c == '\r' || c == '\n') {
                eolLength = (c == '\r' && i + 1 < n && text[i + 1] == '\n') ? 2 : 1;
                break;
            }
            ++i;
        }
        record.fields.append({ fieldStart, i });
        record.end = i;
        records.append(record);
        pos = i + eolLength;
        if (eolLength == 0) {
            break;
        }
    }
    return records;
}

QList<LineField> fieldsInLine(QByteArrayView line, QByteArrayView delimiter, bool startInQuotes, int startColumn)
{
    QList<LineField> fields;
    int column = startColumn;
    bool inQuotes = startInQuotes;
    qsizetype fieldStart = 0;
    for (qsizetype i = 0; i < line.size(); ++i) {
        const char c = line[i];
        if (inQuotes) {
            if (c == '"') {
                if (i + 1 < line.size() && line[i + 1] == '"') {
                    ++i;
                } else {
                    inQuotes = false;
                }
            }
        } else if (c == '"' && i == fieldStart) {
            inQuotes = true;
        } else if (delimiterAt(line, i, delimiter)) {
            fields.append({ column, fieldStart, i });
            ++column;
            i += delimiter.size() - 1;
            fieldStart = i + 1;
        }
    }
    fields.append({ column, fieldStart, line.size() });
    return fields;
}

QString fieldValue(QByteArrayView text, const Field &field)
{
    QByteArrayView raw = text.sliced(field.start, field.end - field.start);
    if (raw.size() >= 1 && raw.front() == '"') {
        raw = raw.sliced(1);
        const qsizetype close = [&]() {
            // Position of the closing quote: the first '"' not doubled.
            for (qsizetype i = 0; i < raw.size(); ++i) {
                if (raw[i] == '"') {
                    if (i + 1 < raw.size() && raw[i + 1] == '"') {
                        ++i;
                        continue;
                    }
                    return i;
                }
            }
            return raw.size();
        }();
        QByteArray inner = raw.first(close).toByteArray();
        inner.replace("\"\"", "\"");
        // Anything after the closing quote (malformed input) is kept as-is.
        if (close + 1 < raw.size()) {
            inner += raw.sliced(close + 1);
        }
        return QString::fromUtf8(inner);
    }
    return QString::fromUtf8(raw);
}

int columnAtOffset(const Record &record, qsizetype offset)
{
    if (offset < record.start || offset > record.end) {
        return -1;
    }
    for (int i = 0; i < record.fields.size(); ++i) {
        if (offset <= record.fields[i].end) {
            return i;
        }
    }
    return int(record.fields.size()) - 1;
}

int recordAtOffset(const QList<Record> &records, qsizetype offset)
{
    const auto it = std::upper_bound(records.cbegin(), records.cend(), offset,
                                     [](qsizetype off, const Record &r) { return off < r.start; });
    if (it == records.cbegin()) {
        return -1;
    }
    const auto rec = std::prev(it);
    if (offset > rec->end) {
        return -1;
    }
    return int(std::distance(records.cbegin(), rec));
}

std::optional<double> parseNumber(QStringView value)
{
    QString s = value.trimmed().toString();
    if (s.isEmpty()) {
        return std::nullopt;
    }
    s.remove(u' ');
    s.remove(QChar(0x00A0)); // no-break space
    s.remove(QChar(0x202F)); // narrow no-break space
    s.remove(u'_');
    s.remove(u'\'');
    if (s.endsWith(u'%')) {
        s.chop(1);
    }
    // U+2212 MINUS SIGN, used by some locales.
    s.replace(QChar(0x2212), u'-');

    const qsizetype lastComma = s.lastIndexOf(u',');
    const qsizetype lastDot = s.lastIndexOf(u'.');
    if (lastComma >= 0 && lastDot >= 0) {
        if (lastComma < lastDot) {
            s.remove(u','); // 1,234.5
        } else {
            s.remove(u'.'); // 1.234,5
            s.replace(u',', u'.');
        }
    } else if (lastComma >= 0) {
        if (s.count(u',') == 1) {
            s.replace(u',', u'.'); // 3,14
        } else {
            s.remove(u','); // 1,234,567
        }
    }

    bool ok = false;
    const double d = QLocale::c().toDouble(s, &ok);
    if (!ok || std::isnan(d)) {
        return std::nullopt;
    }
    return d;
}

std::optional<qint64> parseDateTime(QStringView value, int formatIndex)
{
    const QString s = value.trimmed().toString();
    if (s.isEmpty() || formatIndex < 0 || formatIndex >= dateTimeFormatCount()) {
        return std::nullopt;
    }
    if (formatIndex == kIsoFormat || formatIndex == kRfc2822Format) {
        const QDateTime dt = QDateTime::fromString(
            s, formatIndex == kIsoFormat ? Qt::ISODateWithMs : Qt::RFC2822Date);
        if (!dt.isValid()) {
            return std::nullopt;
        }
        return dt.toMSecsSinceEpoch();
    }
    const QString &pattern = dateTimePatterns().at(formatIndex - kFirstPatternFormat);
    const QDateTime dt = QDateTime::fromString(s, pattern);
    if (!dt.isValid()) {
        return std::nullopt;
    }
    // Rebuild as UTC so values do not shift across DST changes.
    return QDateTime(dt.date(), dt.time(), QTimeZone::UTC).toMSecsSinceEpoch();
}

int detectDateTimeFormat(const QStringList &values)
{
    bool anyValue = false;
    for (int format = 0; format < dateTimeFormatCount(); ++format) {
        bool all = true;
        for (const QString &v : values) {
            if (v.trimmed().isEmpty()) {
                continue;
            }
            anyValue = true;
            if (!parseDateTime(v, format)) {
                all = false;
                break;
            }
        }
        if (!anyValue) {
            return -1;
        }
        if (all) {
            return format;
        }
    }
    return -1;
}

SortType detectSortType(const QStringList &values)
{
    bool anyValue = false;
    bool allNumbers = true;
    for (const QString &v : values) {
        if (v.trimmed().isEmpty()) {
            continue;
        }
        anyValue = true;
        if (!parseNumber(v)) {
            allNumbers = false;
            break;
        }
    }
    if (!anyValue) {
        return SortType::Natural;
    }
    if (allNumbers) {
        return SortType::Number;
    }
    if (detectDateTimeFormat(values) >= 0) {
        return SortType::DateTime;
    }
    return SortType::Natural;
}

bool guessHasHeader(QByteArrayView text, const QList<Record> &records)
{
    if (records.size() < 2) {
        return false;
    }
    const Record &first = records.first();
    const qsizetype sampleEnd = std::min<qsizetype>(records.size(), kHeaderSampleRecords + 1);
    for (int column = 0; column < first.fields.size(); ++column) {
        const QString head = fieldValue(text, first.fields[column]).trimmed();
        if (head.isEmpty()) {
            continue;
        }
        QStringList rest;
        for (qsizetype r = 1; r < sampleEnd; ++r) {
            const Record &rec = records[r];
            if (column < rec.fields.size()) {
                rest.append(fieldValue(text, rec.fields[column]));
            }
        }
        const SortType type = detectSortType(rest);
        if (type == SortType::Number && !parseNumber(head)) {
            return true;
        }
        if (type == SortType::DateTime) {
            if (!parseDateTime(head, detectDateTimeFormat(rest))) {
                return true;
            }
        }
    }
    return false;
}

QByteArray sortRecords(QByteArrayView text, QByteArrayView delimiter, const SortOptions &options,
                       QByteArrayView eol)
{
    const QList<Record> records = parseRecords(text, delimiter);
    const qsizetype bodyStart = options.hasHeader ? 1 : 0;
    if (records.size() - bodyStart < 2 || options.column < 0) {
        return text.toByteArray();
    }

    const qsizetype count = records.size() - bodyStart;
    QStringList values;
    values.reserve(count);
    for (qsizetype i = bodyStart; i < records.size(); ++i) {
        const Record &rec = records[i];
        values.append(options.column < rec.fields.size()
                          ? fieldValue(text, rec.fields[options.column]).trimmed()
                          : QString());
    }

    SortType type = options.type == SortType::Auto ? detectSortType(values) : options.type;

    struct Key {
        bool empty = true;
        bool parsed = false;
        double number = 0;
    };
    QList<Key> keys(count);
    QList<QCollatorSortKey> textKeys;

    QCollator collator;
    if (type == SortType::Natural) {
        collator.setNumericMode(true);
        collator.setCaseSensitivity(Qt::CaseInsensitive);
    } else if (type == SortType::TextCaseInsensitive) {
        collator.setCaseSensitivity(Qt::CaseInsensitive);
    }
    const bool useCollator = type != SortType::Text;

    const int dateFormat = type == SortType::DateTime ? detectDateTimeFormat(values) : -1;
    for (qsizetype i = 0; i < count; ++i) {
        Key &k = keys[i];
        k.empty = values[i].isEmpty();
        if (type == SortType::Number) {
            if (const auto n = parseNumber(values[i])) {
                k.parsed = true;
                k.number = *n;
            }
        } else if (type == SortType::DateTime) {
            if (const auto ms = parseDateTime(values[i], dateFormat)) {
                k.parsed = true;
                k.number = double(*ms);
            }
        }
        if (useCollator) {
            textKeys.append(collator.sortKey(values[i]));
        }
    }

    auto compareText = [&](qsizetype a, qsizetype b) -> int {
        if (useCollator) {
            return textKeys[a].compare(textKeys[b]);
        }
        return values[a].compare(values[b]);
    };

    QList<qsizetype> order(count);
    std::iota(order.begin(), order.end(), 0);
    std::stable_sort(order.begin(), order.end(), [&](qsizetype a, qsizetype b) {
        const Key &ka = keys[a];
        const Key &kb = keys[b];
        // Empty values always sort last, whatever the direction.
        if (ka.empty != kb.empty) {
            return kb.empty;
        }
        if (ka.empty) {
            return false;
        }
        // Values that could not be read as the chosen type come after the
        // ones that could, ordered among themselves as text.
        if (ka.parsed != kb.parsed) {
            return ka.parsed;
        }
        int cmp = 0;
        if (ka.parsed) {
            cmp = ka.number < kb.number ? -1 : (ka.number > kb.number ? 1 : 0);
        } else {
            cmp = compareText(a, b);
        }
        return options.descending ? cmp > 0 : cmp < 0;
    });

    QByteArray out;
    out.reserve(text.size() + records.size() * eol.size());
    bool firstOut = true;
    auto appendWithSeparator = [&](const Record &rec) {
        if (!firstOut) {
            out += eol;
        }
        firstOut = false;
        out += text.sliced(rec.start, rec.end - rec.start);
    };
    if (options.hasHeader) {
        appendWithSeparator(records.first());
    }
    for (qsizetype idx : order) {
        appendWithSeparator(records[bodyStart + idx]);
    }
    if (endsWithLineBreak(text)) {
        out += eol;
    }
    return out;
}

} // namespace Csv
