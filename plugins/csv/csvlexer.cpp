#include "csvlexer.h"
#include "csvutil.h"

#include <Scintilla.h>

#include <QByteArrayView>

#include <algorithm>
#include <cstdlib>
#include <string>
#include <vector>

namespace {

// Bytes read from the start of the document to guess the delimiter.
constexpr Sci_Position kDelimiterSampleBytes = 64 * 1024;

// Line state stored at the end of each line, read back when lexing resumes
// on the next line: bit 0 = inside a quoted field, bit 1 = a shown field was
// seen earlier in the record, bits 2.. = column index.
int encodeState(bool inQuotes, bool seenShown, int column)
{
    return (column << 2) | (seenShown ? 2 : 0) | (inQuotes ? 1 : 0);
}

int columnStyle(int column)
{
    return CsvLexer::kFirstColumnStyle + (column % CsvLexer::kColumnStyleCount);
}

class CsvRainbowLexer final : public Scintilla::ILexer5 {
private:
    int refCount_ = 1;
    std::string delimiterProperty_;
    std::string hiddenProperty_;
    std::vector<bool> hidden_;
    std::string propertyValueStorage_;

    bool isHidden(int column) const
    {
        return column >= 0 && column < static_cast<int>(hidden_.size()) && hidden_[column];
    }

    int fieldStyle(int column) const
    {
        return isHidden(column) ? CsvLexer::kHiddenStyle : columnStyle(column);
    }

    void parseHidden()
    {
        hidden_.clear();
        size_t pos = 0;
        while (pos < hiddenProperty_.size()) {
            size_t next = hiddenProperty_.find(',', pos);
            if (next == std::string::npos) {
                next = hiddenProperty_.size();
            }
            const std::string item = hiddenProperty_.substr(pos, next - pos);
            char *endPtr = nullptr;
            const long column = std::strtol(item.c_str(), &endPtr, 10);
            if (endPtr != item.c_str() && column >= 0 && column < 100000) {
                if (hidden_.size() <= static_cast<size_t>(column)) {
                    hidden_.resize(static_cast<size_t>(column) + 1, false);
                }
                hidden_[static_cast<size_t>(column)] = true;
            }
            pos = next + 1;
        }
    }
    std::string lastDelimiter_;

    std::string delimiterFor(Scintilla::IDocument *pAccess)
    {
        const QByteArray forced = Csv::delimiterFromProperty(
            QByteArrayView(delimiterProperty_.data(), qsizetype(delimiterProperty_.size())));
        if (!forced.isEmpty()) {
            return forced.toStdString();
        }
        const Sci_Position sampleLength = std::min(pAccess->Length(), kDelimiterSampleBytes);
        std::string sample(static_cast<size_t>(sampleLength), '\0');
        pAccess->GetCharRange(sample.data(), 0, sampleLength);
        return std::string(1, Csv::detectDelimiter(QByteArrayView(sample.data(), qsizetype(sample.size()))));
    }

public:
    int SCI_METHOD Version() const override { return Scintilla::lvRelease5; }

    void SCI_METHOD Release() override
    {
        if (--refCount_ <= 0) {
            delete this;
        }
    }

    const char *SCI_METHOD PropertyNames() override { return "lexer.csv.delimiter\nlexer.csv.hidden.columns"; }
    int SCI_METHOD PropertyType(const char *) override { return SC_TYPE_STRING; }

    const char *SCI_METHOD DescribeProperty(const char *name) override
    {
        if (name && std::string_view(name) == CsvLexer::kDelimiterProperty) {
            return "Field delimiter, one or more characters (\\t for tab); empty to auto-detect.";
        }
        if (name && std::string_view(name) == CsvLexer::kHiddenColumnsProperty) {
            return "Comma separated 0-based indices of columns to hide.";
        }
        return "";
    }

    Sci_Position SCI_METHOD PropertySet(const char *key, const char *val) override
    {
        if (!key) {
            return -1;
        }
        const std::string value = val ? val : "";
        if (std::string_view(key) == CsvLexer::kDelimiterProperty) {
            if (value == delimiterProperty_) {
                return -1;
            }
            delimiterProperty_ = value;
            return 0; // restyle from the start
        }
        if (std::string_view(key) == CsvLexer::kHiddenColumnsProperty) {
            if (value == hiddenProperty_) {
                return -1;
            }
            hiddenProperty_ = value;
            parseHidden();
            return 0;
        }
        return -1;
    }

    const char *SCI_METHOD DescribeWordListSets() override { return ""; }
    Sci_Position SCI_METHOD WordListSet(int, const char *) override { return -1; }

    void SCI_METHOD Lex(Sci_PositionU startPos, Sci_Position lengthDoc, int,
                        Scintilla::IDocument *pAccess) override
    {
        if (!pAccess) {
            return;
        }
        const Sci_Position docLength = pAccess->Length();
        if (docLength <= 0) {
            return;
        }

        const std::string delimiter = delimiterFor(pAccess);
        Sci_Position start = std::clamp<Sci_Position>(static_cast<Sci_Position>(startPos), 0, docLength);
        Sci_Position end = std::clamp<Sci_Position>(static_cast<Sci_Position>(startPos) + lengthDoc, 0, docLength);
        if (delimiter != lastDelimiter_) {
            // The delimiter guess changed (e.g. the first line was edited):
            // everything styled so far is stale.
            lastDelimiter_ = delimiter;
            start = 0;
        }

        Sci_Position line = pAccess->LineFromPosition(start);
        start = pAccess->LineStart(line);
        if (end < docLength) {
            end = pAccess->LineEnd(pAccess->LineFromPosition(end));
        }
        if (end <= start) {
            return;
        }

        const int prevState = line > 0 ? pAccess->GetLineState(line - 1) : 0;
        bool inQuotes = (prevState & 1) != 0;
        int column = prevState >> 2;
        bool atFieldStart = !inQuotes && column == 0;
        // Whether a shown field occurred in this record up to the current one.
        bool seenShown = inQuotes ? (prevState & 2) != 0 : !isHidden(0);

        // Read one extra byte so a closing '"' followed by '"' is recognised
        // at the end of the range.
        const Sci_Position readEnd = std::min(end + 1, docLength);
        std::string text(static_cast<size_t>(readEnd - start), '\0');
        pAccess->GetCharRange(text.data(), start, readEnd - start);
        const size_t length = static_cast<size_t>(end - start);

        std::vector<char> styles(length, static_cast<char>(CsvLexer::kDelimiterStyle));
        for (size_t i = 0; i < length; ++i) {
            const char c = text[i];
            const bool isLineEnd = c == '\n' || (c == '\r' && !(i + 1 < text.size() && text[i + 1] == '\n'));

            if (inQuotes) {
                styles[i] = static_cast<char>(fieldStyle(column));
                if (c == '"') {
                    if (i + 1 < text.size() && text[i + 1] == '"') {
                        styles[i + 1 < length ? i + 1 : i] = static_cast<char>(fieldStyle(column));
                        ++i;
                    } else {
                        inQuotes = false;
                    }
                }
            } else if (text.compare(i, delimiter.size(), delimiter) == 0 && i + delimiter.size() <= length) {
                // Shown only between a shown field and the next shown field.
                const bool shown = seenShown && !isHidden(column + 1);
                for (size_t k = 0; k + 1 < delimiter.size(); ++k) {
                    styles[i + k] = static_cast<char>(shown ? CsvLexer::kDelimiterLeadStyle : CsvLexer::kHiddenStyle);
                }
                i += delimiter.size() - 1;
                styles[i] = static_cast<char>(shown ? CsvLexer::kDelimiterStyle : CsvLexer::kHiddenStyle);
                ++column;
                seenShown = seenShown || !isHidden(column);
                atFieldStart = true;
                continue;
            } else if (c == '\r' || c == '\n') {
                styles[i] = static_cast<char>(CsvLexer::kDelimiterStyle);
                if (isLineEnd) {
                    column = 0;
                    seenShown = !isHidden(0);
                    atFieldStart = true;
                }
            } else {
                styles[i] = static_cast<char>(fieldStyle(column));
                if (c == '"' && atFieldStart) {
                    inQuotes = true;
                }
            }
            atFieldStart = false;

            if (isLineEnd) {
                const Sci_Position lineOfChar = pAccess->LineFromPosition(start + static_cast<Sci_Position>(i));
                pAccess->SetLineState(lineOfChar, encodeState(inQuotes, inQuotes && seenShown, inQuotes ? column : 0));
                atFieldStart = !inQuotes;
            }
        }

        pAccess->StartStyling(start);
        pAccess->SetStyles(end - start, styles.data());
    }

    void SCI_METHOD Fold(Sci_PositionU, Sci_Position, int, Scintilla::IDocument *) override {}
    void *SCI_METHOD PrivateCall(int, void *) override { return nullptr; }
    int SCI_METHOD LineEndTypesSupported() override { return 0; }
    int SCI_METHOD AllocateSubStyles(int, int) override { return -1; }
    int SCI_METHOD SubStylesStart(int) override { return -1; }
    int SCI_METHOD SubStylesLength(int) override { return 0; }
    int SCI_METHOD StyleFromSubStyle(int subStyle) override { return subStyle; }
    int SCI_METHOD PrimaryStyleFromStyle(int style) override { return style; }
    void SCI_METHOD FreeSubStyles() override {}
    void SCI_METHOD SetIdentifiers(int, const char *) override {}
    int SCI_METHOD DistanceToSecondaryStyles() override { return 0; }
    const char *SCI_METHOD GetSubStyleBases() override { return ""; }

    int SCI_METHOD NamedStyles() override { return CsvLexer::kDelimiterLeadStyle + 1; }

    const char *SCI_METHOD NameOfStyle(int style) override
    {
        static constexpr const char *names[] = {
            "Delimiter", "Column1", "Column2", "Column3", "Column4", "Column5",
            "Column6", "Column7", "Column8", "Column9", "Column10", "Hidden", "DelimiterLead",
        };
        if (style < 0 || style >= static_cast<int>(std::size(names))) {
            return "";
        }
        return names[style];
    }

    const char *SCI_METHOD TagsOfStyle(int) override { return ""; }
    const char *SCI_METHOD DescriptionOfStyle(int style) override { return NameOfStyle(style); }
    const char *SCI_METHOD GetName() override { return CsvLexer::kLexerName; }
    int SCI_METHOD GetIdentifier() override { return 0; }

    const char *SCI_METHOD PropertyGet(const char *key) override
    {
        propertyValueStorage_.clear();
        if (key && std::string_view(key) == CsvLexer::kDelimiterProperty) {
            propertyValueStorage_ = delimiterProperty_;
        } else if (key && std::string_view(key) == CsvLexer::kHiddenColumnsProperty) {
            propertyValueStorage_ = hiddenProperty_;
        }
        return propertyValueStorage_.c_str();
    }
};

} // namespace

namespace CsvLexer
{
QColor columnBackground(int columnStyleIndex, const QColor &editorBackground)
{
    // Evenly spaced hues, ordered so neighbouring columns contrast.
    static constexpr int hues[kColumnStyleCount] = { 0, 200, 50, 270, 120, 320, 180, 30, 240, 90 };
    const int hue = hues[((columnStyleIndex % kColumnStyleCount) + kColumnStyleCount) % kColumnStyleCount];
    const bool dark = editorBackground.lightnessF() < 0.5;
    const QColor tint = QColor::fromHsl(hue, 200, dark ? 110 : 150);
    const qreal alpha = dark ? 0.30 : 0.35;
    return QColor::fromRgbF(
        editorBackground.redF() * (1 - alpha) + tint.redF() * alpha,
        editorBackground.greenF() * (1 - alpha) + tint.greenF() * alpha,
        editorBackground.blueF() * (1 - alpha) + tint.blueF() * alpha);
}
}

Scintilla::ILexer5 *createCsvLexer()
{
    return new CsvRainbowLexer();
}
