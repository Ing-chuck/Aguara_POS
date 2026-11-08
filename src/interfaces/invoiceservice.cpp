#include "invoiceservice.h"
#include "customerservice.h"

#include <QCoreApplication>
#include <QRegularExpression>

namespace AguaraInvoice {

namespace {
QString tr(const char *text)
{
    return QCoreApplication::translate("AguaraInvoice", text);
}
}

QString formatNumber(const QString &establishment, const QString &point, qint64 number)
{
    return QStringLiteral("%1-%2-%3").arg(establishment, point).arg(number, 7, 10, QLatin1Char('0'));
}

QString formatNumber(const InvoiceNumber &invoice)
{
    return formatNumber(invoice.establishment, invoice.point, invoice.number);
}

bool validTimbradoNumber(const QString &number)
{
    static const QRegularExpression shape(QStringLiteral("^[0-9]{8}$"));
    return shape.match(number).hasMatch();
}

bool validCode(const QString &code)
{
    static const QRegularExpression shape(QStringLiteral("^[0-9]{3}$"));
    return shape.match(code).hasMatch() && code != QLatin1String("000");
}

QString check(const Timbrado &t)
{
    if (!validTimbradoNumber(t.number))
        return tr("El timbrado tiene 8 dígitos.");
    if (!validCode(t.establishment))
        return tr("El establecimiento tiene 3 dígitos, por ejemplo 001.");
    if (!validCode(t.point))
        return tr("El punto de expedición tiene 3 dígitos, por ejemplo 001.");
    if (!t.validFrom.isValid() || !t.validTo.isValid())
        return tr("Falta la vigencia del timbrado.");
    if (t.validTo < t.validFrom)
        return tr("El fin de la vigencia es anterior al inicio.");
    if (t.first < 1 || t.first > 9999999)
        return tr("La numeración empieza entre 1 y 9.999.999.");
    if (t.last < t.first || t.last > 9999999)
        return tr("El último número va después del primero y hasta 9.999.999.");
    if (t.registerId == 0)
        return tr("Elija la caja que imprime con este timbrado.");
    return QString();
}

QString warning(const Timbrado &t, const QDate &today)
{
    QStringList parts;
    const qint64 days = today.daysTo(t.validTo);
    if (days <= WarnDays)
        parts << (days == 0 ? tr("El timbrado %1 vence hoy.").arg(t.number)
                            : tr("El timbrado %1 vence el %2.").arg(t.number, t.validTo.toString(QStringLiteral("dd/MM/yyyy"))));
    if (t.left() <= WarnNumbers)
        parts << tr("Quedan %1 facturas del timbrado %2.").arg(t.left()).arg(t.number);
    return parts.join(QLatin1Char(' '));
}

QString anonymousName()
{
    return QStringLiteral("Sin Nombre");
}

QString documentLabel(const QString &document)
{
    return document.contains(QLatin1Char('-')) ? QStringLiteral("RUC") : QStringLiteral("C.I.");
}

QString checkCustomer(const QString &name, const QString &document)
{
    const QString n = name.trimmed();
    const QString d = document.trimmed();
    if (d.isEmpty())
        return n.isEmpty() || n.compare(anonymousName(), Qt::CaseInsensitive) == 0
            ? QString() : tr("Falta el RUC o la cédula del cliente, o la factura sale a nombre de \"Sin Nombre\".");
    if (d.contains(QLatin1Char('-')) ? !AguaraCustomer::validRuc(d) : !AguaraCustomer::validCi(d))
        return d.contains(QLatin1Char('-'))
            ? tr("El RUC no es válido: revise el número y su dígito verificador (80009735-1).")
            : tr("La cédula lleva solo números.");
    if (n.isEmpty())
        return tr("Falta el nombre o la razón social del cliente.");
    return QString();
}

} // namespace AguaraInvoice
