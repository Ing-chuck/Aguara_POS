#include "accountledger.h"
#include "connectionmonitor.h"

#include <userservice.h>

#include <QCoreApplication>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QVariant>

namespace {

QVariant link(qint64 id)
{
    return id > 0 ? QVariant(id) : QVariant(QVariant::LongLong);
}

/// A null QString binds as NULL: the column wants text.
QString text(const QString &note)
{
    const QString trimmed = note.trimmed();
    return trimmed.isNull() ? QStringLiteral("") : trimmed;
}

} // namespace

bool AccountLedger::run(QSqlQuery &query)
{
    if (m_monitor->exec(query, true))
        return true;
    *m_error = m_monitor->lastError();
    return false;
}

QString AccountLedger::userName() const
{
    const auto user = m_users ? m_users->currentUser() : std::nullopt;
    return user ? user->username : QString();
}

bool AccountLedger::add(const char *table, qint64 id, Money amount, Money *balance)
{
    const QSqlDatabase db = QSqlDatabase::database(m_connectionName, false);
    QSqlQuery update(db);
    update.prepare(QStringLiteral("UPDATE %1 SET saldo = saldo + ? WHERE id = ?").arg(QLatin1String(table)));
    update.addBindValue(amount);
    update.addBindValue(id);
    if (!run(update))
        return false;
    if (update.numRowsAffected() != 1) {
        *m_error = QCoreApplication::translate("AccountLedger", "La cuenta no existe.");
        return false;
    }
    QSqlQuery read(db);
    read.prepare(QStringLiteral("SELECT saldo FROM %1 WHERE id = ?").arg(QLatin1String(table)));
    read.addBindValue(id);
    if (!run(read) || !read.next())
        return false;
    *balance = read.value(0).toLongLong();
    return true;
}

bool AccountLedger::provider(qint64 accountId, const char *type, Money amount, Money paid, const QString &note,
                             const Links &links)
{
    Money balance = 0;
    if (!add("proveedor_cuentas", accountId, amount, &balance))
        return false;
    QSqlQuery q(QSqlDatabase::database(m_connectionName, false));
    q.prepare(QStringLiteral(
        "INSERT INTO proveedor_movimientos (cuenta_id, tipo, monto, saldo, pagado, venta_id, caja_movimiento_id,"
        " usuario, nota) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?)"));
    q.addBindValue(accountId);
    q.addBindValue(QString::fromLatin1(type));
    q.addBindValue(amount);
    q.addBindValue(balance);
    q.addBindValue(paid);
    q.addBindValue(link(links.saleId));
    q.addBindValue(link(links.cashMovementId));
    q.addBindValue(userName());
    q.addBindValue(text(note));
    return run(q);
}

bool AccountLedger::customer(qint64 customerId, const char *type, Money amount, const QString &note,
                             const Links &links)
{
    Money balance = 0;
    if (!add("clientes", customerId, amount, &balance))
        return false;
    QSqlQuery q(QSqlDatabase::database(m_connectionName, false));
    q.prepare(QStringLiteral(
        "INSERT INTO cliente_movimientos (cliente_id, tipo, monto, saldo, venta_id, devolucion_id, caja_movimiento_id,"
        " usuario, nota) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?)"));
    q.addBindValue(customerId);
    q.addBindValue(QString::fromLatin1(type));
    q.addBindValue(amount);
    q.addBindValue(balance);
    q.addBindValue(link(links.saleId));
    q.addBindValue(link(links.returnId));
    q.addBindValue(link(links.cashMovementId));
    q.addBindValue(userName());
    q.addBindValue(text(note));
    return run(q);
}
