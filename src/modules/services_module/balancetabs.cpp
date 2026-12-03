#include "balancetabs.h"

#include <formcheck.h>

#include <QComboBox>
#include <QDateEdit>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QLocale>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QTableWidget>
#include <QVBoxLayout>

namespace {

QVBoxLayout *header(QDialog *dialog, const QString &title, const QString &subtitle)
{
    dialog->setWindowTitle(title);
    auto layout = new QVBoxLayout(dialog);
    layout->setContentsMargins(24, 20, 24, 18);
    layout->setSpacing(10);
    auto heading = new QLabel(title);
    AguaraStyle::setRole(heading, AguaraStyle::Title);
    layout->addWidget(heading);
    if (!subtitle.isEmpty()) {
        auto text = new QLabel(subtitle);
        text->setWordWrap(true);
        AguaraStyle::setRole(text, AguaraStyle::Muted);
        layout->addWidget(text);
    }
    return layout;
}

QDialogButtonBox *buttons(QDialog *dialog, const QString &acceptText)
{
    auto box = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    box->button(QDialogButtonBox::Ok)->setText(acceptText);
    box->button(QDialogButtonBox::Ok)->setObjectName(QStringLiteral("dialogAccept"));
    AguaraStyle::setRole(box->button(QDialogButtonBox::Ok), AguaraStyle::Primary);
    box->button(QDialogButtonBox::Cancel)->setText(QObject::tr("Cancelar"));
    QObject::connect(box, &QDialogButtonBox::accepted, dialog, &QDialog::accept);
    QObject::connect(box, &QDialogButtonBox::rejected, dialog, &QDialog::reject);
    return box;
}

QTableWidget *makeTable(const QStringList &headers, const char *name)
{
    auto table = new QTableWidget(0, headers.size());
    table->setObjectName(QLatin1String(name));
    table->setHorizontalHeaderLabels(headers);
    table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table->setSelectionBehavior(QAbstractItemView::SelectRows);
    table->setSelectionMode(QAbstractItemView::SingleSelection);
    table->setAlternatingRowColors(true);
    table->setShowGrid(false);
    table->verticalHeader()->hide();
    table->horizontalHeader()->setHighlightSections(false);
    table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    return table;
}

QTableWidgetItem *right(const QString &text)
{
    auto item = new QTableWidgetItem(text);
    item->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
    return item;
}

QLineEdit *moneyEdit(const QString &name, const QString &text = QString())
{
    auto edit = new QLineEdit(text);
    edit->setObjectName(name);
    edit->setAlignment(Qt::AlignRight);
    return edit;
}

QComboBox *registers(ReportService *reports, qint64 current, const QString &name)
{
    auto box = new QComboBox;
    box->setObjectName(name);
    box->addItem(QObject::tr("Ninguna"), 0);
    for (const ReportChoice &c : reports->registers())
        box->addItem(c.name, c.id);
    box->setCurrentIndex(qMax(0, box->findData(current)));
    return box;
}

QString count(qint64 value)
{
    return QLocale(QLocale::Spanish, QLocale::Paraguay).toString(value);
}

QHBoxLayout *buttonRow(QWidget *owner, const QList<QPair<QString, const char *>> &items, QList<QPushButton *> *made)
{
    auto row = new QHBoxLayout;
    for (const auto &item : items) {
        auto button = new QPushButton(item.first);
        button->setObjectName(QLatin1String(item.second));
        button->setParent(owner);
        row->addWidget(button);
        made->append(button);
    }
    row->addStretch();
    return row;
}

} // namespace

// --- AccountsTab -----------------------------------------------------------------

AccountsTab::AccountsTab(ServiceCatalog *services, UserService *users, ReportService *reports, QWidget *parent)
    : QWidget(parent), services(services), users(users), reports(reports)
{
    auto layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 12, 0, 0);
    layout->setSpacing(10);
    auto hint = new QLabel(tr("Cada teléfono, billetera o sistema de un proveedor que tiene saldo. Los servicios que lo usan "
                              "lo mueven solos; los pagos al proveedor lo cargan. Al cerrar, la caja asignada anota lo que "
                              "muestra la línea y la diferencia sale en la planilla."));
    hint->setWordWrap(true);
    AguaraStyle::setRole(hint, AguaraStyle::Muted);
    layout->addWidget(hint);
    table = makeTable({ tr("Cuenta"), tr("Proveedor"), tr("Caja"), tr("Saldo"), tr("Mínimo"), tr("Último control"),
                        tr("Diferencia"), tr("Estado") }, "accountTable");
    for (int column = 1; column < table->columnCount(); ++column)
        table->setColumnWidth(column, column == 5 ? 140 : 110);
    layout->addWidget(table, 1);
    message = new QLabel;
    message->setObjectName(QStringLiteral("accountMessage"));
    message->setWordWrap(true);
    message->hide();
    layout->addWidget(message);
    QList<QPushButton *> made;
    layout->addLayout(buttonRow(this, { { tr("Nueva cuenta"), "accountAdd" }, { tr("Modificar"), "accountEdit" },
                                        { tr("Movimientos"), "accountMovements" },
                                        { tr("Pago o depósito"), "accountPayment" },
                                        { tr("Comisión acreditada"), "accountCommission" },
                                        { tr("Control de saldo"), "accountCheck" }, { tr("Ajuste"), "accountAdjust" },
                                        { tr("Dar de baja o reactivar"), "accountToggle" } }, &made));
    AguaraStyle::setRole(made.at(0), AguaraStyle::Primary);
    connect(made.at(0), &QPushButton::clicked, this, &AccountsTab::add);
    connect(made.at(1), &QPushButton::clicked, this, &AccountsTab::editSelected);
    connect(made.at(2), &QPushButton::clicked, this, &AccountsTab::showMovements);
    connect(made.at(3), &QPushButton::clicked, this, [this]() { addMoney(ProviderMovementType::Payment); });
    connect(made.at(4), &QPushButton::clicked, this, [this]() { addMoney(ProviderMovementType::Commission); });
    connect(made.at(5), &QPushButton::clicked, this, &AccountsTab::check);
    connect(made.at(6), &QPushButton::clicked, this, [this]() { addMoney(ProviderMovementType::Adjustment); });
    connect(made.at(7), &QPushButton::clicked, this, &AccountsTab::toggle);
    connect(table, &QTableWidget::cellDoubleClicked, this, &AccountsTab::showMovements);
    reload();
}

void AccountsTab::say(const char *role, const QString &text)
{
    AguaraStyle::setRole(message, role);
    message->setText(text);
    message->setVisible(!text.isEmpty());
}

void AccountsTab::reload()
{
    const qint64 keep = selected() ? selected()->id : 0;
    list = services->accounts(true);
    table->setRowCount(list.size());
    int current = list.isEmpty() ? -1 : 0;
    for (int row = 0; row < list.size(); ++row) {
        const ProviderAccount &a = list.at(row);
        table->setItem(row, 0, new QTableWidgetItem(a.name));
        table->setItem(row, 1, new QTableWidgetItem(a.provider));
        table->setItem(row, 2, new QTableWidgetItem(a.registerName));
        table->setItem(row, 3, right(AguaraMoney::format(a.balance)));
        table->setItem(row, 4, right(a.minimum > 0 ? AguaraMoney::format(a.minimum) : QString()));
        table->setItem(row, 5, new QTableWidgetItem(a.lastCheck.isValid() ? a.lastCheck.toString(QStringLiteral("dd/MM/yyyy HH:mm"))
                                                                          : QString()));
        table->setItem(row, 6, right(a.lastCheck.isValid() ? AguaraMoney::format(a.lastDifference) : QString()));
        const QString state = !a.active ? tr("De baja") : a.balance < 0 ? tr("Se le debe")
                            : a.low() ? tr("Cargar saldo") : tr("Bien");
        auto stateItem = new QTableWidgetItem(state);
        if (a.low() || (a.active && a.balance < 0))
            stateItem->setForeground(AguaraStyle::color(AguaraStyle::Color::Danger));
        table->setItem(row, 7, stateItem);
        if (a.id == keep)
            current = row;
    }
    if (current >= 0)
        table->selectRow(current);
}

const ProviderAccount *AccountsTab::selected() const
{
    const int row = table->currentRow();
    return row >= 0 && row < list.size() ? &list.at(row) : nullptr;
}

void AccountsTab::add()
{
    if (!users->authorize(QStringLiteral("servicios.editar"), tr("Crear una cuenta de proveedor"), this))
        return;
    if (AccountDialog(services, reports, ProviderAccount(), this).exec() == QDialog::Accepted) {
        reload();
        say(AguaraStyle::Success, tr("Cuenta creada. Asígnela a los servicios que la usan, en la pestaña Servicios."));
    }
}

void AccountsTab::editSelected()
{
    if (!selected())
        return;
    const ProviderAccount a = *selected();
    if (!users->authorize(QStringLiteral("servicios.editar"), tr("Modificar la cuenta %1").arg(a.name), this))
        return;
    if (AccountDialog(services, reports, a, this).exec() == QDialog::Accepted)
        reload();
}

void AccountsTab::showMovements()
{
    if (!selected())
        return;
    AccountMovementsDialog(services, *selected(), this).exec();
}

void AccountsTab::addMoney(const char *type)
{
    if (!selected())
        return;
    const ProviderAccount a = *selected();
    if (!users->authorize(QStringLiteral("servicios.saldos"), tr("Mover el saldo de %1").arg(a.name), this))
        return;
    if (AccountMoneyDialog(services, a, type, this).exec() == QDialog::Accepted) {
        reload();
        say(AguaraStyle::Success, tr("Movimiento registrado en %1.").arg(a.name));
    }
}

/// What the line says now, against the system. Whoever does it sees the
/// difference: this is not the cashier's blind count.
void AccountsTab::check()
{
    if (!selected())
        return;
    const ProviderAccount a = *selected();
    if (!users->authorize(QStringLiteral("servicios.saldos"), tr("Controlar el saldo de %1").arg(a.name), this))
        return;
    bool ok = false;
    const QString text = QInputDialog::getText(this, tr("Control de saldo"),
                                               tr("Saldo que muestra %1 ahora:").arg(a.name), QLineEdit::Normal, QString(), &ok);
    if (!ok)
        return;
    Money reported = 0;
    if (!AguaraMoney::parse(text, &reported)) {
        say(AguaraStyle::Error, tr("El saldo no es un importe válido."));
        return;
    }
    if (!services->checkAccount(a.id, reported, 0)) {
        say(AguaraStyle::Error, services->lastError());
        return;
    }
    reload();
    const Money difference = reported - a.balance;
    say(difference == 0 ? AguaraStyle::Success : AguaraStyle::Warning,
        difference == 0 ? tr("%1 coincide con el sistema.").arg(a.name)
                        : tr("%1: la línea dice Gs. %2 y el sistema Gs. %3, diferencia Gs. %4. Revise las operaciones; "
                             "si la línea tiene razón, haga un ajuste.")
                              .arg(a.name, AguaraMoney::format(reported), AguaraMoney::format(a.balance),
                                   AguaraMoney::format(difference)));
}

void AccountsTab::toggle()
{
    if (!selected())
        return;
    const ProviderAccount a = *selected();
    if (!users->authorize(QStringLiteral("servicios.editar"),
                          (a.active ? tr("Dar de baja la cuenta %1") : tr("Reactivar la cuenta %1")).arg(a.name), this))
        return;
    if (!services->setAccountActive(a.id, !a.active))
        say(AguaraStyle::Error, services->lastError());
    reload();
}

// --- AccountDialog ---------------------------------------------------------------

AccountDialog::AccountDialog(ServiceCatalog *services, ReportService *reports, const ProviderAccount &account, QWidget *parent)
    : QDialog(parent), services(services), account(account)
{
    const bool fresh = account.id == 0;
    QVBoxLayout *layout = header(this, fresh ? tr("Nueva cuenta de proveedor") : tr("Modificar cuenta"),
        tr("Un teléfono, billetera o sistema con saldo. En las notas, cómo cargarlo y a quién llamar: nunca claves ni PIN."));
    auto form = new QFormLayout;
    form->setHorizontalSpacing(12);
    form->setVerticalSpacing(8);
    name = new QLineEdit(account.name);
    name->setObjectName(QStringLiteral("accountName"));
    name->setPlaceholderText(tr("Tigo 1 - 0983 338017"));
    provider = new QComboBox;
    provider->setObjectName(QStringLiteral("accountProvider"));
    provider->setEditable(true);
    QStringList known;
    for (const ProviderAccount &a : services->accounts(true)) {
        if (!a.provider.isEmpty() && !known.contains(a.provider, Qt::CaseInsensitive))
            known << a.provider;
    }
    known.sort(Qt::CaseInsensitive);
    provider->addItems(known);
    provider->setCurrentText(account.provider);
    registerBox = registers(reports, account.registerId, QStringLiteral("accountRegister"));
    registerBox->setToolTip(tr("La caja que tiene el teléfono: al cerrar, anota su saldo."));
    minimum = moneyEdit(QStringLiteral("accountMinimum"), account.minimum > 0 ? AguaraMoney::format(account.minimum) : QString());
    minimum->setToolTip(tr("Por debajo, la caja avisa que hay que cargar."));
    notes = new QPlainTextEdit(account.notes);
    notes->setObjectName(QStringLiteral("accountNotes"));
    notes->setMaximumHeight(90);
    form->addRow(AguaraForm::required(tr("Nombre:")), name);
    form->addRow(tr("Proveedor:"), provider);
    form->addRow(tr("Caja que la controla:"), registerBox);
    form->addRow(tr("Mínimo a mantener:"), minimum);
    if (fresh) {
        opening = moneyEdit(QStringLiteral("accountOpening"), QStringLiteral("0"));
        opening->setToolTip(tr("Lo que tiene hoy. Negativo si se le debe al proveedor."));
        form->addRow(tr("Saldo inicial:"), opening);
    }
    form->addRow(tr("Notas:"), notes);
    layout->addLayout(form);
    error = AguaraForm::errorLabel(QStringLiteral("accountDialogError"));
    layout->addWidget(error);
    layout->addWidget(buttons(this, tr("Guardar")));
    setMinimumWidth(520);
    name->setFocus();
}

void AccountDialog::accept()
{
    ProviderAccount a = account;
    a.name = name->text();
    a.provider = provider->currentText();
    a.registerId = registerBox->currentData().toLongLong();
    a.notes = notes->toPlainText();
    a.minimum = 0;
    if (!minimum->text().trimmed().isEmpty() && (!AguaraMoney::parse(minimum->text(), &a.minimum) || a.minimum < 0)) {
        AguaraForm::showError(error, tr("El mínimo no es un importe válido."), minimum);
        return;
    }
    if (opening) {
        QString text = opening->text().trimmed();
        const bool negative = text.startsWith(QLatin1Char('-'));
        if (negative)
            text.remove(0, 1);
        if (!text.isEmpty() && !AguaraMoney::parse(text, &a.balance)) {
            AguaraForm::showError(error, tr("El saldo inicial no es un importe válido."), opening);
            return;
        }
        if (negative)
            a.balance = -a.balance;
    }
    if (services->saveAccount(a) == 0) {
        AguaraForm::showError(error, services->lastError(), name);
        return;
    }
    QDialog::accept();
}

// --- AccountMoneyDialog ----------------------------------------------------------

AccountMoneyDialog::AccountMoneyDialog(ServiceCatalog *services, const ProviderAccount &account, const char *type,
                                       QWidget *parent)
    : QDialog(parent), services(services), account(account), type(type)
{
    const QString kind = QString::fromLatin1(type);
    const bool payment = kind == QLatin1String(ProviderMovementType::Payment);
    const bool adjustment = kind == QLatin1String(ProviderMovementType::Adjustment);
    QVBoxLayout *layout = header(this,
        payment ? tr("Pago o depósito: %1").arg(account.name)
                : adjustment ? tr("Ajuste: %1").arg(account.name) : tr("Comisión acreditada: %1").arg(account.name),
        payment ? tr("Saldo comprado o lo cobrado depositado, pagado fuera de la caja (banco, transferencia). "
                     "Si se paga con el efectivo de una caja, hágalo desde la caja: Pago a proveedor.")
        : adjustment ? tr("Para que el sistema diga lo mismo que la línea: positivo suma, negativo resta. El motivo queda en la auditoría.")
                     : tr("La comisión que el proveedor cargó en el saldo."));
    auto form = new QFormLayout;
    form->setHorizontalSpacing(12);
    form->setVerticalSpacing(8);
    amount = moneyEdit(QStringLiteral("accountAmount"));
    form->addRow(AguaraForm::required(payment ? tr("Acreditado en el saldo:") : tr("Monto:")), amount);
    if (payment) {
        paid = moneyEdit(QStringLiteral("accountPaid"));
        paid->setToolTip(tr("Lo que costó. Si el proveedor vende con descuento, es menos que lo acreditado."));
        form->addRow(AguaraForm::required(tr("Pagado:")), paid);
        connect(amount, &QLineEdit::textEdited, paid, [this](const QString &text) {
            if (!paid->isModified())
                paid->setText(text);
        });
    }
    note = new QLineEdit;
    note->setObjectName(QStringLiteral("accountNote"));
    form->addRow(adjustment ? AguaraForm::required(tr("Motivo:")) : tr("Nota:"), note);
    layout->addLayout(form);
    error = AguaraForm::errorLabel(QStringLiteral("accountMoneyError"));
    layout->addWidget(error);
    layout->addWidget(buttons(this, tr("Registrar")));
    setMinimumWidth(480);
    amount->setFocus();
}

void AccountMoneyDialog::accept()
{
    QString text = amount->text().trimmed();
    const bool negative = text.startsWith(QLatin1Char('-'));
    if (negative)
        text.remove(0, 1);
    Money value = 0, cost = 0;
    if (!AguaraMoney::parse(text, &value) || value == 0) {
        AguaraForm::showError(error, tr("Escriba el monto."), amount);
        return;
    }
    if (negative)
        value = -value;
    if (paid && (!AguaraMoney::parse(paid->text(), &cost) || cost < 0)) {
        AguaraForm::showError(error, tr("Escriba lo que se pagó."), paid);
        return;
    }
    if (!services->addAccountMovement(account.id, type, value, cost, note->text())) {
        AguaraForm::showError(error, services->lastError(), amount);
        return;
    }
    QDialog::accept();
}

// --- AccountMovementsDialog ------------------------------------------------------

AccountMovementsDialog::AccountMovementsDialog(ServiceCatalog *services, const ProviderAccount &account, QWidget *parent)
    : QDialog(parent), services(services), account(account)
{
    QVBoxLayout *layout = header(this, tr("Movimientos: %1").arg(account.name),
                                 tr("Saldo según el sistema: %1").arg(AguaraMoney::formatWithSymbol(account.balance)));
    auto dates = new QHBoxLayout;
    from = new QDateEdit(QDate::currentDate().addDays(-30));
    from->setObjectName(QStringLiteral("movementsFrom"));
    from->setCalendarPopup(true);
    to = new QDateEdit(QDate::currentDate());
    to->setObjectName(QStringLiteral("movementsTo"));
    to->setCalendarPopup(true);
    dates->addWidget(new QLabel(tr("Desde")));
    dates->addWidget(from);
    dates->addWidget(new QLabel(tr("hasta")));
    dates->addWidget(to);
    dates->addStretch();
    layout->addLayout(dates);
    table = makeTable({ tr("Detalle"), tr("Fecha"), tr("Documento"), tr("Monto"), tr("Pagado"), tr("Saldo"), tr("Usuario") },
                      "movementsTable");
    table->setColumnWidth(1, 140);
    table->setColumnWidth(2, 150);
    layout->addWidget(table, 1);
    auto close = new QDialogButtonBox(QDialogButtonBox::Close);
    close->button(QDialogButtonBox::Close)->setText(tr("Cerrar"));
    connect(close, &QDialogButtonBox::rejected, this, &QDialog::reject);
    layout->addWidget(close);
    connect(from, &QDateEdit::dateChanged, this, &AccountMovementsDialog::reload);
    connect(to, &QDateEdit::dateChanged, this, &AccountMovementsDialog::reload);
    resize(900, 520);
    reload();
}

void AccountMovementsDialog::reload()
{
    const QList<ProviderMovement> moves = services->accountMovements(account.id, from->date(), to->date());
    table->setRowCount(moves.size());
    for (int row = 0; row < moves.size(); ++row) {
        const ProviderMovement &m = moves.at(row);
        QString what = m.type == QLatin1String(ProviderMovementType::Sale) ? tr("Venta")
                     : m.type == QLatin1String(ProviderMovementType::Void) ? tr("Anulación")
                     : m.type == QLatin1String(ProviderMovementType::Payment) ? tr("Pago o compra de saldo")
                     : m.type == QLatin1String(ProviderMovementType::Commission) ? tr("Comisión") : tr("Ajuste");
        if (!m.note.isEmpty())
            what += QStringLiteral(": ") + m.note;
        table->setItem(row, 0, new QTableWidgetItem(what));
        table->setItem(row, 1, new QTableWidgetItem(m.when.toString(QStringLiteral("dd/MM/yyyy HH:mm"))));
        table->setItem(row, 2, new QTableWidgetItem(m.document));
        table->setItem(row, 3, right(AguaraMoney::format(m.amount)));
        table->setItem(row, 4, right(m.paid != 0 ? AguaraMoney::format(m.paid) : QString()));
        table->setItem(row, 5, right(AguaraMoney::format(m.balance)));
        table->setItem(row, 6, new QTableWidgetItem(m.user));
    }
    table->scrollToBottom();
}

// --- MetersTab -------------------------------------------------------------------

MetersTab::MetersTab(MeterService *meters, ProductService *products, UserService *users, ReportService *reports,
                     QWidget *parent)
    : QWidget(parent), meters(meters), products(products), users(users), reports(reports)
{
    auto layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 12, 0, 0);
    layout->setSpacing(10);
    auto hint = new QLabel(tr("Fotocopiadoras e impresoras con contador. Lo que hizo la máquina entre dos lecturas se compara "
                              "con lo vendido de sus artículos. La caja asignada anota el contador al cerrar."));
    hint->setWordWrap(true);
    AguaraStyle::setRole(hint, AguaraStyle::Muted);
    layout->addWidget(hint);
    table = makeTable({ tr("Máquina"), tr("Caja"), tr("Artículos"), tr("Última lectura"), tr("Fecha"), tr("Estado") },
                      "meterTable");
    table->setColumnWidth(1, 110);
    table->setColumnWidth(2, 220);
    table->setColumnWidth(3, 110);
    table->setColumnWidth(4, 140);
    table->setColumnWidth(5, 90);
    layout->addWidget(table, 1);
    message = new QLabel;
    message->setObjectName(QStringLiteral("meterMessage"));
    message->setWordWrap(true);
    message->hide();
    layout->addWidget(message);
    QList<QPushButton *> made;
    layout->addLayout(buttonRow(this, { { tr("Nuevo contador"), "meterAdd" }, { tr("Modificar"), "meterEdit" },
                                        { tr("Anotar lectura"), "meterRead" },
                                        { tr("Dar de baja o reactivar"), "meterToggle" } }, &made));
    AguaraStyle::setRole(made.at(0), AguaraStyle::Primary);
    connect(made.at(0), &QPushButton::clicked, this, &MetersTab::add);
    connect(made.at(1), &QPushButton::clicked, this, &MetersTab::editSelected);
    connect(made.at(2), &QPushButton::clicked, this, &MetersTab::read);
    connect(made.at(3), &QPushButton::clicked, this, &MetersTab::toggle);
    reload();
}

void MetersTab::say(const char *role, const QString &text)
{
    AguaraStyle::setRole(message, role);
    message->setText(text);
    message->setVisible(!text.isEmpty());
}

void MetersTab::reload()
{
    const qint64 keep = selected() ? selected()->id : 0;
    list = meters->meters(true);
    table->setRowCount(list.size());
    int current = list.isEmpty() ? -1 : 0;
    for (int row = 0; row < list.size(); ++row) {
        const Meter &m = list.at(row);
        table->setItem(row, 0, new QTableWidgetItem(m.name));
        table->setItem(row, 1, new QTableWidgetItem(m.registerName));
        table->setItem(row, 2, new QTableWidgetItem(m.articles.join(QStringLiteral(", "))));
        table->setItem(row, 3, right(m.lastReading >= 0 ? count(m.lastReading) : QString()));
        table->setItem(row, 4, new QTableWidgetItem(m.lastReadingAt.isValid()
                                                        ? m.lastReadingAt.toString(QStringLiteral("dd/MM/yyyy HH:mm")) : QString()));
        table->setItem(row, 5, new QTableWidgetItem(m.active ? tr("En uso") : tr("De baja")));
        if (m.id == keep)
            current = row;
    }
    if (current >= 0)
        table->selectRow(current);
}

const Meter *MetersTab::selected() const
{
    const int row = table->currentRow();
    return row >= 0 && row < list.size() ? &list.at(row) : nullptr;
}

void MetersTab::add()
{
    if (!users->authorize(QStringLiteral("servicios.contadores"), tr("Crear un contador"), this))
        return;
    if (MeterDialog(meters, products, reports, Meter(), this).exec() == QDialog::Accepted) {
        reload();
        say(AguaraStyle::Success, tr("Contador creado. Anote la primera lectura: desde ahí se compara."));
    }
}

void MetersTab::editSelected()
{
    if (!selected())
        return;
    const Meter m = *selected();
    if (!users->authorize(QStringLiteral("servicios.contadores"), tr("Modificar el contador %1").arg(m.name), this))
        return;
    if (MeterDialog(meters, products, reports, m, this).exec() == QDialog::Accepted)
        reload();
}

void MetersTab::read()
{
    if (!selected())
        return;
    const Meter m = *selected();
    if (!users->authorize(QStringLiteral("servicios.contadores"), tr("Anotar el contador de %1").arg(m.name), this))
        return;
    bool ok = false;
    const QString text = QInputDialog::getText(this, tr("Anotar lectura"),
        m.lastReading >= 0 ? tr("Contador de %1 ahora (anterior: %2):").arg(m.name, count(m.lastReading))
                           : tr("Contador de %1 ahora:").arg(m.name), QLineEdit::Normal, QString(), &ok);
    if (!ok)
        return;
    QString digits = text.trimmed();
    digits.remove(QLatin1Char('.'));
    const qint64 value = digits.toLongLong(&ok);
    if (!ok) {
        say(AguaraStyle::Error, tr("El contador es un número."));
        return;
    }
    qint64 own = 0;
    if (m.lastReading >= 0) {
        own = QInputDialog::getInt(this, tr("Anotar lectura"), tr("Copias propias o fallidas desde la lectura anterior:"),
                                   0, 0, 100000000, 1, &ok);
        if (!ok)
            return;
    }
    const std::optional<MeterCheck> c = meters->addReading(m.id, value, own, 0, QString());
    if (!c) {
        say(AguaraStyle::Error, meters->lastError());
        return;
    }
    reload();
    if (m.lastReading < 0)
        say(AguaraStyle::Success, tr("Primera lectura de %1 anotada.").arg(m.name));
    else
        say(c->difference() == 0 ? AguaraStyle::Success : AguaraStyle::Warning,
            tr("%1: hizo %2 copias, se vendieron %3 y %4 fueron propias o fallidas. Diferencia: %5.")
                .arg(m.name, count(c->made()), count(c->sold), count(c->own), count(c->difference())));
}

void MetersTab::toggle()
{
    if (!selected())
        return;
    const Meter m = *selected();
    if (!users->authorize(QStringLiteral("servicios.contadores"),
                          (m.active ? tr("Dar de baja el contador %1") : tr("Reactivar el contador %1")).arg(m.name), this))
        return;
    if (!meters->setMeterActive(m.id, !m.active))
        say(AguaraStyle::Error, meters->lastError());
    reload();
}

// --- MeterDialog -----------------------------------------------------------------

MeterDialog::MeterDialog(MeterService *meters, ProductService *products, ReportService *reports, const Meter &meter,
                         QWidget *parent)
    : QDialog(parent), meters(meters), products(products), meter(meter)
{
    QVBoxLayout *layout = header(this, meter.id == 0 ? tr("Nuevo contador") : tr("Modificar contador"),
        tr("La máquina y lo que se vende de lo que hace: fotocopias, impresiones. Cada unidad vendida cuenta una copia."));
    auto form = new QFormLayout;
    form->setHorizontalSpacing(12);
    form->setVerticalSpacing(8);
    name = new QLineEdit(meter.name);
    name->setObjectName(QStringLiteral("meterName"));
    name->setPlaceholderText(tr("Toshiba 2060"));
    registerBox = registers(reports, meter.registerId, QStringLiteral("meterRegister"));
    articles = new QLineEdit(meter.articles.join(QStringLiteral(", ")));
    articles->setObjectName(QStringLiteral("meterArticles"));
    articles->setPlaceholderText(tr("Códigos, separados por comas"));
    found = new QLabel;
    found->setObjectName(QStringLiteral("meterFound"));
    found->setWordWrap(true);
    AguaraStyle::setRole(found, AguaraStyle::Muted);
    form->addRow(AguaraForm::required(tr("Máquina:")), name);
    form->addRow(tr("Caja que la controla:"), registerBox);
    form->addRow(AguaraForm::required(tr("Artículos:")), articles);
    form->addRow(QString(), found);
    layout->addLayout(form);
    error = AguaraForm::errorLabel(QStringLiteral("meterDialogError"));
    layout->addWidget(error);
    layout->addWidget(buttons(this, tr("Guardar")));
    setMinimumWidth(520);
    connect(articles, &QLineEdit::editingFinished, this, &MeterDialog::describe);
    describe();
    name->setFocus();
}

void MeterDialog::describe()
{
    QStringList names;
    for (const QString &part : articles->text().split(QLatin1Char(','), Qt::SkipEmptyParts)) {
        const QString code = part.trimmed();
        const std::optional<Product> p = products->product(code);
        names << (p ? QStringLiteral("%1: %2").arg(code, p->description) : tr("%1: no existe").arg(code));
    }
    found->setText(names.join(QStringLiteral("; ")));
}

void MeterDialog::accept()
{
    Meter m = meter;
    m.name = name->text();
    m.registerId = registerBox->currentData().toLongLong();
    m.articles.clear();
    for (const QString &part : articles->text().split(QLatin1Char(','), Qt::SkipEmptyParts))
        m.articles << part.trimmed();
    if (meters->saveMeter(m) == 0) {
        AguaraForm::showError(error, meters->lastError(), m.name.trimmed().isEmpty() ? name : articles);
        return;
    }
    QDialog::accept();
}
