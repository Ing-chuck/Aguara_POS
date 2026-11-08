#include "invoicedialogs.h"
#include "saledialogs.h"

#include <aguarastyle.h>
#include <formcheck.h>
#include <invoiceservice.h>

#include <QCheckBox>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QStackedWidget>
#include <QVBoxLayout>

DocumentDialog::DocumentDialog(CustomerService *customers, UserService *users, bool online, const SaleDraft &draft,
                               const QString &warning, QWidget *parent)
    : QDialog(parent), customers(customers), users(users), online(online)
{
    QVBoxLayout *layout = dialogHeader(this, tr("¿Ticket o factura?"),
                                       tr("Pregunte al cliente si necesita factura."));
    pages = new QStackedWidget;
    layout->addWidget(pages, 1);

    // The question
    auto choice = new QWidget;
    auto choiceRow = new QHBoxLayout(choice);
    choiceRow->setContentsMargins(0, 8, 0, 8);
    choiceRow->setSpacing(16);
    ticketButton = new QPushButton(tr("Ticket\n(Enter o T)"));
    ticketButton->setObjectName(QStringLiteral("documentTicket"));
    invoiceButton = new QPushButton(tr("Factura\n(F)"));
    invoiceButton->setObjectName(QStringLiteral("documentInvoice"));
    for (QPushButton *button : { ticketButton, invoiceButton }) {
        button->setMinimumSize(180, 84);
        button->setStyleSheet(QStringLiteral("font-size: 14pt;"));
        choiceRow->addWidget(button);
    }
    AguaraStyle::setRole(ticketButton, AguaraStyle::Primary);
    ticketButton->setDefault(true);
    connect(ticketButton, &QPushButton::clicked, this, &DocumentDialog::chooseTicket);
    connect(invoiceButton, &QPushButton::clicked, this, &DocumentDialog::chooseInvoice);
    pages->addWidget(choice);

    // Who the factura is for
    auto customer = new QWidget;
    auto customerLayout = new QVBoxLayout(customer);
    customerLayout->setContentsMargins(0, 0, 0, 0);
    customerLayout->setSpacing(10);
    document = new QLineEdit(draft.customerDocument);
    document->setObjectName(QStringLiteral("invoiceDocument"));
    document->setPlaceholderText(tr("80009735-1, o la cédula: 1234567"));
    name = new QLineEdit(draft.customerName);
    name->setObjectName(QStringLiteral("invoiceName"));
    name->setPlaceholderText(tr("Nombre y apellido, o razón social"));
    foundId = draft.customerId;
    auto form = new QFormLayout;
    form->setHorizontalSpacing(12);
    form->setVerticalSpacing(10);
    form->addRow(tr("RUC o C.I.:"), document);
    form->addRow(tr("Nombre:"), name);
    customerLayout->addLayout(form);
    found = new QLabel;
    found->setObjectName(QStringLiteral("invoiceFound"));
    AguaraStyle::setRole(found, AguaraStyle::Muted);
    found->setText(tr("El RUC lleva el guión y el dígito verificador. Sin datos, sale a nombre de \"%1\".")
                       .arg(AguaraInvoice::anonymousName()));
    found->setWordWrap(true);
    customerLayout->addWidget(found);
    saveCustomer = new QCheckBox(tr("Guardar como cliente"));
    saveCustomer->setObjectName(QStringLiteral("invoiceSaveCustomer"));
    saveCustomer->setVisible(false);
    customerLayout->addWidget(saveCustomer);
    if (!warning.isEmpty()) {
        auto notice = new QLabel(warning);
        notice->setObjectName(QStringLiteral("invoiceWarning"));
        notice->setWordWrap(true);
        AguaraStyle::setRole(notice, AguaraStyle::Warning);
        customerLayout->addWidget(notice);
    }
    error = AguaraForm::errorLabel(QStringLiteral("invoiceError"));
    customerLayout->addWidget(error);
    customerLayout->addStretch();

    auto buttons = new QDialogButtonBox;
    auto backButton = buttons->addButton(tr("Volver"), QDialogButtonBox::ResetRole);
    backButton->setObjectName(QStringLiteral("invoiceBack"));
    backButton->setAutoDefault(false);
    auto nobody = buttons->addButton(tr("Sin nombre"), QDialogButtonBox::ActionRole);
    nobody->setObjectName(QStringLiteral("invoiceAnonymous"));
    nobody->setAutoDefault(false);
    auto ok = buttons->addButton(tr("Continuar"), QDialogButtonBox::AcceptRole);
    ok->setObjectName(QStringLiteral("invoiceContinue"));
    AguaraStyle::setRole(ok, AguaraStyle::Primary);
    connect(backButton, &QPushButton::clicked, this, &DocumentDialog::back);
    connect(nobody, &QPushButton::clicked, this, &DocumentDialog::anonymous);
    connect(buttons, &QDialogButtonBox::accepted, this, &DocumentDialog::accept);
    customerLayout->addWidget(buttons);
    pages->addWidget(customer);

    // Enter goes on: from the document to the name, from the name to the payment
    connect(document, &QLineEdit::returnPressed, this, [this]() {
        lookUp();
        name->setFocus();
        name->selectAll();
    });
    connect(document, &QLineEdit::editingFinished, this, &DocumentDialog::lookUp);
    connect(name, &QLineEdit::returnPressed, this, &DocumentDialog::accept);
    connect(name, &QLineEdit::textEdited, this, [this]() {
        if (foundId != 0)
            foundId = 0;            // a different name: not that customer any more
    });

    // Each page as tall as it needs: the question alone is short
    connect(pages, &QStackedWidget::currentChanged, this, [this](int index) {
        for (int i = 0; i < pages->count(); ++i)
            pages->widget(i)->setSizePolicy(QSizePolicy::Preferred, i == index ? QSizePolicy::Preferred : QSizePolicy::Ignored);
        adjustSize();
    });
    pages->widget(1)->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Ignored);

    setMinimumWidth(480);
    ticketButton->setFocus();
}

QString DocumentDialog::customerName() const
{
    return document->text().trimmed().isEmpty() ? QString() : name->text().trimmed();
}

QString DocumentDialog::customerDocument() const
{
    return document->text().trimmed();
}

void DocumentDialog::keyPressEvent(QKeyEvent *event)
{
    if (pages->currentIndex() == 0) {
        if (event->key() == Qt::Key_T || event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) {
            chooseTicket();
            return;
        }
        if (event->key() == Qt::Key_F) {
            chooseInvoice();
            return;
        }
    } else if (event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) {
        return;                     // the fields handle it: never a stray accept
    }
    QDialog::keyPressEvent(event);
}

void DocumentDialog::chooseTicket()
{
    wantsInvoice = false;
    QDialog::accept();
}

void DocumentDialog::chooseInvoice()
{
    wantsInvoice = true;
    pages->setCurrentIndex(1);
    document->setFocus();
    document->selectAll();
}

void DocumentDialog::back()
{
    wantsInvoice = false;
    error->hide();
    pages->setCurrentIndex(0);
    ticketButton->setFocus();
}

void DocumentDialog::anonymous()
{
    document->clear();
    name->setText(AguaraInvoice::anonymousName());
    foundId = 0;
    saveCustomer->setVisible(false);
    accept();
}

/// A known customer fills in the name. Digits only also find a RUC that
/// starts with them: the cashier types the CI of someone with a RUC.
void DocumentDialog::lookUp()
{
    const QString text = document->text().trimmed();
    saveCustomer->setVisible(false);
    if (text.isEmpty() || !online)
        return;
    const QList<Customer> matches = customers->customers(text);
    for (const Customer &c : matches) {
        if (c.document == text || (!text.contains(QLatin1Char('-')) && c.document.startsWith(text + QLatin1Char('-')))) {
            document->setText(c.document);
            name->setText(c.name);
            foundId = c.id;
            found->setText(tr("Cliente: %1").arg(c.name));
            return;
        }
    }
    foundId = 0;
    found->setText(tr("No está entre los clientes."));
    saveCustomer->setVisible(users->can(QStringLiteral("clientes.editar")));
}

void DocumentDialog::accept()
{
    if (!wantsInvoice) {
        QDialog::accept();
        return;
    }
    const QString wrong = AguaraInvoice::checkCustomer(name->text(), document->text());
    if (!wrong.isEmpty()) {
        AguaraForm::showError(error, wrong, document->text().trimmed().isEmpty() ? document
                                            : (name->text().trimmed().isEmpty() ? name : document));
        return;
    }
    if (saveCustomer->isVisible() && saveCustomer->isChecked() && !document->text().trimmed().isEmpty()) {
        Customer c;
        c.name = name->text().trimmed();
        c.document = document->text().trimmed();
        c.documentType = QString::fromLatin1(c.document.contains(QLatin1Char('-')) ? DocumentType::Ruc : DocumentType::Ci);
        foundId = customers->saveCustomer(c);
        if (foundId == 0) {
            AguaraForm::showError(error, customers->lastError(), name);
            return;
        }
    }
    QDialog::accept();
}
