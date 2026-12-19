/*
 * Tests for carrying the view position from one editor to another (a tab
 * moved or cloned into another view). The top of the view is kept as a
 * document line, so it survives a different word wrap in the target editor.
 */
#include "document.h"
#include "sciedit.h"

#include <Scintilla.h>

#include <QSaveFile>
#include <QTemporaryDir>

#include <QtTest/QtTest>

using namespace Qt::StringLiterals;

namespace {

constexpr sptr_t kTopDocLine = 100;

bool writeFileBytes(const QString &path, const QByteArray &data)
{
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly)) {
        return false;
    }
    file.write(data);
    return file.commit();
}

QString sampleText()
{
    // Every line is long enough to wrap in the editors used below.
    QString text;
    for (int i = 0; i < 200; ++i) {
        text += u"line %1 the quick brown fox jumps over the lazy dog again and again and again\n"_s.arg(i);
    }
    return text;
}

QString longerText()
{
    // Same lines, but each one wraps into more sub-lines.
    QString text;
    for (int i = 0; i < 200; ++i) {
        text += u"line %1 the quick brown fox jumps over the lazy dog again and again and again and again and again\n"_s.arg(i);
    }
    return text;
}

// Scintilla wraps the lines while painting, and the top line is verified
// after each paint: paint a few times so that the top of the view is laid out.
void settle(SciEdit *editor)
{
    for (int i = 0; i < 4; ++i) {
        editor->grab();
        QCoreApplication::processEvents();
    }
}

void prepare(SciEdit *editor, int width, sptr_t wrapMode)
{
    editor->resize(width, 300);
    editor->setWrapMode(wrapMode);
    const QString text = sampleText();
    editor->setText(text.toUtf8().constData());
}

// The display line a document line starts at.
sptr_t topOf(SciEdit *editor, sptr_t docLine)
{
    return editor->visibleFromDocLine(docLine);
}

// An editor that shows the text wrapped at the given width, scrolled to the
// given sub-line of kTopDocLine.
void prepareSource(SciEdit *editor, int width, sptr_t subLine)
{
    prepare(editor, width, SC_WRAP_WORD);
    settle(editor);
    editor->setFirstVisibleLine(topOf(editor, kTopDocLine));
    settle(editor);
    editor->lineScroll(0, subLine);
    settle(editor);
}

} // namespace

class ViewPositionTest : public QObject
{
    Q_OBJECT

private slots:
    void topLineSurvivesAnotherWrap();
    void subLineIsKeptOnlyForTheSameWrap();
    void selectionIsCarried();
    void withoutWrapNothingIsDeferred();
    void topLineStaysWhenLaidOutLate();
    void replacedContentKeepsTheTopLine();
    void reloadKeepsTheTopLine();
    void positionsBeyondTheEndAreClamped();
};

void ViewPositionTest::topLineSurvivesAnotherWrap()
{
    SciEdit source;
    prepareSource(&source, 480, 0);
    const SciEdit::ViewPosition pos = source.viewPosition();

    // The source has to be wrapped, otherwise this test proves nothing
    QVERIFY(pos.firstVisibleWrapCount > 1);
    QCOMPARE(pos.firstVisibleDocLine, kTopDocLine);

    // A new editor of another width, like a view that has just been created
    SciEdit narrowTarget;
    prepare(&narrowTarget, 240, SC_WRAP_WORD);
    narrowTarget.restoreViewPosition(pos);
    settle(&narrowTarget);

    // It is wrapped (more than the source), and the same line is on top.
    // Copying the display line instead would end up further down the text.
    QVERIFY(topOf(&narrowTarget, kTopDocLine) > topOf(&source, kTopDocLine));
    QCOMPARE(narrowTarget.docLineFromVisible(narrowTarget.firstVisibleLine()), kTopDocLine);
}

void ViewPositionTest::subLineIsKeptOnlyForTheSameWrap()
{
    SciEdit source;
    prepareSource(&source, 480, 1);
    const SciEdit::ViewPosition pos = source.viewPosition();
    QVERIFY(pos.firstVisibleWrapCount > 1);
    QCOMPARE(pos.firstVisibleDocLine, kTopDocLine);
    QCOMPARE(pos.firstVisibleSubLine, 1);

    // Wrapped the same way (a new editor of the same width): the same
    // sub-line is on top again
    SciEdit sameWidth;
    prepare(&sameWidth, 480, SC_WRAP_WORD);
    sameWidth.restoreViewPosition(pos);
    settle(&sameWidth);
    QCOMPARE(sameWidth.wrapCount(kTopDocLine), pos.firstVisibleWrapCount);
    QCOMPARE(sameWidth.docLineFromVisible(sameWidth.firstVisibleLine()), kTopDocLine);
    QCOMPARE(sameWidth.firstVisibleLine(), topOf(&sameWidth, kTopDocLine) + 1);

    // Wrapped differently: the sub-line does not exist there, the line is aligned
    SciEdit narrower;
    prepare(&narrower, 240, SC_WRAP_WORD);
    narrower.restoreViewPosition(pos);
    settle(&narrower);
    QVERIFY(narrower.wrapCount(kTopDocLine) != pos.firstVisibleWrapCount);
    QCOMPARE(narrower.docLineFromVisible(narrower.firstVisibleLine()), kTopDocLine);
    QCOMPARE(narrower.firstVisibleLine(), topOf(&narrower, kTopDocLine));
}

void ViewPositionTest::selectionIsCarried()
{
    SciEdit source;
    prepareSource(&source, 480, 0);

    // A rectangular selection across several lines
    const sptr_t rectAnchor = source.positionFromLine(kTopDocLine + 2) + 4;
    const sptr_t rectCaret = source.positionFromLine(kTopDocLine + 6) + 30;
    source.setRectangularSelectionAnchor(rectAnchor);
    source.setRectangularSelectionCaret(rectCaret);
    source.cancel();
    SciEdit::ViewPosition pos = source.viewPosition();
    QCOMPARE(pos.selectionMode, SC_SEL_RECTANGLE);

    SciEdit target;
    prepare(&target, 240, SC_WRAP_WORD);
    target.restoreViewPosition(pos);
    settle(&target);

    QCOMPARE(target.selectionMode(), SC_SEL_RECTANGLE);
    QCOMPARE(target.rectangularSelectionAnchor(), rectAnchor);
    QCOMPARE(target.rectangularSelectionCaret(), rectCaret);
    QCOMPARE(target.docLineFromVisible(target.firstVisibleLine()), kTopDocLine);

    // A plain selection
    source.setSelectionMode(SC_SEL_STREAM);
    source.setSel(source.positionFromLine(kTopDocLine + 8) + 12, source.positionFromLine(kTopDocLine + 7) + 3);
    pos = source.viewPosition();
    QCOMPARE(pos.selectionMode, SC_SEL_STREAM);

    SciEdit streamTarget;
    prepare(&streamTarget, 240, SC_WRAP_WORD);
    streamTarget.restoreViewPosition(pos);

    QCOMPARE(streamTarget.anchor(), pos.anchor);
    QCOMPARE(streamTarget.currentPos(), pos.caret);
    QCOMPARE(streamTarget.selectionMode(), SC_SEL_STREAM);
}

void ViewPositionTest::withoutWrapNothingIsDeferred()
{
    SciEdit source;
    SciEdit target;
    prepare(&source, 480, SC_WRAP_NONE);
    prepare(&target, 480, SC_WRAP_NONE);
    settle(&source);

    source.setFirstVisibleLine(kTopDocLine);
    source.setXOffset(60);
    settle(&source);
    const SciEdit::ViewPosition pos = source.viewPosition();
    QCOMPARE(pos.firstVisibleDocLine, kTopDocLine);
    QCOMPARE(pos.firstVisibleSubLine, 0);
    const sptr_t sourceXOffset = source.xOffset();
    QVERIFY(sourceXOffset > 0);

    target.restoreViewPosition(pos);

    // Display lines are document lines here: everything is in place at once
    QCOMPARE(target.firstVisibleLine(), kTopDocLine);
    QCOMPARE(target.xOffset(), sourceXOffset);
}

void ViewPositionTest::topLineStaysWhenLaidOutLate()
{
    // An editor may get its queued work done before it has its size, so that
    // its lines are not wrapped although word wrap is on. The top line must
    // still be the saved document line then: a sub-line would be a whole
    // line. (Whether the lines are wrapped depends on the platform; the
    // top line has to be right in both cases.)
    SciEdit source;
    prepareSource(&source, 480, 1);
    const SciEdit::ViewPosition pos = source.viewPosition();
    QCOMPARE(pos.firstVisibleDocLine, kTopDocLine);
    QCOMPARE(pos.firstVisibleSubLine, 1);

    SciEdit lateTarget;
    prepare(&lateTarget, 480, SC_WRAP_WORD);
    QCoreApplication::processEvents();
    lateTarget.restoreViewPosition(pos);
    settle(&lateTarget);

    QCOMPARE(lateTarget.docLineFromVisible(lateTarget.firstVisibleLine()), kTopDocLine);
}

void ViewPositionTest::replacedContentKeepsTheTopLine()
{
    // Like a file read again into the same editor: the text is new, and its
    // lines wrap differently.
    SciEdit editor;
    prepare(&editor, 480, SC_WRAP_WORD);
    settle(&editor);
    editor.setFirstVisibleLine(topOf(&editor, kTopDocLine));
    editor.setSel(editor.positionFromLine(kTopDocLine + 8) + 12, editor.positionFromLine(kTopDocLine + 7) + 3);
    settle(&editor);
    const SciEdit::ViewPosition pos = editor.viewPosition();
    QCOMPARE(pos.firstVisibleDocLine, kTopDocLine);

    const QString longer = longerText();
    editor.setText(longer.toUtf8().constData());
    editor.restoreViewPosition(pos);
    settle(&editor);

    QCOMPARE(editor.docLineFromVisible(editor.firstVisibleLine()), kTopDocLine);
    QCOMPARE(editor.anchor(), pos.anchor);
    QCOMPARE(editor.currentPos(), pos.caret);
}

void ViewPositionTest::reloadKeepsTheTopLine()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath(u"reload.txt"_s);
    QVERIFY(writeFileBytes(path, sampleText().toUtf8()));

    SciEdit editor;
    editor.resize(480, 300);
    editor.setWrapMode(SC_WRAP_WORD);

    Document doc;
    doc.filePath = path;
    doc.untitled = false;
    doc.addEditorReference(&editor); // loads the file into the editor
    settle(&editor);

    editor.setFirstVisibleLine(topOf(&editor, kTopDocLine));
    settle(&editor);
    QCOMPARE(editor.docLineFromVisible(editor.firstVisibleLine()), kTopDocLine);

    // The file changes on disk: its lines wrap more now
    QVERIFY(writeFileBytes(path, longerText().toUtf8()));

    QVERIFY(doc.reload());
    settle(&editor);

    QCOMPARE(editor.docLineFromVisible(editor.firstVisibleLine()), kTopDocLine);
}

void ViewPositionTest::positionsBeyondTheEndAreClamped()
{
    // The text got shorter since the position was saved
    SciEdit editor;
    prepare(&editor, 480, SC_WRAP_NONE);
    SciEdit::ViewPosition pos;
    pos.anchor = 500000;
    pos.caret = 600000;
    pos.firstVisibleDocLine = 5000;
    settle(&editor);

    editor.restoreViewPosition(pos);

    QCOMPARE(editor.anchor(), editor.length());
    QCOMPARE(editor.currentPos(), editor.length());
    const sptr_t lastLine = editor.lineCount() - 1;
    QVERIFY(editor.docLineFromVisible(editor.firstVisibleLine()) <= lastLine);
}

QTEST_MAIN(ViewPositionTest)
#include "viewposition_test.moc"
