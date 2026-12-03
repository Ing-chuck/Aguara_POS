// Facturas printed as autoimpresor: what a timbrado must be, which one a
// register prints with, numbers that never skip or repeat (also during an
// outage), and what the paper says (Decree 6539/05, articles 19 and 20), on
// SQLite and PostgreSQL. The till's question, ticket or factura, is in tst_modules.
#include "escpos.h"
#include "testsupport.h"

#include <QTemporaryDir>
#include <QtTest>

using TestSupport::CoreFixture;
using TestSupport::inCash;

namespace {

CashCount worth(Money amount)
{
    DenominationCount note;
    note.denomination = 50;
    note.count = int(amount / 50);
    return { note };
}

SaleLine articleLine(const QString &code, Money price, int vatRate)
{
    SaleLine line;
    line.code = code;
    line.description = QStringLiteral("ARTICULO %1").arg(code);
    line.unit = QStringLiteral("un");
    line.unitPrice = price;
    line.vatRate = vatRate;
    return line;
}

QString receiptText(const Receipt &receipt)
{
    QStringList lines;
    for (const ReceiptLine &line : receipt.lines)
        lines << line.left + QLatin1Char('|') + line.right;
    return lines.join(QLatin1Char('\n'));
}

} // namespace

class tst_Invoices : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase_data() { TestSupport::addBackendRows(); }
    void cleanup();

    void numbersAndChecks();
    void whoAFacturaIsFor();
    void theTimbradoWarns();

    void aTimbradoComesBackAsSaved();
    void whatTheTimbradoRefuses();
    void onceUsedItKeepsWhatItPrinted();
    void theRegisterPrintsWithTheValidOne();

    void aFacturaTakesTheNextNumber();
    void aFacturaNeedsATimbradoAndACustomer();
    void theNumbersRunOut();
    void anOutageKeepsTheNumbering();

    void theStoreKeepsItsTaxData();
    void theFacturaSaysWhatTheLawAsks();
    void anAnonymousFacturaAndOthersMoney();
    void itPrintsWithItsCopy();
    void itPrintsOnItsOwnPrinter();
    void theReportListsEveryNumber();

private:
    void fill();
    bool openTill() { return m_core.cash->openSession(worth(100000)); }
    qint64 registerId() { return m_core.cash->currentRegister().id; }
    Timbrado timbrado(qint64 first = 1, qint64 last = 500) const;
    qint64 sell(bool invoice, const QString &name, const QString &document);
    /// For Comercial Ejemplo S.A., RUC 80009735-1.
    qint64 sell(bool invoice);

    QTemporaryDir m_tmp;
    CoreFixture m_core;
};

void tst_Invoices::cleanup()
{
    m_core.close();
}

/// Articles at 10 %, 5 % and exempt, and the store's tax data.
void tst_Invoices::fill()
{
    const QList<std::pair<QString, int>> articles = { { QStringLiteral("10"), 10 }, { QStringLiteral("5"), 5 },
                                                      { QStringLiteral("0"), 0 } };
    for (const auto &a : articles) {
        Product p;
        p.code = a.first;
        p.description = QStringLiteral("ARTICULO %1").arg(a.first);
        p.price = 11000;
        p.cost = 6000;
        p.vatRate = a.second;
        p.stock = AguaraQuantity::whole(50);
        QVERIFY2(m_core.products->saveProduct(p), qPrintable(m_core.products->lastError()));
    }
    StoreInfo store;
    store.name = QStringLiteral("Despensa Aguara");
    store.legalName = QStringLiteral("Aguara Comercial S.R.L.");
    store.ruc = QStringLiteral("80009735-1");
    store.address = QStringLiteral("Mcal. López 1234, Asunción");
    store.activity = QStringLiteral("Comercio al por menor de alimentos");
    store.authorization = QStringLiteral("Autorizado como autoimpresor por la DNIT, solicitud N° 123456");
    QVERIFY(m_core.print->saveStoreInfo(store));
}

Timbrado tst_Invoices::timbrado(qint64 first, qint64 last) const
{
    Timbrado t;
    t.number = QStringLiteral("12345678");
    t.validFrom = QDate::currentDate().addMonths(-1);
    t.validTo = QDate::currentDate().addMonths(11);
    t.establishment = QStringLiteral("001");
    t.point = QStringLiteral("002");
    t.first = first;
    t.last = last;
    t.registerId = m_core.cash->currentRegister().id;
    return t;
}

qint64 tst_Invoices::sell(bool invoice)
{
    return sell(invoice, QStringLiteral("Comercial Ejemplo S.A."), QStringLiteral("80009735-1"));
}

/// 10 % and 5 % at Gs. 11.000, and one exempt: cash.
qint64 tst_Invoices::sell(bool invoice, const QString &name, const QString &document)
{
    SaleDraft draft;
    draft.lines << articleLine(QStringLiteral("10"), 11000, 10) << articleLine(QStringLiteral("5"), 10500, 5)
                << articleLine(QStringLiteral("0"), 5000, 0);
    draft.invoice = invoice;
    draft.customerName = name;
    draft.customerDocument = document;
    return m_core.sales->checkout(draft, { inCash(30000) });
}

// --- the rules ---------------------------------------------------------------

void tst_Invoices::numbersAndChecks()
{
    QCOMPARE(AguaraInvoice::formatNumber(QStringLiteral("001"), QStringLiteral("002"), 123),
             QStringLiteral("001-002-0000123"));
    QVERIFY(AguaraInvoice::validTimbradoNumber(QStringLiteral("12345678")));
    QVERIFY(!AguaraInvoice::validTimbradoNumber(QStringLiteral("1234567")));
    QVERIFY(!AguaraInvoice::validTimbradoNumber(QStringLiteral("1234567a")));
    QVERIFY(AguaraInvoice::validCode(QStringLiteral("001")));
    QVERIFY(!AguaraInvoice::validCode(QStringLiteral("000")));
    QVERIFY(!AguaraInvoice::validCode(QStringLiteral("1")));

    Timbrado t;
    t.number = QStringLiteral("12345678");
    t.validFrom = QDate(2026, 1, 1);
    t.validTo = QDate(2026, 12, 31);
    t.establishment = QStringLiteral("001");
    t.point = QStringLiteral("001");
    t.last = 100;
    t.registerId = 1;
    QVERIFY(AguaraInvoice::check(t).isEmpty());
    Timbrado wrong = t;
    wrong.validTo = QDate(2025, 12, 31);
    QCOMPARE(AguaraInvoice::check(wrong), QStringLiteral("El fin de la vigencia es anterior al inicio."));
    wrong = t;
    wrong.last = 0;
    QVERIFY(!AguaraInvoice::check(wrong).isEmpty());
    wrong = t;
    wrong.registerId = 0;
    QCOMPARE(AguaraInvoice::check(wrong), QStringLiteral("Elija la caja que imprime con este timbrado."));

    t.lastUsed = 0;
    QCOMPARE(t.left(), qint64(100));
    QVERIFY(!t.used());
    t.lastUsed = 40;
    QCOMPARE(t.left(), qint64(60));
    QVERIFY(t.validOn(QDate(2026, 12, 31)));
    QVERIFY(!t.validOn(QDate(2027, 1, 1)));
    t.active = false;
    QVERIFY(!t.validOn(QDate(2026, 6, 1)));
}

void tst_Invoices::whoAFacturaIsFor()
{
    QVERIFY(AguaraInvoice::checkCustomer(QStringLiteral("Comercial S.A."), QStringLiteral("80009735-1")).isEmpty());
    QVERIFY(AguaraInvoice::checkCustomer(QStringLiteral("Juan Pérez"), QStringLiteral("1234567")).isEmpty());
    QVERIFY(AguaraInvoice::checkCustomer(QString(), QString()).isEmpty());                  // Sin Nombre
    QVERIFY(AguaraInvoice::checkCustomer(QStringLiteral("sin nombre"), QString()).isEmpty());
    QVERIFY(!AguaraInvoice::checkCustomer(QStringLiteral("Juan Pérez"), QString()).isEmpty());
    QVERIFY(!AguaraInvoice::checkCustomer(QString(), QStringLiteral("1234567")).isEmpty());
    QCOMPARE(AguaraInvoice::checkCustomer(QStringLiteral("X"), QStringLiteral("80009735-2")),
             QStringLiteral("El RUC no es válido: revise el número y su dígito verificador (80009735-1)."));
    QCOMPARE(AguaraInvoice::checkCustomer(QStringLiteral("X"), QStringLiteral("12.345")),
             QStringLiteral("La cédula lleva solo números."));
    QCOMPARE(AguaraInvoice::documentLabel(QStringLiteral("80009735-1")), QStringLiteral("RUC"));
    QCOMPARE(AguaraInvoice::documentLabel(QStringLiteral("1234567")), QStringLiteral("C.I."));
}

void tst_Invoices::theTimbradoWarns()
{
    Timbrado t;
    t.number = QStringLiteral("12345678");
    t.validFrom = QDate(2026, 1, 1);
    t.validTo = QDate(2026, 12, 31);
    t.first = 1;
    t.last = 10000;
    QVERIFY(AguaraInvoice::warning(t, QDate(2026, 6, 1)).isEmpty());
    QCOMPARE(AguaraInvoice::warning(t, QDate(2026, 12, 20)), QStringLiteral("El timbrado 12345678 vence el 31/12/2026."));
    QCOMPARE(AguaraInvoice::warning(t, QDate(2026, 12, 31)), QStringLiteral("El timbrado 12345678 vence hoy."));
    t.lastUsed = 9900;
    QCOMPARE(AguaraInvoice::warning(t, QDate(2026, 6, 1)), QStringLiteral("Quedan 100 facturas del timbrado 12345678."));
}

// --- the timbrados -----------------------------------------------------------

void tst_Invoices::aTimbradoComesBackAsSaved()
{
    AGUARA_OPEN_FIXTURE(m_core, m_tmp.path());
    const CashRegister till = m_core.cash->currentRegister();
    QVERIFY(till.id != 0);
    QCOMPARE(m_core.invoices->registers().size(), 1);
    QCOMPARE(m_core.invoices->registers().first().name, till.name);

    Timbrado t = timbrado(101, 600);
    t.address = QStringLiteral("Sucursal Lambaré, Av. Cacique 55");
    const qint64 id = m_core.invoices->saveTimbrado(t);
    QVERIFY2(id, qPrintable(m_core.invoices->lastError()));
    const QList<Timbrado> all = m_core.invoices->timbrados();
    QCOMPARE(all.size(), 1);
    const Timbrado &read = all.first();
    QCOMPARE(read.id, id);
    QCOMPARE(read.number, QStringLiteral("12345678"));
    QCOMPARE(read.validFrom, t.validFrom);
    QCOMPARE(read.validTo, t.validTo);
    QCOMPARE(read.point, QStringLiteral("002"));
    QCOMPARE(read.first, qint64(101));
    QCOMPARE(read.last, qint64(600));
    QCOMPARE(read.lastUsed, qint64(100));               // nothing printed yet
    QCOMPARE(read.left(), qint64(500));
    QCOMPARE(read.registerName, till.name);
    QCOMPARE(read.address, t.address);

    // taken down, it's only in the full list
    QVERIFY(m_core.invoices->setTimbradoActive(id, false));
    QVERIFY(m_core.invoices->timbrados().isEmpty());
    QCOMPARE(m_core.invoices->timbrados(true).size(), 1);
    QVERIFY(m_core.invoices->setTimbradoActive(id, true));
    QCOMPARE(m_core.invoices->timbrados().size(), 1);
}

void tst_Invoices::whatTheTimbradoRefuses()
{
    AGUARA_OPEN_FIXTURE(m_core, m_tmp.path());
    Timbrado bad = timbrado();
    bad.number = QStringLiteral("123");
    QCOMPARE(m_core.invoices->saveTimbrado(bad), qint64(0));
    QCOMPARE(m_core.invoices->lastError(), QStringLiteral("El timbrado tiene 8 dígitos."));

    QVERIFY(m_core.invoices->saveTimbrado(timbrado(1, 500)));
    // the same point, numbers and days: twice is once too many
    Timbrado again = timbrado(400, 900);
    again.number = QStringLiteral("87654321");
    QCOMPARE(m_core.invoices->saveTimbrado(again), qint64(0));
    QVERIFY(m_core.invoices->lastError().startsWith(QStringLiteral("El punto 001-002 ya tiene esos números")));
    // the next one continues the numbering: fine
    again.first = 501;
    QVERIFY2(m_core.invoices->saveTimbrado(again), qPrintable(m_core.invoices->lastError()));
    // the same timbrado for the same point: refused by the database
    Timbrado same = timbrado(901, 1000);
    QCOMPARE(m_core.invoices->saveTimbrado(same), qint64(0));
    QCOMPARE(m_core.invoices->lastError(), QStringLiteral("Ese timbrado ya está cargado para el punto 001-002."));

    m_core.monitor->simulateOutage(true);
    Timbrado other = timbrado(1, 10);
    other.point = QStringLiteral("003");
    QCOMPARE(m_core.invoices->saveTimbrado(other), qint64(0));
    m_core.monitor->simulateOutage(false);
}

void tst_Invoices::onceUsedItKeepsWhatItPrinted()
{
    AGUARA_OPEN_FIXTURE(m_core, m_tmp.path());
    fill();
    QVERIFY(openTill());
    const qint64 id = m_core.invoices->saveTimbrado(timbrado(1, 500));
    QVERIFY(id);
    QVERIFY2(sell(true) > 0, qPrintable(m_core.sales->lastError()));
    QVERIFY2(sell(true) > 0, qPrintable(m_core.sales->lastError()));

    Timbrado t = m_core.invoices->timbrados().first();
    QCOMPARE(t.lastUsed, qint64(2));
    Timbrado changed = t;
    changed.point = QStringLiteral("009");
    QCOMPARE(m_core.invoices->saveTimbrado(changed), qint64(0));
    QVERIFY(m_core.invoices->lastError().startsWith(QStringLiteral("El timbrado ya imprimió facturas")));
    changed = t;
    changed.last = 1;
    QCOMPARE(m_core.invoices->saveTimbrado(changed), qint64(0));
    QVERIFY(m_core.invoices->lastError().contains(QStringLiteral("(2)")));
    // a longer validity or more numbers are fine
    changed = t;
    changed.validTo = t.validTo.addMonths(1);
    changed.last = 900;
    QVERIFY2(m_core.invoices->saveTimbrado(changed), qPrintable(m_core.invoices->lastError()));
    t = m_core.invoices->timbrados().first();
    QCOMPARE(t.last, qint64(900));
    QCOMPARE(t.lastUsed, qint64(2));
}

void tst_Invoices::theRegisterPrintsWithTheValidOne()
{
    AGUARA_OPEN_FIXTURE(m_core, m_tmp.path());
    const qint64 till = registerId();
    const QDate today = QDate::currentDate();
    QVERIFY(!m_core.invoices->currentTimbrado(till, today));

    Timbrado expired = timbrado(1, 100);
    expired.number = QStringLiteral("11111111");
    expired.validFrom = today.addYears(-2);
    expired.validTo = today.addYears(-1);
    QVERIFY(m_core.invoices->saveTimbrado(expired));
    QVERIFY(!m_core.invoices->currentTimbrado(till, today));

    Timbrado current = timbrado(101, 200);
    QVERIFY(m_core.invoices->saveTimbrado(current));
    Timbrado next = timbrado(201, 300);
    next.number = QStringLiteral("22222222");
    next.validFrom = today.addMonths(6);
    next.validTo = today.addMonths(18);
    QVERIFY(m_core.invoices->saveTimbrado(next));

    QCOMPARE(m_core.invoices->currentTimbrado(till, today)->number, QStringLiteral("12345678"));
    QCOMPARE(m_core.invoices->currentTimbrado(till, today.addMonths(7))->number, QStringLiteral("22222222"));
    QVERIFY(!m_core.invoices->currentTimbrado(till + 1, today));      // another register's point
}

// --- selling -----------------------------------------------------------------

void tst_Invoices::aFacturaTakesTheNextNumber()
{
    AGUARA_OPEN_FIXTURE(m_core, m_tmp.path());
    fill();
    QVERIFY(openTill());
    const qint64 tId = m_core.invoices->saveTimbrado(timbrado(41, 500));
    QVERIFY(tId);

    const qint64 first = sell(true);
    QVERIFY2(first > 0, qPrintable(m_core.sales->lastError()));
    const std::optional<SaleRecord> one = m_core.sales->sale(first);
    QVERIFY(one->invoice.issued());
    QCOMPARE(one->invoice.timbradoId, tId);
    QCOMPARE(one->invoice.number, qint64(41));
    QCOMPARE(one->invoice.timbrado, QStringLiteral("12345678"));
    QCOMPARE(one->invoice.validTo, timbrado().validTo);
    QCOMPARE(AguaraInvoice::formatNumber(one->invoice), QStringLiteral("001-002-0000041"));
    QCOMPARE(one->customerDocument, QStringLiteral("80009735-1"));

    // a ticket takes no number of the timbrado
    const qint64 ticket = sell(false, QString(), QString());
    QVERIFY(ticket > 0);
    QVERIFY(!m_core.sales->sale(ticket)->invoice.issued());

    // a voided factura keeps its number: the next one doesn't reuse it
    QVERIFY(m_core.sales->voidSale(first, QStringLiteral("Error de carga")));
    QCOMPARE(m_core.sales->sale(first)->invoice.number, qint64(41));
    const qint64 second = sell(true, QStringLiteral("Juan Pérez"), QStringLiteral("1234567"));
    QCOMPARE(m_core.sales->sale(second)->invoice.number, qint64(42));
    QCOMPARE(m_core.invoices->timbrados().first().lastUsed, qint64(42));
    // the session's list shows it too
    const QList<SaleRecord> listed = m_core.sales->sessionSales(m_core.cash->currentSession()->id);
    QCOMPARE(listed.size(), 3);
    QCOMPARE(listed.first().invoice.number, qint64(42));
}

void tst_Invoices::aFacturaNeedsATimbradoAndACustomer()
{
    AGUARA_OPEN_FIXTURE(m_core, m_tmp.path());
    fill();
    QVERIFY(openTill());
    QCOMPARE(sell(true), qint64(0));
    QVERIFY(m_core.sales->lastError().startsWith(QStringLiteral("Esta caja no tiene un timbrado vigente")));

    QVERIFY(m_core.invoices->saveTimbrado(timbrado(1, 500)));
    QCOMPARE(sell(true, QStringLiteral("Comercial"), QStringLiteral("80009735-9")), qint64(0));
    QVERIFY(m_core.sales->lastError().startsWith(QStringLiteral("El RUC no es válido")));
    QCOMPARE(sell(true, QStringLiteral("Comercial"), QString()), qint64(0));
    QCOMPARE(sell(true, QString(), QStringLiteral("1234567")), qint64(0));
    QCOMPARE(m_core.sales->lastError(), QStringLiteral("Falta el nombre o la razón social del cliente."));

    // nothing was charged, and no number was spent
    QVERIFY(m_core.sales->sessionSales(m_core.cash->currentSession()->id).isEmpty());
    const qint64 anonymous = sell(true, QString(), QString());
    QVERIFY2(anonymous > 0, qPrintable(m_core.sales->lastError()));
    QCOMPARE(m_core.sales->sale(anonymous)->invoice.number, qint64(1));
}

void tst_Invoices::theNumbersRunOut()
{
    AGUARA_OPEN_FIXTURE(m_core, m_tmp.path());
    fill();
    QVERIFY(openTill());
    QVERIFY(m_core.invoices->saveTimbrado(timbrado(9, 10)));
    QVERIFY(sell(true) > 0);
    QVERIFY(sell(true) > 0);
    QCOMPARE(sell(true), qint64(0));
    QVERIFY(m_core.sales->lastError().startsWith(QStringLiteral("Esta caja no tiene un timbrado vigente")));
    QVERIFY(!m_core.invoices->currentTimbrado(registerId(), QDate::currentDate()));
    QVERIFY(sell(false, QString(), QString()) > 0);     // tickets go on
}

void tst_Invoices::anOutageKeepsTheNumbering()
{
    AGUARA_OPEN_FIXTURE(m_core, m_tmp.path());
    fill();
    QVERIFY(openTill());
    QVERIFY(m_core.invoices->saveTimbrado(timbrado(1, 500)));
    QCOMPARE(m_core.sales->sale(sell(true))->invoice.number, qint64(1));

    // without a server: the register numbers its own point, from what it knows
    m_core.monitor->simulateOutage(true);
    const qint64 a = sell(true);
    const qint64 b = sell(true, QString(), QString());
    QVERIFY2(a < 0 && b < 0, qPrintable(m_core.sales->lastError()));
    const std::optional<SaleRecord> queued = m_core.sales->sale(a);
    QCOMPARE(queued->invoice.number, qint64(2));
    QCOMPARE(queued->invoice.timbrado, QStringLiteral("12345678"));     // the paper needs it
    QCOMPARE(m_core.sales->sale(b)->invoice.number, qint64(3));
    QVERIFY(!m_core.invoices->timbrados().isEmpty());                  // the last ones known

    // back: they arrive with the numbers they were printed with, and the next one follows
    m_core.monitor->simulateOutage(false);
    QVERIFY(m_core.sales->flushPending());
    QList<qint64> numbers;
    for (const SaleRecord &s : m_core.sales->sessionSales(m_core.cash->currentSession()->id))
        numbers << s.invoice.number;
    std::sort(numbers.begin(), numbers.end());
    QCOMPARE(numbers, (QList<qint64>{ 1, 2, 3 }));
    QCOMPARE(m_core.invoices->timbrados().first().lastUsed, qint64(3));
    QCOMPARE(m_core.sales->sale(sell(true))->invoice.number, qint64(4));
}

// --- the paper ---------------------------------------------------------------

void tst_Invoices::theStoreKeepsItsTaxData()
{
    AGUARA_OPEN_FIXTURE(m_core, m_tmp.path());
    fill();
    StoreInfo store = m_core.print->storeInfo();
    QCOMPARE(store.legalName, QStringLiteral("Aguara Comercial S.R.L."));
    QCOMPARE(store.activity, QStringLiteral("Comercio al por menor de alimentos"));
    QVERIFY(store.authorization.contains(QStringLiteral("123456")));
    QVERIFY(store.invoiceCopy);
    store.invoiceCopy = false;
    QVERIFY(m_core.print->saveStoreInfo(store));
    QVERIFY(!m_core.print->storeInfo().invoiceCopy);
    // remembered for an outage
    m_core.monitor->simulateOutage(true);
    QCOMPARE(m_core.print->storeInfo().legalName, QStringLiteral("Aguara Comercial S.R.L."));
    m_core.monitor->simulateOutage(false);
}

void tst_Invoices::theFacturaSaysWhatTheLawAsks()
{
    AGUARA_OPEN_FIXTURE(m_core, m_tmp.path());
    fill();
    QVERIFY(openTill());
    QVERIFY(m_core.invoices->saveTimbrado(timbrado(1, 500)));
    const std::optional<SaleRecord> sale = m_core.sales->sale(sell(true));
    const QString paper = receiptText(m_core.print->invoiceReceipt(*sale, SqlPrintService::InvoiceCopy::Original));
    const QString from = timbrado().validFrom.toString(QStringLiteral("dd/MM/yyyy"));
    const QString to = timbrado().validTo.toString(QStringLiteral("dd/MM/yyyy"));
    // article 19: what the paper carries
    for (const QString &expected : {
             QStringLiteral("Despensa Aguara|"), QStringLiteral("Aguara Comercial S.R.L.|"),
             QStringLiteral("RUC: 80009735-1|"), QStringLiteral("Comercio al por menor de alimentos|"),
             QStringLiteral("Mcal. López 1234, Asunción|"), QStringLiteral("TIMBRADO N° 12345678|"),
             QStringLiteral("Inicio de vigencia: %1|").arg(from), QStringLiteral("Fin de vigencia: %1|").arg(to),
             QStringLiteral("FACTURA|"), QStringLiteral("N° 001-002-0000001|"),
             QStringLiteral("Autorizado como autoimpresor por la DNIT, solicitud N° 123456|"),
             QStringLiteral("ORIGINAL: CLIENTE|") })
        QVERIFY2(paper.contains(expected), qPrintable(expected + QStringLiteral("\n\n") + paper));
    // article 20: what the sale fills in
    for (const QString &expected : {
             QStringLiteral("|Condición: Contado"), QStringLiteral("RUC: 80009735-1|\nNombre: Comercial Ejemplo S.A.|"),
             QStringLiteral("  1 un x 11.000  10%|11.000"), QStringLiteral("  1 un x 10.500  5%|10.500"),
             QStringLiteral("  1 un x 5.000  Exenta|5.000"),
             QStringLiteral("Subtotal exentas|5.000"), QStringLiteral("Subtotal gravadas 5%|10.500"),
             QStringLiteral("Subtotal gravadas 10%|11.000"), QStringLiteral("TOTAL Gs.|26.500"),
             QStringLiteral("  IVA 5%|500"), QStringLiteral("  IVA 10%|1.000"), QStringLiteral("  Total IVA|1.500") })
        QVERIFY2(paper.contains(expected), qPrintable(expected + QStringLiteral("\n\n") + paper));
    QVERIFY(!paper.contains(QStringLiteral("No válido")));
    QVERIFY(!paper.contains(QStringLiteral("Casa matriz")));

    // the copy for the archive, and any later one
    const QString archive = receiptText(m_core.print->invoiceReceipt(*sale, SqlPrintService::InvoiceCopy::Archive));
    QVERIFY(archive.contains(QStringLiteral("DUPLICADO: ARCHIVO TRIBUTARIO|")));
    const QString again = receiptText(m_core.print->invoiceReceipt(*sale, SqlPrintService::InvoiceCopy::Reprint));
    QCOMPARE(again.count(QStringLiteral("COPIA - No válido para crédito fiscal")), 2);
    QVERIFY(!again.contains(QStringLiteral("ORIGINAL")));
}

void tst_Invoices::anAnonymousFacturaAndOthersMoney()
{
    AGUARA_OPEN_FIXTURE(m_core, m_tmp.path());
    fill();
    QVERIFY(openTill());
    Timbrado t = timbrado(1, 500);
    t.address = QStringLiteral("Av. Cacique 55, Lambaré");
    QVERIFY(m_core.invoices->saveTimbrado(t));

    ServiceInfo topUp;
    topUp.name = QStringLiteral("Recarga Tigo");
    topUp.category = QStringLiteral("Recargas");
    topUp.feeFixed = 500;
    topUp.id = m_core.services->saveService(topUp);
    QVERIFY(topUp.id);
    SaleDraft draft;
    draft.lines << articleLine(QStringLiteral("10"), 11000, 10);
    SaleLine service;
    service.service = AguaraService::charge(topUp, 20000, 500, { ServiceDatum{ QStringLiteral("Teléfono"),
                                                                               QStringLiteral("0981123456") } });
    service.description = AguaraService::lineDescription(service.service);
    service.unitPrice = AguaraSale::lineGross(service);
    service.vatRate = 10;
    draft.lines << service;
    draft.invoice = true;
    const qint64 id = m_core.sales->checkout(draft, { inCash(32000) });
    QVERIFY2(id > 0, qPrintable(m_core.sales->lastError()));
    const QString paper = receiptText(m_core.print->saleReceipt(*m_core.sales->sale(id)));
    for (const QString &expected : {
             QStringLiteral("RUC: X   C.I.: X|"), QStringLiteral("Nombre: Sin Nombre|"),
             QStringLiteral("Casa matriz: Mcal. López 1234, Asunción|"), QStringLiteral("Sucursal: Av. Cacique 55, Lambaré|"),
             QStringLiteral("Cargo por servicio: Recarga Tigo|"), QStringLiteral("  1 x 500  10%|500"),
             QStringLiteral("Subtotal gravadas 10%|11.500"), QStringLiteral("TOTAL Gs.|11.500"),
             QStringLiteral("Cobros por cuenta de terceros (no forman parte de esta factura)|"),
             QStringLiteral("    Teléfono: 0981123456|"), QStringLiteral("    Monto|20.000"),
             QStringLiteral("TOTAL A PAGAR Gs.|31.500"), QStringLiteral("Vuelto|500") })
        QVERIFY2(paper.contains(expected), qPrintable(expected + QStringLiteral("\n\n") + paper));
}

void tst_Invoices::itPrintsWithItsCopy()
{
    AGUARA_OPEN_FIXTURE(m_core, m_tmp.path());
    fill();
    QVERIFY(openTill());
    QVERIFY(m_core.invoices->saveTimbrado(timbrado(1, 500)));
    PrinterSettings thermal;
    thermal.kind = PrinterKind::Thermal;
    thermal.name = QStringLiteral("TM-T20");
    thermal.printEverySale = false;             // a factura prints anyway: it's the customer's
    thermal.openDrawerOnCash = false;
    m_core.print->savePrinterSettings(thermal);

    const qint64 id = sell(true);
    QVERIFY(m_core.print->finishSale(id));
    QCOMPARE(m_core.printed.size(), 2);         // the customer's and the archive's
    QVERIFY(m_core.printed.at(0).contains("ORIGINAL: CLIENTE"));
    QVERIFY(m_core.printed.at(1).contains("DUPLICADO: ARCHIVO TRIBUTARIO"));
    QCOMPARE(m_core.sales->sale(id)->printCount, 1);

    QVERIFY(m_core.print->printSale(id));
    QCOMPARE(m_core.printed.size(), 3);
    QVERIFY(m_core.printed.at(2).contains("COPIA - No v"));

    StoreInfo store = m_core.print->storeInfo();
    store.invoiceCopy = false;
    QVERIFY(m_core.print->saveStoreInfo(store));
    m_core.printed.clear();
    QVERIFY(m_core.print->finishSale(sell(true)));
    QCOMPARE(m_core.printed.size(), 1);

    // a ticket still follows the setting
    m_core.printed.clear();
    QVERIFY(m_core.print->finishSale(sell(false, QString(), QString())));
    QVERIFY(m_core.printed.isEmpty());

    // no printer: the factura didn't come out, and the screen must say so
    PrinterSettings none;
    m_core.print->savePrinterSettings(none);
    QVERIFY(!m_core.print->finishSale(sell(true)));
    QVERIFY(m_core.print->lastError().contains(QStringLiteral("no salió")));
}

void tst_Invoices::itPrintsOnItsOwnPrinter()
{
    AGUARA_OPEN_FIXTURE(m_core, m_tmp.path());
    fill();
    QVERIFY(openTill());
    QVERIFY(m_core.invoices->saveTimbrado(timbrado(1, 500)));
    PrinterSettings tickets;
    tickets.kind = PrinterKind::Thermal;
    tickets.name = QStringLiteral("TM-T20");
    m_core.print->savePrinterSettings(tickets);
    const QString ticketPrinter = tickets.name;
    const QString invoicePrinter = QStringLiteral("FACTURAS");

    // without its own, a factura goes to the tickets' printer, carrying the drawer's pulse
    QVERIFY(!m_core.print->hasInvoicePrinter());
    QCOMPARE(m_core.print->invoicePrinterSettings().name, ticketPrinter);
    QVERIFY(m_core.print->finishSale(sell(true)));
    QCOMPARE(m_core.printedOn, QStringList({ ticketPrinter, ticketPrinter }));
    QVERIFY(m_core.printed.at(0).contains(EscPos::drawerPulse()));

    PrinterSettings invoices;
    invoices.kind = PrinterKind::Thermal;
    invoices.name = invoicePrinter;
    invoices.columns = 32;
    invoices.printEverySale = false;            // not a choice for a factura
    m_core.print->saveInvoicePrinterSettings(invoices);
    QVERIFY(m_core.print->hasInvoicePrinter());
    const PrinterSettings read = m_core.print->invoicePrinterSettings();
    QCOMPARE(read.name, invoicePrinter);
    QCOMPARE(read.columns, 32);
    QVERIFY(read.printEverySale);
    QVERIFY(!read.openDrawerOnCash);
    QCOMPARE(m_core.print->printerSettings().name, ticketPrinter);

    // its own: the drawer opens from the tickets' printer, then both papers
    m_core.printed.clear();
    m_core.printedOn.clear();
    const qint64 id = sell(true);
    QVERIFY2(m_core.print->finishSale(id), qPrintable(m_core.print->lastError()));
    QCOMPARE(m_core.printedOn, QStringList({ ticketPrinter, invoicePrinter, invoicePrinter }));
    QCOMPARE(m_core.printed.at(0), EscPos::drawerPulse());
    QVERIFY(!m_core.printed.at(1).contains(EscPos::drawerPulse()));
    QVERIFY(m_core.printed.at(1).contains("ORIGINAL: CLIENTE"));
    QVERIFY(m_core.printed.at(2).contains("DUPLICADO: ARCHIVO TRIBUTARIO"));

    // a reprint goes there too, and a ticket stays on the tickets' printer
    m_core.printedOn.clear();
    QVERIFY(m_core.print->printSale(id));
    QCOMPARE(m_core.printedOn, QStringList({ invoicePrinter }));
    m_core.printedOn.clear();
    QVERIFY(m_core.print->finishSale(sell(false, QString(), QString())));
    QCOMPARE(m_core.printedOn, QStringList({ ticketPrinter }));

    // without a tickets' printer the facturas still come out, on theirs
    m_core.print->savePrinterSettings(PrinterSettings());
    m_core.printedOn.clear();
    QVERIFY(m_core.print->finishSale(sell(true)));
    QCOMPARE(m_core.printedOn, QStringList({ invoicePrinter, invoicePrinter }));

    // back to the tickets' printer
    m_core.print->saveInvoicePrinterSettings(std::nullopt);
    QVERIFY(!m_core.print->hasInvoicePrinter());
    QVERIFY(!QSettings(DatabaseSettings::settingsPath(), QSettings::IniFormat)
                 .childGroups().contains(QStringLiteral("invoice_printer")));
    QVERIFY(!m_core.print->finishSale(sell(true)));
    QVERIFY(m_core.print->lastError().contains(QStringLiteral("no salió")));
}

void tst_Invoices::theReportListsEveryNumber()
{
    AGUARA_OPEN_FIXTURE(m_core, m_tmp.path());
    fill();
    QVERIFY(openTill());
    QVERIFY(m_core.invoices->saveTimbrado(timbrado(1, 500)));
    const qint64 first = sell(true);
    QVERIFY(sell(false, QString(), QString()) > 0);             // a ticket: not listed
    QVERIFY(sell(true, QString(), QString()) > 0);
    QVERIFY(m_core.sales->voidSale(first, QStringLiteral("Error")));

    const std::optional<ReportResult> report = m_core.reports->run(QStringLiteral("facturas.emitidas"), ReportFilter());
    QVERIFY2(report, qPrintable(m_core.reports->lastError()));
    QCOMPARE(report->rows.size(), 2);
    QCOMPARE(report->rows.at(0).at(1).toString(), QStringLiteral("001-002-0000001"));
    QCOMPARE(report->rows.at(0).at(2).toString(), QStringLiteral("12345678"));
    QCOMPARE(report->rows.at(0).at(3).toString(), QStringLiteral("Anulada"));
    QCOMPARE(report->rows.at(0).at(11).toLongLong(), qint64(0));
    QCOMPARE(report->rows.at(1).at(1).toString(), QStringLiteral("001-002-0000002"));
    QCOMPARE(report->rows.at(1).at(4).toString(), QStringLiteral("X"));
    QCOMPARE(report->rows.at(1).at(5).toString(), QStringLiteral("Sin Nombre"));
    QCOMPARE(report->rows.at(1).at(6).toLongLong(), qint64(11000));     // gravado 10 %
    QCOMPARE(report->rows.at(1).at(7).toLongLong(), qint64(1000));
    QCOMPARE(report->rows.at(1).at(11).toLongLong(), qint64(26500));
    QCOMPARE(report->totals.at(11).toLongLong(), qint64(26500));
}

QTEST_GUILESS_MAIN(tst_Invoices)
#include "tst_invoices.moc"
