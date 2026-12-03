#include "sqlprintservice.h"
#include "connectionmonitor.h"
#include "database.h"
#include "escpos.h"
#include "logging.h"
#include "sqlcashservice.h"
#include "sqlsalesservice.h"

#include <QCoreApplication>
#include <QFile>
#include <QPrinter>
#include <QPrinterInfo>
#include <QSettings>
#include <QSqlQuery>
#include <QTextDocument>
#include <QVariant>

#ifdef Q_OS_WIN
#include <windows.h>
#include <winspool.h>
#endif

namespace {

/// How a sale was paid. Cash withdrawals go apart from the change, though
/// they are saved in it: the customer must see what each sum is.
void addPayments(Receipt &r, const SaleRecord &sale, ReceiptLine::Style strong)
{
    const auto money = [](Money amount) { return AguaraMoney::format(amount); };
    const auto tr = [](const char *text) { return QCoreApplication::translate("SqlPrintService", text); };
    for (const SalePayment &p : sale.payments) {
        const QString name = AguaraSale::methodName(p.method);
        Money change = p.change;
        if (p.method == QLatin1String(PaymentMethod::Cash) && sale.totals.withdrawals > 0) {
            if (p.amount != 0)
                r.add(name, money(p.amount));
            r.add(tr("Extracción entregada en efectivo"), money(sale.totals.withdrawals), strong);
            change -= sale.totals.withdrawals;
            if (change != 0)
                r.add(p.amount == 0 ? tr("Entregado en efectivo") : tr("Vuelto"), money(change), strong);
            continue;
        }
        if (p.amount == 0 && change != 0) {             // services paid out
            r.add(tr("Entregado en efectivo"), money(change), strong);
            continue;
        }
        r.add(p.reference.isEmpty() ? name : QStringLiteral("%1 %2").arg(name, p.reference), money(p.amount));
        if (change != 0)
            r.add(tr("Vuelto"), money(change), strong);
    }
}

const char *const kStoreName    = "comercio.nombre";
const char *const kStoreRuc     = "comercio.ruc";
const char *const kStoreAddress = "comercio.direccion";
const char *const kStorePhone   = "comercio.telefono";
const char *const kStoreFooter  = "comercio.pie";
const char *const kStoreLegal   = "comercio.razon_social";
const char *const kStoreActivity = "comercio.actividad";
const char *const kStoreAuthorization = "comercio.autoimpresor";
const char *const kStoreInvoiceCopy = "comercio.factura_duplicado";

QString kindName(PrinterKind kind)
{
    switch (kind) {
    case PrinterKind::Thermal: return QStringLiteral("termica");
    case PrinterKind::System:  return QStringLiteral("comun");
    default:                   return QStringLiteral("ninguna");
    }
}

PrinterKind kindFromName(const QString &name)
{
    if (name == QLatin1String("termica"))
        return PrinterKind::Thermal;
    return name == QLatin1String("comun") ? PrinterKind::System : PrinterKind::None;
}

// The groups of aguara.ini. The tickets' one keeps its old name: it was the only printer.
const char *const kTicketPrinter  = "printer";
const char *const kInvoicePrinter = "invoice_printer";

/// What every printer has, from the current group of `ini`.
PrinterSettings readPrinter(QSettings &ini)
{
    PrinterSettings s;
    s.kind = kindFromName(ini.value(QStringLiteral("kind")).toString());
    s.name = ini.value(QStringLiteral("name")).toString();
    s.columns = ini.value(QStringLiteral("columns"), s.columns).toInt();
    s.cut = ini.value(QStringLiteral("cut"), s.cut).toBool();
    return s;
}

void writePrinter(QSettings &ini, const PrinterSettings &s)
{
    ini.setValue(QStringLiteral("kind"), kindName(s.kind));
    ini.setValue(QStringLiteral("name"), s.name);
    ini.setValue(QStringLiteral("columns"), s.columns);
    ini.setValue(QStringLiteral("cut"), s.cut);
}

} // namespace

SqlPrintService::SqlPrintService(ConnectionMonitor *monitor, SqlSalesService *sales, SqlCashService *cash,
                                 QObject *parent)
    : QObject(parent), m_monitor(monitor), m_sales(sales), m_cash(cash)
    , m_connectionName(monitor->connectionName())
    , m_rawSender(&SqlPrintService::sendToWindowsQueue)
{
}

QSqlDatabase SqlPrintService::db() const
{
    return QSqlDatabase::database(m_connectionName, false);
}

bool SqlPrintService::exec(QSqlQuery &q) const
{
    if (m_monitor->exec(q, false))
        return true;
    m_lastError = m_monitor->lastError();
    return false;
}

// --- settings ----------------------------------------------------------------

StoreInfo SqlPrintService::storeInfo() const
{
    StoreInfo store;
    QSqlQuery q(db());
    q.prepare(QStringLiteral("SELECT clave, valor FROM configuracion WHERE clave LIKE 'comercio.%'"));
    if (!exec(q))
        return m_knownStore;
    while (q.next()) {
        const QString key = q.value(0).toString();
        const QString value = q.value(1).toString();
        if (key == QLatin1String(kStoreName))
            store.name = value;
        else if (key == QLatin1String(kStoreRuc))
            store.ruc = value;
        else if (key == QLatin1String(kStoreAddress))
            store.address = value;
        else if (key == QLatin1String(kStorePhone))
            store.phone = value;
        else if (key == QLatin1String(kStoreFooter))
            store.footer = value;
        else if (key == QLatin1String(kStoreLegal))
            store.legalName = value;
        else if (key == QLatin1String(kStoreActivity))
            store.activity = value;
        else if (key == QLatin1String(kStoreAuthorization))
            store.authorization = value;
        else if (key == QLatin1String(kStoreInvoiceCopy))
            store.invoiceCopy = value != QLatin1String("0");
    }
    m_knownStore = store;
    return store;
}

bool SqlPrintService::saveStoreInfo(const StoreInfo &store)
{
    // One statement: all of it or none of it, on both databases
    QSqlQuery q(db());
    q.prepare(QStringLiteral(
        "INSERT INTO configuracion (clave, valor) VALUES (?, ?), (?, ?), (?, ?), (?, ?), (?, ?), (?, ?), (?, ?), (?, ?),"
        " (?, ?) ON CONFLICT (clave) DO UPDATE SET valor = excluded.valor"));
    const QList<std::pair<const char *, QString>> values = {
        { kStoreName, store.name.trimmed() }, { kStoreRuc, store.ruc.trimmed() },
        { kStoreAddress, store.address.trimmed() }, { kStorePhone, store.phone.trimmed() },
        { kStoreFooter, store.footer.trimmed() }, { kStoreLegal, store.legalName.trimmed() },
        { kStoreActivity, store.activity.trimmed() }, { kStoreAuthorization, store.authorization.trimmed() },
        { kStoreInvoiceCopy, store.invoiceCopy ? QStringLiteral("1") : QStringLiteral("0") },
    };
    for (const auto &value : values) {
        q.addBindValue(QString::fromLatin1(value.first));
        q.addBindValue(value.second.isNull() ? QStringLiteral("") : value.second);
    }
    if (!exec(q))
        return false;
    if (m_users)
        m_users->audit(QStringLiteral("comercio.modificar"), QStringLiteral("configuracion"), QStringLiteral("comercio"));
    storeInfo();
    return true;
}

PrinterSettings SqlPrintService::printerSettings() const
{
    QSettings ini(DatabaseSettings::settingsPath(), QSettings::IniFormat);
    ini.beginGroup(QLatin1String(kTicketPrinter));
    PrinterSettings s = readPrinter(ini);
    s.printEverySale = ini.value(QStringLiteral("print_every_sale"), s.printEverySale).toBool();
    s.openDrawerOnCash = ini.value(QStringLiteral("open_drawer_on_cash"), s.openDrawerOnCash).toBool();
    return s;
}

void SqlPrintService::savePrinterSettings(const PrinterSettings &s)
{
    QSettings ini(DatabaseSettings::settingsPath(), QSettings::IniFormat);
    ini.beginGroup(QLatin1String(kTicketPrinter));
    writePrinter(ini, s);
    ini.setValue(QStringLiteral("print_every_sale"), s.printEverySale);
    ini.setValue(QStringLiteral("open_drawer_on_cash"), s.openDrawerOnCash);
}

PrinterSettings SqlPrintService::invoicePrinterSettings() const
{
    QSettings ini(DatabaseSettings::settingsPath(), QSettings::IniFormat);
    ini.beginGroup(QLatin1String(kInvoicePrinter));
    PrinterSettings s = readPrinter(ini);
    if (s.kind == PrinterKind::None)
        return printerSettings();
    s.printEverySale = true;                // a factura is the customer's: it always prints
    s.openDrawerOnCash = false;             // the drawer hangs from the tickets' printer
    return s;
}

bool SqlPrintService::hasInvoicePrinter() const
{
    QSettings ini(DatabaseSettings::settingsPath(), QSettings::IniFormat);
    ini.beginGroup(QLatin1String(kInvoicePrinter));
    return readPrinter(ini).kind != PrinterKind::None;
}

void SqlPrintService::saveInvoicePrinterSettings(const std::optional<PrinterSettings> &s)
{
    QSettings ini(DatabaseSettings::settingsPath(), QSettings::IniFormat);
    if (!s || s->kind == PrinterKind::None) {
        ini.remove(QLatin1String(kInvoicePrinter));
        return;
    }
    ini.beginGroup(QLatin1String(kInvoicePrinter));
    writePrinter(ini, *s);
}

QStringList SqlPrintService::printers() const
{
    return QPrinterInfo::availablePrinterNames();
}

// --- what a ticket says ------------------------------------------------------

Receipt SqlPrintService::saleReceipt(const SaleRecord &sale)
{
    if (sale.invoice.issued())
        return invoiceReceipt(sale, sale.printCount > 0 ? InvoiceCopy::Reprint : InvoiceCopy::Original);
    const StoreInfo store = storeInfo();
    const SaleTotals &t = sale.totals;
    const QString copy = tr("*** COPIA ***");
    const auto money = [](Money amount) { return AguaraMoney::format(amount); };

    Receipt r;
    if (!store.name.isEmpty())
        r.center(store.name, ReceiptLine::Title);
    if (!store.ruc.isEmpty())
        r.center(tr("RUC %1").arg(store.ruc));
    if (!store.address.isEmpty())
        r.center(store.address);
    if (!store.phone.isEmpty())
        r.center(tr("Tel. %1").arg(store.phone));
    if (sale.printCount > 0)
        r.center(copy, ReceiptLine::Strong);
    r.rule();
    r.add(tr("Ticket %1").arg(AguaraSale::formatNumber(sale.registerId, sale.number)), m_cash->currentRegister().name);
    r.add(sale.when.toString(QStringLiteral("dd/MM/yyyy HH:mm")), tr("Cajero: %1").arg(sale.user));
    if (!sale.customerName.isEmpty())
        r.add(tr("Cliente: %1").arg(sale.customerName), sale.customerDocument);
    r.rule();

    for (const SaleItem &item : t.items) {
        if (item.isService()) {
            const ServiceCharge &s = item.service;
            r.add(s.name);
            for (const ServiceDatum &datum : s.data) {
                if (!datum.value.isEmpty())
                    r.add(QStringLiteral("  %1: %2").arg(datum.name, datum.value));
            }
            if (s.withdrawal)
                r.add(tr("  Extracción con tarjeta"), money(s.amount));
            else
                r.add(s.payout ? tr("  Entregado al cliente") : tr("  Monto"), money(s.signedAmount()));
            if (s.fee != 0)
                r.add(tr("  Cargo  IVA %1").arg(s.feeVatRate == 0 ? tr("exento") : QStringLiteral("%1%").arg(s.feeVatRate)),
                      money(s.fee));
            continue;
        }
        r.add(item.description);
        const QString quantity = AguaraQuantity::format(item.quantity, item.decimals);
        r.add(tr("  %1 %2 x %3  IVA %4")
                  .arg(quantity, item.unit, money(item.unitPrice),
                       item.vatRate == 0 ? tr("exento") : QStringLiteral("%1%").arg(item.vatRate)),
              money(item.gross));
        if (item.promotionDiscount != 0)
            r.add(tr("  Promo: %1").arg(item.promotionName), money(-item.promotionDiscount));
        if (item.discount != item.promotionDiscount)
            r.add(tr("  Descuento"), money(item.promotionDiscount - item.discount));
    }
    r.rule();

    if (t.discount != 0) {
        r.add(tr("Subtotal"), money(t.gross));
        r.add(tr("Descuentos"), money(-t.discount));
    }
    if (t.rounding != 0) {
        r.add(tr("Exacto"), money(t.net));
        r.add(tr("Redondeo en efectivo"), money(t.rounding));
    }
    if (t.total < 0)
        r.add(tr("A ENTREGAR Gs."), money(-t.total), ReceiptLine::Total);
    else
        r.add(tr("TOTAL Gs."), money(t.total), ReceiptLine::Total);
    r.rule();

    if (t.vat10 != 0 || t.taxed10 != 0)
        r.add(tr("Gravado 10% (IVA %1)").arg(money(t.vat10)), money(t.taxed10));
    if (t.vat5 != 0 || t.taxed5 != 0)
        r.add(tr("Gravado 5% (IVA %1)").arg(money(t.vat5)), money(t.taxed5));
    if (t.exempt != 0)
        r.add(tr("Exento"), money(t.exempt));
    if (t.services != 0)
        r.add(tr("Servicios de terceros, sin IVA"), money(t.services));
    r.rule();

    addPayments(r, sale, ReceiptLine::Strong);
    r.rule();

    if (!store.footer.isEmpty()) {
        for (const QString &line : store.footer.split(QLatin1Char('\n')))
            r.center(line);
    }
    r.center(tr("Comprobante interno. No válido como factura."));
    if (sale.printCount > 0)
        r.center(copy, ReceiptLine::Strong);
    return r;
}

Receipt SqlPrintService::invoiceReceipt(const SaleRecord &sale, InvoiceCopy copy)
{
    const StoreInfo store = storeInfo();
    const SaleTotals &t = sale.totals;
    const InvoiceNumber &invoice = sale.invoice;
    const auto money = [](Money amount) { return AguaraMoney::format(amount); };
    const auto date = [](const QDate &day) { return day.toString(QStringLiteral("dd/MM/yyyy")); };
    const auto rate = [this](int vatRate) { return vatRate == 0 ? tr("Exenta") : QStringLiteral("%1%").arg(vatRate); };
    const QString reprint = tr("COPIA - No válido para crédito fiscal");

    // What the paper carries (article 19)
    Receipt r;
    if (!store.name.isEmpty())
        r.center(store.name, ReceiptLine::Title);
    if (!store.legalName.isEmpty() && store.legalName.compare(store.name, Qt::CaseInsensitive) != 0)
        r.center(store.legalName, ReceiptLine::Strong);
    if (!store.ruc.isEmpty())
        r.center(tr("RUC: %1").arg(store.ruc));
    if (!store.activity.isEmpty())
        r.center(store.activity);
    if (!store.address.isEmpty())
        r.center(invoice.address.isEmpty() ? store.address : tr("Casa matriz: %1").arg(store.address));
    if (!invoice.address.isEmpty())
        r.center(tr("Sucursal: %1").arg(invoice.address));
    if (!store.phone.isEmpty())
        r.center(tr("Tel. %1").arg(store.phone));
    r.rule();
    r.center(tr("TIMBRADO N° %1").arg(invoice.timbrado), ReceiptLine::Strong);
    r.center(tr("Inicio de vigencia: %1").arg(date(invoice.validFrom)));
    r.center(tr("Fin de vigencia: %1").arg(date(invoice.validTo)));
    r.center(tr("FACTURA"), ReceiptLine::Title);
    r.center(tr("N° %1").arg(AguaraInvoice::formatNumber(invoice)), ReceiptLine::Strong);
    if (!store.authorization.isEmpty())
        r.center(store.authorization);
    if (copy == InvoiceCopy::Reprint)
        r.center(reprint, ReceiptLine::Strong);
    if (sale.state == QLatin1String(SaleState::Voided))
        r.center(tr("*** ANULADA ***"), ReceiptLine::Strong);
    r.rule();

    // What is filled in at the sale (article 20)
    r.add(tr("Fecha: %1").arg(sale.when.toString(QStringLiteral("dd/MM/yyyy HH:mm"))), tr("Condición: Contado"));
    const QString document = sale.customerDocument.trimmed();
    if (document.isEmpty()) {
        r.add(tr("RUC: X   C.I.: X"));
        r.add(tr("Nombre: %1").arg(AguaraInvoice::anonymousName()));
    } else {
        r.add(QStringLiteral("%1: %2").arg(AguaraInvoice::documentLabel(document), document));
        r.add(tr("Nombre: %1").arg(sale.customerName));
    }
    r.rule();
    r.add(tr("Cant. x Precio unit. (IVA incl.)  IVA"), tr("Importe"));
    for (const SaleItem &item : t.items) {
        if (item.isService()) {
            if (item.service.fee == 0)
                continue;                   // the store sold nothing: the money is someone else's
            r.add(tr("Cargo por servicio: %1").arg(item.service.name));
            r.add(QStringLiteral("  1 x %1  %2").arg(money(item.service.fee), rate(item.service.feeVatRate)),
                  money(item.service.fee));
            continue;
        }
        r.add(item.description);
        r.add(QStringLiteral("  %1 %2 x %3  %4").arg(AguaraQuantity::format(item.quantity, item.decimals), item.unit,
                                                    money(item.unitPrice), rate(item.vatRate)),
              money(item.gross));
        if (item.promotionDiscount != 0)
            r.add(tr("  Promo: %1").arg(item.promotionName), money(-item.promotionDiscount));
        if (item.discount != item.promotionDiscount)
            r.add(tr("  Descuento"), money(item.promotionDiscount - item.discount));
    }
    r.rule();
    r.add(tr("Subtotal exentas"), money(t.exempt));
    r.add(tr("Subtotal gravadas 5%"), money(t.taxed5));
    r.add(tr("Subtotal gravadas 10%"), money(t.taxed10));
    const Money invoiced = t.taxed10 + t.taxed5 + t.exempt;
    r.add(tr("TOTAL Gs."), money(invoiced), ReceiptLine::Total);
    r.rule();
    r.add(tr("Liquidación del IVA"), QString(), ReceiptLine::Strong);
    r.add(tr("  IVA 5%"), money(t.vat5));
    r.add(tr("  IVA 10%"), money(t.vat10));
    r.add(tr("  Total IVA"), money(t.vat5 + t.vat10));
    r.rule();

    // Not part of the factura: others' money, and how it was paid
    if (t.services != 0) {
        r.add(tr("Cobros por cuenta de terceros (no forman parte de esta factura)"));
        for (const SaleItem &item : t.items) {
            if (!item.isService())
                continue;
            const ServiceCharge &s = item.service;
            r.add(QStringLiteral("  %1").arg(s.name));
            for (const ServiceDatum &datum : s.data) {
                if (!datum.value.isEmpty())
                    r.add(QStringLiteral("    %1: %2").arg(datum.name, datum.value));
            }
            r.add(s.payout ? tr("    Entregado al cliente") : tr("    Monto"), money(s.signedAmount()));
        }
        r.rule();
    }
    if (t.withdrawals != 0) {
        r.add(tr("Extracción con tarjeta (no forma parte de esta factura)"), money(t.withdrawals));
        r.rule();
    }
    if (t.rounding != 0)
        r.add(tr("Redondeo en efectivo"), money(t.rounding));
    if (t.services != 0 || t.rounding != 0) {
        if (t.total < 0)
            r.add(tr("A ENTREGAR Gs."), money(-t.total), ReceiptLine::Strong);
        else
            r.add(tr("TOTAL A PAGAR Gs."), money(t.total), ReceiptLine::Strong);
    }
    addPayments(r, sale, ReceiptLine::Normal);
    r.add(tr("Venta %1").arg(AguaraSale::formatNumber(sale.registerId, sale.number)), tr("Cajero: %1").arg(sale.user));
    r.rule();

    switch (copy) {
    case InvoiceCopy::Original:
        r.center(tr("ORIGINAL: CLIENTE"), ReceiptLine::Strong);
        break;
    case InvoiceCopy::Archive:
        r.center(tr("DUPLICADO: ARCHIVO TRIBUTARIO"), ReceiptLine::Strong);
        break;
    case InvoiceCopy::Reprint:
        r.center(reprint, ReceiptLine::Strong);
        break;
    }
    if (copy != InvoiceCopy::Archive && !store.footer.isEmpty()) {
        for (const QString &line : store.footer.split(QLatin1Char('\n')))
            r.center(line);
    }
    return r;
}

Receipt SqlPrintService::returnReceipt(const ReturnRecord &record)
{
    const StoreInfo store = storeInfo();
    const auto money = [](Money amount) { return AguaraMoney::format(amount); };
    const bool creditNote = record.method == QLatin1String(PaymentMethod::CreditNote);

    Receipt r;
    if (!store.name.isEmpty())
        r.center(store.name, ReceiptLine::Title);
    if (!store.ruc.isEmpty())
        r.center(tr("RUC %1").arg(store.ruc));
    r.center(tr("DEVOLUCIÓN"), ReceiptLine::Strong);
    r.rule();
    r.add(tr("Número %1").arg(AguaraReturn::formatNumber(record.id)), tr("Venta %1").arg(record.saleNumber));
    r.add(record.when.toString(QStringLiteral("dd/MM/yyyy HH:mm")), tr("Cajero: %1").arg(record.user));
    if (!record.customerName.isEmpty())
        r.add(tr("Cliente: %1").arg(record.customerName));
    r.rule();
    for (const ReturnedItem &item : record.items) {
        r.add(item.description);
        r.add(tr("  %1 %2").arg(AguaraQuantity::format(item.quantity, item.decimals), item.unit), money(item.amount));
    }
    r.rule();
    if (record.paid != record.amount) {
        r.add(tr("Exacto"), money(record.amount));
        r.add(tr("Redondeo en efectivo"), money(record.paid - record.amount));
    }
    r.add(tr("TOTAL Gs."), money(record.paid), ReceiptLine::Total);
    r.add(record.reference.isEmpty() ? AguaraSale::methodName(record.method)
                                     : QStringLiteral("%1 %2").arg(AguaraSale::methodName(record.method), record.reference),
          money(record.paid));
    r.add(tr("Motivo: %1").arg(record.reason));
    r.add(tr("Autorizó: %1").arg(record.authorizedBy));
    r.rule();
    if (creditNote) {
        r.center(record.reference, ReceiptLine::Title);
        r.center(tr("Guarde este ticket: vale como pago por Gs. %1.").arg(money(record.paid)));
    }
    r.center(tr("Comprobante interno. No válido como factura."));
    return r;
}

QString SqlPrintService::receiptHtml(const Receipt &receipt)
{
    QString rows;
    for (const ReceiptLine &line : receipt.lines) {
        if (line.rule) {
            rows += QStringLiteral("<tr><td colspan=\"2\"><hr/></td></tr>");
            continue;
        }
        QString left = line.left.toHtmlEscaped();
        QString right = line.right.toHtmlEscaped();
        if (line.style != ReceiptLine::Normal) {
            left = QStringLiteral("<b>%1</b>").arg(left);
            right = QStringLiteral("<b>%1</b>").arg(right);
        }
        if (line.style == ReceiptLine::Title || line.style == ReceiptLine::Total) {
            left = QStringLiteral("<span style=\"font-size: 14pt;\">%1</span>").arg(left);
            right = QStringLiteral("<span style=\"font-size: 14pt;\">%1</span>").arg(right);
        }
        if (line.centered || line.style == ReceiptLine::Title)
            rows += QStringLiteral("<tr><td colspan=\"2\" align=\"center\">%1</td></tr>").arg(left);
        else
            rows += QStringLiteral("<tr><td>%1</td><td align=\"right\">%2</td></tr>").arg(left, right);
    }
    return QStringLiteral("<html><body style=\"font-size: 10pt;\"><table width=\"100%\" cellspacing=\"0\""
                          " cellpadding=\"2\">%1</table></body></html>").arg(rows);
}

// --- sending -----------------------------------------------------------------

bool SqlPrintService::sendThermal(const PrinterSettings &settings, const QByteArray &data)
{
    if (settings.name.isEmpty()) {
        m_lastError = tr("Elija la impresora en Preferencias > Impresoras.");
        return false;
    }
    QString error;
    if (m_rawSender(settings.name, data, &error))
        return true;
    m_lastError = error;
    return false;
}

bool SqlPrintService::printOnPage(const PrinterSettings &settings, const Receipt &receipt)
{
    // By name, never the Windows default: it could be anybody's printer
    const QPrinterInfo info = QPrinterInfo::printerInfo(settings.name);
    if (settings.name.isEmpty() || info.isNull()) {
        m_lastError = tr("La impresora %1 no está instalada en este equipo.").arg(settings.name);
        return false;
    }
    QPrinter printer(info, QPrinter::HighResolution);
    QTextDocument document;
    document.setHtml(receiptHtml(receipt));
    document.print(&printer);
    if (printer.printerState() == QPrinter::Error) {
        m_lastError = tr("No se pudo imprimir en %1.").arg(settings.name);
        return false;
    }
    return true;
}

bool SqlPrintService::send(const PrinterSettings &settings, const Receipt &receipt, bool drawer)
{
    switch (settings.kind) {
    case PrinterKind::Thermal:
        return sendThermal(settings, EscPos::render(receipt, settings.columns, settings.cut, drawer));
    case PrinterKind::System:
        return printOnPage(settings, receipt);
    default:
        m_lastError = tr("Este equipo no tiene impresora: se configura en Preferencias > Impresoras.");
        return false;
    }
}

void SqlPrintService::markPrinted(const SaleRecord &sale)
{
    m_sales->recordPrint(sale.id);
    if (sale.printCount > 0 && m_users)
        m_users->audit(sale.invoice.issued() ? QStringLiteral("factura.reimprimir") : QStringLiteral("venta.reimprimir"),
                       QStringLiteral("venta"), sale.invoice.issued()
                           ? AguaraInvoice::formatNumber(sale.invoice)
                           : AguaraSale::formatNumber(sale.registerId, sale.number));
}

bool SqlPrintService::finishSale(qint64 saleId)
{
    const PrinterSettings settings = printerSettings();
    const std::optional<SaleRecord> sale = m_sales->sale(saleId);
    if (!sale) {
        m_lastError = m_sales->lastError();
        return false;
    }
    bool cash = false;
    for (const SalePayment &p : sale->payments)
        cash = cash || p.method == QLatin1String(PaymentMethod::Cash);
    const bool drawer = cash && settings.openDrawerOnCash && settings.kind == PrinterKind::Thermal;

    if (sale->invoice.issued())
        return finishInvoice(*sale, drawer);
    if (settings.kind == PrinterKind::None)
        return true;

    if (settings.printEverySale) {
        if (!send(settings, saleReceipt(*sale), drawer))
            return false;
        markPrinted(*sale);
        return true;
    }
    return !drawer || sendThermal(settings, EscPos::drawerPulse());
}

/// A factura is the customer's: it always prints, with the archive's copy. On
/// the tickets' printer it carries the drawer's pulse; on its own printer the
/// pulse goes apart, first, since the cashier needs the change either way.
bool SqlPrintService::finishInvoice(const SaleRecord &sale, bool drawer)
{
    const bool own = hasInvoicePrinter();
    QString drawerError;
    if (own && drawer && !sendThermal(printerSettings(), EscPos::drawerPulse()))
        drawerError = m_lastError;

    const PrinterSettings settings = invoicePrinterSettings();
    if (settings.kind == PrinterKind::None) {
        m_lastError = tr("Este equipo no tiene impresora: la factura %1 no salió. Configure la impresora en "
                         "Preferencias > Impresoras.").arg(AguaraInvoice::formatNumber(sale.invoice));
        return false;
    }
    if (!send(settings, invoiceReceipt(sale, InvoiceCopy::Original), drawer && !own))
        return false;
    markPrinted(sale);
    if (storeInfo().invoiceCopy && !send(settings, invoiceReceipt(sale, InvoiceCopy::Archive), false)) {
        m_lastError = tr("Salió la factura del cliente, no su duplicado: %1").arg(m_lastError);
        return false;
    }
    if (!drawerError.isEmpty()) {
        m_lastError = tr("Salió la factura, pero el cajón no abrió: %1").arg(drawerError);
        return false;
    }
    return true;
}

bool SqlPrintService::printSale(qint64 saleId)
{
    const std::optional<SaleRecord> sale = m_sales->sale(saleId);
    if (!sale) {
        m_lastError = m_sales->lastError();
        return false;
    }
    if (sale->state != QLatin1String(SaleState::Paid)) {
        m_lastError = tr("La venta está anulada: no se imprime.");
        return false;
    }
    const PrinterSettings settings = sale->invoice.issued() ? invoicePrinterSettings() : printerSettings();
    if (!send(settings, saleReceipt(*sale), false))
        return false;
    markPrinted(*sale);
    return true;
}

bool SqlPrintService::saveSalePdf(qint64 saleId, const QString &fileName)
{
    const std::optional<SaleRecord> sale = m_sales->sale(saleId);
    if (!sale) {
        m_lastError = m_sales->lastError();
        return false;
    }
    if (sale->state != QLatin1String(SaleState::Paid)) {
        m_lastError = tr("La venta está anulada: no se imprime.");
        return false;
    }
    QPrinter printer(QPrinter::HighResolution);
    printer.setOutputFormat(QPrinter::PdfFormat);
    printer.setOutputFileName(fileName);
    QTextDocument document;
    document.setHtml(receiptHtml(saleReceipt(*sale)));
    document.print(&printer);
    if (printer.printerState() == QPrinter::Error || !QFile::exists(fileName)) {
        m_lastError = tr("No se pudo guardar el archivo.");
        return false;
    }
    markPrinted(*sale);
    return true;
}

bool SqlPrintService::finishReturn(const ReturnRecord &record)
{
    const PrinterSettings settings = printerSettings();
    if (settings.kind == PrinterKind::None)
        return true;
    const bool drawer = record.method == QLatin1String(PaymentMethod::Cash) && settings.openDrawerOnCash
                        && settings.kind == PrinterKind::Thermal;
    return send(settings, returnReceipt(record), drawer);
}

bool SqlPrintService::printReceipt(const Receipt &receipt)
{
    return send(printerSettings(), receipt, false);
}

bool SqlPrintService::printTest(const PrinterSettings &settings)
{
    Receipt r;
    r.center(tr("Prueba de impresión"), ReceiptLine::Title);
    r.rule();
    r.add(tr("Impresora"), settings.name);
    r.add(tr("Ancho"), tr("%1 columnas").arg(settings.columns));
    r.add(tr("Acentos"), QStringLiteral("áéíóú ñ Ñ ü ¿?"));
    r.rule();
    r.add(tr("TOTAL Gs."), AguaraMoney::format(123456), ReceiptLine::Total);
    return send(settings, r, false);
}

bool SqlPrintService::openDrawer()
{
    const PrinterSettings settings = printerSettings();
    if (settings.kind != PrinterKind::Thermal) {
        m_lastError = tr("El cajón se abre desde una impresora térmica: configúrela en Preferencias > Impresoras.");
        return false;
    }
    if (!sendThermal(settings, EscPos::drawerPulse()))
        return false;
    if (m_users)
        m_users->audit(QStringLiteral("caja.abrir_cajon"), QStringLiteral("caja"), m_cash->currentRegister().name);
    return true;
}

// --- the Windows queue -------------------------------------------------------

bool SqlPrintService::sendToWindowsQueue(const QString &printer, const QByteArray &data, QString *error)
{
#ifdef Q_OS_WIN
    const auto failed = [&](const char *step) {
        qCWarning(lcApp) << "Printing to" << printer << "failed at" << step << ": Windows error" << GetLastError();
        *error = tr("No se pudo imprimir en %1. Revise que esté encendida y conectada.").arg(printer);
        return false;
    };

    std::wstring name = printer.toStdWString();
    HANDLE handle = nullptr;
    if (!OpenPrinterW(&name[0], &handle, nullptr))
        return failed("OpenPrinter");

    // Windows queues the job for a printer that is off, and it would all come
    // out later: an old ticket, and the drawer opening by itself.
    DWORD needed = 0;
    GetPrinterW(handle, 2, nullptr, 0, &needed);
    QByteArray info(int(needed), Qt::Uninitialized);
    if (needed && GetPrinterW(handle, 2, reinterpret_cast<LPBYTE>(info.data()), needed, &needed)) {
        const auto details = reinterpret_cast<const PRINTER_INFO_2W *>(info.constData());
        if ((details->Attributes & PRINTER_ATTRIBUTE_WORK_OFFLINE) || (details->Status & PRINTER_STATUS_OFFLINE)) {
            ClosePrinter(handle);
            *error = tr("La impresora %1 figura fuera de línea.").arg(printer);
            return false;
        }
    }

    wchar_t documentName[] = L"Ticket AguaraPOS";
    wchar_t dataType[] = L"RAW";
    DOC_INFO_1W document = { documentName, nullptr, dataType };
    if (!StartDocPrinterW(handle, 1, reinterpret_cast<LPBYTE>(&document))) {
        const bool ok = failed("StartDocPrinter");
        ClosePrinter(handle);
        return ok;
    }
    bool ok = StartPagePrinter(handle);
    DWORD written = 0;
    ok = ok && WritePrinter(handle, const_cast<char *>(data.constData()), DWORD(data.size()), &written)
         && written == DWORD(data.size());
    if (!ok)
        failed("WritePrinter");
    EndPagePrinter(handle);
    EndDocPrinter(handle);
    ClosePrinter(handle);
    return ok;
#else
    Q_UNUSED(printer)
    Q_UNUSED(data)
    *error = tr("Imprimir en una térmica solo funciona en Windows.");
    return false;
#endif
}
