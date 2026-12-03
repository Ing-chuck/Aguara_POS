#ifndef CUSTOMERACCOUNTDIALOG_H
#define CUSTOMERACCOUNTDIALOG_H

#include <interfaces.h>

#include <QDialog>

class QCheckBox;
class QDateEdit;
class QLabel;
class QLineEdit;
class QTableWidget;

/// A customer's account: whether they may buy on account and up to how much,
/// and the statement. Payments and deposits are taken at the till.
class CustomerAccountDialog : public QDialog
{
    Q_OBJECT
public:
    CustomerAccountDialog(CustomerService *customers, UserService *users, const Customer &customer, QWidget *parent);

private:
    void refresh();
    void reloadStatement();
    void saveCredit();
    void adjust();

    CustomerService *customers;
    UserService *users;
    Customer customer;
    QLabel *balance;
    QCheckBox *credit;
    QLineEdit *limit;
    QDateEdit *from;
    QDateEdit *to;
    QTableWidget *table;
    QLabel *message;
};

#endif // CUSTOMERACCOUNTDIALOG_H
