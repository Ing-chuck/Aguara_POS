#ifndef BALANCETABS_H
#define BALANCETABS_H

#include <interfaces.h>

#include <QDialog>
#include <QWidget>

class QComboBox;
class QDateEdit;
class QLabel;
class QLineEdit;
class QPlainTextEdit;
class QTableWidget;

/// The providers' lines and accounts with a balance: what each has, what it
/// should have at least, and how it moved.
class AccountsTab : public QWidget
{
    Q_OBJECT
public:
    AccountsTab(ServiceCatalog *services, UserService *users, ReportService *reports, QWidget *parent = nullptr);
    void reload();

private:
    const ProviderAccount *selected() const;
    void add();
    void editSelected();
    void showMovements();
    void addMoney(const char *type);
    void check();
    void toggle();
    void say(const char *role, const QString &text);

    ServiceCatalog *services;
    UserService *users;
    ReportService *reports;
    QList<ProviderAccount> list;
    QTableWidget *table;
    QLabel *message;
};

/// One account: its name, provider, register and minimum.
class AccountDialog : public QDialog
{
    Q_OBJECT
public:
    AccountDialog(ServiceCatalog *services, ReportService *reports, const ProviderAccount &account, QWidget *parent);
    void accept() override;

private:
    ServiceCatalog *services;
    ProviderAccount account;
    QLineEdit *name;
    QComboBox *provider;
    QComboBox *registerBox;
    QLineEdit *minimum;
    QLineEdit *opening = nullptr;
    QPlainTextEdit *notes;
    QLabel *error;
};

/// A payment from the bank, a commission credited, or an adjustment.
class AccountMoneyDialog : public QDialog
{
    Q_OBJECT
public:
    AccountMoneyDialog(ServiceCatalog *services, const ProviderAccount &account, const char *type, QWidget *parent);
    void accept() override;

private:
    ServiceCatalog *services;
    ProviderAccount account;
    const char *type;
    QLineEdit *amount;
    QLineEdit *paid = nullptr;
    QLineEdit *note;
    QLabel *error;
};

/// An account's ledger between two dates.
class AccountMovementsDialog : public QDialog
{
    Q_OBJECT
public:
    AccountMovementsDialog(ServiceCatalog *services, const ProviderAccount &account, QWidget *parent);

private:
    void reload();

    ServiceCatalog *services;
    ProviderAccount account;
    QDateEdit *from;
    QDateEdit *to;
    QTableWidget *table;
};

/// The copiers and printers with a counter.
class MetersTab : public QWidget
{
    Q_OBJECT
public:
    MetersTab(MeterService *meters, ProductService *products, UserService *users, ReportService *reports,
              QWidget *parent = nullptr);
    void reload();

private:
    const Meter *selected() const;
    void add();
    void editSelected();
    void read();
    void toggle();
    void say(const char *role, const QString &text);

    MeterService *meters;
    ProductService *products;
    UserService *users;
    ReportService *reports;
    QList<Meter> list;
    QTableWidget *table;
    QLabel *message;
};

/// One counter: the machine, its register and the articles it makes.
class MeterDialog : public QDialog
{
    Q_OBJECT
public:
    MeterDialog(MeterService *meters, ProductService *products, ReportService *reports, const Meter &meter,
                QWidget *parent);
    void accept() override;

private:
    void describe();

    MeterService *meters;
    ProductService *products;
    Meter meter;
    QLineEdit *name;
    QComboBox *registerBox;
    QLineEdit *articles;
    QLabel *found;
    QLabel *error;
};

#endif // BALANCETABS_H
