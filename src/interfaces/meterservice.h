#ifndef METERSERVICE_H
#define METERSERVICE_H

#include "apiversion.h"
#include "aguara_global.h"

#include <QDateTime>
#include <QList>
#include <QString>
#include <QStringList>
#include <QtPlugin>

#include <optional>

/// A machine that counts what it does: a photocopier, a printer. Its counter
/// is read now and then, and what it made between two readings is compared
/// with what was sold of its articles.
struct Meter {
    qint64      id = 0;
    QString     name;               ///< "Toshiba 2060"
    qint64      registerId = 0;     ///< the register that reads it at closing; 0: none
    QString     registerName;
    QStringList articles;           ///< codes of what it makes: one unit sold, one copy
    bool        active = true;
    qint64      lastReading = -1;   ///< -1: never read
    QDateTime   lastReadingAt;
};

/// From one reading to the next.
struct MeterCheck {
    qint64    meterId = 0;
    QString   meter;
    QDateTime from;                 ///< the reading before
    QDateTime to;
    qint64    start = 0;
    qint64    end = 0;
    qint64    sold = 0;             ///< units of its articles sold in between, less returns
    qint64    own = 0;              ///< the store's own copies and spoiled ones, as declared
    QString   user;
    QString   note;

    qint64 made() const { return end - start; }
    /// Above zero: copies made that nobody paid for.
    qint64 difference() const { return made() - sold - own; }
};

/// The counters. Provided by the core. Every method returns false, 0 or
/// nothing on failure, with the reason in lastError().
class MeterService {
public:
    virtual ~MeterService() = default;

    /// By name. Without `inactive`, those in use.
    virtual QList<Meter> meters(bool inactive = false) const = 0;
    /// New (id 0) or changed. Check servicios.contadores first.
    virtual qint64 saveMeter(const Meter &meter) = 0;
    virtual bool setMeterActive(qint64 id, bool active) = 0;
    /// What the counter shows now: never less than the last reading. `own`:
    /// copies since the last reading that nobody pays for. `sessionId`: the
    /// closing it was read at, or 0. Returns the check against the reading
    /// before; the first reading has nothing to compare (start == end).
    virtual std::optional<MeterCheck> addReading(qint64 meterId, qint64 value, qint64 own, qint64 sessionId,
                                                 const QString &note) = 0;
    /// Every pair of readings between two dates (invalid: no limit), of one
    /// meter or all (0), oldest first.
    virtual QList<MeterCheck> checks(const QDate &from, const QDate &to, qint64 meterId = 0) const = 0;
    /// The readings taken at a closing, each against the one before.
    virtual QList<MeterCheck> sessionChecks(qint64 sessionId) const = 0;

    virtual QString lastError() const = 0;
};

#define MeterService_iid "org.AguaraPOS.MeterService/" AGUARA_API_VERSION
Q_DECLARE_INTERFACE(MeterService, MeterService_iid)

#endif // METERSERVICE_H
