// What the store's daily spreadsheet did by hand: the balance of each
// provider line and its check at closing, cash moved between registers, cash
// withdrawals with a card, expense categories and the profit report, the
// copier counters, and customer accounts with deposits. SQLite and PostgreSQL.
#include "testsupport.h"

#include <QTemporaryDir>
#include <QtTest>

using TestSupport::CoreFixture;
using TestSupport::byVoucher;
using TestSupport::inCash;

namespace {

CashCount worth(Money amount)
{
    DenominationCount note;
    note.denomination = 50;
    note.count = int(amount / 50);
    return { note };
}

SaleLine articleLine(const QString &code, Money price, Quantity quantity = AguaraQuantity::One)
{
    SaleLine line;
    line.code = code;
    line.description = QStringLiteral("ARTICULO %1").arg(code);
    line.unit = QStringLiteral("un");
    line.unitPrice = price;
    line.quantity = quantity;
    line.vatRate = 10;
    return line;
}

SaleLine serviceLine(const ServiceInfo &service, Money amount, Money fee = 0)
{
    SaleLine line;
    line.service = AguaraService::charge(service, amount, fee, { { QStringLiteral("Celular"), QStringLiteral("0981123456") } });
    line.description = AguaraService::lineDescription(line.service);
    line.unitPrice = AguaraSale::lineGross(line);
    line.vatRate = line.service.feeVatRate;
    return line;
}

QString receiptText(const Receipt &receipt)
{
    QStringList lines;
    for (const ReceiptLine &line : receipt.lines)
        lines << line.left + QLatin1Char('|') + line.right;
    return lines.join(QLatin1Char('\n'));
}

int column(const ReportResult &r, const QString &title)
{
    for (int i = 0; i < r.columns.size(); ++i) {
        if (r.columns.at(i).title == title)
            return i;
    }
    return -1;
}

Money rowValue(const ReportResult &r, const QString &concept)
{
    for (const QVector<QVariant> &row : r.rows) {
        if (row.at(0).toString() == concept)
            return row.at(1).toLongLong();
    }
    return -999999;
}

} // namespace

class tst_Controls : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase_data() { TestSupport::addBackendRows(); }
    void cleanup();

    void aLineMovesWithItsServices();
    void aProviderIsPaidAndChecked();
    void theBalancesReport();
    void cashGoesToAnotherRegister();
    void aCardPaysAWithdrawal();
    void expensesHaveCategories();
    void theProfitReport();
    void theCopierCounts();
    void aCustomerBuysOnAccount();
    void aCustomerPaysAndLeavesADeposit();
    void theAccountComesBackWithVoidsAndReturns();

private:
    void fill();
    bool openTill() { return m_core.cash->openSession(worth(500000)); }
    Money expected();
    ProviderAccount line(const QString &name, Money opening, Money minimum = 0);
    ServiceInfo topUp(qint64 accountId);
    ServiceInfo giroReceived(qint64 accountId);
    ServiceInfo withdrawal();
    qint64 customer(bool credit, Money limit);

    QTemporaryDir m_tmp;
    CoreFixture m_core;
};

void tst_Controls::cleanup()
{
    m_core.close();
}

void tst_Controls::fill()
{
    for (const QString &code : { QStringLiteral("100"), QStringLiteral("COPIA") }) {
        Product p;
        p.code = code;
        p.description = code == QLatin1String("COPIA") ? QStringLiteral("FOTOCOPIA B/N") : QStringLiteral("CUADERNO");
        p.price = code == QLatin1String("COPIA") ? 250 : 10000;
        p.cost = code == QLatin1String("COPIA") ? 100 : 6000;
        p.vatRate = 10;
        p.stock = AguaraQuantity::whole(1000);
        QVERIFY2(m_core.products->saveProduct(p), qPrintable(m_core.products->lastError()));
    }
}

Money tst_Controls::expected()
{
    const std::optional<CashSession> session = m_core.cash->currentSession();
    return session ? m_core.cash->sessionReport(session->id)->expectedCash : -1;
}

ProviderAccount tst_Controls::line(const QString &name, Money opening, Money minimum)
{
    ProviderAccount a;
    a.name = name;
    a.provider = QStringLiteral("Tigo");
    a.registerId = m_core.cash->currentRegister().id;
    a.minimum = minimum;
    a.balance = opening;
    a.id = m_core.services->saveAccount(a);
    return a;
}

ServiceInfo tst_Controls::topUp(qint64 accountId)
{
    ServiceInfo s;
    s.name = QStringLiteral("Recarga Tigo");
    s.category = QStringLiteral("Recargas");
    s.accountId = accountId;
    s.commissionRate = 5000;        // 5 %
    s.id = m_core.services->saveService(s);
    return s;
}

ServiceInfo tst_Controls::giroReceived(qint64 accountId)
{
    ServiceInfo s;
    s.name = QStringLiteral("Giro Tigo recibido");
    s.category = QStringLiteral("Giros");
    s.payout = true;
    s.accountId = accountId;
    s.id = m_core.services->saveService(s);
    return s;
}

ServiceInfo tst_Controls::withdrawal()
{
    ServiceInfo s;
    s.name = QStringLiteral("Extracción Infonet");
    s.category = QStringLiteral("Extracciones");
    s.withdrawal = true;
    s.feeFixed = 5000;
    s.id = m_core.services->saveService(s);
    return s;
}

qint64 tst_Controls::customer(bool credit, Money limit)
{
    Customer c;
    c.name = QStringLiteral("Imprenta Rodríguez");
    c.documentType = QString::fromLatin1(DocumentType::Ci);
    c.document = QStringLiteral("1234567");
    const qint64 id = m_core.customers->saveCustomer(c);
    if (credit)
        m_core.customers->setCredit(id, true, limit);
    return id;
}

// --- the providers' balances -------------------------------------------------------

void tst_Controls::aLineMovesWithItsServices()
{
    AGUARA_OPEN_FIXTURE(m_core, m_tmp.path());
    fill();
    QVERIFY(openTill());
    const ProviderAccount tigo = line(QStringLiteral("Tigo 1 - 0983 338017"), 500000, 300000);
    QVERIFY2(tigo.id, qPrintable(m_core.services->lastError()));
    const ServiceInfo recarga = topUp(tigo.id);
    const ServiceInfo giro = giroReceived(tigo.id);
    QVERIFY(recarga.id && giro.id);
    QCOMPARE(m_core.services->services().first().accountId, tigo.id);

    // a top-up uses the balance, a giro paid out gives it back
    SaleDraft draft;
    draft.lines << serviceLine(recarga, 250000);
    const qint64 sold = m_core.sales->checkout(draft, { inCash(250000) });
    QVERIFY2(sold > 0, qPrintable(m_core.sales->lastError()));
    QCOMPARE(m_core.services->accounts().first().balance, Money(250000));
    QVERIFY(m_core.services->accounts().first().low());
    SaleDraft paidOut;
    paidOut.lines << serviceLine(giro, 100000);
    QVERIFY2(m_core.sales->checkout(paidOut, {}) > 0, qPrintable(m_core.sales->lastError()));
    QCOMPARE(m_core.services->accounts().first().balance, Money(350000));
    QVERIFY(!m_core.services->accounts().first().low());

    // voided, the top-up comes back
    QVERIFY2(m_core.sales->voidSale(sold, QStringLiteral("número equivocado")), qPrintable(m_core.sales->lastError()));
    QCOMPARE(m_core.services->accounts().first().balance, Money(600000));

    const QList<ProviderMovement> moves = m_core.services->accountMovements(tigo.id, QDate(), QDate());
    QCOMPARE(moves.size(), 4);
    QCOMPARE(moves.at(0).type, QString::fromLatin1(ProviderMovementType::Adjustment));     // the opening balance
    QCOMPARE(moves.at(1).amount, Money(-250000));
    QCOMPARE(moves.at(1).balance, Money(250000));
    QVERIFY(moves.at(1).document.startsWith(QStringLiteral("Venta ")));
    QCOMPARE(moves.at(2).amount, Money(100000));
    QCOMPARE(moves.at(3).type, QString::fromLatin1(ProviderMovementType::Void));
    QCOMPARE(moves.at(3).balance, Money(600000));

    // the sale keeps the account it used
    const std::optional<SaleRecord> record = m_core.sales->sale(sold);
    QCOMPARE(record->totals.items.first().service.accountId, tigo.id);
}

void tst_Controls::aProviderIsPaidAndChecked()
{
    AGUARA_OPEN_FIXTURE(m_core, m_tmp.path());
    fill();
    QVERIFY(openTill());
    const ProviderAccount tigo = line(QStringLiteral("Tigo 1"), 0);
    const Money before = expected();

    // balance bought with the drawer's cash, at a discount
    QVERIFY2(m_core.cash->payProvider(tigo.id, 380000, 400000, QStringLiteral("vendedor Hugo")),
             qPrintable(m_core.cash->lastError()));
    QCOMPARE(expected(), before - 380000);
    QCOMPARE(m_core.services->accounts().first().balance, Money(400000));
    // never more than the drawer has; blind, it doesn't say how much
    QVERIFY(!m_core.cash->payProvider(tigo.id, 10000000, 10000000, QString()));
    QVERIFY(m_core.cash->lastError().contains(QStringLiteral("no alcanza")));
    QVERIFY(!m_core.cash->payProvider(tigo.id, 0, 1000, QString()));

    // from the bank, a commission, an adjustment with its reason
    QVERIFY(m_core.services->addAccountMovement(tigo.id, ProviderMovementType::Payment, 500000, 475000, QStringLiteral("transferencia")));
    QVERIFY(m_core.services->addAccountMovement(tigo.id, ProviderMovementType::Commission, 12000, 0, QString()));
    QVERIFY(!m_core.services->addAccountMovement(tigo.id, ProviderMovementType::Adjustment, -2000, 0, QString()));
    QVERIFY(m_core.services->addAccountMovement(tigo.id, ProviderMovementType::Adjustment, -2000, 0, QStringLiteral("según el teléfono")));
    QCOMPARE(m_core.services->accounts().first().balance, Money(910000));

    // the movement in the drawer says where the money went
    const QList<CashMovement> moves = m_core.cash->movements(m_core.cash->currentSession()->id);
    QCOMPARE(moves.size(), 1);
    QCOMPARE(moves.first().type, QString::fromLatin1(CashMovementType::ProviderPayment));
    QCOMPARE(moves.first().accountName, QStringLiteral("Tigo 1"));
    QCOMPARE(moves.first().cashEffect(), Money(-380000));

    // a check records the difference and changes nothing
    const qint64 session = m_core.cash->currentSession()->id;
    QVERIFY(m_core.services->checkAccount(tigo.id, 900000, session));
    QCOMPARE(m_core.services->accounts().first().balance, Money(910000));
    QCOMPARE(m_core.services->accounts().first().lastDifference, Money(-10000));
    QVERIFY(m_core.services->accounts().first().lastCheck.isValid());
    const QList<BalanceCheck> checks = m_core.services->sessionChecks(session);
    QCOMPARE(checks.size(), 1);
    QCOMPARE(checks.first().difference(), Money(-10000));
    QCOMPARE(m_core.cash->sessionReport(session)->balanceChecks.size(), 1);

    // the closing sheet's count still matches
    QCOMPARE(m_core.cash->closeSession(worth(expected())), CloseResult::Closed);
}

void tst_Controls::theBalancesReport()
{
    AGUARA_OPEN_FIXTURE(m_core, m_tmp.path());
    fill();
    QVERIFY(openTill());
    const ProviderAccount tigo = line(QStringLiteral("Tigo 1"), 100000, 300000);
    ProviderAccount aqui;
    aqui.name = QStringLiteral("Aquí Pago");
    aqui.provider = QStringLiteral("Aquí Pago");
    aqui.id = m_core.services->saveAccount(aqui);
    ServiceInfo bill;
    bill.name = QStringLiteral("ANDE");
    bill.category = QStringLiteral("Pagos");
    bill.accountId = aqui.id;
    bill.id = m_core.services->saveService(bill);
    SaleDraft draft;
    draft.lines << serviceLine(bill, 450000);
    QVERIFY(m_core.sales->checkout(draft, { inCash(450000) }) > 0);

    const std::optional<ReportResult> balances = m_core.reports->run(QStringLiteral("saldos.proveedores"), ReportFilter());
    QVERIFY2(balances, qPrintable(m_core.reports->lastError()));
    QCOMPARE(balances->rows.size(), 2);
    const int state = column(*balances, QStringLiteral("Estado"));
    for (const QVector<QVariant> &row : balances->rows) {
        if (row.at(0).toString() == QStringLiteral("Aquí Pago")) {
            QCOMPARE(row.at(3).toLongLong(), Money(-450000));
            QCOMPARE(row.at(state).toString(), QStringLiteral("Se le debe al proveedor"));
        } else {
            QCOMPARE(row.at(state).toString(), QStringLiteral("Bajo el mínimo: cargar"));
        }
    }
    ReportFilter f;
    f.text = QStringLiteral("aquí");
    const std::optional<ReportResult> moves = m_core.reports->run(QStringLiteral("saldos.movimientos"), f);
    QVERIFY(moves);
    QCOMPARE(moves->rows.size(), 1);
    QCOMPARE(moves->rows.first().at(4).toLongLong(), Money(-450000));
    Q_UNUSED(tigo)
}

// --- between registers ---------------------------------------------------------------

void tst_Controls::cashGoesToAnotherRegister()
{
    AGUARA_OPEN_FIXTURE(m_core, m_tmp.path());
    fill();
    QVERIFY(openTill());
    SqlCashService other(m_core.monitor.get(), QStringLiteral("PC-CAJA-2"));
    const CashRegister two = other.currentRegister();
    QVERIFY(two.id);

    // closed, it can't receive
    QVERIFY(m_core.cash->openRegisters().isEmpty());
    QVERIFY(!m_core.cash->transfer(two.id, 100000, QStringLiteral("cambio")));
    QVERIFY(other.openSession(worth(50000)));
    QCOMPARE(m_core.cash->openRegisters().size(), 1);
    QCOMPARE(m_core.cash->openRegisters().first().name, two.name);

    const Money mine = expected();
    QVERIFY(!m_core.cash->transfer(two.id, 100000, QString()));             // a reason is required
    QVERIFY(!m_core.cash->transfer(two.id, 10000000, QStringLiteral("x")));    // more than there is
    QVERIFY2(m_core.cash->transfer(two.id, 120000, QStringLiteral("préstamo para cambio")),
             qPrintable(m_core.cash->lastError()));
    QCOMPARE(expected(), mine - 120000);
    QCOMPARE(other.sessionReport(other.currentSession()->id)->expectedCash, Money(170000));

    const CashMovement sent = m_core.cash->movements(m_core.cash->currentSession()->id).first();
    QCOMPARE(sent.type, QString::fromLatin1(CashMovementType::TransferOut));
    QCOMPARE(sent.counterpart, two.name);
    QCOMPARE(sent.describe(), QStringLiteral("Transferencia a %1").arg(two.name));
    const CashMovement received = other.movements(other.currentSession()->id).first();
    QCOMPARE(received.type, QString::fromLatin1(CashMovementType::TransferIn));
    QCOMPARE(received.counterpart, m_core.cash->currentRegister().name);

    // the day's count of every register: the transfers add up to nothing
    ReportFilter today;
    today.from = today.to = QDate::currentDate();
    const std::optional<ReportResult> day = m_core.reports->run(QStringLiteral("caja.dia"), today);
    QVERIFY2(day, qPrintable(m_core.reports->lastError()));
    QCOMPARE(day->rows.size(), 2);
    const int transfers = column(*day, QStringLiteral("Transferencias"));
    QCOMPARE(day->totals.at(transfers).toLongLong(), Money(0));
    QVERIFY(day->rows.first().at(column(*day, QStringLiteral("Esperado"))).isNull());     // open: blind

    QCOMPARE(other.closeSession(worth(170000)), CloseResult::Closed);
    QVERIFY(!m_core.cash->transfer(two.id, 1000, QStringLiteral("x")));
}

// --- cash withdrawals with a card ------------------------------------------------------

void tst_Controls::aCardPaysAWithdrawal()
{
    AGUARA_OPEN_FIXTURE(m_core, m_tmp.path());
    fill();
    QVERIFY(openTill());
    const ServiceInfo cashOut = withdrawal();
    QVERIFY2(cashOut.id, qPrintable(m_core.services->lastError()));
    QVERIFY(m_core.services->services().first().withdrawal);
    const Money before = expected();

    SaleDraft draft;
    draft.lines << serviceLine(cashOut, 200000, 5000) << articleLine(QStringLiteral("100"), 10000);
    const SaleTotals totals = AguaraSale::totals(draft);
    QCOMPARE(totals.withdrawals, Money(200000));
    QCOMPARE(totals.net, Money(15000));             // the fee and the notebook
    QCOMPARE(totals.services, Money(0));

    // no card, or not enough of one: refused
    QCOMPARE(m_core.sales->checkout(draft, { inCash(300000) }), qint64(0));
    QVERIFY(m_core.sales->lastError().contains(QStringLiteral("tarjeta")));
    QCOMPARE(m_core.sales->checkout(draft, { byVoucher(PaymentMethod::Debit, 100000, QStringLiteral("A1")), inCash(150000) }), qint64(0));
    // never more by card than the sale and the withdrawal
    QCOMPARE(m_core.sales->checkout(draft, { byVoucher(PaymentMethod::Debit, 300000, QStringLiteral("A1")) }), qint64(0));

    // the card pays everything; the drawer hands the withdrawal over
    const qint64 id = m_core.sales->checkout(draft, { byVoucher(PaymentMethod::Debit, 215000, QStringLiteral("A1")) });
    QVERIFY2(id > 0, qPrintable(m_core.sales->lastError()));
    const std::optional<SaleRecord> record = m_core.sales->sale(id);
    QCOMPARE(record->totals.total, Money(15000));
    QCOMPARE(record->totals.withdrawals, Money(200000));
    QCOMPARE(expected(), before - 200000);

    // part by card, part in cash: the change and the withdrawal come out together
    SaleDraft second;
    second.lines << serviceLine(cashOut, 100000, 5000) << articleLine(QStringLiteral("100"), 10000);
    const qint64 mixed = m_core.sales->checkout(second, { byVoucher(PaymentMethod::Credit, 100000, QStringLiteral("B2")),
                                                          inCash(20000) });
    QVERIFY2(mixed > 0, qPrintable(m_core.sales->lastError()));
    const std::optional<SaleRecord> two = m_core.sales->sale(mixed);
    QCOMPARE(two->totals.total, Money(15000));
    QCOMPARE(expected(), before - 200000 - 100000 + 15000);
    const QString text = receiptText(m_core.print->saleReceipt(*two));
    QVERIFY2(text.contains(QStringLiteral("Extracción entregada en efectivo|100.000")), qPrintable(text));
    QVERIFY2(text.contains(QStringLiteral("Vuelto|5.000")), qPrintable(text));

    // on the closing sheet and the services report, apart from others' money
    const std::optional<CashSessionReport> report = m_core.cash->sessionReport(m_core.cash->currentSession()->id);
    QCOMPARE(report->withdrawals, Money(300000));
    QCOMPARE(report->salesTotal, Money(30000));
    QCOMPARE(report->services.first().collected, Money(0));
    QCOMPARE(report->services.first().withdrawn, Money(300000));
    const std::optional<ReportResult> services = m_core.reports->run(QStringLiteral("servicios.resumen"), ReportFilter());
    QCOMPARE(services->totals.at(column(*services, QStringLiteral("Extracciones"))).toLongLong(), Money(300000));
    QCOMPARE(services->totals.at(column(*services, QStringLiteral("Cobrado"))).toLongLong(), Money(0));

    // voided, the customer gives the cash back
    QVERIFY(m_core.sales->voidSale(id, QStringLiteral("tarjeta rechazada")));
    QCOMPARE(expected(), before - 100000 + 15000);
    QCOMPARE(m_core.cash->closeSession(worth(expected())), CloseResult::Closed);
}

// --- expenses and profit -------------------------------------------------------------

void tst_Controls::expensesHaveCategories()
{
    AGUARA_OPEN_FIXTURE(m_core, m_tmp.path());
    QVERIFY(openTill());
    const QList<ExpenseCategory> categories = m_core.cash->expenseCategories();
    QCOMPARE(categories.size(), 10);
    QVERIFY(std::any_of(categories.cbegin(), categories.cend(),
                        [](const ExpenseCategory &c) { return c.name == AguaraCash::ownerCategory(); }));

    QVERIFY(m_core.cash->addMovement(CashMovementType::Out, 450000, QStringLiteral("factura de octubre"), QStringLiteral("luz (ande)")));
    QVERIFY(!m_core.cash->addMovement(CashMovementType::Out, 1000, QStringLiteral("x"), QStringLiteral("Viajes")));
    QVERIFY(m_core.cash->lastError().contains(QStringLiteral("Viajes")));
    QVERIFY(m_core.cash->addMovement(CashMovementType::Out, 1000, QStringLiteral("sin categoría")));    // still allowed
    const QList<CashMovement> moves = m_core.cash->movements(m_core.cash->currentSession()->id);
    QCOMPARE(moves.first().category, QStringLiteral("Luz (ANDE)"));
    QCOMPARE(moves.first().describe(), QStringLiteral("Egreso (Luz (ANDE))"));

    ExpenseCategory ads;
    ads.name = QStringLiteral("Publicidad");
    QVERIFY(m_core.cash->saveExpenseCategory(ads));
    QVERIFY(!m_core.cash->saveExpenseCategory(ads));                 // already there
    ExpenseCategory off = m_core.cash->expenseCategories().first();
    off.active = false;
    QVERIFY(m_core.cash->saveExpenseCategory(off));
    QCOMPARE(m_core.cash->expenseCategories().size(), 10);
    QCOMPARE(m_core.cash->expenseCategories(true).size(), 11);

    const std::optional<ReportResult> report = m_core.reports->run(QStringLiteral("caja.gastos"), ReportFilter());
    QVERIFY(report);
    QCOMPARE(report->rows.size(), 2);
    QCOMPARE(report->rows.first().at(0).toString(), QStringLiteral("Luz (ANDE)"));
    QCOMPARE(report->totals.at(2).toLongLong(), Money(451000));
}

void tst_Controls::theProfitReport()
{
    AGUARA_OPEN_FIXTURE(m_core, m_tmp.path());
    fill();
    QVERIFY(openTill());
    const ProviderAccount tigo = line(QStringLiteral("Tigo 1"), 0);
    const ServiceInfo recarga = topUp(tigo.id);

    SaleDraft draft;
    draft.lines << articleLine(QStringLiteral("100"), 10000, AguaraQuantity::whole(3)) << serviceLine(recarga, 100000, 2000);
    QVERIFY(m_core.sales->checkout(draft, { inCash(132000) }) > 0);
    QVERIFY(m_core.cash->payProvider(tigo.id, 95000, 100000, QString()));
    QVERIFY(m_core.cash->addMovement(CashMovementType::Out, 40000, QStringLiteral("agua"), QStringLiteral("Agua")));
    QVERIFY(m_core.cash->addMovement(CashMovementType::Out, 50000, QStringLiteral("para la casa"), AguaraCash::ownerCategory()));

    const std::optional<ReportResult> r = m_core.reports->run(QStringLiteral("ganancia.periodo"), ReportFilter());
    QVERIFY2(r, qPrintable(m_core.reports->lastError()));
    QCOMPARE(rowValue(*r, QStringLiteral("Ventas de artículos")), Money(30000));
    QCOMPARE(rowValue(*r, QStringLiteral("Costo de lo vendido")), Money(-18000));
    QCOMPARE(rowValue(*r, QStringLiteral("Cargos de servicios")), Money(2000));
    QCOMPARE(rowValue(*r, QStringLiteral("Comisiones de servicios")), Money(5000));
    QCOMPARE(rowValue(*r, QStringLiteral("Descuento en compras de saldo")), Money(5000));
    QCOMPARE(rowValue(*r, QStringLiteral("Ganancia bruta")), Money(24000));
    QCOMPARE(rowValue(*r, QStringLiteral("Gasto: Agua")), Money(-40000));
    QCOMPARE(rowValue(*r, QStringLiteral("Total de gastos")), Money(-40000));
    QCOMPARE(r->totals.at(1).toLongLong(), Money(-16000));
    QCOMPARE(rowValue(*r, QStringLiteral("Retiros del dueño (no son gasto)")), Money(-50000));

    const std::optional<ReportResult> months = m_core.reports->run(QStringLiteral("servicios.comisiones"), ReportFilter());
    QVERIFY(months);
    QCOMPARE(months->rows.size(), 1);
    QCOMPARE(months->totals.at(4).toLongLong(), MilliMoney(5000000));
}

// --- copiers ----------------------------------------------------------------------------

void tst_Controls::theCopierCounts()
{
    AGUARA_OPEN_FIXTURE(m_core, m_tmp.path());
    fill();
    QVERIFY(openTill());
    Meter m;
    m.name = QStringLiteral("Toshiba 2060");
    m.registerId = m_core.cash->currentRegister().id;
    QCOMPARE(m_core.meters->saveMeter(m), qint64(0));            // it needs its articles
    m.articles = QStringList{ QStringLiteral("NO-EXISTE") };
    QCOMPARE(m_core.meters->saveMeter(m), qint64(0));
    m.articles = QStringList{ QStringLiteral("COPIA") };
    m.id = m_core.meters->saveMeter(m);
    QVERIFY2(m.id, qPrintable(m_core.meters->lastError()));
    QCOMPARE(m_core.meters->meters().first().articles, QStringList{ QStringLiteral("COPIA") });

    const std::optional<MeterCheck> first = m_core.meters->addReading(m.id, 312093, 0, 0, QString());
    QVERIFY(first);
    QCOMPARE(first->made(), qint64(0));
    QTest::qSleep(1100);                     // the readings and the sales are to the second

    SaleDraft copies;
    copies.lines << articleLine(QStringLiteral("COPIA"), 250, AguaraQuantity::whole(75));
    QVERIFY(m_core.sales->checkout(copies, { inCash(18750) }) > 0);
    QTest::qSleep(1100);

    QVERIFY(!m_core.meters->addReading(m.id, 312000, 0, 0, QString()));      // it can't go back
    const qint64 session = m_core.cash->currentSession()->id;
    const std::optional<MeterCheck> c = m_core.meters->addReading(m.id, 312175, 4, session, QString());
    QVERIFY2(c, qPrintable(m_core.meters->lastError()));
    QCOMPARE(c->made(), qint64(82));
    QCOMPARE(c->sold, qint64(75));
    QCOMPARE(c->own, qint64(4));
    QCOMPARE(c->difference(), qint64(3));
    QCOMPARE(m_core.meters->meters().first().lastReading, qint64(312175));

    QCOMPARE(m_core.meters->sessionChecks(session).size(), 1);
    QCOMPARE(m_core.cash->sessionReport(session)->meterChecks.first().difference(), qint64(3));
    const std::optional<ReportResult> report = m_core.reports->run(QStringLiteral("caja.contadores"), ReportFilter());
    QVERIFY(report);
    QCOMPARE(report->rows.size(), 1);
    QCOMPARE(report->totals.at(column(*report, QStringLiteral("Diferencia"))).toLongLong(), qint64(3));
}

// --- customer accounts ---------------------------------------------------------------

void tst_Controls::aCustomerBuysOnAccount()
{
    AGUARA_OPEN_FIXTURE(m_core, m_tmp.path());
    fill();
    QVERIFY(openTill());
    const qint64 id = customer(false, 0);
    QVERIFY(!m_core.customers->setCredit(id, true, 0));                 // a limit is required
    QVERIFY(m_core.customers->setCredit(id, true, 50000));
    QCOMPARE(m_core.customers->customer(id)->creditLimit, Money(50000));

    SaleDraft draft;
    draft.lines << articleLine(QStringLiteral("100"), 10000, AguaraQuantity::whole(3));
    SalePayment account;
    account.method = QString::fromLatin1(PaymentMethod::Account);
    account.amount = 30000;
    // without the customer on the sale, refused
    QCOMPARE(m_core.sales->checkout(draft, { account }), qint64(0));
    draft.customerId = id;
    draft.customerName = QStringLiteral("Imprenta Rodríguez");
    const Money before = expected();
    const qint64 sold = m_core.sales->checkout(draft, { account });
    QVERIFY2(sold > 0, qPrintable(m_core.sales->lastError()));
    QCOMPARE(m_core.customers->customer(id)->balance, Money(30000));
    QCOMPARE(expected(), before);                                       // nothing in the drawer

    // beyond the limit, refused; part on account, part in cash, fine
    SaleDraft more = draft;
    more.lines.first().quantity = AguaraQuantity::whole(3);
    QCOMPARE(m_core.sales->checkout(more, { account }), qint64(0));
    QVERIFY(m_core.sales->lastError().contains(QStringLiteral("20.000")));
    account.amount = 20000;
    QVERIFY(m_core.sales->checkout(more, { account, inCash(10000) }) > 0);
    QCOMPARE(m_core.customers->customer(id)->balance, Money(50000));
    QCOMPARE(AguaraCustomer::available(*m_core.customers->customer(id)), Money(0));

    // not a voucher to reconcile, and on the sale's payments
    const std::optional<CashSessionReport> report = m_core.cash->sessionReport(m_core.cash->currentSession()->id);
    QVERIFY(std::none_of(report->vouchers.cbegin(), report->vouchers.cend(),
                         [](const PaymentVoucher &v) { return v.method == QLatin1String(PaymentMethod::Account); }));
    QCOMPARE(m_core.sales->sale(sold)->payments.first().method, QString::fromLatin1(PaymentMethod::Account));

    const QList<CustomerMovement> moves = m_core.customers->accountMovements(id, QDate(), QDate());
    QCOMPARE(moves.size(), 2);
    QCOMPARE(moves.last().balance, Money(50000));
    QVERIFY(moves.first().document.startsWith(QStringLiteral("Venta ")));
}

void tst_Controls::aCustomerPaysAndLeavesADeposit()
{
    AGUARA_OPEN_FIXTURE(m_core, m_tmp.path());
    fill();
    QVERIFY(openTill());
    const qint64 id = customer(false, 0);                // no credit: only what they leave
    const Money before = expected();

    // a deposit for a print job: in their favor
    const qint64 paid = m_core.cash->receiveAccountPayment(id, QString::fromLatin1(PaymentMethod::Cash), 60000, QString(),
                                                           QStringLiteral("seña del tríptico"));
    QVERIFY2(paid > 0, qPrintable(m_core.cash->lastError()));
    QCOMPARE(m_core.customers->customer(id)->balance, Money(-60000));
    QCOMPARE(expected(), before + 60000);
    // by card it waits to be reconciled, outside the drawer
    QVERIFY(!m_core.cash->receiveAccountPayment(id, QString::fromLatin1(PaymentMethod::Debit), 15000, QString(), QString()));
    QVERIFY(m_core.cash->receiveAccountPayment(id, QString::fromLatin1(PaymentMethod::Debit), 15000, QStringLiteral("c9"), QString()));
    QCOMPARE(expected(), before + 60000);
    QVERIFY(!m_core.cash->receiveAccountPayment(id, QString::fromLatin1(PaymentMethod::Account), 1000, QString(), QString()));
    const std::optional<CashSessionReport> report = m_core.cash->sessionReport(m_core.cash->currentSession()->id);
    QCOMPARE(report->vouchers.size(), 1);
    QCOMPARE(report->vouchers.first().reference, QStringLiteral("C9"));
    QCOMPARE(report->cashIn, Money(60000));

    // the job is delivered: the deposit pays it, the rest in cash
    SaleDraft job;
    job.lines << articleLine(QStringLiteral("100"), 10000, AguaraQuantity::whole(10));
    job.customerId = id;
    SalePayment account;
    account.method = QString::fromLatin1(PaymentMethod::Account);
    account.amount = 75000;
    QVERIFY2(m_core.sales->checkout(job, { account, inCash(25000) }) > 0, qPrintable(m_core.sales->lastError()));
    QCOMPARE(m_core.customers->customer(id)->balance, Money(0));
    account.amount = 1000;
    QCOMPARE(m_core.sales->checkout(job, { account, inCash(99000) }), qint64(0));     // nothing left

    const std::optional<ReportResult> statement = m_core.reports->run(QStringLiteral("clientes.estado"), [] {
        ReportFilter f;
        f.text = QStringLiteral("rodríguez");
        return f;
    }());
    QVERIFY(statement);
    QCOMPARE(statement->rows.size(), 3);
    QCOMPARE(statement->totals.at(column(*statement, QStringLiteral("Debe"))).toLongLong(), Money(75000));
    QCOMPARE(statement->totals.at(column(*statement, QStringLiteral("Haber"))).toLongLong(), Money(75000));
    QCOMPARE(m_core.cash->closeSession(worth(expected())), CloseResult::Closed);
}

void tst_Controls::theAccountComesBackWithVoidsAndReturns()
{
    AGUARA_OPEN_FIXTURE(m_core, m_tmp.path());
    fill();
    QVERIFY(openTill());
    const qint64 id = customer(true, 100000);
    QVERIFY(!m_core.customers->adjustAccount(id, 5000, QString()));
    QVERIFY(m_core.customers->adjustAccount(id, 5000, QStringLiteral("saldo de la planilla")));

    SaleDraft draft;
    draft.lines << articleLine(QStringLiteral("100"), 10000, AguaraQuantity::whole(4));
    draft.customerId = id;
    SalePayment account;
    account.method = QString::fromLatin1(PaymentMethod::Account);
    account.amount = 40000;
    const qint64 voided = m_core.sales->checkout(draft, { account });
    const qint64 kept = m_core.sales->checkout(draft, { account });
    QVERIFY(voided > 0 && kept > 0);
    QCOMPARE(m_core.customers->customer(id)->balance, Money(85000));
    QVERIFY(m_core.sales->voidSale(voided, QStringLiteral("se equivocó")));
    QCOMPARE(m_core.customers->customer(id)->balance, Money(45000));

    // one notebook back, to the account it was charged to
    const std::optional<SaleRecord> record = m_core.sales->sale(kept);
    const std::optional<ReturnableSale> sale = m_core.returns->findSale(AguaraSale::formatNumber(record->registerId, record->number));
    QVERIFY2(sale, qPrintable(m_core.returns->lastError()));
    ReturnRequest request;
    request.saleId = kept;
    request.lines << ReturnLine{ sale->items.first().line, AguaraQuantity::One };
    request.method = QString::fromLatin1(PaymentMethod::Account);
    request.reason = QStringLiteral("hoja rota");
    request.authorizedBy = QStringLiteral("admin");
    QVERIFY2(m_core.returns->processReturn(request) > 0, qPrintable(m_core.returns->lastError()));
    QCOMPARE(m_core.customers->customer(id)->balance, Money(35000));

    const std::optional<ReportResult> balances = m_core.reports->run(QStringLiteral("clientes.saldos"), ReportFilter());
    QVERIFY(balances);
    QCOMPARE(balances->rows.size(), 1);
    QCOMPARE(balances->rows.first().at(3).toLongLong(), Money(35000));
    QCOMPARE(balances->rows.first().at(4).toLongLong(), Money(65000));
    const QList<CustomerMovement> moves = m_core.customers->accountMovements(id, QDate(), QDate());
    QCOMPARE(moves.size(), 5);
    QCOMPARE(moves.at(3).type, QString::fromLatin1(CustomerMovementType::Void));
    QCOMPARE(moves.at(4).type, QString::fromLatin1(CustomerMovementType::Return));
    QVERIFY(moves.at(4).document.startsWith(QStringLiteral("Devolución")));
}

QTEST_MAIN(tst_Controls)
#include "tst_controls.moc"
