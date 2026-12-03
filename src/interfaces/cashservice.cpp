#include "cashservice.h"
#include "salesservice.h"

#include <QCoreApplication>

namespace {

QString tr(const char *text)
{
    return QCoreApplication::translate("AguaraCash", text);
}

} // namespace

namespace AguaraCash {

QString movementName(const QString &type)
{
    if (type == QLatin1String(CashMovementType::In))
        return tr("Ingreso");
    if (type == QLatin1String(CashMovementType::Out))
        return tr("Egreso");
    if (type == QLatin1String(CashMovementType::Withdrawal))
        return tr("Retiro");
    if (type == QLatin1String(CashMovementType::TransferOut))
        return tr("Transferencia enviada");
    if (type == QLatin1String(CashMovementType::TransferIn))
        return tr("Transferencia recibida");
    if (type == QLatin1String(CashMovementType::AccountPayment))
        return tr("Cobro de cuenta");
    if (type == QLatin1String(CashMovementType::ProviderPayment))
        return tr("Pago a proveedor");
    return type;
}

QString ownerCategory()
{
    return tr("Retiro del dueño");
}

} // namespace AguaraCash

QString CashMovement::describe() const
{
    QString text = AguaraCash::movementName(type);
    if (type == QLatin1String(CashMovementType::Out) && !category.isEmpty())
        text += QStringLiteral(" (%1)").arg(category);
    else if (type == QLatin1String(CashMovementType::TransferOut))
        text = tr("Transferencia a %1").arg(counterpart);
    else if (type == QLatin1String(CashMovementType::TransferIn))
        text = tr("Transferencia de %1").arg(counterpart);
    else if (type == QLatin1String(CashMovementType::AccountPayment))
        text += QStringLiteral(": %1").arg(customerName);
    else if (type == QLatin1String(CashMovementType::ProviderPayment))
        text += QStringLiteral(": %1").arg(accountName);
    if (!inCash())
        text += QStringLiteral(" - %1 %2").arg(AguaraSale::methodName(method), reference).trimmed();
    return text;
}
