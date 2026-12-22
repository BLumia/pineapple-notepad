#include "csvcolumnoutline.h"

#include "csveditor.h"

#include <pineapple-notepad/plugin.h>

#include <QAbstractScrollArea>
#include <QEvent>
#include <QPainter>
#include <QPainterPath>

// Transparent widget over the editor's viewport that strokes the sides.
class CsvOutlineOverlay : public QWidget
{
public:
    CsvOutlineOverlay(Pn::Editor *editor, QAbstractScrollArea *area)
        : QWidget(area)
        , m_editor(editor)
        , m_viewport(area->viewport())
    {
        setAttribute(Qt::WA_TransparentForMouseEvents);
        setAttribute(Qt::WA_NoSystemBackground);
        setFocusPolicy(Qt::NoFocus);
        m_viewport->installEventFilter(this);
        followViewport();
        show();
    }

    void setCells(const QList<CsvEditor::Cell> &cells)
    {
        m_cells = cells;
        update();
    }
    const QList<CsvEditor::Cell> &cells() const { return m_cells; }

    // What the cells were computed for, to skip redundant recomputation.
    int column = -1;
    qint64 firstLine = -1;
    qint64 lastLine = -1;

protected:
    bool eventFilter(QObject *watched, QEvent *event) override
    {
        if (watched == m_viewport && (event->type() == QEvent::Resize || event->type() == QEvent::Move)) {
            followViewport();
        }
        return false;
    }

    void paintEvent(QPaintEvent *) override
    {
        if (m_cells.isEmpty()) {
            return;
        }
        // Rows: left x, right x, top y, bottom y, in viewport coordinates.
        struct Row { qreal left, right, top, bottom; };
        QList<Row> rows;
        rows.reserve(m_cells.size());
        for (const CsvEditor::Cell &cell : std::as_const(m_cells)) {
            const sptr_t line = m_editor->send(SCI_LINEFROMPOSITION, cell.start);
            const qreal top = m_editor->send(SCI_POINTYFROMPOSITION, 0, cell.start);
            const qreal height = m_editor->send(SCI_TEXTHEIGHT, line);
            qreal left = m_editor->send(SCI_POINTXFROMPOSITION, 0, cell.start);
            qreal right = m_editor->send(SCI_POINTXFROMPOSITION, 0, cell.end);
            if (right < left) { // right-to-left text measured backwards
                std::swap(left, right);
            }
            rows.append({ left, right, top, top + height });
        }

        // Don't draw over the margins (line numbers etc.).
        int marginsWidth = 0;
        const int margins = int(m_editor->send(SCI_GETMARGINS));
        for (int i = 0; i < margins; ++i) {
            marginsWidth += int(m_editor->send(SCI_GETMARGINWIDTHN, i));
        }

        QColor color = QColor::fromRgb(QRgb(m_editor->send(SCI_STYLEGETFORE, STYLE_DEFAULT)));
        color = QColor(color.blue(), color.green(), color.red()); // Scintilla stores BGR
        color.setAlphaF(0.8);

        // One path per side: vertical through each row, joined by a step to
        // the next row when it starts directly below.
        QPainterPath leftSide;
        QPainterPath rightSide;
        for (qsizetype i = 0; i < rows.size(); ++i) {
            const Row &r = rows[i];
            // Just outside the text, centred on a pixel.
            const qreal lx = std::floor(r.left) - 0.5;
            const qreal rx = std::ceil(r.right) + 0.5;
            const bool joined = i > 0 && qAbs(rows[i - 1].bottom - r.top) < 0.5;
            if (joined) {
                leftSide.lineTo(lx, r.top);
                rightSide.lineTo(rx, r.top);
            } else {
                leftSide.moveTo(lx, r.top);
                rightSide.moveTo(rx, r.top);
            }
            leftSide.lineTo(lx, r.bottom);
            rightSide.lineTo(rx, r.bottom);
        }

        QPainter p(this);
        p.setClipRect(QRect(marginsWidth, 0, width() - marginsWidth, height()));
        p.setPen(QPen(color, 1.0));
        p.drawPath(leftSide);
        p.drawPath(rightSide);
    }

private:
    void followViewport()
    {
        setGeometry(m_viewport->geometry());
        raise();
    }

    Pn::Editor *m_editor;
    QWidget *m_viewport;
    QList<CsvEditor::Cell> m_cells;
};

CsvColumnOutline::~CsvColumnOutline()
{
    for (const QPointer<CsvOutlineOverlay> &o : std::as_const(m_overlays)) {
        delete o.data();
    }
}

CsvOutlineOverlay *CsvColumnOutline::overlay(Pn::Editor *editor, bool create)
{
    QWidget *widget = editor ? editor->widget() : nullptr;
    if (!widget) {
        return nullptr;
    }
    QPointer<CsvOutlineOverlay> &o = m_overlays[widget];
    if (!o && create) {
        if (auto *area = qobject_cast<QAbstractScrollArea *>(widget)) {
            o = new CsvOutlineOverlay(editor, area);
        }
    }
    return o.data();
}

void CsvColumnOutline::clear(Pn::Editor *editor)
{
    if (CsvOutlineOverlay *o = overlay(editor, false)) {
        o->column = -1;
        o->setCells({});
    }
}

QList<QPair<qint64, qint64>> CsvColumnOutline::outlinedCells(Pn::Editor *editor) const
{
    QList<QPair<qint64, qint64>> result;
    const QPointer<CsvOutlineOverlay> o = editor ? m_overlays.value(editor->widget()) : nullptr;
    if (o) {
        for (const CsvEditor::Cell &c : o->cells()) {
            result.append({ c.start, c.end });
        }
    }
    return result;
}

void CsvColumnOutline::update(Pn::Editor *editor, bool enabled, bool force)
{
    if (!editor) {
        return;
    }
    if (!enabled || !CsvEditor::isCsvLexer(editor)) {
        clear(editor);
        return;
    }

    const QByteArray delimiter = CsvEditor::delimiter(editor);
    const sptr_t caret = editor->send(SCI_GETCURRENTPOS);
    int column = CsvEditor::columnAtPosition(editor, caret, delimiter);
    if (CsvEditor::hiddenColumns(editor).contains(column)) {
        column = -1;
    }

    // Visible lines, plus a screenful more so a taller window or zooming out
    // is covered until the next update.
    const sptr_t lineCount = editor->send(SCI_GETLINECOUNT);
    const sptr_t firstVisible = editor->send(SCI_GETFIRSTVISIBLELINE);
    const sptr_t onScreen = editor->send(SCI_LINESONSCREEN);
    const sptr_t firstLine = editor->send(SCI_DOCLINEFROMVISIBLE, firstVisible);
    const sptr_t lastLine = qMin(lineCount - 1, editor->send(SCI_DOCLINEFROMVISIBLE, firstVisible + 2 * onScreen + 1));

    CsvOutlineOverlay *o = overlay(editor, column >= 0);
    if (!o) {
        return;
    }
    if (!force && o->column == column && o->firstLine == firstLine && o->lastLine == lastLine) {
        o->update(); // scrolled sideways, or repainted: positions are read when painting
        return;
    }
    o->column = column;
    o->firstLine = firstLine;
    o->lastLine = lastLine;
    o->setCells(column < 0 ? QList<CsvEditor::Cell>()
                           : CsvEditor::cellsInLines(editor, column, firstLine, lastLine, delimiter));
}
