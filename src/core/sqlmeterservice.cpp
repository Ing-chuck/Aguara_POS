#include "sqlmeterservice.h"
#include "connectionmonitor.h"
#include "errors.h"

#include <quantity.h>
#include <salesservice.h>
#include <userservice.h>

#include <QSqlError>
#include <QSqlQuery>

#include <algorithm>

SqlMeterService::SqlMeterService(ConnectionMonitor *monitor, QObject *parent)
    : QObject(parent), m_monitor(monitor), m_connectionName(monitor->connectionName())
{
}

QSqlDatabase SqlMeterService::db() const
{
    return QSqlDatabase::database(m_connectionName, false);
}

bool SqlMeterService::exec(QSqlQuery &q) const
{
    if (m_monitor->exec(q, m_inTransaction))
        return true;
    m_lastError = m_monitor->lastError();
    return false;
}

QVariant SqlMeterService::timeValue(const QDateTime &when) const
{
    if (m_monitor->isPostgres())
        return when;
    return when.toString(QStringLiteral("yyyy-MM-ddTHH:mm:ss"));
}

QList<Meter> SqlMeterService::meters(bool inactive) const
{
    QList<Meter> result;
    QSqlQuery q(db());
    q.prepare(QStringLiteral(
        "SELECT m.id, m.nombre, m.caja_id, c.nombre, m.activo, l.valor, l.fecha FROM contadores m"
        " LEFT JOIN cajas c ON c.id = m.caja_id"
        " LEFT JOIN contador_lecturas l ON l.id = (SELECT MAX(id) FROM contador_lecturas WHERE contador_id = m.id)")
        + (inactive ? QString() : QStringLiteral(" WHERE m.activo = 1")));
    if (!exec(q))
        return result;
    while (q.next()) {
        Meter m;
        m.id = q.value(0).toLongLong();
        m.name = q.value(1).toString();
        m.registerId = q.value(2).toLongLong();
        m.registerName = q.value(3).toString();
        m.active = q.value(4).toInt() != 0;
        m.lastReading = q.value(5).isNull() ? -1 : q.value(5).toLongLong();
        m.lastReadingAt = q.value(6).toDateTime();
        result << m;
    }
    q.finish();
    QSqlQuery articles(db());
    articles.prepare(QStringLiteral("SELECT contador_id, producto_codigo FROM contador_productos ORDER BY producto_codigo"));
    if (exec(articles)) {
        while (articles.next()) {
            for (Meter &m : result) {
                if (m.id == articles.value(0).toLongLong())
                    m.articles << articles.value(1).toString();
            }
        }
    }
    std::sort(result.begin(), result.end(), [](const Meter &a, const Meter &b) {
        return QString::localeAwareCompare(a.name, b.name) < 0;
    });
    return result;
}

qint64 SqlMeterService::saveMeter(const Meter &meter)
{
    const QString name = meter.name.simplified();
    if (name.isEmpty()) {
        m_lastError = tr("Escriba el nombre del contador: la máquina, por ejemplo Toshiba 2060.");
        return 0;
    }
    if (meter.articles.isEmpty()) {
        m_lastError = tr("Elija al menos un artículo: lo que se vende de lo que hace la máquina.");
        return 0;
    }
    for (const Meter &other : meters(true)) {
        if (other.id != meter.id && other.name.compare(name, Qt::CaseInsensitive) == 0) {
            m_lastError = tr("Ya hay un contador %1.").arg(other.name);
            return 0;
        }
    }
    for (const QString &code : meter.articles) {
        QSqlQuery found(db());
        found.prepare(QStringLiteral("SELECT 1 FROM productos WHERE codigo = ?"));
        found.addBindValue(code);
        if (!exec(found))
            return 0;
        if (!found.next()) {
            m_lastError = tr("El artículo %1 no existe.").arg(code);
            return 0;
        }
    }

    if (m_monitor->connectionBroken())
        m_monitor->reconnect();
    if (!db().transaction()) {
        m_lastError = AguaraErrors::logAndExplain(db().lastError(), QStringLiteral("BEGIN"));
        return 0;
    }
    m_inTransaction = true;
    const auto fail = [this]() {
        m_inTransaction = false;
        db().rollback();
        return qint64(0);
    };
    QSqlQuery q(db());
    q.prepare(meter.id == 0 ? QStringLiteral("INSERT INTO contadores (nombre, caja_id, activo) VALUES (?, ?, ?)")
                            : QStringLiteral("UPDATE contadores SET nombre = ?, caja_id = ?, activo = ? WHERE id = ?"));
    q.addBindValue(name);
    q.addBindValue(meter.registerId > 0 ? QVariant(meter.registerId) : QVariant(QVariant::LongLong));
    q.addBindValue(meter.active ? 1 : 0);
    if (meter.id != 0)
        q.addBindValue(meter.id);
    if (!exec(q))
        return fail();
    const qint64 id = meter.id != 0 ? meter.id : q.lastInsertId().toLongLong();
    QSqlQuery clear(db());
    clear.prepare(QStringLiteral("DELETE FROM contador_productos WHERE contador_id = ?"));
    clear.addBindValue(id);
    if (!exec(clear))
        return fail();
    QStringList done;
    for (const QString &code : meter.articles) {
        if (done.contains(code))
            continue;
        done << code;
        QSqlQuery add(db());
        add.prepare(QStringLiteral("INSERT INTO contador_productos (contador_id, producto_codigo) VALUES (?, ?)"));
        add.addBindValue(id);
        add.addBindValue(code);
        if (!exec(add))
            return fail();
    }
    m_inTransaction = false;
    QSqlDatabase database = db();
    if (!database.commit()) {
        m_lastError = AguaraErrors::logAndExplain(database.lastError(), QStringLiteral("COMMIT"));
        database.rollback();
        return 0;
    }
    if (m_users)
        m_users->audit(meter.id != 0 ? QStringLiteral("contador.modificar") : QStringLiteral("contador.crear"),
                       QStringLiteral("contador"), QString::number(id), QString(),
                       tr("%1: %2").arg(name, done.join(QStringLiteral(", "))));
    return id;
}

bool SqlMeterService::setMeterActive(qint64 id, bool active)
{
    QSqlQuery q(db());
    q.prepare(QStringLiteral("UPDATE contadores SET activo = ? WHERE id = ?"));
    q.addBindValue(active ? 1 : 0);
    q.addBindValue(id);
    if (!exec(q))
        return false;
    if (m_users)
        m_users->audit(active ? QStringLiteral("contador.reactivar") : QStringLiteral("contador.baja"),
                       QStringLiteral("contador"), QString::number(id));
    return true;
}

QList<SqlMeterService::Reading> SqlMeterService::readings(qint64 meterId) const
{
    QList<Reading> result;
    QSqlQuery q(db());
    q.prepare(QStringLiteral(
        "SELECT l.id, l.contador_id, m.nombre, l.fecha, l.valor, l.propias, l.sesion_id, l.usuario, l.nota"
        " FROM contador_lecturas l JOIN contadores m ON m.id = l.contador_id")
        + (meterId != 0 ? QStringLiteral(" WHERE l.contador_id = ?") : QString())
        + QStringLiteral(" ORDER BY l.contador_id, l.id"));
    if (meterId != 0)
        q.addBindValue(meterId);
    if (!exec(q))
        return result;
    while (q.next()) {
        Reading r;
        r.id = q.value(0).toLongLong();
        r.meterId = q.value(1).toLongLong();
        r.meter = q.value(2).toString();
        r.when = q.value(3).toDateTime();
        r.value = q.value(4).toLongLong();
        r.own = q.value(5).toLongLong();
        r.sessionId = q.value(6).toLongLong();
        r.user = q.value(7).toString();
        r.note = q.value(8).toString();
        result << r;
    }
    return result;
}

qint64 SqlMeterService::sold(qint64 meterId, const QDateTime &from, const QDateTime &to) const
{
    Quantity units = 0;
    QSqlQuery sales(db());
    sales.prepare(QStringLiteral(
        "SELECT CAST(COALESCE(SUM(i.cantidad), 0) AS BIGINT) FROM ventas_items i JOIN ventas v ON v.id = i.venta_id"
        " WHERE v.estado = ? AND v.fecha > ? AND v.fecha <= ?"
        " AND i.producto_codigo IN (SELECT producto_codigo FROM contador_productos WHERE contador_id = ?)"));
    sales.addBindValue(QString::fromLatin1(SaleState::Paid));
    sales.addBindValue(timeValue(from));
    sales.addBindValue(timeValue(to));
    sales.addBindValue(meterId);
    if (exec(sales) && sales.next())
        units += sales.value(0).toLongLong();
    QSqlQuery back(db());
    back.prepare(QStringLiteral(
        "SELECT CAST(COALESCE(SUM(i.cantidad), 0) AS BIGINT) FROM devoluciones_items i"
        " JOIN devoluciones d ON d.id = i.devolucion_id WHERE d.fecha > ? AND d.fecha <= ?"
        " AND i.producto_codigo IN (SELECT producto_codigo FROM contador_productos WHERE contador_id = ?)"));
    back.addBindValue(timeValue(from));
    back.addBindValue(timeValue(to));
    back.addBindValue(meterId);
    if (exec(back) && back.next())
        units -= back.value(0).toLongLong();
    return (units + AguaraQuantity::One / 2) / AguaraQuantity::One;
}

MeterCheck SqlMeterService::check(const Reading &current, const Reading *previous) const
{
    MeterCheck c;
    c.meterId = current.meterId;
    c.meter = current.meter;
    c.to = current.when;
    c.end = current.value;
    c.own = current.own;
    c.user = current.user;
    c.note = current.note;
    if (previous) {
        c.from = previous->when;
        c.start = previous->value;
        c.sold = sold(current.meterId, previous->when, current.when);
    } else {
        c.from = current.when;
        c.start = current.value;
        c.own = 0;
    }
    return c;
}

std::optional<MeterCheck> SqlMeterService::addReading(qint64 meterId, qint64 value, qint64 own, qint64 sessionId,
                                                      const QString &note)
{
    if (value < 0 || own < 0) {
        m_lastError = tr("El contador y las copias propias no pueden ser negativos.");
        return std::nullopt;
    }
    const QList<Meter> all = meters(true);
    const auto meter = std::find_if(all.cbegin(), all.cend(), [meterId](const Meter &m) { return m.id == meterId; });
    if (meter == all.cend() || !meter->active) {
        m_lastError = tr("Ese contador no existe o está de baja.");
        return std::nullopt;
    }
    if (value < meter->lastReading) {
        m_lastError = tr("%1 no puede marcar menos que la lectura anterior (%2). Revise el número; si la máquina "
                         "cambió, dé de alta un contador nuevo.").arg(meter->name).arg(meter->lastReading);
        return std::nullopt;
    }
    const auto user = m_users ? m_users->currentUser() : std::nullopt;
    QSqlQuery q(db());
    q.prepare(QStringLiteral("INSERT INTO contador_lecturas (contador_id, valor, propias, sesion_id, usuario, nota)"
                             " VALUES (?, ?, ?, ?, ?, ?)"));
    q.addBindValue(meterId);
    q.addBindValue(value);
    q.addBindValue(own);
    q.addBindValue(sessionId > 0 ? QVariant(sessionId) : QVariant(QVariant::LongLong));
    q.addBindValue(user ? user->username : QString());
    q.addBindValue(note.trimmed().isNull() ? QStringLiteral("") : note.trimmed());
    if (!exec(q))
        return std::nullopt;
    const qint64 id = q.lastInsertId().toLongLong();
    const QList<Reading> list = readings(meterId);
    for (int i = 0; i < list.size(); ++i) {
        if (list.at(i).id != id)
            continue;
        const MeterCheck c = check(list.at(i), i > 0 ? &list.at(i - 1) : nullptr);
        if (m_users && c.difference() != 0 && i > 0)
            m_users->audit(QStringLiteral("contador.lectura"), QStringLiteral("contador"), QString::number(meterId),
                           QString(), tr("%1: hizo %2, vendidas %3, propias %4, diferencia %5")
                                          .arg(c.meter).arg(c.made()).arg(c.sold).arg(c.own).arg(c.difference()));
        return c;
    }
    m_lastError = tr("No se encontró la lectura recién anotada.");
    return std::nullopt;
}

QList<MeterCheck> SqlMeterService::checks(const QDate &from, const QDate &to, qint64 meterId) const
{
    QList<MeterCheck> result;
    const QList<Reading> list = readings(meterId);
    for (int i = 1; i < list.size(); ++i) {
        const Reading &r = list.at(i);
        if (list.at(i - 1).meterId != r.meterId)
            continue;
        if ((from.isValid() && r.when.date() < from) || (to.isValid() && r.when.date() > to))
            continue;
        result << check(r, &list.at(i - 1));
    }
    std::stable_sort(result.begin(), result.end(), [](const MeterCheck &a, const MeterCheck &b) { return a.to < b.to; });
    return result;
}

QList<MeterCheck> SqlMeterService::sessionChecks(qint64 sessionId) const
{
    QList<MeterCheck> result;
    const QList<Reading> list = readings(0);
    for (int i = 0; i < list.size(); ++i) {
        const Reading &r = list.at(i);
        if (r.sessionId != sessionId)
            continue;
        const bool hasPrevious = i > 0 && list.at(i - 1).meterId == r.meterId;
        result << check(r, hasPrevious ? &list.at(i - 1) : nullptr);
    }
    return result;
}
