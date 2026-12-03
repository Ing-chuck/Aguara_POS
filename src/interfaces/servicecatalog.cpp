#include "servicecatalog.h"

#include <QCoreApplication>
#include <QRegularExpression>
#include <QStringList>

namespace AguaraService {

namespace {

QString tr(const char *text)
{
    return QCoreApplication::translate("AguaraService", text);
}

bool digitsOnly(const QString &value)
{
    if (value.isEmpty())
        return false;
    for (const QChar c : value) {
        if (c < QLatin1Char('0') || c > QLatin1Char('9'))
            return false;
    }
    return true;
}

/// A fixed part and a percent, as the form and the list show them.
QString describe(Money fixed, int rate, const QString &none)
{
    QStringList parts;
    if (fixed != 0)
        parts << AguaraMoney::formatWithSymbol(fixed);
    if (rate != 0)
        parts << formatRate(rate);
    return parts.isEmpty() ? none : parts.join(QStringLiteral(" + "));
}

} // namespace

Money fee(const ServiceInfo &service, Money amount)
{
    return service.feeFixed + (amount * service.feeRate + FullRate / 2) / FullRate;
}

MilliMoney commission(const ServiceInfo &service, Money amount)
{
    // amount * rate / FullRate guaraníes, in thousandths: amount * rate / 100
    return service.commissionFixed * 1000 + (amount * service.commissionRate + 50) / 100;
}

QString formatRate(int rate)
{
    QString text = QString::number(rate / 1000);
    const int fraction = rate % 1000;
    if (fraction != 0) {
        QString digits = QStringLiteral("%1").arg(fraction, 3, 10, QLatin1Char('0'));
        while (digits.endsWith(QLatin1Char('0')))
            digits.chop(1);
        text += QLatin1Char(',') + digits;
    }
    return text + QStringLiteral(" %");
}

bool parseRate(const QString &text, int *rate)
{
    QString s = text.trimmed();
    if (s.endsWith(QLatin1Char('%')))
        s.chop(1);
    s = s.trimmed();
    static const QRegularExpression re(QStringLiteral("^(\\d{1,3})(?:[.,](\\d{1,3}))?$"));
    const QRegularExpressionMatch m = re.match(s);
    if (!m.hasMatch())
        return false;
    const QString fraction = (m.captured(2) + QStringLiteral("000")).left(3);
    const int value = m.captured(1).toInt() * 1000 + fraction.toInt();
    if (value > FullRate)
        return false;
    *rate = value;
    return true;
}

QString describeFee(const ServiceInfo &service)
{
    return describe(service.feeFixed, service.feeRate, tr("Sin cargo"));
}

QString describeCommission(const ServiceInfo &service)
{
    return describe(service.commissionFixed, service.commissionRate, tr("Sin comisión"));
}

QString normalize(const ServiceField &field, const QString &value)
{
    QString s = value.trimmed();
    const QString type = field.type;
    if (type == QLatin1String(ServiceFieldType::Phone) || type == QLatin1String(ServiceFieldType::Number)) {
        s.remove(QRegularExpression(QStringLiteral("[\\s.\\-/()]")));
        if (type == QLatin1String(ServiceFieldType::Phone)) {
            if (s.startsWith(QLatin1Char('+')))
                s.remove(0, 1);
            if (s.startsWith(QLatin1String("595")) && s.length() == 12)
                s = QLatin1Char('0') + s.mid(3);        // +595 981 ... is 0981 ...
        }
        return s;
    }
    if (type == QLatin1String(ServiceFieldType::Document)) {
        s.remove(QRegularExpression(QStringLiteral("[\\s.]")));
        return s.toUpper();
    }
    return s.simplified();
}

QString checkField(const ServiceField &field, const QString &value)
{
    if (value.isEmpty())
        return field.required ? tr("Falta %1.").arg(field.name) : QString();
    const QString type = field.type;
    if (type == QLatin1String(ServiceFieldType::Number) && !digitsOnly(value))
        return tr("%1 lleva solo números.").arg(field.name);
    if (type == QLatin1String(ServiceFieldType::Phone)
        && (!digitsOnly(value) || value.length() != 10 || !value.startsWith(QLatin1String("09"))))
        return tr("%1 no es un celular: son 10 números, como 0981 123456.").arg(field.name);
    if (type == QLatin1String(ServiceFieldType::Document)) {
        static const QRegularExpression document(QStringLiteral("^\\d{3,10}(-\\d)?$"));
        if (!document.match(value).hasMatch())
            return tr("%1 no es una cédula ni un RUC.").arg(field.name);
    }
    if (field.minLength > 0 && value.length() < field.minLength)
        return tr("%1 lleva al menos %2 caracteres.").arg(field.name).arg(field.minLength);
    if (field.maxLength > 0 && value.length() > field.maxLength)
        return tr("%1 lleva como máximo %2 caracteres.").arg(field.name).arg(field.maxLength);
    return QString();
}

QString checkAmount(const ServiceInfo &service, Money amount)
{
    if (amount <= 0)
        return tr("Escriba el monto.");
    if (service.minAmount > 0 && amount < service.minAmount)
        return tr("El monto mínimo es %1.").arg(AguaraMoney::formatWithSymbol(service.minAmount));
    if (service.maxAmount > 0 && amount > service.maxAmount)
        return tr("El monto máximo es %1.").arg(AguaraMoney::formatWithSymbol(service.maxAmount));
    return QString();
}

QString lineDescription(const ServiceCharge &charge)
{
    for (const ServiceDatum &datum : charge.data) {
        if (!datum.value.isEmpty())
            return QStringLiteral("%1 %2").arg(charge.name, datum.value);
    }
    return charge.name;
}

QString dataText(const QList<ServiceDatum> &data)
{
    QStringList parts;
    for (const ServiceDatum &datum : data) {
        if (!datum.value.isEmpty())
            parts << QStringLiteral("%1: %2").arg(datum.name, datum.value);
    }
    return parts.join(QStringLiteral(", "));
}

ServiceCharge charge(const ServiceInfo &service, Money amount, Money fee, const QList<ServiceDatum> &data)
{
    ServiceCharge c;
    c.serviceId = service.id;
    c.name = service.name;
    c.category = service.category;
    c.payout = service.payout && !service.withdrawal;
    c.withdrawal = service.withdrawal;
    c.accountId = service.withdrawal ? 0 : service.accountId;
    c.amount = amount;
    c.fee = fee;
    c.feeVatRate = service.feeVatRate;
    c.commission = commission(service, amount);
    c.data = data;
    return c;
}

} // namespace AguaraService
