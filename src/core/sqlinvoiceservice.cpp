#include "sqlinvoiceservice.h"
#include "connectionmonitor.h"

#include <userservice.h>

#include <QSqlQuery>
#include <QVariant>

#include <algorithm>

namespace {

QString describe(const Timbrado &t)
{
    return QStringLiteral("%1 %2-%3 del %4 al %5, %6 a %7, caja %8")
        .arg(t.number, t.establishment, t.point, t.validFrom.toString(QStringLiteral("dd/MM/yyyy")),
             t.validTo.toString(QStringLiteral("dd/MM/yyyy")))
        .arg(t.first).arg(t.last).arg(t.registerId);
}

} // namespace

SqlInvoiceService::SqlInvoiceService(ConnectionMonitor *monitor, QObject *parent)
    : QObject(parent), m_monitor(monitor), m_connectionName(monitor->connectionName())
{
}

QSqlDatabase SqlInvoiceService::db() const
{
    return QSqlDatabase::database(m_connectionName, false);
}

bool SqlInvoiceService::exec(QSqlQuery &q) const
{
    if (m_monitor->exec(q, false))
        return true;
    m_lastError = m_monitor->lastError();
    return false;
}

QList<Timbrado> SqlInvoiceService::timbrados(bool inactive) const
{
    if (m_monitor->isConnected()) {
        QSqlQuery q(db());
        q.setForwardOnly(true);
        q.prepare(QStringLiteral(
            "SELECT t.id, t.numero, t.inicio, t.fin, t.establecimiento, t.punto, t.desde, t.hasta, t.ultimo, t.caja_id,"
            " c.nombre, t.direccion, t.activo FROM timbrados t JOIN cajas c ON c.id = t.caja_id"
            " ORDER BY t.inicio DESC, t.id DESC"));
        if (exec(q)) {
            QList<Timbrado> read;
            while (q.next()) {
                Timbrado t;
                t.id = q.value(0).toLongLong();
                t.number = q.value(1).toString();
                t.validFrom = q.value(2).toDate();
                t.validTo = q.value(3).toDate();
                t.establishment = q.value(4).toString();
                t.point = q.value(5).toString();
                t.first = q.value(6).toLongLong();
                t.last = q.value(7).toLongLong();
                t.lastUsed = q.value(8).toLongLong();
                t.registerId = q.value(9).toLongLong();
                t.registerName = q.value(10).toString();
                t.address = q.value(11).toString();
                t.active = q.value(12).toInt() != 0;
                read << t;
            }
            // A number printed during an outage, not yet in the database, isn't forgotten
            for (Timbrado &t : read) {
                if (const std::optional<Timbrado> before = known(t.id))
                    t.lastUsed = qMax(t.lastUsed, before->lastUsed);
            }
            m_known = read;
        }
    }
    QList<Timbrado> result;
    for (const Timbrado &t : qAsConst(m_known)) {
        if (inactive || t.active)
            result << t;
    }
    return result;
}

std::optional<Timbrado> SqlInvoiceService::known(qint64 id) const
{
    const auto found = std::find_if(m_known.cbegin(), m_known.cend(), [id](const Timbrado &t) { return t.id == id; });
    if (found == m_known.cend())
        return std::nullopt;
    return *found;
}

void SqlInvoiceService::noteUsed(qint64 id, qint64 number)
{
    for (Timbrado &t : m_known) {
        if (t.id == id)
            t.lastUsed = qMax(t.lastUsed, number);
    }
}

qint64 SqlInvoiceService::saveTimbrado(const Timbrado &given)
{
    Timbrado t = given;
    t.number = t.number.trimmed();
    t.establishment = t.establishment.trimmed();
    t.point = t.point.trimmed();
    t.address = t.address.trimmed();
    const QString wrong = AguaraInvoice::check(t);
    if (!wrong.isEmpty()) {
        m_lastError = wrong;
        return 0;
    }
    if (!m_monitor->isConnected()) {
        m_lastError = tr("Sin conexión con el servidor: los timbrados se cargan cuando vuelva.");
        return 0;
    }

    std::optional<Timbrado> before;
    if (t.id != 0) {
        timbrados(true);
        before = known(t.id);
        if (!before) {
            m_lastError = tr("El timbrado no existe.");
            return 0;
        }
        // What is printed on facturas already issued can't change under them
        if (before->used()) {
            if (t.number != before->number || t.establishment != before->establishment || t.point != before->point
                || t.first != before->first || t.validFrom != before->validFrom || t.registerId != before->registerId) {
                m_lastError = tr("El timbrado ya imprimió facturas: solo se pueden cambiar el fin de la vigencia, "
                                 "el último número, la dirección y si está en uso.");
                return 0;
            }
            if (t.last < before->lastUsed) {
                m_lastError = tr("El último número no puede ser menor que la última factura impresa (%1).")
                                  .arg(before->lastUsed);
                return 0;
            }
        }
    }

    QSqlQuery twice(db());
    twice.prepare(QStringLiteral("SELECT id FROM timbrados WHERE id <> ? AND numero = ? AND establecimiento = ? AND punto = ?"));
    twice.addBindValue(t.id);
    twice.addBindValue(t.number);
    twice.addBindValue(t.establishment);
    twice.addBindValue(t.point);
    if (!exec(twice))
        return 0;
    if (twice.next()) {
        m_lastError = tr("Ese timbrado ya está cargado para el punto %1-%2.").arg(t.establishment, t.point);
        return 0;
    }
    twice.finish();

    // The same point of sale can't be given twice for overlapping numbers and days
    QSqlQuery clash(db());
    clash.prepare(QStringLiteral(
        "SELECT numero FROM timbrados WHERE id <> ? AND activo = 1 AND establecimiento = ? AND punto = ?"
        " AND inicio <= ? AND fin >= ? AND desde <= ? AND hasta >= ?"));
    clash.addBindValue(t.id);
    clash.addBindValue(t.establishment);
    clash.addBindValue(t.point);
    clash.addBindValue(t.validTo.toString(Qt::ISODate));
    clash.addBindValue(t.validFrom.toString(Qt::ISODate));
    clash.addBindValue(t.last);
    clash.addBindValue(t.first);
    if (!exec(clash))
        return 0;
    if (clash.next() && t.active) {
        m_lastError = tr("El punto %1-%2 ya tiene esos números en el timbrado %3, en las mismas fechas.")
                          .arg(t.establishment, t.point, clash.value(0).toString());
        return 0;
    }
    clash.finish();

    QSqlQuery q(db());
    if (t.id == 0) {
        q.prepare(QStringLiteral(
            "INSERT INTO timbrados (numero, inicio, fin, establecimiento, punto, desde, hasta, ultimo, caja_id, direccion,"
            " activo) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)"));
        q.addBindValue(t.number);
        q.addBindValue(t.validFrom.toString(Qt::ISODate));
        q.addBindValue(t.validTo.toString(Qt::ISODate));
        q.addBindValue(t.establishment);
        q.addBindValue(t.point);
        q.addBindValue(t.first);
        q.addBindValue(t.last);
        q.addBindValue(t.first - 1);
        q.addBindValue(t.registerId);
        q.addBindValue(t.address.isNull() ? QStringLiteral("") : t.address);
        q.addBindValue(t.active ? 1 : 0);
    } else {
        // `ultimo` follows a new first number only while nothing was printed
        q.prepare(QStringLiteral(
            "UPDATE timbrados SET numero = ?, inicio = ?, fin = ?, establecimiento = ?, punto = ?, desde = ?, hasta = ?,"
            " ultimo = CASE WHEN ultimo < desde THEN ? ELSE ultimo END, caja_id = ?, direccion = ?, activo = ?"
            " WHERE id = ?"));
        q.addBindValue(t.number);
        q.addBindValue(t.validFrom.toString(Qt::ISODate));
        q.addBindValue(t.validTo.toString(Qt::ISODate));
        q.addBindValue(t.establishment);
        q.addBindValue(t.point);
        q.addBindValue(t.first);
        q.addBindValue(t.last);
        q.addBindValue(t.first - 1);
        q.addBindValue(t.registerId);
        q.addBindValue(t.address.isNull() ? QStringLiteral("") : t.address);
        q.addBindValue(t.active ? 1 : 0);
        q.addBindValue(t.id);
    }
    if (!exec(q))
        return 0;
    const qint64 id = t.id != 0 ? t.id : q.lastInsertId().toLongLong();
    if (m_users)
        m_users->audit(t.id != 0 ? QStringLiteral("timbrado.modificar") : QStringLiteral("timbrado.crear"),
                       QStringLiteral("timbrado"), QString::number(id),
                       before ? describe(*before) : QString(), describe(t));
    timbrados(true);
    return id;
}

bool SqlInvoiceService::setTimbradoActive(qint64 id, bool active)
{
    timbrados(true);
    std::optional<Timbrado> t = known(id);
    if (!t) {
        m_lastError = tr("El timbrado no existe.");
        return false;
    }
    t->active = active;
    if (active)
        return saveTimbrado(*t) != 0;       // checked again: it could clash
    QSqlQuery q(db());
    q.prepare(QStringLiteral("UPDATE timbrados SET activo = 0 WHERE id = ?"));
    q.addBindValue(id);
    if (!exec(q))
        return false;
    if (m_users)
        m_users->audit(QStringLiteral("timbrado.baja"), QStringLiteral("timbrado"), QString::number(id));
    timbrados(true);
    return true;
}

QList<CashRegister> SqlInvoiceService::registers() const
{
    QList<CashRegister> result;
    QSqlQuery q(db());
    q.prepare(QStringLiteral("SELECT id, nombre, puesto FROM cajas ORDER BY id"));
    if (!exec(q))
        return result;
    while (q.next()) {
        CashRegister r;
        r.id = q.value(0).toLongLong();
        r.name = q.value(1).toString();
        r.station = q.value(2).toString();
        result << r;
    }
    return result;
}

std::optional<Timbrado> SqlInvoiceService::currentTimbrado(qint64 registerId, const QDate &day) const
{
    // newest first: the latest that is valid wins
    for (const Timbrado &t : timbrados()) {
        if (t.registerId == registerId && t.validOn(day) && t.left() > 0)
            return t;
    }
    return std::nullopt;
}
