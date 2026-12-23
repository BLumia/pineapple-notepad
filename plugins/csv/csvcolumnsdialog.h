#pragma once

#include <QDialog>

class QListWidget;

// Choose which CSV columns to show. The others are hidden in the view only.
class CsvColumnsDialog : public QDialog
{
    Q_OBJECT
public:
    // columnTitles: header values (may be shorter than columnCount, or empty
    // if the file has no header row).
    CsvColumnsDialog(const QStringList &columnTitles, int columnCount,
                     const QList<int> &hiddenColumns, QWidget *parent = nullptr);

    QList<int> hiddenColumns() const;

private:
    void setAllChecked(bool checked);
    void updateOkButton();

    QListWidget *m_list = nullptr;
    class QPushButton *m_okButton = nullptr;
};
