/*
 * Tests for CSV parsing, column sorting, column selection and the rainbow
 * CSV lexer.
 */
#include "csvcolumnaligner.h"
#include "csvdelimiterdialog.h"
#include "csvcolumnoutline.h"
#include "csveditor.h"
#include "csvlexer.h"
#include "csvutil.h"
#include "plugineditor.h"
#include "sciedit.h"

#include <Scintilla.h>

#include <QClipboard>
#include <QGuiApplication>
#include <QtTest/QtTest>

using namespace Qt::StringLiterals;

class CsvTest : public QObject
{
    Q_OBJECT

private:
    static SciEdit *createEditor(const QByteArray &text)
    {
        auto *edit = new SciEdit;
        edit->setText(text.constData());
        edit->setLexer(createCsvLexer(), QStringLiteral("csv"));
        edit->colourise(0, -1);
        return edit;
    }

    static QByteArray allText(SciEdit *e)
    {
        return e->get_text_range(0, e->textLength());
    }

    static QByteArray sorted(const QByteArray &text, int column, Csv::SortType type,
                             bool descending = false, bool header = false)
    {
        Csv::SortOptions o;
        o.column = column;
        o.type = type;
        o.descending = descending;
        o.hasHeader = header;
        return Csv::sortRecords(text, QByteArray(1, Csv::detectDelimiter(text)), o, "\n");
    }

private slots:
    void detectDelimiter_data()
    {
        QTest::addColumn<QByteArray>("text");
        QTest::addColumn<char>("expected");
        QTest::newRow("comma") << "a,b,c\n1,2,3\n"_ba << ',';
        QTest::newRow("semicolon with decimal commas") << "a;b;c\n1,5;2,5;3\n"_ba << ';';
        QTest::newRow("tab") << "a\tb\n1\t2\n"_ba << '\t';
        QTest::newRow("pipe") << "a|b|c\n1|2|3\n"_ba << '|';
        QTest::newRow("quoted comma ignored") << "\"x,y\";b\n\"1,2\";3\n"_ba << ';';
        QTest::newRow("none") << "hello\n"_ba << ',';
    }

    void detectDelimiter()
    {
        QFETCH(QByteArray, text);
        QFETCH(char, expected);
        QCOMPARE(Csv::detectDelimiter(text), expected);
    }

    void parseRecords()
    {
        const QByteArray text = "a,\"b,1\",c\r\n\"multi\nline\",\"q\"\"x\"\n,\n"_ba;
        const auto records = Csv::parseRecords(text, ",");
        QCOMPARE(records.size(), 3);
        QCOMPARE(records[0].fields.size(), 3);
        QCOMPARE(Csv::fieldValue(text, records[0].fields[1]), u"b,1"_s);
        QCOMPARE(records[1].fields.size(), 2);
        QCOMPARE(Csv::fieldValue(text, records[1].fields[0]), u"multi\nline"_s);
        QCOMPARE(Csv::fieldValue(text, records[1].fields[1]), u"q\"x"_s);
        QCOMPARE(records[2].fields.size(), 2);
        QCOMPARE(Csv::fieldValue(text, records[2].fields[0]), QString());
    }

    void columnAtOffset()
    {
        const QByteArray text = "aa,bb,cc"_ba;
        const auto records = Csv::parseRecords(text, ",");
        QCOMPARE(Csv::columnAtOffset(records[0], 0), 0);
        QCOMPARE(Csv::columnAtOffset(records[0], 2), 0); // on the delimiter
        QCOMPARE(Csv::columnAtOffset(records[0], 3), 1);
        QCOMPARE(Csv::columnAtOffset(records[0], 8), 2);
    }

    void parseNumber_data()
    {
        QTest::addColumn<QString>("text");
        QTest::addColumn<double>("expected");
        QTest::newRow("int") << u"42"_s << 42.0;
        QTest::newRow("neg") << u"-3.5"_s << -3.5;
        QTest::newRow("decimal comma") << u"3,25"_s << 3.25;
        QTest::newRow("thousands") << u"1,234,567"_s << 1234567.0;
        QTest::newRow("us") << u"1,234.5"_s << 1234.5;
        QTest::newRow("eu") << u"1.234,5"_s << 1234.5;
        QTest::newRow("space thousands") << u"1 234"_s << 1234.0;
        QTest::newRow("percent") << u"12%"_s << 12.0;
        QTest::newRow("exp") << u"1e3"_s << 1000.0;
    }

    void parseNumber()
    {
        QFETCH(QString, text);
        QFETCH(double, expected);
        const auto n = Csv::parseNumber(text);
        QVERIFY(n.has_value());
        QCOMPARE(*n, expected);
    }

    void parseNumberRejects()
    {
        QVERIFY(!Csv::parseNumber(u"abc"));
        QVERIFY(!Csv::parseNumber(u""));
        QVERIFY(!Csv::parseNumber(u"2024-01-02"));
        QVERIFY(!Csv::parseNumber(u"nan"));
    }

    void detectSortType()
    {
        QCOMPARE(Csv::detectSortType({ u"1"_s, u"10"_s, u""_s, u"2.5"_s }), Csv::SortType::Number);
        QCOMPARE(Csv::detectSortType({ u"2024-01-02"_s, u"2023-12-31T10:00:00"_s }), Csv::SortType::DateTime);
        QCOMPARE(Csv::detectSortType({ u"13/01/2024"_s, u"02/03/2024"_s }), Csv::SortType::DateTime);
        QCOMPARE(Csv::detectSortType({ u"apple"_s, u"10"_s }), Csv::SortType::Natural);
    }

    void dayFirstVsMonthFirst()
    {
        // 01/13 cannot be day-first, so the column is read month-first.
        const QStringList values = { u"01/13/2024"_s, u"02/01/2024"_s };
        const int format = Csv::detectDateTimeFormat(values);
        QVERIFY(format >= 0);
        QVERIFY(*Csv::parseDateTime(values[0], format) < *Csv::parseDateTime(values[1], format));
    }

    void sortNumber()
    {
        QCOMPARE(sorted("10\n9\n100\n\n-1\n"_ba, 0, Csv::SortType::Auto),
                 "-1\n9\n10\n100\n\n"_ba);
        QCOMPARE(sorted("10\n9\n100\n-1\n"_ba, 0, Csv::SortType::Number, true),
                 "100\n10\n9\n-1\n"_ba);
    }

    void sortTextModes()
    {
        const QByteArray text = "b10\nB2\na\nb2\n"_ba;
        QCOMPARE(sorted(text, 0, Csv::SortType::Text), "B2\na\nb10\nb2\n"_ba);
        QCOMPARE(sorted(text, 0, Csv::SortType::Natural), "a\nB2\nb2\nb10\n"_ba);
    }

    void sortDateTimeWithHeader()
    {
        const QByteArray text = "name;when\nx;2024-03-01\ny;2023-12-24 18:00\nz;2024-01-15\n"_ba;
        const auto records = Csv::parseRecords(text, ";");
        QVERIFY(Csv::guessHasHeader(text, records));
        QCOMPARE(sorted(text, 1, Csv::SortType::Auto, false, true),
                 "name;when\ny;2023-12-24 18:00\nz;2024-01-15\nx;2024-03-01\n"_ba);
    }

    void sortKeepsMultilineRecords()
    {
        const QByteArray text = "2,\"two\nlines\"\n1,one"_ba;
        QCOMPARE(sorted(text, 0, Csv::SortType::Number), "1,one\n2,\"two\nlines\""_ba);
    }

    void sortEmptyLast()
    {
        QCOMPARE(sorted("b\n\na\n"_ba, 0, Csv::SortType::Text, true), "b\na\n\n"_ba);
    }

    void lexerStylesColumns()
    {
        std::unique_ptr<SciEdit> e(createEditor("ab,\"c,d\",e\n\"x\ny\",z\n"_ba));
        QCOMPARE(e->lexerLanguage(), QByteArray(CsvLexer::kLexerName));
        const int col0 = CsvLexer::kFirstColumnStyle;
        QCOMPARE(e->styleAt(0), col0);
        QCOMPARE(e->styleAt(2), CsvLexer::kDelimiterStyle);
        QCOMPARE(e->styleAt(4), col0 + 1); // ',' inside quotes
        QCOMPARE(e->styleAt(9), col0 + 2);
        // Quoted field spanning a line break keeps its column on the next line.
        const sptr_t line2 = e->positionFromLine(2);
        QCOMPARE(e->styleAt(line2), col0);     // 'y'
        QCOMPARE(e->styleAt(line2 + 3), col0 + 1); // 'z'
    }

    void lexerColumnStylesWrap()
    {
        QByteArray text;
        for (int i = 0; i < CsvLexer::kColumnStyleCount + 2; ++i) {
            text += (i ? "," : "") + QByteArray::number(i);
        }
        std::unique_ptr<SciEdit> e(createEditor(text));
        const sptr_t lastField = text.lastIndexOf(',') + 1;
        QCOMPARE(e->styleAt(lastField), CsvLexer::kFirstColumnStyle + 1);
    }

    void columnBackgroundsDiffer()
    {
        const QColor bg(Qt::white);
        QVERIFY(CsvLexer::columnBackground(0, bg) != CsvLexer::columnBackground(1, bg));
        QVERIFY(CsvLexer::columnBackground(0, bg) != bg);
    }

    void selectColumn()
    {
        std::unique_ptr<SciEdit> e(createEditor("h1,h2\na,bb\nc\nd,e\n"_ba));
        e->gotoPos(e->positionFromLine(1) + 3); // in "bb"
        QCOMPARE(CsvEditor::currentColumn(e->pluginEditor()), 1);
        QCOMPARE(CsvEditor::selectColumn(e->pluginEditor(), 1), 3); // "c" row has no column 1
        QCOMPARE(e->selections(), 3);
        QCOMPARE(e->mainSelection(), 1);
        QCOMPARE(e->get_text_range(e->selectionNStart(1), e->selectionNEnd(1)), "bb"_ba);
        QCOMPARE(CsvEditor::selectColumn(e->pluginEditor(), 1, true), 2);
    }

    void sortByColumnInEditor()
    {
        std::unique_ptr<SciEdit> e(createEditor("id,name\n3,c\n1,a\n2,b\n"_ba));
        Csv::SortOptions o;
        o.column = 0;
        o.hasHeader = CsvEditor::guessHasHeader(e->pluginEditor());
        QVERIFY(o.hasHeader);
        QVERIFY(CsvEditor::sortByColumn(e->pluginEditor(), o));
        QCOMPARE(allText(e.get()), "id,name\n1,a\n2,b\n3,c\n"_ba);
        e->undo();
        QCOMPARE(allText(e.get()), "id,name\n3,c\n1,a\n2,b\n"_ba);
    }

    // Fields starting with right-to-left text used to measure as ~0 px wide
    // on Qt, so the next fields were drawn over them (see
    // cmake/patches/scintilla/qt-rtl-text-measure.patch).
    void rightToLeftFieldsDoNotOverlap()
    {
        const QByteArray line = "2,\xd8\xa3\xd8\xad\xd9\x85\xd8\xaf \xd9\x85\xd8\xad\xd9\x85\xd8\xaf,"
                                "Arabiska,\xd9\x85\xd8\xb1\xd8\xad\xd8\xa8\xd8\xa7!,890.0\n"_ba;
        QList<sptr_t> fieldStarts;
        for (qsizetype i = 0; i < line.size(); ++i) {
            if (i == 0 || line[i - 1] == ',') {
                fieldStarts.append(i);
            }
        }
        fieldStarts.append(line.size() - 1); // end of line

        auto positions = [&](bool csv) {
            std::unique_ptr<SciEdit> e(new SciEdit);
            e->setText(line.constData());
            if (csv) {
                e->setLexer(createCsvLexer(), QStringLiteral("csv"));
                e->colourise(0, -1);
            }
            e->resize(900, 100);
            e->show();
            QList<int> xs;
            for (sptr_t pos : fieldStarts) {
                xs.append(int(e->pointXFromPosition(pos)));
            }
            return xs;
        };

        const QList<int> plain = positions(false);
        const QList<int> styled = positions(true);
        for (qsizetype i = 1; i < styled.size(); ++i) {
            QVERIFY2(styled[i] > styled[i - 1], qPrintable(u"field %1 starts at %2, before field %3 at %4"_s
                                                               .arg(i).arg(styled[i]).arg(i - 1).arg(styled[i - 1])));
            QVERIFY(std::abs(styled[i] - plain[i]) <= 2);
        }
    }

    void lexerHidesColumns()
    {
        // Columns: 0 a, 1 bb, 2 c, 3 dd. Hide 1 and 2: shown text is "a,dd".
        std::unique_ptr<SciEdit> e(createEditor("a,bb,c,dd\n"_ba));
        e->setProperty(CsvLexer::kHiddenColumnsProperty, "1,2");
        e->colourise(0, -1);
        const int hidden = CsvLexer::kHiddenStyle;
        const int col0 = CsvLexer::kFirstColumnStyle;
        const QList<int> expected = {
            col0,                    // a
            hidden,                  // , before hidden column 1
            hidden, hidden,          // bb
            hidden,                  // ,
            hidden,                  // c
            CsvLexer::kDelimiterStyle, // , between c (hidden) and dd: shown, separates a and dd
            col0 + 3, col0 + 3,      // dd keeps its own column colour
        };
        for (int i = 0; i < expected.size(); ++i) {
            QVERIFY2(e->styleAt(i) == expected[i], qPrintable(u"pos %1: %2 != %3"_s.arg(i).arg(e->styleAt(i)).arg(expected[i])));
        }
    }

    void lexerHidesFirstColumn()
    {
        // Hiding the first column also hides the delimiter after it.
        std::unique_ptr<SciEdit> e(createEditor("a,b,c\n"_ba));
        e->setProperty(CsvLexer::kHiddenColumnsProperty, "0");
        e->colourise(0, -1);
        QCOMPARE(e->styleAt(0), CsvLexer::kHiddenStyle);
        QCOMPARE(e->styleAt(1), CsvLexer::kHiddenStyle);
        QCOMPARE(e->styleAt(2), CsvLexer::kFirstColumnStyle + 1);
        QCOMPARE(e->styleAt(3), CsvLexer::kDelimiterStyle);
    }

    void lexerHidesMultilineField()
    {
        // A quoted field spanning lines stays hidden on its second line, and
        // the delimiter after it is shown (a was shown before it).
        std::unique_ptr<SciEdit> e(createEditor("a,\"x\ny\",c\nd,e,f\n"_ba));
        e->setProperty(CsvLexer::kHiddenColumnsProperty, "1");
        e->colourise(0, -1);
        const sptr_t line1 = e->positionFromLine(1);
        QCOMPARE(e->styleAt(line1), CsvLexer::kHiddenStyle);          // y
        QCOMPARE(e->styleAt(line1 + 1), CsvLexer::kHiddenStyle);      // closing quote
        QCOMPARE(e->styleAt(line1 + 2), CsvLexer::kDelimiterStyle);   // , before c
        QCOMPARE(e->styleAt(line1 + 3), CsvLexer::kFirstColumnStyle + 2);
        const sptr_t line2 = e->positionFromLine(2);
        QCOMPARE(e->styleAt(line2), CsvLexer::kFirstColumnStyle);     // d
        QCOMPARE(e->styleAt(line2 + 2), CsvLexer::kHiddenStyle);      // e
    }

    void hiddenColumnsRoundTrip()
    {
        std::unique_ptr<SciEdit> e(createEditor("a,b,c\n"_ba));
        QVERIFY(CsvEditor::isCsvLexer(e->pluginEditor()));
        QVERIFY(CsvEditor::hiddenColumns(e->pluginEditor()).isEmpty());
        CsvEditor::setHiddenColumns(e->pluginEditor(), { 2, 0 });
        QCOMPARE(CsvEditor::hiddenColumns(e->pluginEditor()), (QList<int>{ 0, 2 }));
        QCOMPARE(e->styleAt(0), CsvLexer::kHiddenStyle);
        CsvEditor::setHiddenColumns(e->pluginEditor(), {});
        QCOMPARE(e->styleAt(0), CsvLexer::kFirstColumnStyle);
        // Text is never changed.
        QCOMPARE(allText(e.get()), "a,b,c\n"_ba);
    }

    void fieldsInLine()
    {
        const QList<Csv::LineField> f = Csv::fieldsInLine("a,\"b,c\",,d", ",");
        QCOMPARE(f.size(), 4);
        QCOMPARE(f[1].column, 1);
        QCOMPARE(f[1].start, 2);
        QCOMPARE(f[1].end, 7);   // quotes included
        QCOMPARE(f[2].start, f[2].end); // empty field
        QCOMPARE(f[3].column, 3);
        // Continuing a quoted field from the previous line, in column 2.
        const QList<Csv::LineField> g = Csv::fieldsInLine("y\",z", ",", true, 2);
        QCOMPARE(g.size(), 2);
        QCOMPARE(g[0].column, 2);
        QCOMPARE(g[0].end, 2);
        QCOMPARE(g[1].column, 3);
    }

    void columnAtPositionAndCells()
    {
        //                                    0123456 789
        std::unique_ptr<SciEdit> e(createEditor("id,name,\"multi\nline\",x\n1,Bo,c,d\n"_ba));
        Pn::Editor *pe = e->pluginEditor();
        QCOMPARE(CsvEditor::columnAtPosition(pe, 0, ","), 0);
        QCOMPARE(CsvEditor::columnAtPosition(pe, 2, ","), 0); // right after "id"
        QCOMPARE(CsvEditor::columnAtPosition(pe, 3, ","), 1);
        const sptr_t line1 = e->positionFromLine(1);
        QCOMPARE(CsvEditor::columnAtPosition(pe, line1 + 1, ","), 2); // in "line"
        QCOMPARE(CsvEditor::columnAtPosition(pe, line1 + 7, ","), 3); // x
        const sptr_t line2 = e->positionFromLine(2);
        QCOMPARE(CsvEditor::columnAtPosition(pe, line2 + 3, ","), 1); // Bo

        const QList<CsvEditor::Cell> cells = CsvEditor::cellsInLines(pe, 2, 0, 2, ",");
        QCOMPARE(cells.size(), 3); // both parts of the multi-line field, and "c"
        QCOMPARE(e->get_text_range(int(cells[0].start), int(cells[0].end)), "\"multi"_ba);
        QCOMPARE(e->get_text_range(int(cells[1].start), int(cells[1].end)), "line\""_ba);
        QCOMPARE(e->get_text_range(int(cells[2].start), int(cells[2].end)), "c"_ba);
    }

    void outlineCurrentColumn()
    {
        std::unique_ptr<SciEdit> e(createEditor("ID,Name,Lang\n1,Anna,sv\n2,Bo,en\n"_ba));
        e->resize(600, 300);
        Pn::Editor *pe = e->pluginEditor();
        CsvColumnOutline outline;
        auto outlined = [&]() {
            QList<QByteArray> texts;
            for (const auto &[start, end] : outline.outlinedCells(pe)) {
                texts.append(e->get_text_range(int(start), int(end)));
            }
            return texts;
        };

        e->gotoPos(4); // in "Name"
        outline.update(pe, true);
        QCOMPARE(outlined(), (QList<QByteArray>{ "Name", "Anna", "Bo" }));

        e->gotoPos(e->positionFromLine(2) + 6); // in "en"
        outline.update(pe, true);
        QCOMPARE(outlined(), (QList<QByteArray>{ "Lang", "sv", "en" }));

        // Hidden column: no outline.
        CsvEditor::setHiddenColumns(pe, { 2 });
        outline.update(pe, true, true);
        QVERIFY(outlined().isEmpty());
        CsvEditor::setHiddenColumns(pe, {});

        // Disabled: removed.
        outline.update(pe, true, true);
        QCOMPARE(outlined().size(), 3);
        outline.update(pe, false);
        QVERIFY(outlined().isEmpty());

        // Not the CSV lexer: removed too.
        outline.update(pe, true, true);
        e->setILexer(0);
        outline.update(pe, true);
        QVERIFY(outlined().isEmpty());
    }

    void outlineDrawsSidesOnly()
    {
        // Two rows of the same cell width: the outline is two vertical lines
        // at the cell's left and right; no line between the rows.
        std::unique_ptr<SciEdit> e(createEditor("a,bbbb,c\na,bbbb,c\n"_ba));
        e->styleSetBack(STYLE_DEFAULT, 0xFFFFFF);
        e->styleSetFore(STYLE_DEFAULT, 0x000000);
        for (int s = 0; s <= CsvLexer::kHiddenStyle; ++s) {
            e->styleSetBack(s, 0xFFFFFF);
            e->styleSetFore(s, 0xFFFFFF); // text invisible: only the outline is dark
        }
        e->setMarginWidthN(0, 0);
        e->setMarginWidthN(1, 0);
        e->setCaretStyle(CARETSTYLE_INVISIBLE);
        e->setCaretLineVisible(false);
        e->resize(400, 200);
        e->show();
        QVERIFY(QTest::qWaitForWindowExposed(e.get()));
        e->gotoPos(3);
        CsvColumnOutline outline;
        outline.update(e->pluginEditor(), true);
        QTest::qWait(50);
        const QImage img = e->grab().toImage();

        const int left = int(e->pointXFromPosition(2));
        const int right = int(e->pointXFromPosition(6));
        const int top = int(e->pointYFromPosition(2));
        const int bottom = int(e->pointYFromPosition(e->positionFromLine(1))) + int(e->textHeight(1));
        auto dark = [&](int x, int y) { return qGray(img.pixel(x, y)) < 160; };
        auto darkInColumn = [&](int x) {
            int n = 0;
            for (int y = top; y < bottom; ++y) n += dark(x, y);
            return n;
        };
        // Sides: a dark line within a pixel of each edge, over both rows.
        const int leftLine = qMax(darkInColumn(left - 1), darkInColumn(left));
        const int rightLine = qMax(darkInColumn(right), darkInColumn(right + 1));
        QVERIFY2(leftLine >= (bottom - top) - 2, qPrintable(u"left %1 of %2"_s.arg(leftLine).arg(bottom - top)));
        QVERIFY2(rightLine >= (bottom - top) - 2, qPrintable(u"right %1 of %2"_s.arg(rightLine).arg(bottom - top)));
        // No top, bottom or between-row lines inside the cell.
        const int midX = (left + right) / 2;
        for (int y = qMax(0, top - 2); y < qMin(img.height(), bottom + 2); ++y) {
            QVERIFY2(!dark(midX, y), qPrintable(u"dark pixel inside at y=%1"_s.arg(y)));
        }
    }

    void scintillaTabstopAdvance()
    {
        // The Scintilla extension on its own: after a character in a flagged
        // style, text continues at the line's n-th tab stop.
        std::unique_ptr<SciEdit> e(new SciEdit);
        e->setText("a,b,c\n");
        e->resize(400, 100);
        e->show();
        e->send(SCI_STARTSTYLING, 0);
        e->send(SCI_SETSTYLING, 1, 1); // a
        e->send(SCI_SETSTYLING, 1, 2); // ,
        e->send(SCI_SETSTYLING, 1, 1); // b
        e->send(SCI_SETSTYLING, 1, 2); // ,
        e->send(SCI_SETSTYLING, 1, 1); // c
        QCOMPARE(e->send(SCI_STYLEGETTABSTOPADVANCE, 2), 0);
        e->send(SCI_STYLESETTABSTOPADVANCE, 2, 1);
        QCOMPARE(e->send(SCI_STYLEGETTABSTOPADVANCE, 2), 1);
        const int bBefore = int(e->pointXFromPosition(2));
        const int origin = int(e->pointXFromPosition(0));
        e->send(SCI_ADDTABSTOP, 0, 100);
        e->send(SCI_ADDTABSTOP, 0, 150);
        // The layout follows the new stops without other changes.
        QCOMPARE(int(e->pointXFromPosition(2)) - origin, 100);
        QCOMPARE(int(e->pointXFromPosition(4)) - origin, 150);
        // A stop left of the text changes nothing.
        e->send(SCI_CLEARTABSTOPS, 0);
        e->send(SCI_ADDTABSTOP, 0, 1);
        QCOMPARE(int(e->pointXFromPosition(2)), bBefore);
    }

    void alignColumns()
    {
        //                                  rows: "1" "Anna", "22" "Bo", "333" "Cecilia"
        std::unique_ptr<SciEdit> e(createEditor("ID,Name,Lang\n1,Anna,sv\n22,Bo,en\n333,Cecilia,fi\n"_ba));
        e->resize(600, 300);
        e->show();
        Pn::Editor *pe = e->pluginEditor();
        auto fieldX = [&](int line, int column) {
            sptr_t lineStart = 0;
            const auto fields = CsvEditor::fieldsOnLine(pe, line, ",", &lineStart);
            return int(e->pointXFromPosition(lineStart + fields[column].start));
        };
        const QByteArray before = allText(e.get());
        QVERIFY(fieldX(1, 1) != fieldX(3, 1));

        CsvColumnAligner aligner;
        aligner.update(pe, true, 40);
        for (int column : { 1, 2 }) {
            for (int line = 1; line < 4; ++line) {
                QCOMPARE(fieldX(line, column), fieldX(0, column));
            }
        }
        // The widest cell ("Cecilia") is followed by its delimiter and a space.
        QVERIFY(fieldX(0, 2) > fieldX(3, 1) + int(e->textWidth(CsvLexer::kFirstColumnStyle, "Cecilia,")));
        QCOMPARE(allText(e.get()), before); // view only

        // Width limit of 5 characters: "Cecilia" no longer fits; its row's
        // next column is pushed right, the others stay aligned.
        aligner.update(pe, true, 5);
        QCOMPARE(fieldX(1, 2), fieldX(0, 2));
        QCOMPARE(fieldX(2, 2), fieldX(0, 2));
        QVERIFY(fieldX(3, 2) > fieldX(0, 2));

        // Hidden middle column: the last column aligns right after the first.
        // (The plugin registers kHiddenStyle as invisible; do that by hand.)
        e->styleSetVisible(CsvLexer::kHiddenStyle, false);
        CsvEditor::setHiddenColumns(pe, { 1 });
        aligner.update(pe, true, 40);
        for (int line = 1; line < 4; ++line) {
            QCOMPARE(fieldX(line, 2), fieldX(0, 2));
        }
        QCOMPARE(aligner.columnStarts(pe)[1], -1);
        CsvEditor::setHiddenColumns(pe, {});

        // Off: back to the plain layout.
        aligner.update(pe, false, 40);
        QVERIFY(fieldX(1, 1) != fieldX(3, 1));
        QCOMPARE(e->send(SCI_STYLEGETTABSTOPADVANCE, CsvLexer::kDelimiterStyle), 0);
    }

    void alignColumnsRightToLeft()
    {
        // Arabic cells are measured like any other: the next column still lines up.
        std::unique_ptr<SciEdit> e(createEditor("a,x\n\xd9\x85\xd8\xb1\xd8\xad\xd8\xa8\xd8\xa7,y\n"_ba));
        e->resize(600, 200);
        e->show();
        Pn::Editor *pe = e->pluginEditor();
        CsvColumnAligner aligner;
        aligner.update(pe, true, 40);
        sptr_t s0 = 0, s1 = 0;
        const auto f0 = CsvEditor::fieldsOnLine(pe, 0, ",", &s0);
        const auto f1 = CsvEditor::fieldsOnLine(pe, 1, ",", &s1);
        QCOMPARE(int(e->pointXFromPosition(s0 + f0[1].start)), int(e->pointXFromPosition(s1 + f1[1].start)));
    }

    void delimiterDialog()
    {
        // Preselects the forced delimiter; "Other" round-trips escapes.
        QCOMPARE(CsvDelimiterDialog(""_ba, ";"_ba).delimiter(), QByteArray());
        QCOMPARE(CsvDelimiterDialog(";"_ba, ","_ba).delimiter(), ";"_ba);
        QCOMPARE(CsvDelimiterDialog("\t"_ba, ","_ba).delimiter(), "\t"_ba);
        QCOMPARE(CsvDelimiterDialog("\t|"_ba, ","_ba).delimiter(), "\t|"_ba);
        QCOMPARE(CsvDelimiterDialog::describe("\t"), CsvDelimiterDialog::tr("Tab"));
        QCOMPARE(CsvDelimiterDialog::describe("::"), u"\u201C::\u201D"_s);
    }

    void delimiterProperty()
    {
        QCOMPARE(Csv::delimiterFromProperty(""), QByteArray());
        QCOMPARE(Csv::delimiterFromProperty("tab"), "\t"_ba);
        QCOMPARE(Csv::delimiterFromProperty("\\t"), "\t"_ba);
        QCOMPARE(Csv::delimiterFromProperty("::"), "::"_ba);
        QCOMPARE(Csv::delimiterFromProperty("\\t|"), "\t|"_ba);
        QCOMPARE(Csv::delimiterFromProperty("a\\\\b"), "a\\b"_ba);
        QCOMPARE(Csv::delimiterFromProperty("x\ny"), "xy"_ba);
        for (const QByteArray d : { ","_ba, "\t"_ba, "::"_ba, "\t|"_ba, "a\\b"_ba, "\\t"_ba }) {
            QCOMPARE(Csv::delimiterFromProperty(Csv::delimiterToProperty(d)), d);
        }
    }

    void multiCharacterDelimiter()
    {
        const QByteArray text = "a::\"b::c\"::d\n1::2::3\n";
        const auto records = Csv::parseRecords(text, "::");
        QCOMPARE(records.size(), 2);
        QCOMPARE(records[0].fields.size(), 3);
        QCOMPARE(Csv::fieldValue(text, records[0].fields[1]), u"b::c"_s);
        QCOMPARE(Csv::fieldValue(text, records[1].fields[2]), u"3"_s);
        const auto f = Csv::fieldsInLine("x::yy::z", "::");
        QCOMPARE(f.size(), 3);
        QCOMPARE(f[1].start, 3);
        QCOMPARE(f[1].end, 5);
        // Sorting keeps the delimiter.
        Csv::SortOptions o;
        o.column = 1;
        o.type = Csv::SortType::Number;
        QCOMPARE(Csv::sortRecords("a::2\nb::1\n", "::", o, "\n"), "b::1\na::2\n"_ba);
    }

    void forcedDelimiterInEditor()
    {
        // Detected as ',', forced to "::".
        std::unique_ptr<SciEdit> e(createEditor("a,b::c,d\nx,y::z,w\n"_ba));
        Pn::Editor *pe = e->pluginEditor();
        QCOMPARE(CsvEditor::delimiter(pe), ","_ba);
        QVERIFY(CsvEditor::forcedDelimiter(pe).isEmpty());
        CsvEditor::setForcedDelimiter(pe, "::");
        QCOMPARE(CsvEditor::forcedDelimiter(pe), "::"_ba);
        QCOMPARE(CsvEditor::delimiter(pe), "::"_ba);
        // "a,b" is column 0; the first ':' is a lead character, the second
        // the delimiter proper; "c,d" is column 1.
        QCOMPARE(e->styleAt(1), CsvLexer::kFirstColumnStyle);
        QCOMPARE(e->styleAt(3), CsvLexer::kDelimiterLeadStyle);
        QCOMPARE(e->styleAt(4), CsvLexer::kDelimiterStyle);
        QCOMPARE(e->styleAt(5), CsvLexer::kFirstColumnStyle + 1);
        QCOMPARE(CsvEditor::columnCount(pe), 2);
        // Tab, and back to detection.
        CsvEditor::setForcedDelimiter(pe, "\t");
        QCOMPARE(pe->lexerProperty(CsvLexer::kDelimiterProperty), QByteArray("\\t"));
        QCOMPARE(e->styleAt(4), CsvLexer::kFirstColumnStyle);
        CsvEditor::setForcedDelimiter(pe, {});
        QCOMPARE(e->styleAt(1), CsvLexer::kDelimiterStyle);
    }

    void alignWithMultiCharacterDelimiter()
    {
        std::unique_ptr<SciEdit> e(createEditor("a::x\nlonger::y\n"_ba));
        e->resize(600, 200);
        e->show();
        Pn::Editor *pe = e->pluginEditor();
        CsvEditor::setForcedDelimiter(pe, "::");
        CsvColumnAligner aligner;
        aligner.update(pe, true, 40);
        QCOMPARE(int(e->pointXFromPosition(3)), int(e->pointXFromPosition(e->positionFromLine(1) + 8)));
    }

    void copyLeavesOutHiddenColumns()
    {
        std::unique_ptr<SciEdit> e(createEditor("ID,Name,Lang,Text\n1,Anna,sv,Hej\n2,Bo,en,\"Hi, you\"\n"_ba));
        // Without hidden text, copy is Scintilla's regular copy.
        bool hasHidden = true;
        e->selectAll();
        QCOMPARE(e->visibleSelectionText(&hasHidden), allText(e.get()));
        QVERIFY(!hasHidden);

        // The plugin registers kHiddenStyle as invisible; do that by hand here.
        e->styleSetVisible(CsvLexer::kHiddenStyle, false);
        CsvEditor::setHiddenColumns(e->pluginEditor(), { 1, 2 });

        e->selectAll();
        QCOMPARE(e->visibleSelectionText(&hasHidden), "ID,Text\n1,Hej\n2,\"Hi, you\"\n"_ba);
        QVERIFY(hasHidden);

        // One row.
        e->setSelection(e->lineEndPosition(1), e->positionFromLine(1));
        QCOMPARE(e->visibleSelectionText(), "1,Hej"_ba);

        // Through the clipboard.
        e->copyVisible();
        QTRY_COMPARE(QGuiApplication::clipboard()->text(), u"1,Hej"_s);

        // Ctrl+C in the editor takes the same path.
        e->setSelection(e->lineEndPosition(2), e->positionFromLine(2));
        e->show();
        QTest::keyClick(e.get(), Qt::Key_C, Qt::ControlModifier);
        QTRY_COMPARE(QGuiApplication::clipboard()->text(), u"2,\"Hi, you\""_s);
    }

    void sortSelectedLinesOnly()
    {
        std::unique_ptr<SciEdit> e(createEditor("9\n3\n2\n1\n0\n"_ba));
        e->setSelection(e->positionFromLine(3), e->positionFromLine(1));
        Csv::SortOptions o;
        QVERIFY(CsvEditor::sortByColumn(e->pluginEditor(), o));
        QCOMPARE(allText(e.get()), "9\n2\n3\n1\n0\n"_ba);
    }
};

QTEST_MAIN(CsvTest)
#include "csv_test.moc"
