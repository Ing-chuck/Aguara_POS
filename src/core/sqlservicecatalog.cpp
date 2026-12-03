#include "sqlservicecatalog.h"
#include "accountledger.h"
#include "connectionmonitor.h"
#include "errors.h"

#include <salesservice.h>
#include <userservice.h>

#include <QHash>
#include <QSet>
#include <QSqlError>
#include <QSqlQuery>
#include <QVariant>

#include <algorithm>

namespace {

QString amountsText(const QList<Money> &amounts)
{
    QStringList parts;
    for (Money amount : amounts)
        parts << QString::number(amount);
    return parts.join(QLatin1Char(' '));
}

QList<Money> amountsOf(const QString &text)
{
    QList<Money> result;
    for (const QString &part : text.split(QLatin1Char(' '), Qt::SkipEmptyParts)) {
        const Money amount = part.toLongLong();
        if (amount > 0)
            result << amount;
    }
    return result;
}

bool knownType(const QString &type)
{
    return type == QLatin1String(ServiceFieldType::Text) || type == QLatin1String(ServiceFieldType::Number)
        || type == QLatin1String(ServiceFieldType::Phone) || type == QLatin1String(ServiceFieldType::Document);
}

} // namespace

SqlServiceCatalog::SqlServiceCatalog(ConnectionMonitor *monitor, QObject *parent)
    : QObject(parent), m_monitor(monitor), m_connectionName(monitor->connectionName())
{
}

QSqlDatabase SqlServiceCatalog::db() const
{
    return QSqlDatabase::database(m_connectionName, false);
}

bool SqlServiceCatalog::exec(QSqlQuery &q) const
{
    if (m_monitor->exec(q, m_inTransaction))
        return true;
    m_lastError = m_monitor->lastError();
    return false;
}

QList<ServiceInfo> SqlServiceCatalog::services(bool inactive) const
{
    QList<ServiceInfo> all = m_known;
    if (m_monitor->isConnected()) {
        QSqlQuery q(db());
        q.setForwardOnly(true);
        q.prepare(QStringLiteral(
            "SELECT id, nombre, tipo, pago_al_cliente, monto_minimo, monto_maximo, montos, cargo_fijo, cargo_tasa,"
            " cargo_editable, cargo_iva, comision_fija, comision_tasa, activo, cuenta_id, extraccion FROM servicios"));
        QSqlQuery f(db());
        f.setForwardOnly(true);
        f.prepare(QStringLiteral(
            "SELECT servicio_id, nombre, tipo, obligatorio, minimo, maximo, confirmar FROM servicio_campos"
            " ORDER BY servicio_id, orden"));
        if (exec(q)) {
            QList<ServiceInfo> read;
            QHash<qint64, int> rows;
            while (q.next()) {
                ServiceInfo s;
                s.id = q.value(0).toLongLong();
                s.name = q.value(1).toString();
                s.category = q.value(2).toString();
                s.payout = q.value(3).toInt() != 0;
                s.minAmount = q.value(4).toLongLong();
                s.maxAmount = q.value(5).toLongLong();
                s.presetAmounts = amountsOf(q.value(6).toString());
                s.feeFixed = q.value(7).toLongLong();
                s.feeRate = q.value(8).toInt();
                s.feeEditable = q.value(9).toInt() != 0;
                s.feeVatRate = q.value(10).toInt();
                s.commissionFixed = q.value(11).toLongLong();
                s.commissionRate = q.value(12).toInt();
                s.active = q.value(13).toInt() != 0;
                s.accountId = q.value(14).toLongLong();
                s.withdrawal = q.value(15).toInt() != 0;
                rows[s.id] = read.size();
                read << s;
            }
            if (exec(f)) {
                while (f.next()) {
                    const auto row = rows.constFind(f.value(0).toLongLong());
                    if (row == rows.constEnd())
                        continue;
                    ServiceField field;
                    field.name = f.value(1).toString();
                    field.type = f.value(2).toString();
                    field.required = f.value(3).toInt() != 0;
                    field.minLength = f.value(4).toInt();
                    field.maxLength = f.value(5).toInt();
                    field.confirm = f.value(6).toInt() != 0;
                    read[row.value()].fields << field;
                }
                // by category, then by name, as the till offers them
                std::sort(read.begin(), read.end(), [](const ServiceInfo &a, const ServiceInfo &b) {
                    const int c = QString::localeAwareCompare(a.category, b.category);
                    return c != 0 ? c < 0 : QString::localeAwareCompare(a.name, b.name) < 0;
                });
                all = read;
                m_known = all;
            }
        }
    }
    if (inactive)
        return all;
    QList<ServiceInfo> inUse;
    for (const ServiceInfo &s : qAsConst(all)) {
        if (s.active)
            inUse << s;
    }
    return inUse;
}

QStringList SqlServiceCatalog::categories() const
{
    QStringList result;
    for (const ServiceInfo &s : services(true)) {
        if (!result.contains(s.category, Qt::CaseInsensitive))
            result << s.category;
    }
    return result;
}

bool SqlServiceCatalog::valid(const ServiceInfo &s) const
{
    QSet<QString> names;
    bool fieldsOk = true;
    for (const ServiceField &field : s.fields) {
        const QString name = field.name.simplified().toLower();
        if (name.isEmpty() || names.contains(name) || !knownType(field.type)
            || field.minLength < 0 || field.maxLength < 0 || (field.maxLength > 0 && field.maxLength < field.minLength))
            fieldsOk = false;
        names.insert(name);
    }
    bool repeated = false;
    for (const ServiceInfo &other : services(true))
        repeated = repeated || (other.id != s.id && other.name.compare(s.name.simplified(), Qt::CaseInsensitive) == 0);

    if (s.name.simplified().isEmpty())
        m_lastError = tr("Escriba el nombre del servicio.");
    else if (repeated)
        m_lastError = tr("Ya hay un servicio %1.").arg(s.name.simplified());
    else if (s.category.simplified().isEmpty())
        m_lastError = tr("Escriba el tipo del servicio: Recargas, Pagos, Giros...");
    else if (s.minAmount < 0 || s.maxAmount < 0 || (s.maxAmount > 0 && s.maxAmount < s.minAmount))
        m_lastError = tr("El monto máximo no puede ser menor que el mínimo.");
    else if (s.feeFixed < 0 || s.feeRate < 0 || s.feeRate > AguaraService::FullRate)
        m_lastError = tr("Revise el cargo al cliente.");
    else if (s.commissionFixed < 0 || s.commissionRate < 0 || s.commissionRate > AguaraService::FullRate)
        m_lastError = tr("Revise la comisión.");
    else if (s.feeVatRate != 10 && s.feeVatRate != 5 && s.feeVatRate != 0)
        m_lastError = tr("El IVA del cargo es 10, 5 o exento.");
    else if (!fieldsOk)
        m_lastError = tr("Revise los datos que pide: cada uno con su nombre, sin repetirse, y el largo máximo no menor que el mínimo.");
    else if (s.withdrawal && s.payout)
        m_lastError = tr("Una extracción con tarjeta no es un pago al cliente: elija una de las dos.");
    else
        return true;
    return false;
}

// --- the providers' balances ---------------------------------------------------

bool SqlServiceCatalog::begin()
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

bool SqlServiceCatalog::commit()
{
    m_inTransaction = false;
    QSqlDatabase database = db();
    if (database.commit())
        return true;
    m_lastError = AguaraErrors::logAndExplain(database.lastError(), QStringLiteral("COMMIT"));
    database.rollback();
    return false;
}

void SqlServiceCatalog::rollback()
{
    m_inTransaction = false;
    db().rollback();
}

/// SQLite keeps dates as text, and compares them as text.
QVariant SqlServiceCatalog::timeValue(const QDateTime &when) const
{
    if (m_monitor->isPostgres())
        return when;
    return when.toString(QStringLiteral("yyyy-MM-ddTHH:mm:ss"));
}

QList<ProviderAccount> SqlServiceCatalog::accounts(bool inactive) const
{
    QList<ProviderAccount> all = m_knownAccounts;
    if (m_monitor->isConnected()) {
        QSqlQuery q(db());
        q.setForwardOnly(true);
        q.prepare(QStringLiteral(
            "SELECT a.id, a.nombre, a.proveedor, a.caja_id, c.nombre, a.minimo, a.saldo, a.notas, a.activo,"
            " k.fecha, k.informado - k.sistema"
            " FROM proveedor_cuentas a LEFT JOIN cajas c ON c.id = a.caja_id"
            " LEFT JOIN proveedor_controles k ON k.id = (SELECT MAX(id) FROM proveedor_controles WHERE cuenta_id = a.id)"));
        if (exec(q)) {
            all.clear();
            while (q.next()) {
                ProviderAccount a;
                a.id = q.value(0).toLongLong();
                a.name = q.value(1).toString();
                a.provider = q.value(2).toString();
                a.registerId = q.value(3).toLongLong();
                a.registerName = q.value(4).toString();
                a.minimum = q.value(5).toLongLong();
                a.balance = q.value(6).toLongLong();
                a.notes = q.value(7).toString();
                a.active = q.value(8).toInt() != 0;
                a.lastCheck = q.value(9).toDateTime();
                a.lastDifference = q.value(10).toLongLong();
                all << a;
            }
            std::sort(all.begin(), all.end(), [](const ProviderAccount &a, const ProviderAccount &b) {
                return QString::localeAwareCompare(a.name, b.name) < 0;
            });
            m_knownAccounts = all;
        }
    }
    if (inactive)
        return all;
    QList<ProviderAccount> inUse;
    for (const ProviderAccount &a : qAsConst(all)) {
        if (a.active)
            inUse << a;
    }
    return inUse;
}

qint64 SqlServiceCatalog::saveAccount(const ProviderAccount &account)
{
    ProviderAccount a = account;
    a.name = a.name.simplified();
    a.provider = a.provider.simplified();
    if (a.name.isEmpty()) {
        m_lastError = tr("Escriba el nombre de la cuenta: la línea o el sistema, por ejemplo Tigo 1 - 0983 338017.");
        return 0;
    }
    if (a.minimum < 0) {
        m_lastError = tr("El mínimo no puede ser negativo.");
        return 0;
    }
    for (const ProviderAccount &other : accounts(true)) {
        if (other.id != a.id && other.name.compare(a.name, Qt::CaseInsensitive) == 0) {
            m_lastError = tr("Ya hay una cuenta %1.").arg(other.name);
            return 0;
        }
    }
    if (!begin())
        return 0;
    QSqlQuery q(db());
    q.prepare(a.id == 0
        ? QStringLiteral("INSERT INTO proveedor_cuentas (nombre, proveedor, caja_id, minimo, notas, activo) VALUES (?, ?, ?, ?, ?, ?)")
        : QStringLiteral("UPDATE proveedor_cuentas SET nombre = ?, proveedor = ?, caja_id = ?, minimo = ?, notas = ?,"
                         " activo = ? WHERE id = ?"));
    q.addBindValue(a.name);
    q.addBindValue(a.provider.isNull() ? QStringLiteral("") : a.provider);
    q.addBindValue(a.registerId > 0 ? QVariant(a.registerId) : QVariant(QVariant::LongLong));
    q.addBindValue(a.minimum);
    q.addBindValue(a.notes.trimmed().isNull() ? QStringLiteral("") : a.notes.trimmed());
    q.addBindValue(a.active ? 1 : 0);
    if (a.id != 0)
        q.addBindValue(a.id);
    if (!exec(q)) {
        rollback();
        return 0;
    }
    const qint64 id = a.id != 0 ? a.id : q.lastInsertId().toLongLong();
    if (a.id == 0 && a.balance != 0) {
        AccountLedger ledger(m_monitor, m_connectionName, &m_lastError, m_users);
        if (!ledger.provider(id, ProviderMovementType::Adjustment, a.balance, 0, tr("Saldo inicial"))) {
            rollback();
            return 0;
        }
    }
    if (!commit())
        return 0;
    if (m_users)
        m_users->audit(a.id != 0 ? QStringLiteral("saldo.modificar") : QStringLiteral("saldo.crear"),
                       QStringLiteral("cuenta_proveedor"), QString::number(id), QString(),
                       tr("%1 (%2), mínimo Gs. %3").arg(a.name, a.provider, AguaraMoney::format(a.minimum)));
    accounts(true);
    return id;
}

bool SqlServiceCatalog::setAccountActive(qint64 id, bool active)
{
    QSqlQuery q(db());
    q.prepare(QStringLiteral("UPDATE proveedor_cuentas SET activo = ? WHERE id = ?"));
    q.addBindValue(active ? 1 : 0);
    q.addBindValue(id);
    if (!exec(q))
        return false;
    if (m_users)
        m_users->audit(active ? QStringLiteral("saldo.reactivar") : QStringLiteral("saldo.baja"),
                       QStringLiteral("cuenta_proveedor"), QString::number(id));
    accounts(true);
    return true;
}

QList<ProviderMovement> SqlServiceCatalog::accountMovements(qint64 id, const QDate &from, const QDate &to) const
{
    QList<ProviderMovement> result;
    QString sql = QStringLiteral(
        "SELECT m.id, m.fecha, m.tipo, m.monto, m.saldo, m.pagado, v.caja_id, v.numero, c.nombre, m.usuario, m.nota"
        " FROM proveedor_movimientos m LEFT JOIN ventas v ON v.id = m.venta_id"
        " LEFT JOIN caja_movimientos cm ON cm.id = m.caja_movimiento_id"
        " LEFT JOIN sesiones_caja s ON s.id = cm.sesion_id LEFT JOIN cajas c ON c.id = s.caja_id"
        " WHERE m.cuenta_id = ?");
    QVariantList values { id };
    if (from.isValid()) {
        sql += QStringLiteral(" AND m.fecha >= ?");
        values << timeValue(from.startOfDay());
    }
    if (to.isValid()) {
        sql += QStringLiteral(" AND m.fecha < ?");
        values << timeValue(to.addDays(1).startOfDay());
    }
    QSqlQuery q(db());
    q.prepare(sql + QStringLiteral(" ORDER BY m.id"));
    for (const QVariant &v : values)
        q.addBindValue(v);
    if (!exec(q))
        return result;
    while (q.next()) {
        ProviderMovement m;
        m.id = q.value(0).toLongLong();
        m.when = q.value(1).toDateTime();
        m.type = q.value(2).toString();
        m.amount = q.value(3).toLongLong();
        m.balance = q.value(4).toLongLong();
        m.paid = q.value(5).toLongLong();
        if (!q.value(7).isNull())
            m.document = tr("Venta %1").arg(AguaraSale::formatNumber(q.value(6).toLongLong(), q.value(7).toLongLong()));
        else
            m.document = q.value(8).toString();
        m.user = q.value(9).toString();
        m.note = q.value(10).toString();
        result << m;
    }
    return result;
}

bool SqlServiceCatalog::addAccountMovement(qint64 id, const char *type, Money amount, Money paid, const QString &note)
{
    const QString kind = QString::fromLatin1(type);
    if (kind == QLatin1String(ProviderMovementType::Payment) || kind == QLatin1String(ProviderMovementType::Commission)) {
        if (amount <= 0 || paid < 0) {
            m_lastError = tr("El monto debe ser mayor que cero.");
            return false;
        }
    } else if (kind == QLatin1String(ProviderMovementType::Adjustment)) {
        if (amount == 0) {
            m_lastError = tr("El ajuste no puede ser cero.");
            return false;
        }
        if (note.trimmed().isEmpty()) {
            m_lastError = tr("Indique el motivo del ajuste.");
            return false;
        }
        paid = 0;
    } else {
        m_lastError = tr("Tipo de movimiento desconocido.");
        return false;
    }
    if (kind != QLatin1String(ProviderMovementType::Payment))
        paid = 0;
    if (!begin())
        return false;
    AccountLedger ledger(m_monitor, m_connectionName, &m_lastError, m_users);
    if (!ledger.provider(id, type, amount, paid, note)) {
        rollback();
        return false;
    }
    if (!commit())
        return false;
    if (m_users)
        m_users->audit(QStringLiteral("saldo.") + kind, QStringLiteral("cuenta_proveedor"), QString::number(id), QString(),
                       tr("Gs. %1 (pagado Gs. %2): %3").arg(AguaraMoney::format(amount), AguaraMoney::format(paid), note.trimmed()));
    accounts(true);
    return true;
}

bool SqlServiceCatalog::checkAccount(qint64 id, Money reported, qint64 sessionId)
{
    QSqlQuery balance(db());
    balance.prepare(QStringLiteral("SELECT saldo, nombre FROM proveedor_cuentas WHERE id = ?"));
    balance.addBindValue(id);
    if (!exec(balance))
        return false;
    if (!balance.next()) {
        m_lastError = tr("Esa cuenta de proveedor no existe.");
        return false;
    }
    const Money system = balance.value(0).toLongLong();
    const QString name = balance.value(1).toString();
    balance.finish();
    const auto user = m_users ? m_users->currentUser() : std::nullopt;
    QSqlQuery q(db());
    q.prepare(QStringLiteral("INSERT INTO proveedor_controles (cuenta_id, sesion_id, sistema, informado, usuario)"
                             " VALUES (?, ?, ?, ?, ?)"));
    q.addBindValue(id);
    q.addBindValue(sessionId > 0 ? QVariant(sessionId) : QVariant(QVariant::LongLong));
    q.addBindValue(system);
    q.addBindValue(reported);
    q.addBindValue(user ? user->username : QString());
    if (!exec(q))
        return false;
    if (m_users && reported != system)
        m_users->audit(QStringLiteral("saldo.control"), QStringLiteral("cuenta_proveedor"), QString::number(id), QString(),
                       tr("%1: informado Gs. %2, sistema Gs. %3").arg(name, AguaraMoney::format(reported), AguaraMoney::format(system)));
    accounts(true);
    return true;
}

QList<BalanceCheck> SqlServiceCatalog::sessionChecks(qint64 sessionId) const
{
    QList<BalanceCheck> result;
    QSqlQuery q(db());
    q.prepare(QStringLiteral("SELECT k.cuenta_id, a.nombre, k.fecha, k.sistema, k.informado, k.usuario"
                             " FROM proveedor_controles k JOIN proveedor_cuentas a ON a.id = k.cuenta_id"
                             " WHERE k.sesion_id = ? ORDER BY k.id"));
    q.addBindValue(sessionId);
    if (!exec(q))
        return result;
    while (q.next()) {
        BalanceCheck c;
        c.accountId = q.value(0).toLongLong();
        c.account = q.value(1).toString();
        c.when = q.value(2).toDateTime();
        c.system = q.value(3).toLongLong();
        c.reported = q.value(4).toLongLong();
        c.user = q.value(5).toString();
        result << c;
    }
    return result;
}

bool SqlServiceCatalog::writeFields(qint64 id, const QList<ServiceField> &fields)
{
    QSqlQuery clear(db());
    clear.prepare(QStringLiteral("DELETE FROM servicio_campos WHERE servicio_id = ?"));
    clear.addBindValue(id);
    if (!exec(clear))
        return false;
    int position = 0;
    for (const ServiceField &field : fields) {
        QSqlQuery q(db());
        q.prepare(QStringLiteral(
            "INSERT INTO servicio_campos (servicio_id, orden, nombre, tipo, obligatorio, minimo, maximo, confirmar)"
            " VALUES (?, ?, ?, ?, ?, ?, ?, ?)"));
        q.addBindValue(id);
        q.addBindValue(++position);
        q.addBindValue(field.name.simplified());
        q.addBindValue(field.type);
        q.addBindValue(field.required ? 1 : 0);
        q.addBindValue(field.minLength);
        q.addBindValue(field.maxLength);
        q.addBindValue(field.confirm ? 1 : 0);
        if (!exec(q))
            return false;
    }
    return true;
}

qint64 SqlServiceCatalog::saveService(const ServiceInfo &service)
{
    if (!valid(service))
        return 0;
    ServiceInfo s = service;
    s.name = s.name.simplified();
    s.category = s.category.simplified();
    // the category as it was first written: "recargas" joins "Recargas"
    for (const QString &known : categories()) {
        if (known.compare(s.category, Qt::CaseInsensitive) == 0)
            s.category = known;
    }

    if (m_monitor->connectionBroken())
        m_monitor->reconnect();
    if (!db().transaction()) {
        m_lastError = AguaraErrors::logAndExplain(db().lastError(), QStringLiteral("BEGIN"));
        return 0;
    }
    m_inTransaction = true;
    QSqlQuery q(db());
    q.prepare(s.id == 0
        ? QStringLiteral("INSERT INTO servicios (nombre, tipo, pago_al_cliente, monto_minimo, monto_maximo, montos,"
                         " cargo_fijo, cargo_tasa, cargo_editable, cargo_iva, comision_fija, comision_tasa, activo,"
                         " cuenta_id, extraccion) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)")
        : QStringLiteral("UPDATE servicios SET nombre = ?, tipo = ?, pago_al_cliente = ?, monto_minimo = ?,"
                         " monto_maximo = ?, montos = ?, cargo_fijo = ?, cargo_tasa = ?, cargo_editable = ?,"
                         " cargo_iva = ?, comision_fija = ?, comision_tasa = ?, activo = ?, cuenta_id = ?,"
                         " extraccion = ? WHERE id = ?"));
    if (s.withdrawal) {
        s.payout = false;
        s.accountId = 0;
    }
    q.addBindValue(s.name);
    q.addBindValue(s.category);
    q.addBindValue(s.payout ? 1 : 0);
    q.addBindValue(s.minAmount);
    q.addBindValue(s.maxAmount);
    const QString amounts = amountsText(s.presetAmounts);
    q.addBindValue(amounts.isEmpty() ? QStringLiteral("") : amounts);     // a null QString binds as NULL
    q.addBindValue(s.feeFixed);
    q.addBindValue(s.feeRate);
    q.addBindValue(s.feeEditable ? 1 : 0);
    q.addBindValue(s.feeVatRate);
    q.addBindValue(s.commissionFixed);
    q.addBindValue(s.commissionRate);
    q.addBindValue(s.active ? 1 : 0);
    q.addBindValue(s.accountId > 0 ? QVariant(s.accountId) : QVariant(QVariant::LongLong));
    q.addBindValue(s.withdrawal ? 1 : 0);
    if (s.id != 0)
        q.addBindValue(s.id);
    const bool wrote = exec(q);
    const qint64 id = s.id != 0 ? s.id : q.lastInsertId().toLongLong();
    if (!wrote || !writeFields(id, s.fields)) {
        m_inTransaction = false;
        db().rollback();
        return 0;
    }
    m_inTransaction = false;
    QSqlDatabase database = db();
    if (!database.commit()) {
        m_lastError = AguaraErrors::logAndExplain(database.lastError(), QStringLiteral("COMMIT"));
        database.rollback();
        return 0;
    }
    if (m_users)
        m_users->audit(s.id != 0 ? QStringLiteral("servicio.modificar") : QStringLiteral("servicio.crear"),
                       QStringLiteral("servicio"), QString::number(id), QString(),
                       tr("%1 (%2): cargo %3, comisión %4").arg(s.name, s.category, AguaraService::describeFee(s),
                                                                 AguaraService::describeCommission(s)));
    services(true);                     // what an outage offers, up to date
    return id;
}

bool SqlServiceCatalog::setServiceActive(qint64 id, bool active)
{
    QSqlQuery q(db());
    q.prepare(QStringLiteral("UPDATE servicios SET activo = ? WHERE id = ?"));
    q.addBindValue(active ? 1 : 0);
    q.addBindValue(id);
    if (!exec(q))
        return false;
    if (m_users)
        m_users->audit(active ? QStringLiteral("servicio.reactivar") : QStringLiteral("servicio.baja"),
                       QStringLiteral("servicio"), QString::number(id));
    services(true);
    return true;
}
