#pragma once

#include <QDialog>

class QButtonGroup;
class QLineEdit;

// Choose the delimiter for a CSV document: detect it, a common one, or any
// other text (several characters allowed, "\t" for tab).
class CsvDelimiterDialog : public QDialog
{
    Q_OBJECT
public:
    // forced: the delimiter forced now (empty: detected). detected: what
    // detection finds, shown as a hint.
    CsvDelimiterDialog(const QByteArray &forced, const QByteArray &detected, QWidget *parent = nullptr);

    // The chosen delimiter; empty means detect automatically.
    QByteArray delimiter() const;

    // How a delimiter is shown to the user ("Tab", "Comma (,)", ...).
    static QString describe(const QByteArray &delimiter);

private:
    void updateOkButton();

    QButtonGroup *m_choices = nullptr;
    QLineEdit *m_other = nullptr;
    class QPushButton *m_okButton = nullptr;
};
