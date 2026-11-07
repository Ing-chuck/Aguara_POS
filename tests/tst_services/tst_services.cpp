// Services: top-ups, bills and giros. What a fee and a commission come to, what
// the till checks in what is typed, and that a sale keeps a service apart from
// what the store sells: its money, the stock, returns, the cash and the reports,
// on SQLite and PostgreSQL. The till's screens are in tst_modules.
#include "saleoutbox.h"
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

ServiceField fieldOf(const QString &name, const char *type, bool required = true)
{
    ServiceField f;
    f.name = name;
    f.type = QString::fromLatin1(type);
    f.required = required;
    return f;
}

/// ANDE: the customer pays the bill and Gs. 1.000; the provider pays 1,5 %.
ServiceInfo ande()
{
    ServiceInfo s;
    s.name = QStringLiteral("ANDE");
    s.category = QStringLiteral("Pagos de servicios");
    s.feeFixed = 1000;
    s.commissionRate = 1500;
    s.fields << fieldOf(QStringLiteral("NIS"), ServiceFieldType::Number);
    return s;
}

/// A giro received: the store hands it out, and keeps 2 % of it.
ServiceInfo giroIn()
{
    ServiceInfo s;
    s.name = QStringLiteral("Giro recibido");
    s.category = QStringLiteral("Giros");
    s.payout = true;
    s.feeRate = 2000;
    s.commissionFixed = 500;
    s.fields << fieldOf(QStringLiteral("Cédula"), ServiceFieldType::Document);
    return s;
}

SaleLine articleLine(Money price)
{
    SaleLine line;
    line.code = QStringLiteral("1");
    line.description = QStringLiteral("ARTICULO 1");
    line.unit = QStringLiteral("un");
    line.unitPrice = price;
    return line;
}

SaleLine serviceLine(const ServiceInfo &service, Money amount, const QString &datum)
{
    SaleLine line;
    QList<ServiceDatum> data;
    if (!service.fields.isEmpty())
        data << ServiceDatum{ service.fields.first().name, datum };
    ServiceInfo saved = service;
    if (saved.id == 0)
        saved.id = 99;                  // the tests with no database: it's a service by its id
    line.service = AguaraService::charge(saved, amount, AguaraService::fee(saved, amount), data);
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

} // namespace

class tst_Services : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase_data() { TestSupport::addBackendRows(); }
    void cleanup();

    void feeAndCommission();
    void ratesReadAndShow();
    void thousandthsShowAndRound();
    void fieldsAreNormalizedAndChecked();
    void amountLimits();
    void totalsKeepOthersMoneyApart();
    void aPayoutRoundsLikeCash();

    void theCatalogComesBackAsSaved();
    void whatTheCatalogRefuses();
    void takenDownItIsNotOffered();
    void anOutageStillOffersThem();

    void aSaleKeepsTheServiceApart();
    void aPayoutHandsCashOut();
    void aPayoutTakesNoCard();
    void aServiceLineIsChecked();
    void voidingTakesItOutOfTheCash();
    void aReturnSkipsTheServices();
    void itSurvivesTheQueueAndTheHold();
    void theTicketShowsIt();
    void theReportsKeepItApart();

private:
    void fill();
    bool openTill() { return m_core.cash->openSession(worth(100000)); }
    Money expectedCash() const;

    QTemporaryDir m_tmp;
    CoreFixture m_core;
    ServiceInfo m_ande, m_giro;
};

void tst_Services::cleanup()
{
    m_core.close();
}

/// An article at Gs. 11.000, and the two services saved.
void tst_Services::fill()
{
    Product p;
    p.code = QStringLiteral("1");
    p.description = QStringLiteral("ARTICULO 1");
    p.price = 11000;
    p.cost = 6000;
    p.stock = AguaraQuantity::whole(20);
    QVERIFY(m_core.products->saveProduct(p));
    m_ande = ande();
    m_ande.id = m_core.services->saveService(m_ande);
    QVERIFY2(m_ande.id, qPrintable(m_core.services->lastError()));
    m_giro = giroIn();
    m_giro.id = m_core.services->saveService(m_giro);
    QVERIFY2(m_giro.id, qPrintable(m_core.services->lastError()));
}

Money tst_Services::expectedCash() const
{
    return m_core.cash->sessionReport(m_core.cash->currentSession()->id)->expectedCash;
}

// --- the money ---------------------------------------------------------------

void tst_Services::feeAndCommission()
{
    ServiceInfo s;
    s.feeFixed = 1000;
    s.feeRate = 1500;                                   // 1,5 %
    QCOMPARE(AguaraService::fee(s, 33333), Money(1500));                // 1.000 + 499,995
    s.commissionRate = 1500;
    QCOMPARE(AguaraService::commission(s, 33333), MilliMoney(499995));  // exact
    s.commissionFixed = 300;
    QCOMPARE(AguaraService::commission(s, 150000), MilliMoney(300000 + 2250000));
    s.commissionRate = 125;                             // 0,125 %
    s.commissionFixed = 0;
    QCOMPARE(AguaraService::commission(s, 7), MilliMoney(9));           // 8,75 thousandths
    QCOMPARE(AguaraService::fee(ServiceInfo(), 50000), Money(0));
}

void tst_Services::ratesReadAndShow()
{
    int rate = -1;
    QVERIFY(AguaraService::parseRate(QStringLiteral("1,5"), &rate));
    QCOMPARE(rate, 1500);
    QVERIFY(AguaraService::parseRate(QStringLiteral("1.5 %"), &rate));
    QCOMPARE(rate, 1500);
    QVERIFY(AguaraService::parseRate(QStringLiteral("0,125"), &rate));
    QCOMPARE(rate, 125);
    QVERIFY(AguaraService::parseRate(QStringLiteral("100"), &rate));
    QCOMPARE(rate, AguaraService::FullRate);
    rate = 7;
    QVERIFY(!AguaraService::parseRate(QStringLiteral("100,001"), &rate));
    QVERIFY(!AguaraService::parseRate(QStringLiteral("1,2345"), &rate));
    QVERIFY(!AguaraService::parseRate(QStringLiteral("uno"), &rate));
    QCOMPARE(rate, 7);
    QCOMPARE(AguaraService::formatRate(1500), QStringLiteral("1,5 %"));
    QCOMPARE(AguaraService::formatRate(2000), QStringLiteral("2 %"));
    QCOMPARE(AguaraService::formatRate(125), QStringLiteral("0,125 %"));
    QCOMPARE(AguaraService::describeFee(ande()), QStringLiteral("Gs. 1.000"));
    QCOMPARE(AguaraService::describeCommission(ande()), QStringLiteral("1,5 %"));
    QCOMPARE(AguaraService::describeFee(ServiceInfo()), QStringLiteral("Sin cargo"));
}

void tst_Services::thousandthsShowAndRound()
{
    QCOMPARE(AguaraMoney::formatMilli(499995), QStringLiteral("499,995"));
    QCOMPARE(AguaraMoney::formatMilli(2250000), QStringLiteral("2.250"));
    QCOMPARE(AguaraMoney::formatMilli(1234500), QStringLiteral("1.234,5"));
    QCOMPARE(AguaraMoney::formatMilli(-1500), QStringLiteral("-1,5"));
    QCOMPARE(AguaraMoney::formatMilli(0), QStringLiteral("0"));
    QCOMPARE(AguaraMoney::roundMilli(499500), Money(500));
    QCOMPARE(AguaraMoney::roundMilli(499499), Money(499));
    QCOMPARE(AguaraMoney::roundMilli(-1500), Money(-2));
    QCOMPARE(AguaraReport::formatCell(ReportCell::MilliMoney, MilliMoney(2249995)), QStringLiteral("2.249,995"));
}

void tst_Services::fieldsAreNormalizedAndChecked()
{
    const ServiceField phone = fieldOf(QStringLiteral("Celular"), ServiceFieldType::Phone);
    QCOMPARE(AguaraService::normalize(phone, QStringLiteral(" 0981 123-456 ")), QStringLiteral("0981123456"));
    QCOMPARE(AguaraService::normalize(phone, QStringLiteral("+595 981 123456")), QStringLiteral("0981123456"));
    QVERIFY(AguaraService::checkField(phone, QStringLiteral("0981123456")).isEmpty());
    QVERIFY(!AguaraService::checkField(phone, QStringLiteral("021123456")).isEmpty());     // a landline
    QVERIFY(!AguaraService::checkField(phone, QStringLiteral("098112345")).isEmpty());     // one short

    const ServiceField number = fieldOf(QStringLiteral("NIS"), ServiceFieldType::Number);
    QVERIFY(AguaraService::checkField(number, AguaraService::normalize(number, QStringLiteral("12.345")))
                .isEmpty());
    QVERIFY(AguaraService::checkField(number, QStringLiteral("12A45")).contains(QStringLiteral("solo números")));
    QCOMPARE(AguaraService::checkField(number, QString()), QStringLiteral("Falta NIS."));

    const ServiceField document = fieldOf(QStringLiteral("Cédula"), ServiceFieldType::Document);
    QCOMPARE(AguaraService::normalize(document, QStringLiteral("1.234.567")), QStringLiteral("1234567"));
    QVERIFY(AguaraService::checkField(document, QStringLiteral("80012345-6")).isEmpty());
    QVERIFY(!AguaraService::checkField(document, QStringLiteral("ABC")).isEmpty());

    ServiceField optional = fieldOf(QStringLiteral("Titular"), ServiceFieldType::Text, false);
    QVERIFY(AguaraService::checkField(optional, QString()).isEmpty());
    QCOMPARE(AguaraService::normalize(optional, QStringLiteral("  Juan   Pérez ")), QStringLiteral("Juan Pérez"));
    optional.minLength = 3;
    optional.maxLength = 5;
    QVERIFY(!AguaraService::checkField(optional, QStringLiteral("ab")).isEmpty());
    QVERIFY(AguaraService::checkField(optional, QStringLiteral("abc")).isEmpty());
    QVERIFY(!AguaraService::checkField(optional, QStringLiteral("abcdef")).isEmpty());
}

void tst_Services::amountLimits()
{
    ServiceInfo s;
    s.minAmount = 5000;
    s.maxAmount = 500000;
    QVERIFY(!AguaraService::checkAmount(s, 0).isEmpty());
    QVERIFY(AguaraService::checkAmount(s, 4999).contains(QStringLiteral("5.000")));
    QVERIFY(AguaraService::checkAmount(s, 5000).isEmpty());
    QVERIFY(AguaraService::checkAmount(s, 500001).contains(QStringLiteral("500.000")));
    QVERIFY(AguaraService::checkAmount(ServiceInfo(), 1).isEmpty());
}

void tst_Services::totalsKeepOthersMoneyApart()
{
    SaleDraft draft;
    draft.lines << articleLine(11000) << serviceLine(ande(), 150000, QStringLiteral("12345"));
    draft.totalDiscount = 1000;                         // only the article can take it
    const SaleTotals t = AguaraSale::totals(draft);
    QCOMPARE(t.net, Money(161000));                     // 10.000 + 150.000 + 1.000
    QCOMPARE(t.services, Money(150000));
    QCOMPARE(t.taxed10, Money(11000));                  // 10.000 of the article, 1.000 of the fee
    QCOMPARE(t.vat10, Money(909 + 91));
    QCOMPARE(t.commission, MilliMoney(2250000));
    QCOMPARE(t.items.at(0).discount, Money(1000));
    QCOMPARE(t.items.at(1).discount, Money(0));
    QCOMPARE(t.items.at(1).net, Money(151000));
    QCOMPARE(t.taxed10 + t.taxed5 + t.exempt + t.services, t.net);
    QCOMPARE(AguaraService::lineDescription(draft.lines.at(1).service), QStringLiteral("ANDE 12345"));
}

void tst_Services::aPayoutRoundsLikeCash()
{
    SaleDraft draft;
    draft.lines << articleLine(30000) << serviceLine(giroIn(), 100000, QStringLiteral("1234567"));
    const SaleTotals t = AguaraSale::totals(draft);
    QCOMPARE(t.net, Money(30000 - 100000 + 2000));
    QCOMPARE(t.services, Money(-100000));
    QCOMPARE(AguaraSale::cashDue(-70030, 0), Money(-70050));
    QCOMPARE(AguaraSale::cashDue(-70020, 0), Money(-70000));
    QCOMPARE(AguaraSale::cashDue(70030, 0), Money(70050));
}

// --- the catalog -------------------------------------------------------------

void tst_Services::theCatalogComesBackAsSaved()
{
    AGUARA_OPEN_FIXTURE(m_core, m_tmp.path());
    ServiceInfo s;
    s.name = QStringLiteral("Recarga Tigo");
    s.category = QStringLiteral("Recargas");
    s.minAmount = 5000;
    s.maxAmount = 500000;
    s.presetAmounts = { 5000, 10000, 20000 };
    s.feeRate = 250;
    s.feeEditable = true;
    s.feeVatRate = 5;
    s.commissionFixed = 100;
    s.commissionRate = 4000;
    ServiceField phone = fieldOf(QStringLiteral("Celular"), ServiceFieldType::Phone);
    phone.confirm = true;
    ServiceField note = fieldOf(QStringLiteral("Nota"), ServiceFieldType::Text, false);
    note.minLength = 2;
    note.maxLength = 30;
    s.fields << phone << note;
    s.id = m_core.services->saveService(s);
    QVERIFY2(s.id, qPrintable(m_core.services->lastError()));

    const QList<ServiceInfo> all = m_core.services->services();
    QCOMPARE(all.size(), 1);
    const ServiceInfo &back = all.first();
    QCOMPARE(back.name, s.name);
    QCOMPARE(back.category, s.category);
    QCOMPARE(back.payout, false);
    QCOMPARE(back.minAmount, Money(5000));
    QCOMPARE(back.maxAmount, Money(500000));
    QCOMPARE(back.presetAmounts, s.presetAmounts);
    QCOMPARE(back.feeRate, 250);
    QCOMPARE(back.feeEditable, true);
    QCOMPARE(back.feeVatRate, 5);
    QCOMPARE(back.commissionFixed, Money(100));
    QCOMPARE(back.commissionRate, 4000);
    QCOMPARE(back.fields.size(), 2);
    QCOMPARE(back.fields.at(0).name, QStringLiteral("Celular"));
    QCOMPARE(back.fields.at(0).type, QString::fromLatin1(ServiceFieldType::Phone));
    QVERIFY(back.fields.at(0).confirm);
    QVERIFY(!back.fields.at(1).required);
    QCOMPARE(back.fields.at(1).minLength, 2);
    QCOMPARE(back.fields.at(1).maxLength, 30);

    // a change replaces the fields, and a category joins the one written before
    s.fields = { note };
    ServiceInfo other = ande();
    other.category = QStringLiteral("recargas");
    other.id = m_core.services->saveService(other);
    QVERIFY(other.id);
    QVERIFY(m_core.services->saveService(s));
    QCOMPARE(m_core.services->categories(), QStringList{ QStringLiteral("Recargas") });
    for (const ServiceInfo &read : m_core.services->services()) {
        if (read.id == s.id)
            QCOMPARE(read.fields.size(), 1);
    }
}

void tst_Services::whatTheCatalogRefuses()
{
    AGUARA_OPEN_FIXTURE(m_core, m_tmp.path());
    QVERIFY(m_core.services->saveService(ande()));
    const auto refused = [this](const ServiceInfo &s, const char *says) {
        if (m_core.services->saveService(s) != 0)
            return false;
        return m_core.services->lastError().contains(QString::fromUtf8(says));
    };
    ServiceInfo s = ande();
    s.name = QStringLiteral("ande");
    QVERIFY(refused(s, "Ya hay"));
    s = ande();
    s.name = QStringLiteral("ESSAP");
    ServiceInfo bad = s;
    bad.name = QStringLiteral("  ");
    QVERIFY(refused(bad, "nombre"));
    bad = s;
    bad.category.clear();
    QVERIFY(refused(bad, "tipo"));
    bad = s;
    bad.minAmount = 10000;
    bad.maxAmount = 5000;
    QVERIFY(refused(bad, "máximo"));
    bad = s;
    bad.commissionRate = AguaraService::FullRate + 1;
    QVERIFY(refused(bad, "comisión"));
    bad = s;
    bad.feeVatRate = 7;
    QVERIFY(refused(bad, "IVA"));
    bad = s;
    bad.fields << fieldOf(QStringLiteral("nis"), ServiceFieldType::Number);     // twice
    QVERIFY(refused(bad, "datos"));
    bad = s;
    bad.fields.first().type = QStringLiteral("color");
    QVERIFY(refused(bad, "datos"));
    QVERIFY(m_core.services->saveService(s));
}

void tst_Services::takenDownItIsNotOffered()
{
    AGUARA_OPEN_FIXTURE(m_core, m_tmp.path());
    const qint64 id = m_core.services->saveService(ande());
    QVERIFY(m_core.services->setServiceActive(id, false));
    QVERIFY(m_core.services->services().isEmpty());
    QCOMPARE(m_core.services->services(true).size(), 1);
    QVERIFY(!m_core.services->services(true).first().active);
    QVERIFY(m_core.services->setServiceActive(id, true));
    QCOMPARE(m_core.services->services().size(), 1);
}

void tst_Services::anOutageStillOffersThem()
{
    AGUARA_OPEN_FIXTURE(m_core, m_tmp.path());
    QVERIFY(m_core.services->saveService(ande()));
    QCOMPARE(m_core.services->services().size(), 1);
    m_core.monitor->simulateOutage(true);
    QCOMPARE(m_core.services->services().size(), 1);   // the last ones known
    m_core.monitor->simulateOutage(false);
}

// --- selling -----------------------------------------------------------------

void tst_Services::aSaleKeepsTheServiceApart()
{
    AGUARA_OPEN_FIXTURE(m_core, m_tmp.path());
    fill();
    QVERIFY(openTill());
    const Money before = expectedCash();
    SaleDraft draft;
    draft.lines << articleLine(11000) << serviceLine(m_ande, 150000, QStringLiteral("12345"));
    const qint64 id = m_core.sales->checkout(draft, { inCash(162000) });
    QVERIFY2(id > 0, qPrintable(m_core.sales->lastError()));

    const std::optional<SaleRecord> sale = m_core.sales->sale(id);
    QVERIFY(sale);
    QCOMPARE(sale->totals.items.size(), 2);
    QCOMPARE(sale->totals.items.at(0).code, QStringLiteral("1"));       // in the order rung up
    const SaleItem &service = sale->totals.items.at(1);
    QVERIFY(service.isService());
    QCOMPARE(service.service.serviceId, m_ande.id);
    QCOMPARE(service.service.name, QStringLiteral("ANDE"));
    QCOMPARE(service.service.amount, Money(150000));
    QCOMPARE(service.service.fee, Money(1000));
    QCOMPARE(service.service.commission, MilliMoney(2250000));
    QCOMPARE(service.service.data.size(), 1);
    QCOMPARE(service.service.data.first().value, QStringLiteral("12345"));
    QCOMPARE(service.net, Money(151000));
    QCOMPARE(service.vat, Money(91));
    QCOMPARE(sale->totals.services, Money(150000));
    QCOMPARE(sale->totals.commission, MilliMoney(2250000));
    QCOMPARE(sale->totals.total, Money(162000));

    QCOMPARE(m_core.products->product(QStringLiteral("1"))->stock, AguaraQuantity::whole(19));
    QCOMPARE(expectedCash(), before + 162000);
    const auto report = m_core.cash->sessionReport(sale->sessionId);
    QCOMPARE(report->salesTotal, Money(12000));         // the article and the fee
    QCOMPARE(report->services.size(), 1);
    QCOMPARE(report->services.first().collected, Money(150000));
    QCOMPARE(report->services.first().fees, Money(1000));
    QCOMPARE(report->services.first().commission, MilliMoney(2250000));

    // a change to the service later doesn't touch the sale
    m_ande.feeFixed = 5000;
    m_ande.name = QStringLiteral("ANDE nueva");
    QVERIFY(m_core.services->saveService(m_ande));
    QCOMPARE(m_core.sales->sale(id)->totals.items.at(1).service.fee, Money(1000));
    QCOMPARE(m_core.sales->sale(id)->totals.items.at(1).service.name, QStringLiteral("ANDE"));
}

void tst_Services::aPayoutHandsCashOut()
{
    AGUARA_OPEN_FIXTURE(m_core, m_tmp.path());
    fill();
    QVERIFY(openTill());
    const Money before = expectedCash();
    SaleDraft draft;
    draft.lines << articleLine(11000) << serviceLine(m_giro, 100030, QStringLiteral("1234567"));
    // 11.000 - 100.030 + 2.001 of fee: -87.029, the store hands 87.050
    const qint64 id = m_core.sales->checkout(draft, {});
    QVERIFY2(id > 0, qPrintable(m_core.sales->lastError()));
    const std::optional<SaleRecord> sale = m_core.sales->sale(id);
    QCOMPARE(sale->totals.net, Money(-87029));
    QCOMPARE(sale->totals.total, Money(-87050));
    QCOMPARE(sale->totals.rounding, Money(-21));
    QCOMPARE(sale->payments.size(), 1);
    QCOMPARE(sale->payments.first().method, QString::fromLatin1(PaymentMethod::Cash));
    QCOMPARE(sale->payments.first().amount, Money(0));
    QCOMPARE(sale->payments.first().change, Money(87050));
    QCOMPARE(expectedCash(), before - 87050);
    const auto report = m_core.cash->sessionReport(sale->sessionId);
    QCOMPARE(report->services.first().paidOut, Money(100030));
    QCOMPARE(report->salesTotal, Money(-87050 + 100030));      // the article, the fee and the rounding
}

void tst_Services::aPayoutTakesNoCard()
{
    AGUARA_OPEN_FIXTURE(m_core, m_tmp.path());
    fill();
    QVERIFY(openTill());
    SaleDraft draft;
    draft.lines << serviceLine(m_giro, 100000, QStringLiteral("1234567"));
    const qint64 id = m_core.sales->checkout(draft, { TestSupport::byVoucher(PaymentMethod::Debit, 1000, QStringLiteral("A1")) });
    QCOMPARE(id, qint64(0));
    QVERIFY(m_core.sales->lastError().contains(QStringLiteral("efectivo")));
}

void tst_Services::aServiceLineIsChecked()
{
    AGUARA_OPEN_FIXTURE(m_core, m_tmp.path());
    fill();
    QVERIFY(openTill());
    SaleDraft draft;
    SaleLine line = serviceLine(m_ande, 150000, QStringLiteral("1"));
    line.discount = 500;
    draft.lines << line;
    QCOMPARE(m_core.sales->checkout(draft, { inCash(200000) }), qint64(0));
    QVERIFY(m_core.sales->lastError().contains(QStringLiteral("ANDE")));
    draft.lines.first().discount = 0;
    draft.lines.first().service.amount = 0;
    QCOMPARE(m_core.sales->checkout(draft, { inCash(200000) }), qint64(0));
    draft.lines.first().service.amount = 150000;
    QVERIFY(m_core.sales->checkout(draft, { inCash(151000) }) > 0);
}

void tst_Services::voidingTakesItOutOfTheCash()
{
    AGUARA_OPEN_FIXTURE(m_core, m_tmp.path());
    fill();
    QVERIFY(openTill());
    const Money before = expectedCash();
    SaleDraft draft;
    draft.lines << articleLine(11000) << serviceLine(m_ande, 150000, QStringLiteral("12345"));
    const qint64 id = m_core.sales->checkout(draft, { inCash(162000) });
    QVERIFY(id > 0);
    QVERIFY2(m_core.sales->voidSale(id, QStringLiteral("NIS equivocado")), qPrintable(m_core.sales->lastError()));
    QCOMPARE(expectedCash(), before);
    QCOMPARE(m_core.products->product(QStringLiteral("1"))->stock, AguaraQuantity::whole(20));
    QVERIFY(m_core.cash->sessionReport(m_core.cash->currentSession()->id)->services.isEmpty());
}

void tst_Services::aReturnSkipsTheServices()
{
    AGUARA_OPEN_FIXTURE(m_core, m_tmp.path());
    fill();
    QVERIFY(openTill());
    SaleDraft draft;
    draft.lines << articleLine(11000) << serviceLine(m_ande, 150000, QStringLiteral("12345")) << articleLine(11000);
    draft.lines.last().quantity = AguaraQuantity::whole(2);
    const qint64 id = m_core.sales->checkout(draft, { inCash(184000) });
    QVERIFY(id > 0);

    const std::optional<SaleRecord> sale = m_core.sales->sale(id);
    const std::optional<ReturnableSale> returnable
        = m_core.returns->findSale(AguaraSale::formatNumber(sale->registerId, sale->number));
    QVERIFY(returnable);
    QCOMPARE(returnable->items.size(), 2);
    QCOMPARE(returnable->items.at(0).line, 1);
    QCOMPARE(returnable->items.at(1).line, 3);          // the service is line 2

    ReturnRequest r;
    r.saleId = id;
    ReturnLine one;
    one.line = 3;
    one.quantity = AguaraQuantity::One;
    r.lines << one;
    r.method = QString::fromLatin1(PaymentMethod::Cash);
    r.reason = QStringLiteral("cambio");
    r.authorizedBy = QStringLiteral("encargado");
    const qint64 back = m_core.returns->processReturn(r);
    QVERIFY2(back != 0, qPrintable(m_core.returns->lastError()));
    QCOMPARE(m_core.returns->returnRecord(back)->items.first().amount, Money(11000));
    QCOMPARE(m_core.products->product(QStringLiteral("1"))->stock, AguaraQuantity::whole(18));
}

void tst_Services::itSurvivesTheQueueAndTheHold()
{
    AGUARA_OPEN_FIXTURE(m_core, m_tmp.path());
    fill();
    QVERIFY(openTill());
    SaleDraft draft;
    draft.lines << articleLine(11000) << serviceLine(m_giro, 50000, QStringLiteral("1234567"));
    const SaleDraft back = SaleJson::toDraft(SaleJson::fromDraft(draft));
    QCOMPARE(back.lines.size(), 2);
    QVERIFY(!back.lines.at(0).isService());
    const ServiceCharge &s = back.lines.at(1).service;
    QCOMPARE(s.serviceId, m_giro.id);
    QVERIFY(s.payout);
    QCOMPARE(s.amount, Money(50000));
    QCOMPARE(s.fee, Money(1000));
    QCOMPARE(s.commission, MilliMoney(500000));
    QCOMPARE(s.data.first().name, QStringLiteral("Cédula"));
    QCOMPARE(s.data.first().value, QStringLiteral("1234567"));

    const qint64 held = m_core.sales->holdSale(draft);
    QVERIFY(held);
    const std::optional<SaleDraft> taken = m_core.sales->takeHeldSale(held);
    QVERIFY(taken);
    QCOMPARE(AguaraSale::totals(*taken).net, AguaraSale::totals(draft).net);
    QCOMPARE(taken->lines.at(1).service.data.first().value, QStringLiteral("1234567"));

    // charged during an outage: it waits in the queue, and arrives whole
    m_core.monitor->simulateOutage(true);
    const qint64 queued = m_core.sales->checkout(draft, {});
    QVERIFY2(queued < 0, qPrintable(m_core.sales->lastError()));
    QCOMPARE(m_core.sales->sale(queued)->totals.services, Money(-50000));
    m_core.monitor->simulateOutage(false);
    QVERIFY(m_core.sales->flushPending());
    const QList<SaleRecord> sales = m_core.sales->sessionSales(m_core.cash->currentSession()->id);
    QCOMPARE(sales.size(), 1);
    const std::optional<SaleRecord> arrived = m_core.sales->sale(sales.first().id);
    QCOMPARE(arrived->totals.items.at(1).service.commission, MilliMoney(500000));
    QCOMPARE(arrived->totals.services, Money(-50000));
}

void tst_Services::theTicketShowsIt()
{
    AGUARA_OPEN_FIXTURE(m_core, m_tmp.path());
    fill();
    QVERIFY(openTill());
    SaleDraft draft;
    draft.lines << serviceLine(m_ande, 150000, QStringLiteral("12345"));
    const qint64 paid = m_core.sales->checkout(draft, { inCash(151000) });
    QVERIFY(paid > 0);
    const QString ticket = receiptText(m_core.print->saleReceipt(*m_core.sales->sale(paid)));
    QVERIFY2(ticket.contains(QStringLiteral("  NIS: 12345|")), qPrintable(ticket));
    QVERIFY(ticket.contains(QStringLiteral("  Monto|150.000")));
    QVERIFY(ticket.contains(QStringLiteral("  Cargo  IVA 10%|1.000")));
    QVERIFY(ticket.contains(QStringLiteral("Servicios de terceros, sin IVA|150.000")));
    QVERIFY(ticket.contains(QStringLiteral("TOTAL Gs.|151.000")));

    SaleDraft out;
    out.lines << serviceLine(m_giro, 100000, QStringLiteral("1234567"));
    const qint64 handed = m_core.sales->checkout(out, {});
    QVERIFY(handed > 0);
    const QString payout = receiptText(m_core.print->saleReceipt(*m_core.sales->sale(handed)));
    QVERIFY2(payout.contains(QStringLiteral("  Entregado al cliente|-100.000")), qPrintable(payout));
    QVERIFY(payout.contains(QStringLiteral("A ENTREGAR Gs.|98.000")));
    QVERIFY(payout.contains(QStringLiteral("Entregado en efectivo|98.000")));
}

void tst_Services::theReportsKeepItApart()
{
    AGUARA_OPEN_FIXTURE(m_core, m_tmp.path());
    fill();
    QVERIFY(openTill());
    SaleDraft first;
    first.lines << articleLine(11000) << serviceLine(m_ande, 150000, QStringLiteral("12345"));
    QVERIFY(m_core.sales->checkout(first, { inCash(162000) }) > 0);
    SaleDraft second;
    second.lines << serviceLine(m_ande, 33333, QStringLiteral("777"));
    QVERIFY(m_core.sales->checkout(second, { inCash(34350) }) > 0);
    SaleDraft third;
    third.lines << serviceLine(m_giro, 100000, QStringLiteral("1234567"));
    QVERIFY(m_core.sales->checkout(third, {}) > 0);

    std::optional<ReportResult> summary = m_core.reports->run(QStringLiteral("servicios.resumen"), ReportFilter());
    QVERIFY2(summary, qPrintable(m_core.reports->lastError()));
    QCOMPARE(summary->rows.size(), 2);
    for (const QVector<QVariant> &row : summary->rows) {
        if (row.at(0).toString() == QLatin1String("ANDE")) {
            QCOMPARE(row.at(2).toInt(), 2);
            QCOMPARE(row.at(3).toLongLong(), Money(183333));
            QCOMPARE(row.at(5).toLongLong(), Money(183333));
            QCOMPARE(row.at(6).toLongLong(), Money(2000));
            QCOMPARE(row.at(7).toLongLong(), MilliMoney(2250000 + 499995));     // exact
        } else {
            QCOMPARE(row.at(4).toLongLong(), Money(100000));
            QCOMPARE(row.at(5).toLongLong(), Money(-100000));
            QCOMPARE(row.at(6).toLongLong(), Money(2000));
        }
    }
    QCOMPARE(summary->totals.at(7).toLongLong(), MilliMoney(2250000 + 499995 + 500000));

    ReportFilter byPhone;
    byPhone.text = QStringLiteral("777");
    const std::optional<ReportResult> detail = m_core.reports->run(QStringLiteral("servicios.detalle"), byPhone);
    QVERIFY(detail);
    QCOMPARE(detail->rows.size(), 1);
    QCOMPARE(detail->rows.first().at(3).toString(), QStringLiteral("NIS: 777"));
    QCOMPARE(detail->rows.first().at(7).toLongLong(), MilliMoney(499995));

    // sold: the article, the fees and the rounding of the cash, not the others' money
    const std::optional<ReportResult> days = m_core.reports->run(QStringLiteral("ventas.periodo"), ReportFilter());
    QVERIFY(days);
    QCOMPARE(days->totals.at(3).toLongLong(), Money(11000 + 1000 + 1000 + 2000 + 17));
    const std::optional<ReportResult> book = m_core.reports->run(QStringLiteral("iva.libro"), ReportFilter());
    QVERIFY(book);
    const QVector<QVariant> &totals = book->totals;
    QCOMPARE(totals.at(9).toLongLong(), totals.at(4).toLongLong() + totals.at(6).toLongLong() + totals.at(8).toLongLong());
}

QTEST_GUILESS_MAIN(tst_Services)
#include "tst_services.moc"
