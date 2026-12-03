#include "controldialogs.h"
#include "saledialogs.h"
#include "tilldialogs.h"

#include <formcheck.h>

#include <QComboBox>
#include <QCoreApplication>
#include <QDateTime>
#include <QLocale>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QTableWidget>
#include <QVBoxLayout>

namespace {

QLineEdit *moneyField(const QString &name, const QString &text = QString())
{
    auto edit = new QLineEdit(text);
    edit->setObjectName(name);
    edit->setAlignment(Qt::AlignRight);
    return edit;
}

QFormLayout *makeForm()
{
    auto form = new QFormLayout;
    form->setHorizontalSpacing(12);
    form->setVerticalSpacing(8);
    return form;
}

/// A whole number, with or without thousands separators.
bool parseCount(const QString &text, qint64 *value)
{
    QString digits = text.trimmed();
    digits.remove(QLatin1Char('.'));
    digits.remove(QLatin1Char(' '));
    bool ok = false;
    *value = digits.toLongLong(&ok);
    return ok && *value >= 0;
}

} // namespace

// --- TransferDialog ------------------------------------------------------------

TransferDialog::TransferDialog(CashService *cash, QWidget *parent) : QDialog(parent), cash(cash)
{
    QVBoxLayout *layout = dialogHeader(this, tr("Transferir a otra caja"),
                                       tr("El efectivo sale de esta caja y entra en la otra, las dos a la vez."));
    registers = cash->openRegisters();
    auto form = makeForm();
    target = new QComboBox;
    target->setObjectName(QStringLiteral("transferRegister"));
    for (const CashRegister &r : qAsConst(registers))
        target->addItem(r.name, r.id);
    amountEdit = moneyField(QStringLiteral("transferAmount"));
    reasonEdit = new QLineEdit;
    reasonEdit->setObjectName(QStringLiteral("transferReason"));
    reasonEdit->setPlaceholderText(tr("Cambio, préstamo, fondo"));
    form->addRow(tr("A la caja:"), target);
    form->addRow(AguaraForm::required(tr("Monto:")), amountEdit);
    form->addRow(AguaraForm::required(tr("Motivo:")), reasonEdit);
    layout->addLayout(form);
    error = AguaraForm::errorLabel(QStringLiteral("transferError"));
    layout->addWidget(error);
    if (registers.isEmpty())
        AguaraForm::showError(error, tr("No hay otra caja abierta: el dinero tiene que entrar en una sesión."));
    layout->addWidget(acceptCancel(this, tr("Transferir")));
    setMinimumWidth(440);
    amountEdit->setFocus();
}

QString TransferDialog::destination() const
{
    return target->currentText();
}

void TransferDialog::accept()
{
    if (registers.isEmpty()) {
        AguaraForm::showError(error, tr("No hay otra caja abierta: el dinero tiene que entrar en una sesión."));
        return;
    }
    Money amount = 0;
    if (!AguaraMoney::parse(amountEdit->text(), &amount) || amount <= 0) {
        AguaraForm::showError(error, tr("Escriba un monto mayor que cero."), amountEdit);
        return;
    }
    if (reasonEdit->text().trimmed().isEmpty()) {
        AguaraForm::showError(error, tr("Indique el motivo de la transferencia."), reasonEdit);
        return;
    }
    if (!cash->transfer(target->currentData().toLongLong(), amount, reasonEdit->text())) {
        AguaraForm::showError(error, cash->lastError(), amountEdit);
        return;
    }
    value = amount;
    QDialog::accept();
}

// --- ProviderPaymentDialog -----------------------------------------------------

ProviderPaymentDialog::ProviderPaymentDialog(ServiceCatalog *services, CashService *cash, QWidget *parent)
    : QDialog(parent), services(services), cash(cash)
{
    QVBoxLayout *layout = dialogHeader(this, tr("Pago a proveedor de servicios"),
        tr("Efectivo de la caja que se paga al proveedor: saldo comprado para una línea, o lo que se le cobró."));
    accounts = services->accounts();
    auto form = makeForm();
    accountBox = new QComboBox;
    accountBox->setObjectName(QStringLiteral("providerAccount"));
    for (const ProviderAccount &a : qAsConst(accounts))
        accountBox->addItem(a.name, a.id);
    balance = new QLabel;
    balance->setObjectName(QStringLiteral("providerBalance"));
    AguaraStyle::setRole(balance, AguaraStyle::Muted);
    paidEdit = moneyField(QStringLiteral("providerPaid"));
    creditedEdit = moneyField(QStringLiteral("providerCredited"));
    creditedEdit->setToolTip(tr("Lo que entra en el saldo. Si el proveedor vende con descuento, es más que lo pagado."));
    noteEdit = new QLineEdit;
    noteEdit->setObjectName(QStringLiteral("providerNote"));
    noteEdit->setPlaceholderText(tr("Vendedor, número de comprobante"));
    form->addRow(tr("Cuenta:"), accountBox);
    form->addRow(QString(), balance);
    form->addRow(AguaraForm::required(tr("Pagado en efectivo:")), paidEdit);
    form->addRow(AguaraForm::required(tr("Acreditado en el saldo:")), creditedEdit);
    form->addRow(tr("Nota:"), noteEdit);
    layout->addLayout(form);
    error = AguaraForm::errorLabel(QStringLiteral("providerError"));
    layout->addWidget(error);
    if (accounts.isEmpty())
        AguaraForm::showError(error, tr("No hay cuentas de proveedores: se cargan en Servicios > Saldos."));
    layout->addWidget(acceptCancel(this, tr("Pagar")));
    setMinimumWidth(460);

    connect(accountBox, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &ProviderPaymentDialog::showBalance);
    connect(paidEdit, &QLineEdit::textEdited, this, [this](const QString &text) {
        if (!creditedTouched)
            creditedEdit->setText(text);
    });
    connect(creditedEdit, &QLineEdit::textEdited, this, [this]() { creditedTouched = true; });
    showBalance();
    paidEdit->setFocus();
}

void ProviderPaymentDialog::showBalance()
{
    const int row = accountBox->currentIndex();
    if (row < 0 || row >= accounts.size()) {
        balance->clear();
        return;
    }
    const ProviderAccount &a = accounts.at(row);
    QString text = tr("Saldo según el sistema: %1").arg(AguaraMoney::formatWithSymbol(a.balance));
    if (a.low())
        text += tr(" (bajo el mínimo de %1)").arg(AguaraMoney::formatWithSymbol(a.minimum));
    balance->setText(text);
}

QString ProviderPaymentDialog::account() const
{
    return accountBox->currentText();
}

void ProviderPaymentDialog::accept()
{
    if (accounts.isEmpty())
        return;
    Money paid = 0, credited = 0;
    if (!AguaraMoney::parse(paidEdit->text(), &paid) || paid <= 0) {
        AguaraForm::showError(error, tr("Escriba lo que se paga, mayor que cero."), paidEdit);
        return;
    }
    if (!AguaraMoney::parse(creditedEdit->text(), &credited) || credited <= 0) {
        AguaraForm::showError(error, tr("Escriba lo que se acredita en el saldo."), creditedEdit);
        return;
    }
    if (!cash->payProvider(accountBox->currentData().toLongLong(), paid, credited, noteEdit->text())) {
        AguaraForm::showError(error, cash->lastError(), paidEdit);
        return;
    }
    paidValue = paid;
    QDialog::accept();
}

// --- AccountPaymentDialog ------------------------------------------------------

AccountPaymentDialog::AccountPaymentDialog(CustomerService *customers, SalesService *sales, CashService *cash,
                                           UserService *users, qint64 customerId, QWidget *parent)
    : QDialog(parent), customers(customers), sales(sales), cash(cash), users(users)
{
    QVBoxLayout *layout = dialogHeader(this, tr("Cobro de cuenta corriente"),
        tr("El cliente paga lo que debe, o deja una seña: queda a su favor para la próxima compra."));
    auto form = makeForm();
    auto who = new QHBoxLayout;
    customerLabel = new QLabel(tr("Elija el cliente"));
    customerLabel->setObjectName(QStringLiteral("accountCustomer"));
    auto choose = new QPushButton(tr("Elegir cliente..."));
    choose->setObjectName(QStringLiteral("accountPick"));
    choose->setAutoDefault(false);
    who->addWidget(customerLabel, 1);
    who->addWidget(choose);
    balanceLabel = new QLabel;
    balanceLabel->setObjectName(QStringLiteral("accountBalance"));
    AguaraStyle::setRole(balanceLabel, AguaraStyle::Muted);
    methodBox = new QComboBox;
    methodBox->setObjectName(QStringLiteral("accountMethod"));
    methodBox->addItem(AguaraSale::methodName(QString::fromLatin1(PaymentMethod::Cash)),
                       QString::fromLatin1(PaymentMethod::Cash));
    methods = sales->paymentMethods();
    for (const PaymentMethodInfo &m : qAsConst(methods))
        methodBox->addItem(AguaraSale::methodName(m.code), m.code);
    referenceEdit = new QLineEdit;
    referenceEdit->setObjectName(QStringLiteral("accountReference"));
    amountEdit = moneyField(QStringLiteral("accountAmount"));
    noteEdit = new QLineEdit;
    noteEdit->setObjectName(QStringLiteral("accountNote"));
    noteEdit->setPlaceholderText(tr("Seña del trabajo, pago de la cuenta de octubre"));
    form->addRow(tr("Cliente:"), who);
    form->addRow(QString(), balanceLabel);
    form->addRow(tr("Medio:"), methodBox);
    form->addRow(tr("Comprobante:"), referenceEdit);
    form->addRow(AguaraForm::required(tr("Monto:")), amountEdit);
    form->addRow(tr("Nota:"), noteEdit);
    layout->addLayout(form);
    error = AguaraForm::errorLabel(QStringLiteral("accountError"));
    layout->addWidget(error);
    layout->addWidget(acceptCancel(this, tr("Cobrar")));
    setMinimumWidth(480);

    connect(choose, &QPushButton::clicked, this, &AccountPaymentDialog::pick);
    connect(methodBox, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &AccountPaymentDialog::methodChanged);
    methodChanged();
    if (customerId > 0) {
        if (const std::optional<Customer> c = customers->customer(customerId))
            showCustomer(*c);
    }
    amountEdit->setFocus();
}

void AccountPaymentDialog::pick()
{
    CustomerPickDialog dialog(customers, users, this);
    if (dialog.exec() == QDialog::Accepted && dialog.customer().id != 0) {
        // the list may be older than the balance
        const std::optional<Customer> fresh = customers->customer(dialog.customer().id);
        showCustomer(fresh ? *fresh : dialog.customer());
    }
}

void AccountPaymentDialog::showCustomer(const Customer &c)
{
    chosen = c;
    customerLabel->setText(c.document.isEmpty() ? c.name : QStringLiteral("%1 (%2)").arg(c.name, c.document));
    if (c.balance > 0)
        balanceLabel->setText(tr("Debe %1").arg(AguaraMoney::formatWithSymbol(c.balance)));
    else if (c.balance < 0)
        balanceLabel->setText(tr("Tiene %1 a su favor").arg(AguaraMoney::formatWithSymbol(-c.balance)));
    else
        balanceLabel->setText(tr("No debe nada"));
    if (c.balance > 0 && amountEdit->text().trimmed().isEmpty())
        amountEdit->setText(AguaraMoney::format(c.balance));
}

void AccountPaymentDialog::methodChanged()
{
    const QString code = method();
    bool needsCode = false;
    for (const PaymentMethodInfo &m : qAsConst(methods)) {
        if (m.code == code)
            needsCode = m.needsCode;
    }
    referenceEdit->setEnabled(needsCode);
    if (!needsCode)
        referenceEdit->clear();
}

QString AccountPaymentDialog::method() const
{
    return methodBox->currentData().toString();
}

QString AccountPaymentDialog::reference() const
{
    return AguaraSale::normalizeReference(referenceEdit->text());
}

void AccountPaymentDialog::accept()
{
    if (chosen.id == 0) {
        AguaraForm::showError(error, tr("Elija el cliente."));
        return;
    }
    Money amount = 0;
    if (!AguaraMoney::parse(amountEdit->text(), &amount) || amount <= 0) {
        AguaraForm::showError(error, tr("Escriba un monto mayor que cero."), amountEdit);
        return;
    }
    if (referenceEdit->isEnabled() && reference().isEmpty()) {
        AguaraForm::showError(error, tr("Escriba el código del comprobante: es lo que prueba el pago."), referenceEdit);
        return;
    }
    movement = cash->receiveAccountPayment(chosen.id, method(), amount, reference(), noteEdit->text());
    if (movement == 0) {
        AguaraForm::showError(error, cash->lastError(), amountEdit);
        return;
    }
    value = amount;
    chosen.balance -= amount;
    QDialog::accept();
}

// --- ClosingControlsDialog -----------------------------------------------------

bool ClosingControlsDialog::needed(ServiceCatalog *services, MeterService *meters, qint64 registerId)
{
    for (const ProviderAccount &a : services->accounts()) {
        if (a.registerId == registerId)
            return true;
    }
    if (meters) {
        for (const Meter &m : meters->meters()) {
            if (m.registerId == registerId)
                return true;
        }
    }
    return false;
}

ClosingControlsDialog::ClosingControlsDialog(ServiceCatalog *services, MeterService *meters, qint64 registerId,
                                             qint64 sessionId, QWidget *parent)
    : QDialog(parent), services(services), meters(meters), sessionId(sessionId)
{
    QVBoxLayout *layout = dialogHeader(this, tr("Saldos y contadores"),
        tr("Anote lo que muestra cada teléfono o sistema, y el contador de cada máquina. Las diferencias "
           "salen en la planilla de cierre."));
    for (const ProviderAccount &a : services->accounts()) {
        if (a.registerId == registerId)
            accounts << a;
    }
    if (meters) {
        for (const Meter &m : meters->meters()) {
            if (m.registerId == registerId)
                counters << m;
        }
    }
    if (!accounts.isEmpty()) {
        auto heading = new QLabel(tr("Saldo que muestra cada línea"));
        heading->setStyleSheet(QStringLiteral("font-weight: 600;"));
        layout->addWidget(heading);
        auto form = makeForm();
        for (const ProviderAccount &a : qAsConst(accounts)) {
            QLineEdit *edit = moneyField(QStringLiteral("check_%1").arg(a.id));
            balances.insert(a.id, edit);
            form->addRow(a.name + QLatin1Char(':'), edit);
        }
        layout->addLayout(form);
    }
    if (!counters.isEmpty()) {
        auto heading = new QLabel(tr("Contadores de las máquinas"));
        heading->setStyleSheet(QStringLiteral("font-weight: 600;"));
        layout->addWidget(heading);
        auto grid = new QGridLayout;
        grid->setHorizontalSpacing(12);
        grid->setVerticalSpacing(8);
        grid->addWidget(new QLabel(tr("Contador")), 0, 1);
        grid->addWidget(new QLabel(tr("Propias o fallidas")), 0, 2);
        grid->setColumnStretch(0, 1);
        int row = 1;
        for (const Meter &m : qAsConst(counters)) {
            QString name = m.name;
            if (m.lastReading >= 0)
                name += tr(" (anterior: %1)").arg(QLocale(QLocale::Spanish, QLocale::Paraguay).toString(m.lastReading));
            grid->addWidget(new QLabel(name), row, 0);
            QLineEdit *reading = moneyField(QStringLiteral("meter_%1").arg(m.id));
            QLineEdit *own = moneyField(QStringLiteral("meterOwn_%1").arg(m.id), QStringLiteral("0"));
            reading->setFixedWidth(120);
            own->setFixedWidth(120);
            readings.insert(m.id, reading);
            owns.insert(m.id, own);
            grid->addWidget(reading, row, 1);
            grid->addWidget(own, row, 2);
            ++row;
        }
        layout->addLayout(grid);
    }
    error = AguaraForm::errorLabel(QStringLiteral("controlsError"));
    layout->addWidget(error);
    auto buttons = acceptCancel(this, tr("Anotar"));
    buttons->button(QDialogButtonBox::Cancel)->setText(tr("Omitir"));
    layout->addWidget(buttons);
    setMinimumWidth(600);
    if (!balances.isEmpty())
        balances.value(accounts.first().id)->setFocus();
    else if (!readings.isEmpty())
        readings.value(counters.first().id)->setFocus();
}

void ClosingControlsDialog::accept()
{
    // everything checked first: nothing half written by a typo
    QHash<qint64, Money> reported;
    for (const ProviderAccount &a : qAsConst(accounts)) {
        if (doneAccounts.contains(a.id))
            continue;
        QLineEdit *edit = balances.value(a.id);
        Money value = 0;
        if (!AguaraMoney::parse(edit->text(), &value)) {
            AguaraForm::showError(error, tr("Escriba el saldo de %1, aunque sea cero.").arg(a.name), edit);
            return;
        }
        reported.insert(a.id, value);
    }
    QHash<qint64, QPair<qint64, qint64>> read;
    for (const Meter &m : qAsConst(counters)) {
        if (doneMeters.contains(m.id))
            continue;
        qint64 value = 0, own = 0;
        if (!parseCount(readings.value(m.id)->text(), &value)) {
            AguaraForm::showError(error, tr("Escriba el contador de %1.").arg(m.name), readings.value(m.id));
            return;
        }
        if (!parseCount(owns.value(m.id)->text(), &own)) {
            AguaraForm::showError(error, tr("Las copias propias de %1 son un número, o cero.").arg(m.name), owns.value(m.id));
            return;
        }
        read.insert(m.id, qMakePair(value, own));
    }
    for (auto it = reported.cbegin(); it != reported.cend(); ++it) {
        if (!services->checkAccount(it.key(), it.value(), sessionId)) {
            AguaraForm::showError(error, services->lastError(), balances.value(it.key()));
            return;
        }
        doneAccounts.insert(it.key());
        balances.value(it.key())->setEnabled(false);
    }
    for (auto it = read.cbegin(); it != read.cend(); ++it) {
        if (!meters->addReading(it.key(), it.value().first, it.value().second, sessionId, QString())) {
            AguaraForm::showError(error, meters->lastError(), readings.value(it.key()));
            return;
        }
        doneMeters.insert(it.key());
        readings.value(it.key())->setEnabled(false);
        owns.value(it.key())->setEnabled(false);
    }
    QDialog::accept();
}

// --- ExpenseCategoriesDialog ---------------------------------------------------

ExpenseCategoriesDialog::ExpenseCategoriesDialog(CashService *cash, QWidget *parent) : QDialog(parent), cash(cash)
{
    QVBoxLayout *layout = dialogHeader(this, tr("Categorías de gastos"),
        tr("Cada egreso de caja lleva una. Agrupan los gastos en el reporte de ganancia."));
    table = makeSalesTable({ tr("Categoría"), tr("Estado") });
    table->setObjectName(QStringLiteral("categoryTable"));
    table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    table->setColumnWidth(1, 100);
    layout->addWidget(table, 1);
    error = AguaraForm::errorLabel(QStringLiteral("categoryError"));
    layout->addWidget(error);
    auto row = new QHBoxLayout;
    const auto add = [&](const QString &text, const char *name, void (ExpenseCategoriesDialog::*action)()) {
        auto button = new QPushButton(text);
        button->setObjectName(QLatin1String(name));
        button->setAutoDefault(false);
        connect(button, &QPushButton::clicked, this, action);
        row->addWidget(button);
    };
    add(tr("Nueva"), "categoryAdd", &ExpenseCategoriesDialog::add);
    add(tr("Cambiar el nombre"), "categoryRename", &ExpenseCategoriesDialog::rename);
    add(tr("Usar o dejar de usar"), "categoryToggle", &ExpenseCategoriesDialog::toggle);
    row->addStretch();
    auto close = new QPushButton(tr("Cerrar"));
    close->setAutoDefault(false);
    connect(close, &QPushButton::clicked, this, &QDialog::accept);
    row->addWidget(close);
    layout->addLayout(row);
    resize(480, 420);
    reload();
}

void ExpenseCategoriesDialog::reload()
{
    list = cash->expenseCategories(true);
    table->setRowCount(list.size());
    for (int i = 0; i < list.size(); ++i) {
        table->setItem(i, 0, new QTableWidgetItem(list.at(i).name));
        table->setItem(i, 1, new QTableWidgetItem(list.at(i).active ? tr("En uso") : tr("Sin usar")));
    }
}

void ExpenseCategoriesDialog::add()
{
    const QString name = askReason(this, tr("Nueva categoría"), tr("El nombre, por ejemplo Publicidad."), tr("Nombre"));
    if (name.isEmpty())
        return;
    ExpenseCategory c;
    c.name = name;
    if (!cash->saveExpenseCategory(c))
        AguaraForm::showError(error, cash->lastError());
    reload();
}

void ExpenseCategoriesDialog::rename()
{
    const int row = table->currentRow();
    if (row < 0 || row >= list.size())
        return;
    ExpenseCategory c = list.at(row);
    const QString name = askReason(this, tr("Cambiar el nombre"), tr("Actualmente: %1. Los egresos ya hechos conservan el nombre anterior.").arg(c.name), tr("Nombre"));
    if (name.isEmpty())
        return;
    c.name = name;
    if (!cash->saveExpenseCategory(c))
        AguaraForm::showError(error, cash->lastError());
    reload();
}

void ExpenseCategoriesDialog::toggle()
{
    const int row = table->currentRow();
    if (row < 0 || row >= list.size())
        return;
    ExpenseCategory c = list.at(row);
    c.active = !c.active;
    if (!cash->saveExpenseCategory(c))
        AguaraForm::showError(error, cash->lastError());
    reload();
}

// --- the receipt -----------------------------------------------------------------

Receipt accountPaymentReceipt(const StoreInfo &store, const Customer &customer, Money amount, const QString &method,
                              const QString &reference, const QString &registerName, const QString &user)
{
    const auto money = [](Money value) { return AguaraMoney::format(value); };
    const auto tr = [](const char *text) { return QCoreApplication::translate("AccountPaymentDialog", text); };
    Receipt r;
    if (!store.name.isEmpty())
        r.center(store.name, ReceiptLine::Title);
    if (!store.ruc.isEmpty())
        r.center(tr("RUC %1").arg(store.ruc));
    r.center(tr("RECIBO DE PAGO A CUENTA"), ReceiptLine::Strong);
    r.rule();
    r.add(QDateTime::currentDateTime().toString(QStringLiteral("dd/MM/yyyy HH:mm")), registerName);
    r.add(tr("Cliente: %1").arg(customer.name), customer.document);
    r.rule();
    r.add(reference.isEmpty() ? AguaraSale::methodName(method)
                              : QStringLiteral("%1 %2").arg(AguaraSale::methodName(method), reference),
          money(amount), ReceiptLine::Total);
    if (customer.balance > 0)
        r.add(tr("Saldo pendiente"), money(customer.balance));
    else if (customer.balance < 0)
        r.add(tr("Saldo a su favor"), money(-customer.balance));
    else
        r.add(tr("Cuenta saldada"));
    r.rule();
    r.add(tr("Recibido por: %1").arg(user));
    r.center(tr("Comprobante interno. No válido como factura."));
    return r;
}
