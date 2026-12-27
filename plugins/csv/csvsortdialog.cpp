#include "csvsortdialog.h"

#include <QCheckBox>
#include <algorithm>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QLabel>
#include <QVBoxLayout>

CsvSortDialog::CsvSortDialog(const QStringList &columnTitles, int columnCount, int currentColumn,
                             bool hasHeader, bool selectionOnly, QWidget *parent)
    : QDialog(parent)
    , m_titles(columnTitles)
{
    setWindowTitle(tr("Sort by Column"));

    m_columnCombo = new QComboBox(this);
    for (int i = 0; i < std::max(1, columnCount); ++i) {
        m_columnCombo->addItem(QString());
    }
    m_columnCombo->setCurrentIndex(std::clamp(currentColumn, 0, m_columnCombo->count() - 1));

    m_typeCombo = new QComboBox(this);
    m_typeCombo->addItem(tr("Automatic"), int(Csv::SortType::Auto));
    m_typeCombo->addItem(tr("Text (natural)"), int(Csv::SortType::Natural));
    m_typeCombo->addItem(tr("Text (case insensitive)"), int(Csv::SortType::TextCaseInsensitive));
    m_typeCombo->addItem(tr("Text (case sensitive)"), int(Csv::SortType::Text));
    m_typeCombo->addItem(tr("Number"), int(Csv::SortType::Number));
    m_typeCombo->addItem(tr("Date / time"), int(Csv::SortType::DateTime));

    m_orderCombo = new QComboBox(this);
    m_orderCombo->addItem(tr("Ascending"));
    m_orderCombo->addItem(tr("Descending"));

    m_headerCheck = new QCheckBox(tr("First row is a header (keep it on top)"), this);
    m_headerCheck->setChecked(hasHeader && !selectionOnly);
    m_headerCheck->setEnabled(!selectionOnly);
    connect(m_headerCheck, &QCheckBox::toggled, this, &CsvSortDialog::updateColumnLabels);

    auto *form = new QFormLayout;
    form->addRow(tr("&Column:"), m_columnCombo);
    form->addRow(tr("Sort &as:"), m_typeCombo);
    form->addRow(tr("&Order:"), m_orderCombo);
    form->addRow(m_headerCheck);

    auto *layout = new QVBoxLayout(this);
    if (selectionOnly) {
        layout->addWidget(new QLabel(tr("Only the selected lines will be sorted."), this));
    }
    layout->addLayout(form);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    layout->addWidget(buttons);

    updateColumnLabels();
}

void CsvSortDialog::updateColumnLabels()
{
    const bool useTitles = m_headerCheck->isChecked();
    for (int i = 0; i < m_columnCombo->count(); ++i) {
        const QString title = (useTitles && i < m_titles.size()) ? m_titles.at(i) : QString();
        m_columnCombo->setItemText(i, title.isEmpty() ? tr("Column %1").arg(i + 1)
                                                      : tr("Column %1: %2").arg(i + 1).arg(title));
    }
}

Csv::SortOptions CsvSortDialog::options() const
{
    Csv::SortOptions o;
    o.column = m_columnCombo->currentIndex();
    o.type = static_cast<Csv::SortType>(m_typeCombo->currentData().toInt());
    o.descending = m_orderCombo->currentIndex() == 1;
    o.hasHeader = m_headerCheck->isEnabled() && m_headerCheck->isChecked();
    return o;
}
