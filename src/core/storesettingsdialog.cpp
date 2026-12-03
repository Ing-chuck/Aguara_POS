#include "storesettingsdialog.h"

#include <aguarastyle.h>
#include <customerservice.h>
#include <formcheck.h>

#include <QDialogButtonBox>
#include <QFormLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QVBoxLayout>

StoreSettingsDialog::StoreSettingsDialog(PrintService *print, QWidget *parent)
    : QDialog(parent), print(print)
{
    setWindowTitle(tr("Datos del comercio"));
    auto layout = new QVBoxLayout(this);
    layout->setContentsMargins(24, 20, 24, 18);
    layout->setSpacing(12);
    auto title = new QLabel(tr("Datos del comercio"));
    AguaraStyle::setRole(title, AguaraStyle::Title);
    layout->addWidget(title);

    const StoreInfo store = print->storeInfo();
    storeName = new QLineEdit(store.name);
    storeName->setObjectName(QStringLiteral("storeName"));
    ruc = new QLineEdit(store.ruc);
    ruc->setObjectName(QStringLiteral("storeRuc"));
    address = new QLineEdit(store.address);
    address->setObjectName(QStringLiteral("storeAddress"));
    phone = new QLineEdit(store.phone);
    phone->setObjectName(QStringLiteral("storePhone"));
    footer = new QPlainTextEdit(store.footer);
    footer->setObjectName(QStringLiteral("storeFooter"));
    footer->setPlaceholderText(tr("¡Gracias por su compra!"));
    footer->setTabChangesFocus(true);
    footer->setMaximumHeight(72);

    auto form = new QFormLayout;
    form->setHorizontalSpacing(12);
    form->setVerticalSpacing(10);
    form->addRow(AguaraForm::required(tr("Nombre:")), storeName);
    form->addRow(tr("RUC:"), ruc);
    form->addRow(tr("Dirección:"), address);
    form->addRow(tr("Teléfono:"), phone);
    form->addRow(tr("Pie del ticket:"), footer);
    form->addRow(QString(), AguaraForm::requiredNote());
    layout->addLayout(form, 1);

    status = new QLabel;
    status->setObjectName(QStringLiteral("storeStatus"));
    status->setWordWrap(true);
    status->hide();
    layout->addWidget(status);

    auto buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    QPushButton *ok = buttons->button(QDialogButtonBox::Ok);
    ok->setText(tr("Guardar"));
    ok->setDefault(true);
    AguaraStyle::setRole(ok, AguaraStyle::Primary);
    buttons->button(QDialogButtonBox::Cancel)->setText(tr("Cancelar"));
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    layout->addWidget(buttons);

    resize(500, sizeHint().height());
}

void StoreSettingsDialog::refuse(QLineEdit *field, const QString &text)
{
    status->setText(text);
    AguaraStyle::setRole(status, AguaraStyle::Error);
    status->show();
    field->setFocus();
    field->selectAll();
}

void StoreSettingsDialog::accept()
{
    if (storeName->text().trimmed().isEmpty()) {
        refuse(storeName, tr("Escriba el nombre del comercio: encabeza los tickets."));
        return;
    }
    if (!ruc->text().trimmed().isEmpty() && !AguaraCustomer::validRuc(ruc->text().trimmed())) {
        refuse(ruc, tr("El RUC no es válido: revise el número y su dígito verificador (80009735-1)."));
        return;
    }
    if (!AguaraForm::validPhone(phone->text())) {
        refuse(phone, tr("El teléfono lleva solo números, por ejemplo 021 555 123."));
        return;
    }
    StoreInfo store = print->storeInfo();      // what the factura adds stays as it is
    store.name = storeName->text();
    store.ruc = ruc->text();
    store.address = address->text();
    store.phone = phone->text();
    store.footer = footer->toPlainText();
    if (!print->saveStoreInfo(store)) {
        status->setText(print->lastError());
        AguaraStyle::setRole(status, AguaraStyle::Error);
        status->show();
        return;
    }
    QDialog::accept();
}
