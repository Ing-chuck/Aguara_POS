#ifndef SERVICEDIALOGS_H
#define SERVICEDIALOGS_H

#include <interfaces.h>

#include <QDialog>

class QLabel;
class QLineEdit;
class QListWidget;

/// The first step of selling a service: its type on the left, the services of
/// that type on the right. Typing looks in all of them. Enter takes the one
/// marked.
class ServicePickDialog : public QDialog
{
    Q_OBJECT
public:
    ServicePickDialog(const QList<ServiceInfo> &services, QWidget *parent);
    ServiceInfo chosen() const;

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    void showCategory();
    void accept() override;

    QList<ServiceInfo> all;
    QList<int> shown;               // indexes into `all`
    QLineEdit *search;
    QListWidget *categoryList;
    QListWidget *serviceList;
    int picked = -1;
};

/// The second step: what this service asks for, the amount and the fee. Enter
/// goes on to the next field, and on the last one adds the service. Given a
/// charge, it changes that one.
class ServiceFormDialog : public QDialog
{
    Q_OBJECT
public:
    ServiceFormDialog(const ServiceInfo &service, const ServiceCharge *existing, QWidget *parent);
    ServiceCharge charge() const { return result; }

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    void accept() override;
    void update();
    bool readAmount(Money *amount) const;
    bool readFee(Money amount, Money *fee) const;

    ServiceInfo service;
    QList<QLineEdit *> values;      // one per field
    QList<QLineEdit *> repeats;     // the second typing, or nullptr
    QList<QLineEdit *> order;       // where Enter goes next
    QLineEdit *amountEdit;
    QLineEdit *feeEdit = nullptr;   // only if the cashier may change it
    QLabel *feeLabel;
    QLabel *summary;
    QLabel *error;
    bool feeTouched = false;
    ServiceCharge result;
};

/// A sale below zero: services paid out are more than what the customer
/// buys. It says how much cash to hand over.
class PayoutDialog : public QDialog
{
    Q_OBJECT
public:
    PayoutDialog(Money exact, Money handOut, QWidget *parent);
};

#endif // SERVICEDIALOGS_H
