#include "csvdelimiterdialog.h"

#include "csvutil.h"

#include <QButtonGroup>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QRadioButton>
#include <QVBoxLayout>

namespace {
enum Choice { Detect, Comma, Semicolon, Tab, Pipe, Other };

const QByteArray &choiceDelimiter(int choice)
{
    static const QByteArray values[] = { QByteArray(), ",", ";", "\t", "|" };
    return values[choice];
}
}

QString CsvDelimiterDialog::describe(const QByteArray &delimiter)
{
    if (delimiter == ",") return tr("Comma (,)");
    if (delimiter == ";") return tr("Semicolon (;)");
    if (delimiter == "\t") return tr("Tab");
    if (delimiter == "|") return tr("Pipe (|)");
    return QStringLiteral("\u201C%1\u201D").arg(QString::fromUtf8(Csv::delimiterToProperty(delimiter)));
}

CsvDelimiterDialog::CsvDelimiterDialog(const QByteArray &forced, const QByteArray &detected, QWidget *parent)
    : QDialog(parent)
{
    setWindowTitle(tr("Set Delimiter"));

    auto *layout = new QVBoxLayout(this);
    layout->addWidget(new QLabel(tr("Character(s) that separate the fields. The file is not changed."), this));

    m_choices = new QButtonGroup(this);
    auto addChoice = [this, layout](int id, const QString &text) {
        auto *button = new QRadioButton(text, this);
        m_choices->addButton(button, id);
        return button;
    };
    layout->addWidget(addChoice(Detect, tr("Detect automatically (now: %1)").arg(describe(detected))));
    layout->addWidget(addChoice(Comma, tr("Comma (,)")));
    layout->addWidget(addChoice(Semicolon, tr("Semicolon (;)")));
    layout->addWidget(addChoice(Tab, tr("Tab")));
    layout->addWidget(addChoice(Pipe, tr("Pipe (|)")));

    auto *otherRow = new QHBoxLayout;
    otherRow->addWidget(addChoice(Other, tr("Other:")));
    m_other = new QLineEdit(this);
    m_other->setPlaceholderText(tr("e.g. :: or \\t|"));
    m_other->setToolTip(tr("One or more characters. Write \\t for a tab and \\\\ for a backslash."));
    otherRow->addWidget(m_other, 1);
    layout->addLayout(otherRow);

    // Preselect the current choice.
    int current = Other;
    for (int c = Detect; c < Other; ++c) {
        if (choiceDelimiter(c) == forced) {
            current = c;
            break;
        }
    }
    m_choices->button(current)->setChecked(true);
    if (current == Other) {
        m_other->setText(QString::fromUtf8(Csv::delimiterToProperty(forced)));
    }

    connect(m_other, &QLineEdit::textEdited, this, [this]() {
        m_choices->button(Other)->setChecked(true);
        updateOkButton();
    });
    connect(m_choices, &QButtonGroup::idToggled, this, &CsvDelimiterDialog::updateOkButton);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    m_okButton = buttons->button(QDialogButtonBox::Ok);
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    layout->addWidget(buttons);

    updateOkButton();
}

QByteArray CsvDelimiterDialog::delimiter() const
{
    const int choice = m_choices->checkedId();
    if (choice == Other) {
        return Csv::delimiterFromProperty(m_other->text().toUtf8());
    }
    return choiceDelimiter(choice < 0 ? Detect : choice);
}

void CsvDelimiterDialog::updateOkButton()
{
    // "Other" needs some text; a quote can't be a delimiter (it quotes fields).
    const bool other = m_choices->checkedId() == Other;
    const QByteArray value = delimiter();
    m_okButton->setEnabled(!other || (!value.isEmpty() && !value.contains('"')));
}
