#include "sqlcashservice.h"
#include "accountledger.h"
#include "connectionmonitor.h"
#include "errors.h"

#include <customerservice.h>
#include <returnservice.h>
#include <salesservice.h>
#include <userservice.h>

#include <QSqlError>
#include <QSqlQuery>
#include <QSysInfo>
#include <QVariant>

namespace {
constexpr const char *CountOpening = "apertura";
constexpr const char *CountClosing = "cierre";
}

SqlCashService::SqlCashService(ConnectionMonitor *monitor, const QString &station, QObject *parent)
    : QObject(parent), m_monitor(monitor), m_connectionName(monitor->connectionName())
    , m_station(station.isEmpty() ? QSysInfo::machineHostName() : station)
{
}

QSqlDatabase SqlCashService::db() const
{
    return QSqlDatabase::database(m_connectionName, false);
}

bool SqlCashService::exec(QSqlQuery &q) const
{
    if (m_monitor->exec(q, m_inTransaction))
        return true;
    m_lastError = m_monitor->lastError();
    return false;
}

bool SqlCashService::begin()
{
    if (m_monitor->connectionBroken())
        m_monitor->reconnect();
    if (!db().transaction()) {
        m_lastError = AguaraErrors::logAndExplain(db().lastError(), QStringLiteral("BEGIN"));
        return false;
    }
    m_inTransaction = true;
    return true;
}

bool SqlCashService::commit()
{
    m_inTransaction = false;
    QSqlDatabase database = db();
    if (database.commit())
        return true;
    m_lastError = AguaraErrors::logAndExplain(database.lastError(), QStringLiteral("COMMIT"));
    database.rollback();
    return false;
}

void SqlCashService::rollback()
{
    m_inTransaction = false;
    db().rollback();
}

void SqlCashService::audit(const QString &action, const QString &entityId, const QString &after)
{
    if (m_users)
        m_users->audit(action, QStringLiteral("caja"), entityId, QString(), after);
}

QString SqlCashService::userName() const
{
    const auto user = m_users ? m_users->currentUser() : std::nullopt;
    return user ? user->username : QString();
}

// --- registers ---------------------------------------------------------------

CashRegister SqlCashService::currentRegister()
{
    if (!m_monitor->isConnected() && m_knownRegister.id != 0)
        return m_knownRegister;
    CashRegister result;
    result.station = m_station;
    QSqlQuery find(db());
    find.prepare(QStringLiteral("SELECT id, nombre FROM cajas WHERE puesto = ?"));
    find.addBindValue(m_station);
    if (!exec(find))
        return m_monitor->isConnected() ? result : m_knownRegister;
    if (find.next()) {
        result.id = find.value(0).toLongLong();
        result.name = find.value(1).toString();
        m_knownRegister = result;
        return result;
    }
    find.finish();

    // Two computers starting together can't take the same station; the name
    // is only a suggestion, the user can change it.
    QSqlQuery count(db());
    if (!m_monitor->exec(count, QStringLiteral("SELECT COUNT(*) FROM cajas")) || !count.next()) {
        m_lastError = m_monitor->lastError();
        return result;
    }
    const QString name = tr("Caja %1").arg(count.value(0).toLongLong() + 1);
    count.finish();
    QSqlQuery add(db());
    add.prepare(QStringLiteral("INSERT INTO cajas (nombre, puesto) VALUES (?, ?)"));
    add.addBindValue(name);
    add.addBindValue(m_station);
    if (!exec(add))
        return result;
    result.id = add.lastInsertId().toLongLong();
    result.name = name;
    audit(QStringLiteral("caja.crear"), QString::number(result.id), name + QStringLiteral(" en ") + m_station);
    return result;
}

bool SqlCashService::renameRegister(const QString &name)
{
    const QString text = name.trimmed();
    if (text.isEmpty()) {
        m_lastError = tr("Falta el nombre de la caja.");
        return false;
    }
    const CashRegister current = currentRegister();
    if (current.id == 0)
        return false;
    QSqlQuery q(db());
    q.prepare(QStringLiteral("UPDATE cajas SET nombre = ? WHERE id = ?"));
    q.addBindValue(text);
    q.addBindValue(current.id);
    if (!exec(q))
        return false;
    audit(QStringLiteral("caja.renombrar"), QString::number(current.id), text);
    return true;
}

// --- sessions ----------------------------------------------------------------

QList<CashSession> SqlCashService::readSessions(const QString &where, const QVariantList &values) const
{
    QList<CashSession> result;
    QSqlQuery q(db());
    q.prepare(QStringLiteral(
        "SELECT s.id, s.caja_id, c.nombre, s.apertura, s.usuario_apertura, s.fondo, s.estado, s.cierre,"
        " s.usuario_cierre, s.esperado, s.contado, s.diferencia, s.motivo, s.autorizado_por"
        " FROM sesiones_caja s JOIN cajas c ON c.id = s.caja_id ") + where);
    for (const QVariant &value : values)
        q.addBindValue(value);
    if (!exec(q))
        return result;
    while (q.next()) {
        CashSession s;
        s.id = q.value(0).toLongLong();
        s.registerId = q.value(1).toLongLong();
        s.registerName = q.value(2).toString();
        s.opened = q.value(3).toDateTime();
        s.openedBy = q.value(4).toString();
        s.openingFloat = q.value(5).toLongLong();
        s.open = q.value(6).toString() == QLatin1String("abierta");
        s.closed = q.value(7).toDateTime();
        s.closedBy = q.value(8).toString();
        s.expected = q.value(9).toLongLong();
        s.counted = q.value(10).toLongLong();
        s.difference = q.value(11).toLongLong();
        s.differenceReason = q.value(12).toString();
        s.authorizedBy = q.value(13).toString();
        result << s;
    }
    return result;
}

std::optional<CashSession> SqlCashService::currentSession()
{
    const CashRegister cashRegister = currentRegister();
    if (!m_monitor->isConnected())
        return m_knownSession;
    if (cashRegister.id == 0)
        return std::nullopt;
    const QList<CashSession> open = readSessions(QStringLiteral("WHERE s.caja_id = ? AND s.estado = 'abierta'"),
                                                 { cashRegister.id });
    if (!m_monitor->isConnected())          // that was the query that found out
        return m_knownSession;

    QSqlQuery number(db());
    number.prepare(QStringLiteral("SELECT ultimo_numero FROM cajas WHERE id = ?"));
    number.addBindValue(cashRegister.id);
    if (exec(number) && number.next())
        m_lastNumber = number.value(0).toLongLong();

    m_knownSession = std::nullopt;
    if (!open.isEmpty())
        m_knownSession = open.first();
    return m_knownSession;
}

/// A sale still on its way isn't in the expected cash yet.
bool SqlCashService::salesArePending()
{
    const int pending = m_pendingSales ? m_pendingSales() : 0;
    if (pending > 0)
        m_lastError = tr("Hay %n venta(s) sin subir al servidor: la caja no se puede cerrar hasta que lleguen. "
                         "Ver Caja > Ventas por subir.", nullptr, pending);
    return pending > 0;
}

CashCount SqlCashService::readCount(qint64 sessionId, const char *moment) const
{
    CashCount result;
    QSqlQuery q(db());
    q.prepare(QStringLiteral("SELECT denominacion, cantidad FROM sesion_conteos WHERE sesion_id = ? AND momento = ?"
                             " ORDER BY denominacion DESC"));
    q.addBindValue(sessionId);
    q.addBindValue(QString::fromLatin1(moment));
    if (!exec(q))
        return result;
    while (q.next()) {
        DenominationCount d;
        d.denomination = q.value(0).toLongLong();
        d.count = q.value(1).toInt();
        result << d;
    }
    return result;
}

bool SqlCashService::writeCount(qint64 sessionId, const char *moment, const CashCount &count)
{
    for (const DenominationCount &d : count) {
        if (d.count == 0)
            continue;
        QSqlQuery q(db());
        q.prepare(QStringLiteral("INSERT INTO sesion_conteos (sesion_id, momento, denominacion, cantidad) VALUES (?, ?, ?, ?)"));
        q.addBindValue(sessionId);
        q.addBindValue(QString::fromLatin1(moment));
        q.addBindValue(d.denomination);
        q.addBindValue(d.count);
        if (!exec(q))
            return false;
    }
    return true;
}

bool SqlCashService::openSession(const CashCount &count)
{
    for (const DenominationCount &d : count) {
        if (d.count < 0) {
            m_lastError = tr("El conteo no puede ser negativo.");
            return false;
        }
    }
    const CashRegister cashRegister = currentRegister();
    if (cashRegister.id == 0)
        return false;
    if (currentSession()) {
        m_lastError = tr("%1 ya tiene una sesión abierta.").arg(cashRegister.name);
        return false;
    }

    const Money openingFloat = AguaraCash::countTotal(count);
    if (!begin())
        return false;
    QSqlQuery q(db());
    q.prepare(QStringLiteral("INSERT INTO sesiones_caja (caja_id, usuario_apertura, fondo) VALUES (?, ?, ?)"));
    q.addBindValue(cashRegister.id);
    q.addBindValue(userName());
    q.addBindValue(openingFloat);
    if (!exec(q)) {
        rollback();
        return false;
    }
    const qint64 id = q.lastInsertId().toLongLong();
    if (!writeCount(id, CountOpening, count)) {
        rollback();
        return false;
    }
    if (!commit())
        return false;
    currentSession();           // remembered: the connection could drop at any moment
    audit(QStringLiteral("caja.abrir"), QString::number(id),
          tr("%1, fondo Gs. %2").arg(cashRegister.name, AguaraMoney::format(openingFloat)));
    return true;
}

qint64 SqlCashService::insertMovement(qint64 sessionId, const CashMovement &m)
{
    QSqlQuery q(db());
    q.prepare(QStringLiteral(
        "INSERT INTO caja_movimientos (sesion_id, tipo, monto, motivo, usuario, categoria, medio, referencia,"
        " cliente_id, cuenta_id) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?)"));
    q.addBindValue(sessionId);
    q.addBindValue(m.type);
    q.addBindValue(m.amount);
    q.addBindValue(m.reason.trimmed());
    q.addBindValue(userName());
    q.addBindValue(m.category.isEmpty() ? QVariant(QVariant::String) : QVariant(m.category));
    q.addBindValue(m.method);
    q.addBindValue(m.reference.isEmpty() ? QVariant(QVariant::String) : QVariant(m.reference));
    q.addBindValue(m.customerId > 0 ? QVariant(m.customerId) : QVariant(QVariant::LongLong));
    q.addBindValue(m.accountId > 0 ? QVariant(m.accountId) : QVariant(QVariant::LongLong));
    if (!exec(q))
        return 0;
    return q.lastInsertId().toLongLong();
}

std::optional<CashSession> SqlCashService::sessionForMoney()
{
    const std::optional<CashSession> session = currentSession();
    if (!session) {
        m_lastError = tr("La caja no está abierta.");
        return std::nullopt;
    }
    if (session->isStale()) {
        m_lastError = tr("La sesión abierta es de otro día: hay que cerrarla primero.");
        return std::nullopt;
    }
    if (!m_monitor->isConnected()) {
        m_lastError = tr("Sin conexión con el servidor: espere a que vuelva.");
        return std::nullopt;
    }
    return session;
}

bool SqlCashService::cashCovers(const CashSession &session, Money amount, const QString &what)
{
    if (expectedCash(session.id, session.openingFloat) >= amount)
        return true;
    m_lastError = tr("El efectivo de la caja no alcanza para %1.").arg(what);
    return false;
}

bool SqlCashService::addMovement(const char *type, Money amount, const QString &reason, const QString &category)
{
    const QString kind = QString::fromLatin1(type);
    if (kind != QLatin1String(CashMovementType::In) && kind != QLatin1String(CashMovementType::Out)
        && kind != QLatin1String(CashMovementType::Withdrawal)) {
        m_lastError = tr("Tipo de movimiento desconocido.");
        return false;
    }
    if (amount <= 0) {
        m_lastError = tr("El monto debe ser mayor que cero.");
        return false;
    }
    if (reason.trimmed().isEmpty()) {
        m_lastError = tr("Indique el motivo del movimiento.");
        return false;
    }
    QString group;
    if (kind == QLatin1String(CashMovementType::Out) && !category.trimmed().isEmpty()) {
        for (const ExpenseCategory &c : expenseCategories()) {
            if (c.name.compare(category.trimmed(), Qt::CaseInsensitive) == 0)
                group = c.name;
        }
        if (group.isEmpty()) {
            m_lastError = tr("La categoría %1 no existe o no está en uso.").arg(category.trimmed());
            return false;
        }
    }
    const std::optional<CashSession> session = currentSession();
    if (!session) {
        m_lastError = tr("La caja no está abierta.");
        return false;
    }
    CashMovement m;
    m.type = kind;
    m.amount = amount;
    m.reason = reason;
    m.category = group;
    if (insertMovement(session->id, m) == 0)
        return false;
    audit(QStringLiteral("caja.movimiento"), QString::number(session->id),
          tr("%1 Gs. %2: %3").arg(group.isEmpty() ? kind : kind + QStringLiteral(" (") + group + QLatin1Char(')'),
                                  AguaraMoney::format(amount), reason.trimmed()));
    return true;
}

QList<CashMovement> SqlCashService::movements(qint64 sessionId) const
{
    QList<CashMovement> result;
    QSqlQuery q(db());
    q.prepare(QStringLiteral(
        "SELECT m.id, m.fecha, m.tipo, m.monto, m.motivo, m.usuario, m.categoria, m.medio, m.referencia,"
        " m.cliente_id, cl.nombre, m.cuenta_id, pc.nombre, oc.nombre"
        " FROM caja_movimientos m"
        " LEFT JOIN clientes cl ON cl.id = m.cliente_id"
        " LEFT JOIN proveedor_cuentas pc ON pc.id = m.cuenta_id"
        " LEFT JOIN caja_movimientos om ON om.id = m.contraparte_id"
        " LEFT JOIN sesiones_caja os ON os.id = om.sesion_id"
        " LEFT JOIN cajas oc ON oc.id = os.caja_id"
        " WHERE m.sesion_id = ? ORDER BY m.id"));
    q.addBindValue(sessionId);
    if (!exec(q))
        return result;
    while (q.next()) {
        CashMovement m;
        m.id = q.value(0).toLongLong();
        m.when = q.value(1).toDateTime();
        m.type = q.value(2).toString();
        m.amount = q.value(3).toLongLong();
        m.reason = q.value(4).toString();
        m.user = q.value(5).toString();
        m.category = q.value(6).toString();
        m.method = q.value(7).toString();
        m.reference = q.value(8).toString();
        m.customerId = q.value(9).toLongLong();
        m.customerName = q.value(10).toString();
        m.accountId = q.value(11).toLongLong();
        m.accountName = q.value(12).toString();
        m.counterpart = q.value(13).toString();
        result << m;
    }
    return result;
}

QList<CashRegister> SqlCashService::openRegisters() const
{
    QList<CashRegister> result;
    QSqlQuery q(db());
    q.prepare(QStringLiteral("SELECT c.id, c.nombre, c.puesto FROM cajas c JOIN sesiones_caja s ON s.caja_id = c.id"
                             " WHERE s.estado = 'abierta' AND c.puesto <> ? ORDER BY c.nombre"));
    q.addBindValue(m_station);
    if (!exec(q))
        return result;
    while (q.next())
        result << CashRegister{ q.value(0).toLongLong(), q.value(1).toString(), q.value(2).toString() };
    return result;
}

bool SqlCashService::transfer(qint64 toRegisterId, Money amount, const QString &reason)
{
    if (amount <= 0) {
        m_lastError = tr("El monto debe ser mayor que cero.");
        return false;
    }
    if (reason.trimmed().isEmpty()) {
        m_lastError = tr("Indique el motivo de la transferencia.");
        return false;
    }
    const std::optional<CashSession> session = sessionForMoney();
    if (!session)
        return false;
    if (toRegisterId == session->registerId) {
        m_lastError = tr("Elija otra caja.");
        return false;
    }
    const QList<CashSession> other = readSessions(QStringLiteral("WHERE s.caja_id = ? AND s.estado = 'abierta'"),
                                                  { toRegisterId });
    if (other.isEmpty()) {
        m_lastError = tr("Esa caja no está abierta: el dinero tiene que entrar en una sesión.");
        return false;
    }
    if (!cashCovers(*session, amount, tr("transferir Gs. %1").arg(AguaraMoney::format(amount))))
        return false;

    if (!begin())
        return false;
    CashMovement out;
    out.type = QString::fromLatin1(CashMovementType::TransferOut);
    out.amount = amount;
    out.reason = reason;
    CashMovement in = out;
    in.type = QString::fromLatin1(CashMovementType::TransferIn);
    const qint64 outId = insertMovement(session->id, out);
    const qint64 inId = outId != 0 ? insertMovement(other.first().id, in) : 0;
    bool linked = inId != 0;
    for (const auto &pair : { qMakePair(outId, inId), qMakePair(inId, outId) }) {
        if (!linked)
            break;
        QSqlQuery link(db());
        link.prepare(QStringLiteral("UPDATE caja_movimientos SET contraparte_id = ? WHERE id = ?"));
        link.addBindValue(pair.second);
        link.addBindValue(pair.first);
        linked = exec(link);
    }
    if (!linked) {
        rollback();
        return false;
    }
    if (!commit())
        return false;
    audit(QStringLiteral("caja.transferir"), QString::number(session->id),
          tr("Gs. %1 de %2 a %3: %4").arg(AguaraMoney::format(amount), session->registerName,
                                          other.first().registerName, reason.trimmed()));
    return true;
}

bool SqlCashService::payProvider(qint64 accountId, Money paid, Money credited, const QString &note)
{
    if (paid <= 0 || credited <= 0) {
        m_lastError = tr("Lo pagado y lo acreditado deben ser mayores que cero.");
        return false;
    }
    const std::optional<CashSession> session = sessionForMoney();
    if (!session)
        return false;
    QSqlQuery account(db());
    account.prepare(QStringLiteral("SELECT nombre, activo FROM proveedor_cuentas WHERE id = ?"));
    account.addBindValue(accountId);
    if (!exec(account))
        return false;
    if (!account.next() || account.value(1).toInt() == 0) {
        m_lastError = tr("Esa cuenta de proveedor no existe o está de baja.");
        return false;
    }
    const QString name = account.value(0).toString();
    account.finish();
    if (!cashCovers(*session, paid, tr("pagar Gs. %1").arg(AguaraMoney::format(paid))))
        return false;

    if (!begin())
        return false;
    CashMovement m;
    m.type = QString::fromLatin1(CashMovementType::ProviderPayment);
    m.amount = paid;
    m.reason = note.trimmed().isEmpty() ? tr("Pago a %1").arg(name) : note.trimmed();
    m.accountId = accountId;
    const qint64 id = insertMovement(session->id, m);
    AccountLedger ledger(m_monitor, m_connectionName, &m_lastError, m_users);
    AccountLedger::Links links;
    links.cashMovementId = id;
    if (id == 0 || !ledger.provider(accountId, ProviderMovementType::Payment, credited, paid,
                                    tr("En efectivo, %1").arg(session->registerName)
                                        + (note.trimmed().isEmpty() ? QString() : QStringLiteral(": ") + note.trimmed()),
                                    links)) {
        rollback();
        return false;
    }
    if (!commit())
        return false;
    audit(QStringLiteral("caja.pago_proveedor"), QString::number(session->id),
          tr("%1: pagado Gs. %2, acreditado Gs. %3").arg(name, AguaraMoney::format(paid), AguaraMoney::format(credited)));
    return true;
}

qint64 SqlCashService::receiveAccountPayment(qint64 customerId, const QString &method, Money amount,
                                             const QString &reference, const QString &note)
{
    if (amount <= 0) {
        m_lastError = tr("El monto debe ser mayor que cero.");
        return 0;
    }
    const std::optional<CashSession> session = sessionForMoney();
    if (!session)
        return 0;
    const QString code = AguaraSale::normalizeReference(reference);
    if (method != QLatin1String(PaymentMethod::Cash)) {
        if (method == QLatin1String(PaymentMethod::CreditNote) || method == QLatin1String(PaymentMethod::Account)) {
            m_lastError = tr("Una cuenta se paga en efectivo, con tarjeta o con transferencia.");
            return 0;
        }
        QSqlQuery found(db());
        found.prepare(QStringLiteral("SELECT requiere_codigo, activo FROM modos_de_pago WHERE codigo = ?"));
        found.addBindValue(method);
        if (!exec(found))
            return 0;
        if (!found.next() || found.value(1).toInt() == 0) {
            m_lastError = tr("El medio de pago %1 no está en uso.").arg(AguaraSale::methodName(method));
            return 0;
        }
        if (found.value(0).toInt() != 0 && code.isEmpty()) {
            m_lastError = tr("Falta el código del comprobante.");
            return 0;
        }
    }
    QSqlQuery customer(db());
    customer.prepare(QStringLiteral("SELECT nombre FROM clientes WHERE id = ?"));
    customer.addBindValue(customerId);
    if (!exec(customer))
        return 0;
    if (!customer.next()) {
        m_lastError = tr("El cliente no existe.");
        return 0;
    }
    const QString name = customer.value(0).toString();
    customer.finish();

    if (!begin())
        return 0;
    CashMovement m;
    m.type = QString::fromLatin1(CashMovementType::AccountPayment);
    m.amount = amount;
    m.reason = note.trimmed().isEmpty() ? tr("Pago de cuenta") : note.trimmed();
    m.method = method;
    m.reference = method == QLatin1String(PaymentMethod::Cash) ? QString() : code;
    m.customerId = customerId;
    const qint64 id = insertMovement(session->id, m);
    AccountLedger ledger(m_monitor, m_connectionName, &m_lastError, m_users);
    AccountLedger::Links links;
    links.cashMovementId = id;
    if (id == 0 || !ledger.customer(customerId, CustomerMovementType::Payment, -amount,
                                    QStringLiteral("%1, %2").arg(AguaraSale::methodName(method), session->registerName)
                                        + (note.trimmed().isEmpty() ? QString() : QStringLiteral(": ") + note.trimmed()),
                                    links)) {
        rollback();
        return 0;
    }
    if (!commit())
        return 0;
    audit(QStringLiteral("caja.cobrar_cuenta"), QString::number(session->id),
          tr("%1: Gs. %2 en %3").arg(name, AguaraMoney::format(amount), AguaraSale::methodName(method)));
    return id;
}

QList<ExpenseCategory> SqlCashService::expenseCategories(bool inactive) const
{
    QList<ExpenseCategory> result;
    QSqlQuery q(db());
    q.prepare(QStringLiteral("SELECT id, nombre, activo FROM categorias_gasto")
              + (inactive ? QString() : QStringLiteral(" WHERE activo = 1")));
    if (!exec(q))
        return result;
    while (q.next())
        result << ExpenseCategory{ q.value(0).toLongLong(), q.value(1).toString(), q.value(2).toInt() != 0 };
    std::sort(result.begin(), result.end(), [](const ExpenseCategory &a, const ExpenseCategory &b) {
        return QString::localeAwareCompare(a.name, b.name) < 0;
    });
    return result;
}

bool SqlCashService::saveExpenseCategory(const ExpenseCategory &category)
{
    const QString name = category.name.simplified();
    if (name.isEmpty()) {
        m_lastError = tr("Escriba el nombre de la categoría.");
        return false;
    }
    for (const ExpenseCategory &c : expenseCategories(true)) {
        if (c.id != category.id && c.name.compare(name, Qt::CaseInsensitive) == 0) {
            m_lastError = tr("Ya existe la categoría %1.").arg(c.name);
            return false;
        }
    }
    QSqlQuery q(db());
    q.prepare(category.id == 0 ? QStringLiteral("INSERT INTO categorias_gasto (nombre, activo) VALUES (?, ?)")
                               : QStringLiteral("UPDATE categorias_gasto SET nombre = ?, activo = ? WHERE id = ?"));
    q.addBindValue(name);
    q.addBindValue(category.active ? 1 : 0);
    if (category.id != 0)
        q.addBindValue(category.id);
    if (!exec(q))
        return false;
    audit(QStringLiteral("caja.categoria"), name, category.active ? tr("En uso") : tr("Fuera de uso"));
    return true;
}

/// float + cash sales - change +- movements in cash. Voided sales don't count.
Money SqlCashService::expectedCash(qint64 sessionId, Money openingFloat) const
{
    Money expected = openingFloat;
    QSqlQuery sales(db());
    sales.prepare(QStringLiteral(
        "SELECT CAST(COALESCE(SUM(p.monto - p.vuelto), 0) AS BIGINT) FROM ventas_pagos p"
        " JOIN ventas v ON v.id = p.venta_id WHERE v.sesion_id = ? AND v.estado = ? AND p.medio = ?"));
    sales.addBindValue(sessionId);
    sales.addBindValue(QString::fromLatin1(SaleState::Paid));
    sales.addBindValue(QString::fromLatin1(PaymentMethod::Cash));
    if (exec(sales) && sales.next())
        expected += sales.value(0).toLongLong();
    QSqlQuery refunds(db());
    refunds.prepare(QStringLiteral("SELECT CAST(COALESCE(SUM(pagado), 0) AS BIGINT) FROM devoluciones"
                                   " WHERE sesion_id = ? AND medio = ?"));
    refunds.addBindValue(sessionId);
    refunds.addBindValue(QString::fromLatin1(PaymentMethod::Cash));
    if (exec(refunds) && refunds.next())
        expected -= refunds.value(0).toLongLong();
    for (const CashMovement &m : movements(sessionId))
        expected += m.cashEffect();
    return expected;
}

bool SqlCashService::finish(const CashSession &session, const CashCount &count, Money expected,
                            const QString &reason, const QString &authorizedBy)
{
    const Money counted = AguaraCash::countTotal(count);
    if (!begin())
        return false;
    QSqlQuery q(db());
    // estado in the WHERE: a second close finds nothing to change
    q.prepare(QStringLiteral(
        "UPDATE sesiones_caja SET estado = 'cerrada', cierre = ?, usuario_cierre = ?, esperado = ?, contado = ?,"
        " diferencia = ?, motivo = ?, autorizado_por = ? WHERE id = ? AND estado = 'abierta'"));
    q.addBindValue(QDateTime::currentDateTime());
    q.addBindValue(userName());
    q.addBindValue(expected);
    q.addBindValue(counted);
    q.addBindValue(counted - expected);
    q.addBindValue(reason);
    q.addBindValue(authorizedBy);
    q.addBindValue(session.id);
    if (!exec(q) || q.numRowsAffected() != 1 || !writeCount(session.id, CountClosing, count)) {
        if (m_lastError.isEmpty())
            m_lastError = tr("La sesión ya estaba cerrada.");
        rollback();
        return false;
    }
    if (!commit())
        return false;
    audit(QStringLiteral("caja.cerrar"), QString::number(session.id),
          tr("Esperado Gs. %1, contado Gs. %2").arg(AguaraMoney::format(expected), AguaraMoney::format(counted))
              + (reason.isEmpty() ? QString() : QStringLiteral(". ") + reason));
    m_knownSession = std::nullopt;
    return true;
}

CloseResult SqlCashService::closeSession(const CashCount &count)
{
    m_lastError.clear();
    if (salesArePending())
        return CloseResult::Failed;
    const std::optional<CashSession> session = currentSession();
    if (!session) {
        m_lastError = tr("La caja no está abierta.");
        return CloseResult::Failed;
    }
    const Money expected = expectedCash(session->id, session->openingFloat);
    const Money counted = AguaraCash::countTotal(count);
    if (counted != expected) {
        audit(QStringLiteral("caja.arqueo_no_coincide"), QString::number(session->id),
              tr("Esperado Gs. %1, contado Gs. %2").arg(AguaraMoney::format(expected), AguaraMoney::format(counted)));
        return CloseResult::Mismatch;
    }
    return finish(*session, count, expected, QString(), QString()) ? CloseResult::Closed : CloseResult::Failed;
}

bool SqlCashService::closeWithDifference(const CashCount &count, const QString &reason, const QString &authorizedBy)
{
    m_lastError.clear();
    if (reason.trimmed().isEmpty()) {
        m_lastError = tr("Indique el motivo de la diferencia.");
        return false;
    }
    if (salesArePending())
        return false;
    const std::optional<CashSession> session = currentSession();
    if (!session) {
        m_lastError = tr("La caja no está abierta.");
        return false;
    }
    return finish(*session, count, expectedCash(session->id, session->openingFloat), reason.trimmed(), authorizedBy);
}

QList<CashSession> SqlCashService::sessions(int limit) const
{
    return readSessions(QStringLiteral("ORDER BY s.id DESC LIMIT %1").arg(qMax(limit, 1)), {});
}

std::optional<CashSessionReport> SqlCashService::sessionReport(qint64 sessionId) const
{
    const QList<CashSession> found = readSessions(QStringLiteral("WHERE s.id = ?"), { sessionId });
    if (found.isEmpty()) {
        m_lastError = tr("La sesión no existe.");
        return std::nullopt;
    }

    CashSessionReport r;
    r.session = found.first();
    r.expectedCash = r.session.open ? expectedCash(sessionId, r.session.openingFloat) : r.session.expected;
    r.openingCount = readCount(sessionId, CountOpening);
    r.closingCount = readCount(sessionId, CountClosing);

    QSqlQuery totals(db());
    totals.prepare(QStringLiteral(
        "SELECT estado, COUNT(*), CAST(SUM(total - servicios) AS BIGINT), CAST(SUM(descuento) AS BIGINT),"
        " CAST(SUM(redondeo) AS BIGINT), CAST(SUM(gravado10) AS BIGINT), CAST(SUM(iva10) AS BIGINT),"
        " CAST(SUM(gravado5) AS BIGINT), CAST(SUM(iva5) AS BIGINT), CAST(SUM(exento) AS BIGINT)"
        " FROM ventas WHERE sesion_id = ? GROUP BY estado"));
    totals.addBindValue(sessionId);
    if (!exec(totals))
        return std::nullopt;
    while (totals.next()) {
        if (totals.value(0).toString() == QLatin1String(SaleState::Voided)) {
            r.voidedCount = totals.value(1).toInt();
            r.voidedTotal = totals.value(2).toLongLong();
            continue;
        }
        r.salesCount = totals.value(1).toInt();
        r.salesTotal = totals.value(2).toLongLong();
        r.discounts = totals.value(3).toLongLong();
        r.rounding = totals.value(4).toLongLong();
        r.taxed10 = totals.value(5).toLongLong();
        r.vat10 = totals.value(6).toLongLong();
        r.taxed5 = totals.value(7).toLongLong();
        r.vat5 = totals.value(8).toLongLong();
        r.exempt = totals.value(9).toLongLong();
    }

    QSqlQuery payments(db());
    payments.prepare(QStringLiteral(
        "SELECT p.medio, CAST(SUM(p.monto - p.vuelto) AS BIGINT) FROM ventas_pagos p"
        " JOIN ventas v ON v.id = p.venta_id WHERE v.sesion_id = ? AND v.estado = ?"
        " GROUP BY p.medio ORDER BY p.medio"));
    payments.addBindValue(sessionId);
    payments.addBindValue(QString::fromLatin1(SaleState::Paid));
    if (!exec(payments))
        return std::nullopt;
    while (payments.next()) {
        PaymentTotal p;
        p.method = payments.value(0).toString();
        p.amount = payments.value(1).toLongLong();
        r.payments << p;
    }

    QSqlQuery vouchers(db());
    vouchers.prepare(QStringLiteral(
        "SELECT v.caja_id, v.numero, p.medio, p.referencia, p.monto FROM ventas_pagos p"
        " JOIN ventas v ON v.id = p.venta_id WHERE v.sesion_id = ? AND v.estado = ? AND p.medio <> ? AND p.medio <> ?"
        " ORDER BY p.medio, p.id"));
    vouchers.addBindValue(sessionId);
    vouchers.addBindValue(QString::fromLatin1(SaleState::Paid));
    vouchers.addBindValue(QString::fromLatin1(PaymentMethod::Cash));
    vouchers.addBindValue(QString::fromLatin1(PaymentMethod::Account));
    if (!exec(vouchers))
        return std::nullopt;
    while (vouchers.next()) {
        PaymentVoucher v;
        v.saleNumber = AguaraSale::formatNumber(vouchers.value(0).toLongLong(), vouchers.value(1).toLongLong());
        v.method = vouchers.value(2).toString();
        v.reference = vouchers.value(3).toString();
        v.amount = vouchers.value(4).toLongLong();
        r.vouchers << v;
    }

    QSqlQuery returned(db());
    returned.prepare(QStringLiteral(
        "SELECT d.id, v.caja_id, v.numero, d.medio, d.referencia, d.pagado, d.motivo, d.usuario, d.autorizo"
        " FROM devoluciones d JOIN ventas v ON v.id = d.venta_id WHERE d.sesion_id = ? ORDER BY d.id"));
    returned.addBindValue(sessionId);
    if (!exec(returned))
        return std::nullopt;
    while (returned.next()) {
        SessionReturn s;
        s.number = AguaraReturn::formatNumber(returned.value(0).toLongLong());
        s.saleNumber = AguaraSale::formatNumber(returned.value(1).toLongLong(), returned.value(2).toLongLong());
        s.method = returned.value(3).toString();
        s.reference = returned.value(4).toString();
        s.amount = returned.value(5).toLongLong();
        s.reason = returned.value(6).toString();
        s.user = returned.value(7).toString();
        s.authorizedBy = returned.value(8).toString();
        if (s.method == QLatin1String(PaymentMethod::Cash))
            r.cashRefunds += s.amount;
        r.returns << s;
    }

    QSqlQuery services(db());
    services.prepare(QStringLiteral(
        "SELECT s.servicio, s.tipo, COUNT(*),"
        " CAST(SUM(CASE WHEN s.pago_al_cliente = 0 AND s.extraccion = 0 THEN s.monto ELSE 0 END) AS BIGINT),"
        " CAST(SUM(CASE WHEN s.pago_al_cliente = 0 THEN 0 ELSE s.monto END) AS BIGINT),"
        " CAST(SUM(s.cargo) AS BIGINT), CAST(SUM(s.comision) AS BIGINT),"
        " CAST(SUM(CASE WHEN s.extraccion = 0 THEN 0 ELSE s.monto END) AS BIGINT)"
        " FROM ventas_servicios s JOIN ventas v ON v.id = s.venta_id WHERE v.sesion_id = ? AND v.estado = ?"
        " GROUP BY s.tipo, s.servicio ORDER BY s.tipo, s.servicio"));
    services.addBindValue(sessionId);
    services.addBindValue(QString::fromLatin1(SaleState::Paid));
    if (!exec(services))
        return std::nullopt;
    while (services.next()) {
        ServiceTotal t;
        t.name = services.value(0).toString();
        t.category = services.value(1).toString();
        t.count = services.value(2).toInt();
        t.collected = services.value(3).toLongLong();
        t.paidOut = services.value(4).toLongLong();
        t.fees = services.value(5).toLongLong();
        t.commission = services.value(6).toLongLong();
        t.withdrawn = services.value(7).toLongLong();
        r.withdrawals += t.withdrawn;
        r.services << t;
    }

    r.movements = movements(sessionId);
    for (const CashMovement &m : r.movements) {
        if (!m.inCash()) {
            PaymentVoucher v;
            v.saleNumber = m.describe();
            v.method = m.method;
            v.reference = m.reference;
            v.amount = m.amount;
            r.vouchers << v;
        } else if (AguaraCash::isIncoming(m.type)) {
            r.cashIn += m.amount;
        } else {
            r.cashOut += m.amount;
        }
    }
    if (m_catalog)
        r.balanceChecks = m_catalog->sessionChecks(sessionId);
    if (m_meters)
        r.meterChecks = m_meters->sessionChecks(sessionId);
    return r;
}
