#include "accountdialog.h"

#include <formcheck.h>

#include <QCheckBox>
#include <QDateEdit>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QTableWidget>
#include <QVBoxLayout>

namespace {

QTableWidgetItem *right(const QString &text)
{
    auto item = new QTableWidgetItem(text);
    item->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
    return item;
}

QString movementName(const QString &type)
{
    if (type == QLatin1String(CustomerMovementType::Sale))
        return QObject::tr("Compra a cuenta");
    if (type == QLatin1String(CustomerMovementType::Payment))
        return QObject::tr("Pago o seña");
    if (type == QLatin1String(CustomerMovementType::Void))
        return QObject::tr("Anulación");
    if (type == QLatin1String(CustomerMovementType::Return))
        return QObject::tr("Devolución");
    return QObject::tr("Ajuste");
}

} // namespace

CustomerAccountDialog::CustomerAccountDialog(CustomerService *customers, UserService *users, const Customer &customer,
                                             QWidget *parent)
    : QDialog(parent), customers(customers), users(users), customer(customer)
{
    setWindowTitle(tr("Cuenta corriente"));
    auto layout = new QVBoxLayout(this);
    layout->setContentsMargins(24, 20, 24, 18);
    layout->setSpacing(10);
    auto heading = new QLabel(tr("Cuenta corriente: %1").arg(customer.name));
    AguaraStyle::setRole(heading, AguaraStyle::Title);
    layout->addWidget(heading);
    auto hint = new QLabel(tr("Los pagos y las señas se cobran en la caja: Caja > Cobro de cuenta corriente o seña. "
                              "Una seña deja saldo a favor, que el cliente usa al pagar con Cuenta corriente."));
    hint->setWordWrap(true);
    AguaraStyle::setRole(hint, AguaraStyle::Muted);
    layout->addWidget(hint);

    balance = new QLabel;
    balance->setObjectName(QStringLiteral("customerBalance"));
    balance->setStyleSheet(QStringLiteral("font-size: 14pt; font-weight: 600;"));
    layout->addWidget(balance);

    auto creditRow = new QHBoxLayout;
    credit = new QCheckBox(tr("Puede comprar a cuenta, hasta"));
    credit->setObjectName(QStringLiteral("customerCredit"));
    credit->setChecked(customer.credit);
    limit = new QLineEdit(customer.creditLimit > 0 ? AguaraMoney::format(customer.creditLimit) : QString());
    limit->setObjectName(QStringLiteral("customerLimit"));
    limit->setAlignment(Qt::AlignRight);
    limit->setMaximumWidth(140);
    auto save = new QPushButton(tr("Guardar crédito"));
    save->setObjectName(QStringLiteral("customerSaveCredit"));
    save->setAutoDefault(false);
    auto adjustButton = new QPushButton(tr("Ajuste o saldo inicial"));
    adjustButton->setObjectName(QStringLiteral("customerAdjust"));
    adjustButton->setAutoDefault(false);
    creditRow->addWidget(credit);
    creditRow->addWidget(limit);
    creditRow->addWidget(save);
    creditRow->addStretch();
    creditRow->addWidget(adjustButton);
    layout->addLayout(creditRow);

    auto dates = new QHBoxLayout;
    from = new QDateEdit(QDate::currentDate().addMonths(-3));
    from->setObjectName(QStringLiteral("statementFrom"));
    from->setCalendarPopup(true);
    to = new QDateEdit(QDate::currentDate());
    to->setObjectName(QStringLiteral("statementTo"));
    to->setCalendarPopup(true);
    dates->addWidget(new QLabel(tr("Movimientos desde")));
    dates->addWidget(from);
    dates->addWidget(new QLabel(tr("hasta")));
    dates->addWidget(to);
    dates->addStretch();
    layout->addLayout(dates);

    table = new QTableWidget(0, 7);
    table->setObjectName(QStringLiteral("statementTable"));
    table->setHorizontalHeaderLabels({ tr("Fecha"), tr("Movimiento"), tr("Documento"), tr("Debe"), tr("Haber"), tr("Saldo"),
                                       tr("Nota") });
    table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table->setSelectionBehavior(QAbstractItemView::SelectRows);
    table->setAlternatingRowColors(true);
    table->setShowGrid(false);
    table->verticalHeader()->hide();
    table->horizontalHeader()->setSectionResizeMode(6, QHeaderView::Stretch);
    table->setColumnWidth(0, 140);
    table->setColumnWidth(1, 130);
    table->setColumnWidth(2, 170);
    layout->addWidget(table, 1);

    message = AguaraForm::errorLabel(QStringLiteral("customerAccountMessage"));
    layout->addWidget(message);
    auto close = new QDialogButtonBox(QDialogButtonBox::Close);
    close->button(QDialogButtonBox::Close)->setText(tr("Cerrar"));
    connect(close, &QDialogButtonBox::rejected, this, &QDialog::reject);
    layout->addWidget(close);

    connect(save, &QPushButton::clicked, this, &CustomerAccountDialog::saveCredit);
    connect(adjustButton, &QPushButton::clicked, this, &CustomerAccountDialog::adjust);
    connect(credit, &QCheckBox::toggled, limit, &QWidget::setEnabled);
    connect(from, &QDateEdit::dateChanged, this, &CustomerAccountDialog::reloadStatement);
    connect(to, &QDateEdit::dateChanged, this, &CustomerAccountDialog::reloadStatement);
    limit->setEnabled(customer.credit);
    resize(900, 560);
    refresh();
}

void CustomerAccountDialog::refresh()
{
    if (const std::optional<Customer> fresh = customers->customer(customer.id))
        customer = *fresh;
    QString text = customer.balance > 0 ? tr("Debe %1").arg(AguaraMoney::formatWithSymbol(customer.balance))
                 : customer.balance < 0 ? tr("A su favor %1").arg(AguaraMoney::formatWithSymbol(-customer.balance))
                                        : tr("No debe nada");
    text += tr("  ·  Disponible para comprar a cuenta: %1").arg(AguaraMoney::formatWithSymbol(qMax<Money>(0, AguaraCustomer::available(customer))));
    balance->setText(text);
    reloadStatement();
}

void CustomerAccountDialog::reloadStatement()
{
    const QList<CustomerMovement> moves = customers->accountMovements(customer.id, from->date(), to->date());
    table->setRowCount(moves.size());
    for (int row = 0; row < moves.size(); ++row) {
        const CustomerMovement &m = moves.at(row);
        table->setItem(row, 0, new QTableWidgetItem(m.when.toString(QStringLiteral("dd/MM/yyyy HH:mm"))));
        table->setItem(row, 1, new QTableWidgetItem(movementName(m.type)));
        table->setItem(row, 2, new QTableWidgetItem(m.document));
        table->setItem(row, 3, right(m.amount > 0 ? AguaraMoney::format(m.amount) : QString()));
        table->setItem(row, 4, right(m.amount < 0 ? AguaraMoney::format(-m.amount) : QString()));
        table->setItem(row, 5, right(AguaraMoney::format(m.balance)));
        table->setItem(row, 6, new QTableWidgetItem(m.note));
    }
    table->scrollToBottom();
}

void CustomerAccountDialog::saveCredit()
{
    Money value = 0;
    if (credit->isChecked() && (!AguaraMoney::parse(limit->text(), &value) || value <= 0)) {
        AguaraForm::showError(message, tr("Escriba el límite: hasta cuánto puede deber."), limit);
        return;
    }
    if (!users->authorize(QStringLiteral("clientes.credito"), tr("Cambiar el crédito de %1").arg(customer.name), this))
        return;
    if (!customers->setCredit(customer.id, credit->isChecked(), value)) {
        AguaraForm::showError(message, customers->lastError(), limit);
        return;
    }
    message->hide();
    refresh();
}

void CustomerAccountDialog::adjust()
{
    if (!users->authorize(QStringLiteral("clientes.credito"), tr("Ajustar la cuenta de %1").arg(customer.name), this))
        return;
    bool ok = false;
    QString text = QInputDialog::getText(this, tr("Ajuste o saldo inicial"),
        tr("Lo que el cliente debe de más (positivo) o de menos (negativo):"), QLineEdit::Normal, QString(), &ok).trimmed();
    if (!ok || text.isEmpty())
        return;
    const bool negative = text.startsWith(QLatin1Char('-'));
    if (negative)
        text.remove(0, 1);
    Money amount = 0;
    if (!AguaraMoney::parse(text, &amount) || amount == 0) {
        AguaraForm::showError(message, tr("El ajuste no es un importe válido."));
        return;
    }
    const QString reason = QInputDialog::getText(this, tr("Ajuste o saldo inicial"), tr("Motivo:"), QLineEdit::Normal,
                                                 tr("Saldo de la planilla"), &ok).trimmed();
    if (!ok)
        return;
    if (!customers->adjustAccount(customer.id, negative ? -amount : amount, reason)) {
        AguaraForm::showError(message, customers->lastError());
        return;
    }
    message->hide();
    refresh();
}
