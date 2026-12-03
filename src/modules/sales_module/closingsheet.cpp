#include "closingsheet.h"

#include <salesservice.h>

#include <QCoreApplication>
#include <QLocale>
#include <QPrinter>
#include <QTextDocument>

namespace {

QString tr(const char *text)
{
    return QCoreApplication::translate("ClosingSheet", text);
}

QString row(const QString &label, const QString &value, bool strong = false)
{
    const QString open = strong ? QStringLiteral("<b>") : QString();
    const QString close = strong ? QStringLiteral("</b>") : QString();
    return QStringLiteral("<tr><td>%1%2%3</td><td align=\"right\">%1%4%3</td></tr>")
        .arg(open, label.toHtmlEscaped(), close, value.toHtmlEscaped());
}

QString money(Money amount)
{
    return AguaraMoney::formatWithSymbol(amount);
}

QString section(const QString &title, const QString &rows)
{
    return QStringLiteral("<h3>%1</h3><table width=\"100%\" cellspacing=\"0\" cellpadding=\"3\">%2</table>")
        .arg(title.toHtmlEscaped(), rows);
}

QString countRows(const CashCount &count)
{
    QString rows;
    for (const DenominationCount &d : count) {
        rows += row(QStringLiteral("%1 x %2").arg(d.count).arg(AguaraMoney::format(d.denomination)),
                    money(d.denomination * d.count));
    }
    return rows;
}

/// What the movement did to the drawer; one not in cash shows as it was.
Money shown(const CashMovement &m)
{
    return AguaraCash::isIncoming(m.type) ? m.amount : -m.amount;
}

QString number(qint64 value)
{
    return QLocale(QLocale::Spanish, QLocale::Paraguay).toString(value);
}

} // namespace

QString ClosingSheet::html(const CashSessionReport &r)
{
    const CashSession &s = r.session;
    const QString dateTime = QStringLiteral("dd/MM/yyyy HH:mm");

    QString body = QStringLiteral("<h2>%1 - %2</h2>").arg(tr("Planilla de cierre"), s.registerName.toHtmlEscaped());
    body += section(tr("Sesión"),
        row(tr("Apertura"), s.opened.toString(dateTime) + QStringLiteral(" - ") + s.openedBy)
        + row(tr("Cierre"), s.closed.toString(dateTime) + QStringLiteral(" - ") + s.closedBy));

    body += section(tr("Ventas"),
        row(tr("Ventas cobradas"), QString::number(r.salesCount))
        + row(tr("Descuentos"), money(r.discounts))
        + row(tr("Redondeo"), money(r.rounding))
        + row(tr("Anuladas (%1)").replace(QLatin1String("%1"), QString::number(r.voidedCount)), money(r.voidedTotal))
        + row(tr("Total vendido"), money(r.salesTotal), true));

    body += section(tr("IVA"),
        row(tr("Gravado 10 %"), money(r.taxed10)) + row(tr("IVA 10 %"), money(r.vat10))
        + row(tr("Gravado 5 %"), money(r.taxed5)) + row(tr("IVA 5 %"), money(r.vat5))
        + row(tr("Exento"), money(r.exempt)));

    if (!r.services.isEmpty()) {
        QString services;
        Money net = 0;
        for (const ServiceTotal &t : r.services) {
            services += row(tr("%1 (%2): cargos %3, comisión Gs. %4").replace(QLatin1String("%1"), t.name)
                                .replace(QLatin1String("%2"), QString::number(t.count))
                                .replace(QLatin1String("%3"), money(t.fees))
                                .replace(QLatin1String("%4"), AguaraMoney::formatMilli(t.commission)),
                            money(t.collected - t.paidOut));
            net += t.collected - t.paidOut;
        }
        services += row(tr("Cobrado menos pagado, de terceros"), money(net), true);
        body += section(tr("Servicios"), services);
    }

    QString payments;
    for (const PaymentTotal &p : r.payments)
        payments += row(AguaraSale::methodName(p.method), money(p.amount));
    body += section(tr("Por medio de pago"), payments.isEmpty() ? row(tr("Sin ventas"), QString()) : payments);

    if (!r.vouchers.isEmpty()) {
        QString vouchers;
        for (const PaymentVoucher &v : r.vouchers) {
            vouchers += row(QStringLiteral("%1 - %2 - %3").arg(AguaraSale::methodName(v.method), v.reference, v.saleNumber),
                            money(v.amount));
        }
        body += section(tr("Comprobantes por conciliar"), vouchers);
    }

    if (!r.returns.isEmpty()) {
        QString returns;
        for (const SessionReturn &d : r.returns) {
            returns += row(QStringLiteral("%1 de la venta %2 - %3 %4 - %5 (autorizó %6)")
                               .arg(d.number, d.saleNumber, AguaraSale::methodName(d.method), d.reference, d.reason, d.authorizedBy),
                           money(-d.amount));
        }
        body += section(tr("Devoluciones"), returns);
    }

    if (!r.movements.isEmpty()) {
        QString movements;
        for (const CashMovement &m : r.movements) {
            movements += row(QStringLiteral("%1 %2 - %3 (%4)").arg(m.when.toString(QStringLiteral("HH:mm")),
                                                                   m.describe(), m.reason, m.user),
                             money(shown(m)));
        }
        body += section(tr("Movimientos de caja"), movements);
    }

    if (!r.balanceChecks.isEmpty()) {
        QString checks;
        for (const BalanceCheck &c : r.balanceChecks) {
            checks += row(tr("%1: informado %2, sistema %3").replace(QLatin1String("%1"), c.account)
                              .replace(QLatin1String("%2"), money(c.reported)).replace(QLatin1String("%3"), money(c.system)),
                          money(c.difference()), c.difference() != 0);
        }
        body += section(tr("Saldos de las líneas"), checks);
    }
    if (!r.meterChecks.isEmpty()) {
        QString meters;
        for (const MeterCheck &c : r.meterChecks) {
            meters += row(tr("%1: contador %2, hechas %3, vendidas %4, propias %5").replace(QLatin1String("%1"), c.meter)
                              .replace(QLatin1String("%2"), number(c.end)).replace(QLatin1String("%3"), number(c.made()))
                              .replace(QLatin1String("%4"), number(c.sold)).replace(QLatin1String("%5"), number(c.own)),
                          number(c.difference()), c.difference() != 0);
        }
        body += section(tr("Contadores (diferencia en copias)"), meters);
    }

    body += section(tr("Arqueo"),
        row(tr("Fondo inicial"), money(s.openingFloat))
        + row(tr("Ventas en efectivo y otros ingresos"),
              money(r.expectedCash - s.openingFloat + r.cashOut + r.cashRefunds + r.withdrawals))
        + (r.withdrawals != 0 ? row(tr("Extracciones con tarjeta"), money(-r.withdrawals)) : QString())
        + row(tr("Devoluciones en efectivo"), money(-r.cashRefunds))
        + row(tr("Egresos, retiros, transferencias y pagos"), money(-r.cashOut))
        + row(tr("Esperado"), money(r.expectedCash), true)
        + row(tr("Contado"), money(s.counted), true)
        + row(s.difference < 0 ? tr("Faltante") : tr("Diferencia"), money(s.difference), true));
    if (s.difference != 0) {
        body += section(tr("Diferencia autorizada"),
            row(tr("Motivo"), s.differenceReason) + row(tr("Autorizó"), s.authorizedBy));
    }

    body += section(tr("Conteo de cierre"), countRows(r.closingCount));
    return QStringLiteral("<html><body style=\"font-size: 10pt;\">%1</body></html>").arg(body);
}

Receipt ClosingSheet::receipt(const CashSessionReport &r)
{
    const CashSession &s = r.session;
    const QString dateTime = QStringLiteral("dd/MM/yyyy HH:mm");
    Receipt out;
    out.center(tr("Planilla de cierre"), ReceiptLine::Title);
    out.center(s.registerName, ReceiptLine::Strong);
    out.rule();
    out.add(tr("Apertura"), s.opened.toString(dateTime));
    out.add(QString(), s.openedBy);
    out.add(tr("Cierre"), s.closed.toString(dateTime));
    out.add(QString(), s.closedBy);
    out.rule();

    out.add(tr("Ventas cobradas"), QString::number(r.salesCount));
    out.add(tr("Descuentos"), money(r.discounts));
    out.add(tr("Redondeo"), money(r.rounding));
    out.add(tr("Anuladas (%1)").replace(QLatin1String("%1"), QString::number(r.voidedCount)), money(r.voidedTotal));
    out.add(tr("Total vendido"), money(r.salesTotal), ReceiptLine::Strong);
    out.rule();

    out.add(tr("Gravado 10 %"), money(r.taxed10));
    out.add(tr("IVA 10 %"), money(r.vat10));
    out.add(tr("Gravado 5 %"), money(r.taxed5));
    out.add(tr("IVA 5 %"), money(r.vat5));
    out.add(tr("Exento"), money(r.exempt));
    out.rule();

    if (!r.services.isEmpty()) {
        out.add(tr("Servicios"), QString(), ReceiptLine::Strong);
        Money net = 0;
        for (const ServiceTotal &t : r.services) {
            out.add(QStringLiteral("%1 (%2)").arg(t.name).arg(t.count), money(t.collected - t.paidOut));
            out.add(tr("  cargos %1, comisión Gs. %2").replace(QLatin1String("%1"), money(t.fees))
                        .replace(QLatin1String("%2"), AguaraMoney::formatMilli(t.commission)));
            net += t.collected - t.paidOut;
        }
        out.add(tr("De terceros"), money(net), ReceiptLine::Strong);
        out.rule();
    }

    out.add(tr("Por medio de pago"), QString(), ReceiptLine::Strong);
    for (const PaymentTotal &p : r.payments)
        out.add(AguaraSale::methodName(p.method), money(p.amount));
    if (!r.vouchers.isEmpty()) {
        out.rule();
        out.add(tr("Comprobantes por conciliar"), QString(), ReceiptLine::Strong);
        for (const PaymentVoucher &v : r.vouchers)
            out.add(QStringLiteral("%1 %2 %3").arg(AguaraSale::methodName(v.method), v.reference, v.saleNumber), money(v.amount));
    }
    if (!r.returns.isEmpty()) {
        out.rule();
        out.add(tr("Devoluciones"), QString(), ReceiptLine::Strong);
        for (const SessionReturn &d : r.returns) {
            out.add(QStringLiteral("%1 %2 %3").arg(d.number, AguaraSale::methodName(d.method), d.reference), money(-d.amount));
            out.add(QStringLiteral("  %1 (%2)").arg(d.reason, d.authorizedBy));
        }
    }
    if (!r.movements.isEmpty()) {
        out.rule();
        out.add(tr("Movimientos de caja"), QString(), ReceiptLine::Strong);
        for (const CashMovement &m : r.movements) {
            out.add(QStringLiteral("%1 %2 - %3 (%4)").arg(m.when.toString(QStringLiteral("HH:mm")), m.describe(), m.reason, m.user),
                    money(shown(m)));
        }
    }
    if (!r.balanceChecks.isEmpty()) {
        out.rule();
        out.add(tr("Saldos de las líneas"), QString(), ReceiptLine::Strong);
        for (const BalanceCheck &c : r.balanceChecks) {
            out.add(c.account, money(c.reported));
            out.add(tr("  sistema %1, diferencia").replace(QLatin1String("%1"), money(c.system)), money(c.difference()),
                    c.difference() != 0 ? ReceiptLine::Strong : ReceiptLine::Normal);
        }
    }
    if (!r.meterChecks.isEmpty()) {
        out.rule();
        out.add(tr("Contadores"), QString(), ReceiptLine::Strong);
        for (const MeterCheck &c : r.meterChecks) {
            out.add(c.meter, number(c.end));
            out.add(tr("  hechas %1, vendidas %2, propias %3").replace(QLatin1String("%1"), number(c.made()))
                        .replace(QLatin1String("%2"), number(c.sold)).replace(QLatin1String("%3"), number(c.own)));
            out.add(tr("  diferencia en copias"), number(c.difference()),
                    c.difference() != 0 ? ReceiptLine::Strong : ReceiptLine::Normal);
        }
    }
    out.rule();

    out.add(tr("Fondo inicial"), money(s.openingFloat));
    out.add(tr("Ventas en efectivo y otros ingresos"),
            money(r.expectedCash - s.openingFloat + r.cashOut + r.cashRefunds + r.withdrawals));
    if (r.withdrawals != 0)
        out.add(tr("Extracciones con tarjeta"), money(-r.withdrawals));
    out.add(tr("Devoluciones en efectivo"), money(-r.cashRefunds));
    out.add(tr("Egresos, retiros, transferencias y pagos"), money(-r.cashOut));
    out.add(tr("Esperado"), money(r.expectedCash), ReceiptLine::Strong);
    out.add(tr("Contado"), money(s.counted), ReceiptLine::Strong);
    out.add(s.difference < 0 ? tr("Faltante") : tr("Diferencia"), money(s.difference), ReceiptLine::Strong);
    if (s.difference != 0) {
        out.add(tr("Motivo: %1").replace(QLatin1String("%1"), s.differenceReason));
        out.add(tr("Autorizó: %1").replace(QLatin1String("%1"), s.authorizedBy));
    }
    return out;
}

void ClosingSheet::print(QPrinter *printer, const CashSessionReport &report)
{
    QTextDocument document;
    document.setHtml(html(report));
    document.print(printer);
}
