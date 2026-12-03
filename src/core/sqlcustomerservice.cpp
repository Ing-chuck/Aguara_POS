#include "sqlcustomerservice.h"
#include "accountledger.h"
#include "connectionmonitor.h"

#include "errors.h"

#include <formcheck.h>
#include <livesearch.h>
#include <salesservice.h>
#include <userservice.h>

#include <QSqlError>
#include <QSqlQuery>
#include <QVariant>

namespace {

const char *const kColumns = "id, nombre, tipo_documento, documento, direccion, telefono, correo, activo,"
                             " credito, limite_credito, saldo";

Customer read(const QSqlQuery &q)
{
    Customer c;
    c.id = q.value(0).toLongLong();
    c.name = q.value(1).toString();
    c.documentType = q.value(2).toString();
    c.document = q.value(3).toString();
    c.address = q.value(4).toString();
    c.phone = q.value(5).toString();
    c.email = q.value(6).toString();
    c.active = q.value(7).toInt() != 0;
    c.credit = q.value(8).toInt() != 0;
    c.creditLimit = q.value(9).toLongLong();
    c.balance = q.value(10).toLongLong();
    return c;
}

} // namespace

SqlCustomerService::SqlCustomerService(ConnectionMonitor *monitor, QObject *parent)
    : QObject(parent), m_monitor(monitor), m_connectionName(monitor->connectionName())
{
}

QSqlDatabase SqlCustomerService::db() const
{
    return QSqlDatabase::database(m_connectionName, false);
}

bool SqlCustomerService::exec(QSqlQuery &q) const
{
    if (m_monitor->exec(q, m_inTransaction))
        return true;
    m_lastError = m_monitor->lastError();
    return false;
}

void SqlCustomerService::audit(const QString &action, qint64 id, const QString &after)
{
    if (m_users)
        m_users->audit(action, QStringLiteral("cliente"), QString::number(id), QString(), after);
}

QList<Customer> SqlCustomerService::customers(const QString &filter, bool inactive) const
{
    QList<Customer> result;
    // Matched here: SQLite's lower() and LIKE only know plain ASCII, so "gonzalez"
    // wouldn't find "GONZÁLEZ". A shop's customers are thousands at most.
    QString sql = QStringLiteral("SELECT %1 FROM clientes").arg(QLatin1String(kColumns));
    if (!inactive)
        sql += QStringLiteral(" WHERE activo = 1");
    QSqlQuery q(db());
    q.setForwardOnly(true);
    q.prepare(sql + QStringLiteral(" ORDER BY lower(nombre)"));
    if (!exec(q))
        return result;
    while (q.next() && result.size() < 500) {
        const Customer c = read(q);
        if (AguaraSearch::matches(filter, c.name + QLatin1Char(' ') + c.document))
            result << c;
    }
    return result;
}

std::optional<Customer> SqlCustomerService::customer(qint64 id) const
{
    QSqlQuery q(db());
    q.prepare(QStringLiteral("SELECT %1 FROM clientes WHERE id = ?").arg(QLatin1String(kColumns)));
    q.addBindValue(id);
    if (!exec(q))
        return std::nullopt;
    if (!q.next()) {
        m_lastError = tr("El cliente no existe.");
        return std::nullopt;
    }
    return read(q);
}

std::optional<QList<Customer>> SqlCustomerService::allCustomers() const
{
    QSqlQuery q(db());
    q.setForwardOnly(true);
    q.prepare(QStringLiteral("SELECT %1 FROM clientes ORDER BY id").arg(QLatin1String(kColumns)));
    if (!exec(q))
        return std::nullopt;
    QList<Customer> result;
    while (q.next())
        result << read(q);
    return result;
}

qint64 SqlCustomerService::saveCustomer(const Customer &customer)
{
    Customer c = customer;
    c.name = c.name.simplified();
    c.document = c.document.trimmed().toUpper();
    if (c.name.isEmpty()) {
        m_lastError = tr("Escriba el nombre del cliente.");
        return 0;
    }
    if (!c.documentType.isEmpty() && c.document.isEmpty()) {
        m_lastError = tr("Escriba el número de documento, o elija Sin documento.");
        return 0;
    }
    if (c.documentType == QLatin1String(DocumentType::Ruc) && !AguaraCustomer::validRuc(c.document)) {
        m_lastError = tr("El RUC no es válido: revise el número y su dígito verificador (80009735-1).");
        return 0;
    }
    if (c.documentType == QLatin1String(DocumentType::Ci) && !AguaraCustomer::validCi(c.document)) {
        m_lastError = tr("La cédula lleva solo números.");
        return 0;
    }
    if (!AguaraForm::validPhone(c.phone)) {
        m_lastError = tr("El teléfono lleva solo números, por ejemplo 0981 123 456.");
        return 0;
    }
    if (!AguaraForm::validEmail(c.email)) {
        m_lastError = tr("El correo no es válido: debe ser como nombre@dominio.com.");
        return 0;
    }
    if (c.documentType.isEmpty())
        c.document.clear();

    if (!c.document.isEmpty()) {
        QSqlQuery same(db());
        same.prepare(QStringLiteral("SELECT nombre FROM clientes WHERE documento = ? AND id <> ?"));
        same.addBindValue(c.document);
        same.addBindValue(c.id);
        if (!exec(same))
            return 0;
        if (same.next()) {
            m_lastError = tr("Ese documento ya es de %1.").arg(same.value(0).toString());
            return 0;
        }
    }

    QSqlQuery q(db());
    q.prepare(c.id == 0
        ? QStringLiteral("INSERT INTO clientes (nombre, tipo_documento, documento, direccion, telefono, correo)"
                         " VALUES (?, ?, ?, ?, ?, ?)")
        : QStringLiteral("UPDATE clientes SET nombre = ?, tipo_documento = ?, documento = ?, direccion = ?,"
                         " telefono = ?, correo = ? WHERE id = ?"));
    q.addBindValue(c.name);
    q.addBindValue(c.documentType.isNull() ? QStringLiteral("") : c.documentType);
    q.addBindValue(c.document.isEmpty() ? QVariant(QVariant::String) : QVariant(c.document));   // many without one
    q.addBindValue(c.address.trimmed());
    q.addBindValue(c.phone.trimmed());
    q.addBindValue(c.email.trimmed());
    if (c.id != 0)
        q.addBindValue(c.id);
    if (!exec(q))
        return 0;
    const qint64 id = c.id != 0 ? c.id : q.lastInsertId().toLongLong();
    audit(c.id != 0 ? QStringLiteral("cliente.modificar") : QStringLiteral("cliente.crear"), id, c.name);
    return id;
}

bool SqlCustomerService::setCustomerActive(qint64 id, bool active)
{
    QSqlQuery q(db());
    q.prepare(QStringLiteral("UPDATE clientes SET activo = ? WHERE id = ?"));
    q.addBindValue(active ? 1 : 0);
    q.addBindValue(id);
    if (!exec(q))
        return false;
    audit(active ? QStringLiteral("cliente.reactivar") : QStringLiteral("cliente.baja"), id, QString());
    return true;
}

bool SqlCustomerService::importCustomers(const QList<Customer> &customers, int *saved)
{
    if (saved)
        *saved = 0;
    if (m_monitor->connectionBroken())
        m_monitor->reconnect();
    if (!db().transaction()) {
        m_lastError = AguaraErrors::logAndExplain(db().lastError(), QStringLiteral("BEGIN"));
        return false;
    }
    m_inTransaction = true;
    for (const Customer &c : customers) {
        if (saveCustomer(c) == 0) {
            m_lastError = tr("Cliente %1: %2").arg(c.name, m_lastError);
            m_inTransaction = false;
            db().rollback();
            return false;
        }
    }
    m_inTransaction = false;
    QSqlDatabase database = db();
    if (!database.commit()) {
        m_lastError = AguaraErrors::logAndExplain(database.lastError(), QStringLiteral("COMMIT"));
        database.rollback();
        return false;
    }
    if (saved)
        *saved = customers.size();
    audit(QStringLiteral("cliente.importar"), 0, tr("%1 clientes").arg(customers.size()));
    emit changed();
    return true;
}

bool SqlCustomerService::setCredit(qint64 id, bool credit, Money limit)
{
    if (credit && limit <= 0) {
        m_lastError = tr("Indique el límite de crédito: hasta cuánto puede deber.");
        return false;
    }
    const std::optional<Customer> c = customer(id);
    if (!c)
        return false;
    QSqlQuery q(db());
    q.prepare(QStringLiteral("UPDATE clientes SET credito = ?, limite_credito = ? WHERE id = ?"));
    q.addBindValue(credit ? 1 : 0);
    q.addBindValue(credit ? limit : 0);
    q.addBindValue(id);
    if (!exec(q))
        return false;
    audit(QStringLiteral("cliente.credito"), id, credit ? tr("%1: límite Gs. %2").arg(c->name, AguaraMoney::format(limit))
                                                        : tr("%1: sin cuenta corriente").arg(c->name));
    return true;
}

QList<CustomerMovement> SqlCustomerService::accountMovements(qint64 id, const QDate &from, const QDate &to) const
{
    QList<CustomerMovement> result;
    QString sql = QStringLiteral(
        "SELECT m.id, m.fecha, m.tipo, m.monto, m.saldo, v.caja_id, v.numero, d.id, c.nombre, m.usuario, m.nota"
        " FROM cliente_movimientos m LEFT JOIN ventas v ON v.id = m.venta_id"
        " LEFT JOIN devoluciones d ON d.id = m.devolucion_id"
        " LEFT JOIN caja_movimientos cm ON cm.id = m.caja_movimiento_id"
        " LEFT JOIN sesiones_caja s ON s.id = cm.sesion_id LEFT JOIN cajas c ON c.id = s.caja_id"
        " WHERE m.cliente_id = ?");
    QVariantList values { id };
    const auto time = [this](const QDateTime &when) {
        return m_monitor->isPostgres() ? QVariant(when) : QVariant(when.toString(QStringLiteral("yyyy-MM-ddTHH:mm:ss")));
    };
    if (from.isValid()) {
        sql += QStringLiteral(" AND m.fecha >= ?");
        values << time(from.startOfDay());
    }
    if (to.isValid()) {
        sql += QStringLiteral(" AND m.fecha < ?");
        values << time(to.addDays(1).startOfDay());
    }
    QSqlQuery q(db());
    q.prepare(sql + QStringLiteral(" ORDER BY m.id"));
    for (const QVariant &v : values)
        q.addBindValue(v);
    if (!exec(q))
        return result;
    while (q.next()) {
        CustomerMovement m;
        m.id = q.value(0).toLongLong();
        m.when = q.value(1).toDateTime();
        m.type = q.value(2).toString();
        m.amount = q.value(3).toLongLong();
        m.balance = q.value(4).toLongLong();
        const QString sale = q.value(6).isNull() ? QString()
                                                 : AguaraSale::formatNumber(q.value(5).toLongLong(), q.value(6).toLongLong());
        if (!q.value(7).isNull())
            m.document = tr("Devolución de la venta %1").arg(sale);
        else if (!sale.isEmpty())
            m.document = tr("Venta %1").arg(sale);
        else
            m.document = q.value(8).toString();
        m.user = q.value(9).toString();
        m.note = q.value(10).toString();
        result << m;
    }
    return result;
}

bool SqlCustomerService::adjustAccount(qint64 id, Money amount, const QString &reason)
{
    if (amount == 0) {
        m_lastError = tr("El ajuste no puede ser cero.");
        return false;
    }
    if (reason.trimmed().isEmpty()) {
        m_lastError = tr("Indique el motivo del ajuste.");
        return false;
    }
    if (m_monitor->connectionBroken())
        m_monitor->reconnect();
    if (!db().transaction()) {
        m_lastError = AguaraErrors::logAndExplain(db().lastError(), QStringLiteral("BEGIN"));
        return false;
    }
    m_inTransaction = true;
    AccountLedger ledger(m_monitor, m_connectionName, &m_lastError, m_users);
    const bool done = ledger.customer(id, CustomerMovementType::Adjustment, amount, reason);
    m_inTransaction = false;
    QSqlDatabase database = db();
    if (!done) {
        database.rollback();
        return false;
    }
    if (!database.commit()) {
        m_lastError = AguaraErrors::logAndExplain(database.lastError(), QStringLiteral("COMMIT"));
        database.rollback();
        return false;
    }
    audit(QStringLiteral("cliente.ajuste_cuenta"), id, tr("Gs. %1: %2").arg(AguaraMoney::format(amount), reason.trimmed()));
    return true;
}
