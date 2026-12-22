#include "csvcolumnsdialog.h"

#include <QDialogButtonBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QListWidget>
#include <QPushButton>
#include <QVBoxLayout>

CsvColumnsDialog::CsvColumnsDialog(const QStringList &columnTitles, int columnCount,
                                   const QList<int> &hiddenColumns, QWidget *parent)
    : QDialog(parent)
{
    setWindowTitle(tr("Show Columns"));

    auto *label = new QLabel(tr("Columns to show. Hidden columns stay in the file; "
                                "only the view changes."), this);
    label->setWordWrap(true);

    m_list = new QListWidget(this);
    for (int i = 0; i < columnCount; ++i) {
        const QString title = i < columnTitles.size() ? columnTitles.at(i) : QString();
        auto *item = new QListWidgetItem(title.isEmpty() ? tr("Column %1").arg(i + 1)
                                                         : tr("Column %1: %2").arg(i + 1).arg(title),
                                         m_list);
        item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
        item->setCheckState(hiddenColumns.contains(i) ? Qt::Unchecked : Qt::Checked);
    }
    connect(m_list, &QListWidget::itemChanged, this, &CsvColumnsDialog::updateOkButton);
    // Toggle with a click anywhere on the row, not only on the checkbox.
    connect(m_list, &QListWidget::itemActivated, this, [](QListWidgetItem *item) {
        item->setCheckState(item->checkState() == Qt::Checked ? Qt::Unchecked : Qt::Checked);
    });

    auto *selectAll = new QPushButton(tr("Select &All"), this);
    auto *selectNone = new QPushButton(tr("Select &None"), this);
    connect(selectAll, &QPushButton::clicked, this, [this]() { setAllChecked(true); });
    connect(selectNone, &QPushButton::clicked, this, [this]() { setAllChecked(false); });
    auto *selectButtons = new QHBoxLayout;
    selectButtons->addWidget(selectAll);
    selectButtons->addWidget(selectNone);
    selectButtons->addStretch(1);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    m_okButton = buttons->button(QDialogButtonBox::Ok);
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);

    auto *layout = new QVBoxLayout(this);
    layout->addWidget(label);
    layout->addWidget(m_list, 1);
    layout->addLayout(selectButtons);
    layout->addWidget(buttons);

    updateOkButton();
}

QList<int> CsvColumnsDialog::hiddenColumns() const
{
    QList<int> hidden;
    for (int i = 0; i < m_list->count(); ++i) {
        if (m_list->item(i)->checkState() != Qt::Checked) {
            hidden.append(i);
        }
    }
    return hidden;
}

void CsvColumnsDialog::setAllChecked(bool checked)
{
    for (int i = 0; i < m_list->count(); ++i) {
        m_list->item(i)->setCheckState(checked ? Qt::Checked : Qt::Unchecked);
    }
}

void CsvColumnsDialog::updateOkButton()
{
    // Showing no column at all would leave an empty-looking document.
    m_okButton->setEnabled(hiddenColumns().size() < m_list->count());
}
