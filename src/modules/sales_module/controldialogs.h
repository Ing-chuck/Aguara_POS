#ifndef CONTROLDIALOGS_H
#define CONTROLDIALOGS_H

#include <interfaces.h>

#include <QDialog>
#include <QHash>
#include <QSet>

class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QTableWidget;

/// Cash from this register to another one that is open. It runs the
/// transfer itself, and stays open with the reason if it is refused.
class TransferDialog : public QDialog
{
    Q_OBJECT
public:
    TransferDialog(CashService *cash, QWidget *parent);
    Money amount() const { return value; }
    QString destination() const;
    void accept() override;

private:
    CashService *cash;
    QList<CashRegister> registers;
    QComboBox *target;
    QLineEdit *amountEdit;
    QLineEdit *reasonEdit;
    QLabel *error;
    Money value = 0;
};

/// Cash from the drawer to a provider: balance bought for a line, or what the
/// store collected for it. What is credited can be more than what is paid.
class ProviderPaymentDialog : public QDialog
{
    Q_OBJECT
public:
    ProviderPaymentDialog(ServiceCatalog *services, CashService *cash, QWidget *parent);
    QString account() const;
    Money paid() const { return paidValue; }
    void accept() override;

private:
    void showBalance();

    ServiceCatalog *services;
    CashService *cash;
    QList<ProviderAccount> accounts;
    QComboBox *accountBox;
    QLabel *balance;
    QLineEdit *paidEdit;
    QLineEdit *creditedEdit;
    QLineEdit *noteEdit;
    QLabel *error;
    Money paidValue = 0;
    bool creditedTouched = false;
};

/// A customer pays their account, or leaves a deposit: in cash or by card or
/// transfer. Runs it, and the module prints the receipt.
class AccountPaymentDialog : public QDialog
{
    Q_OBJECT
public:
    AccountPaymentDialog(CustomerService *customers, SalesService *sales, CashService *cash, UserService *users,
                         qint64 customerId, QWidget *parent);
    qint64 movementId() const { return movement; }
    Customer customer() const { return chosen; }
    Money amount() const { return value; }
    QString method() const;
    QString reference() const;
    void accept() override;

private:
    void pick();
    void showCustomer(const Customer &c);
    void methodChanged();

    CustomerService *customers;
    SalesService *sales;
    CashService *cash;
    UserService *users;
    QList<PaymentMethodInfo> methods;
    Customer chosen;
    QLabel *customerLabel;
    QLabel *balanceLabel;
    QComboBox *methodBox;
    QLineEdit *referenceEdit;
    QLineEdit *amountEdit;
    QLineEdit *noteEdit;
    QLabel *error;
    qint64 movement = 0;
    Money value = 0;
};

/// At closing: what the register's lines and counters show, typed in. Blind
/// like the count: the expected figures go only to the closing sheet.
class ClosingControlsDialog : public QDialog
{
    Q_OBJECT
public:
    ClosingControlsDialog(ServiceCatalog *services, MeterService *meters, qint64 registerId, qint64 sessionId,
                          QWidget *parent);
    /// Anything to check at this register?
    static bool needed(ServiceCatalog *services, MeterService *meters, qint64 registerId);
    void accept() override;

private:
    ServiceCatalog *services;
    MeterService *meters;
    qint64 sessionId;
    QList<ProviderAccount> accounts;
    QList<Meter> counters;
    QHash<qint64, QLineEdit *> balances;
    QHash<qint64, QLineEdit *> readings;
    QHash<qint64, QLineEdit *> owns;
    QSet<qint64> doneAccounts;
    QSet<qint64> doneMeters;
    QLabel *error;
};

/// How expenses are grouped.
class ExpenseCategoriesDialog : public QDialog
{
    Q_OBJECT
public:
    ExpenseCategoriesDialog(CashService *cash, QWidget *parent);

private:
    void reload();
    void add();
    void rename();
    void toggle();

    CashService *cash;
    QList<ExpenseCategory> list;
    QTableWidget *table;
    QLabel *error;
};

/// The till's receipt of an account payment: what the customer takes home.
Receipt accountPaymentReceipt(const StoreInfo &store, const Customer &customer, Money amount, const QString &method,
                              const QString &reference, const QString &registerName, const QString &user);

#endif // CONTROLDIALOGS_H
