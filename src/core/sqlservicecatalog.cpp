#include "sqlservicecatalog.h"
#include "connectionmonitor.h"
#include "errors.h"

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
            " cargo_editable, cargo_iva, comision_fija, comision_tasa, activo FROM servicios"));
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
    else
        return true;
    return false;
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
                         " cargo_fijo, cargo_tasa, cargo_editable, cargo_iva, comision_fija, comision_tasa, activo)"
                         " VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)")
        : QStringLiteral("UPDATE servicios SET nombre = ?, tipo = ?, pago_al_cliente = ?, monto_minimo = ?,"
                         " monto_maximo = ?, montos = ?, cargo_fijo = ?, cargo_tasa = ?, cargo_editable = ?,"
                         " cargo_iva = ?, comision_fija = ?, comision_tasa = ?, activo = ? WHERE id = ?"));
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
