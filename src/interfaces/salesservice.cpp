#include "salesservice.h"

#include <QCoreApplication>

namespace AguaraSale {

Money lineGross(const SaleLine &line)
{
    if (line.isService())
        return line.service.signedAmount() + line.service.fee;
    return line.fixedAmount > 0 ? line.fixedAmount : AguaraQuantity::lineTotal(line.unitPrice, line.quantity);
}

Money linePromoted(const SaleLine &line)
{
    return lineGross(line) - line.promotionDiscount;
}

SaleTotals totals(const SaleDraft &draft)
{
    SaleTotals t;
    Money afterLineDiscounts = 0;
    for (const SaleLine &line : draft.lines) {
        SaleItem item;
        item.code = line.code;
        item.description = line.description;
        item.unit = line.unit;
        item.decimals = line.decimals;
        item.quantity = line.quantity;
        item.unitPrice = line.unitPrice;
        item.vatRate = line.vatRate;
        item.gross = lineGross(line);
        item.discount = line.discount + line.promotionDiscount;
        item.net = item.gross - item.discount;
        item.promotionId = line.promotionId;
        item.promotionName = line.promotionName;
        item.promotionDiscount = line.promotionDiscount;
        item.service = line.service;
        if (item.isService()) {          // nothing discounts others' money
            item.discount = 0;
            item.promotionDiscount = 0;
            item.net = item.gross;
        } else {
            afterLineDiscounts += item.net;
        }
        t.items << item;
    }

    // Each line carries its share of the sale's discount, so that IVA is on
    // what was really charged. The running share keeps the sum exact.
    const Money saleDiscount = qBound(Money(0), draft.totalDiscount, afterLineDiscounts);
    Money runningBase = 0;
    Money shared = 0;
    for (SaleItem &item : t.items) {
        if (afterLineDiscounts <= 0)
            break;
        if (item.isService())
            continue;
        const Money base = item.net;
        runningBase += base;
        const Money reached = (saleDiscount * runningBase + afterLineDiscounts / 2) / afterLineDiscounts;
        const Money share = reached - shared;
        shared = reached;
        item.discount += share;
        item.net -= share;
    }

    for (SaleItem &item : t.items) {
        // a service: the store's part is its fee, the rest is someone else's
        const Money taxable = item.isService() ? item.service.fee : item.net;
        if (item.isService()) {
            item.vatRate = item.service.feeVatRate;
            t.services += item.service.signedAmount();
            t.commission += item.service.commission;
            if (item.service.withdrawal)
                t.withdrawals += item.service.amount;
        }
        item.vat = AguaraMoney::vatIncluded(taxable, item.vatRate);
        t.gross += item.gross;
        t.discount += item.discount;
        t.net += item.net;
        if (item.vatRate == 10) {
            t.taxed10 += taxable;
            t.vat10 += item.vat;
        } else if (item.vatRate == 5) {
            t.taxed5 += taxable;
            t.vat5 += item.vat;
        } else {
            t.exempt += taxable;
        }
    }

    t.total = t.net;
    return t;
}

bool isElectronic(const QString &method)
{
    return !method.isEmpty() && method != QLatin1String(PaymentMethod::Cash);
}

QString formatCreditNote(qint64 id)
{
    return QStringLiteral("NC-%1").arg(id, 6, 10, QLatin1Char('0'));
}

qint64 creditNoteId(const QString &number)
{
    QString digits;
    for (const QChar c : number) {
        if (c.isDigit())
            digits += c;
    }
    return digits.toLongLong();
}

QString methodName(const QString &method)
{
    if (method == QLatin1String(PaymentMethod::Cash))
        return QCoreApplication::translate("AguaraSale", "Efectivo");
    if (method == QLatin1String(PaymentMethod::Debit))
        return QCoreApplication::translate("AguaraSale", "Tarjeta de débito");
    if (method == QLatin1String(PaymentMethod::Credit))
        return QCoreApplication::translate("AguaraSale", "Tarjeta de crédito");
    if (method == QLatin1String(PaymentMethod::Transfer))
        return QCoreApplication::translate("AguaraSale", "Transferencia");
    if (method == QLatin1String(PaymentMethod::Qr))
        return QCoreApplication::translate("AguaraSale", "QR");
    if (method == QLatin1String(PaymentMethod::CreditNote))
        return QCoreApplication::translate("AguaraSale", "Nota de crédito");
    if (method == QLatin1String(PaymentMethod::Account))
        return QCoreApplication::translate("AguaraSale", "Cuenta corriente");
    return method;                      // one added by the store: its code is its name
}

QString normalizeReference(const QString &reference)
{
    return reference.trimmed().toUpper();
}

QString formatNumber(qint64 registerId, qint64 number)
{
    return QStringLiteral("%1-%2").arg(registerId, 3, 10, QLatin1Char('0')).arg(number, 6, 10, QLatin1Char('0'));
}

} // namespace AguaraSale
