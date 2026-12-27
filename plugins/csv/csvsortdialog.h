#pragma once

#include "csvutil.h"

#include <QDialog>

class QCheckBox;
class QComboBox;

// Options for sorting CSV records by a column.
class CsvSortDialog : public QDialog
{
    Q_OBJECT
public:
    // columnTitles: values of the first record, used to label the columns.
    // columnCount may exceed columnTitles.size().
    CsvSortDialog(const QStringList &columnTitles, int columnCount, int currentColumn,
                  bool hasHeader, bool selectionOnly, QWidget *parent = nullptr);

    Csv::SortOptions options() const;

private:
    void updateColumnLabels();

    QStringList m_titles;
    QComboBox *m_columnCombo = nullptr;
    QComboBox *m_typeCombo = nullptr;
    QComboBox *m_orderCombo = nullptr;
    QCheckBox *m_headerCheck = nullptr;
};
