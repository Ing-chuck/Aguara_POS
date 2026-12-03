#ifndef SERVICEDIALOG_H
#define SERVICEDIALOG_H

#include <interfaces.h>

#include <QDialog>

class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QRadioButton;
class QTableWidget;

/// A service: what the customer pays or gets, the fee, the commission, and
/// what the till asks for. An example works the money out as it is typed.
/// Enter moves to the next field: only the button saves.
class ServiceDialog : public QDialog
{
    Q_OBJECT
public:
    ServiceDialog(ServiceCatalog *services, const ServiceInfo &service, QWidget *parent);

protected:
    void keyPressEvent(QKeyEvent *event) override;
    void accept() override;

private:
    QWidget *buildMoney();
    QWidget *buildFields();
    void applyTemplate(int index);
    void addField(const ServiceField &field);
    void removeField();
    void moveField(int step);
    void updateExample();
    /// What the form says. false, with the reason shown, if something doesn't read.
    bool collect(ServiceInfo *out, bool quiet);

    ServiceCatalog *services;
    ServiceInfo original;
    QComboBox *templates = nullptr;
    QLineEdit *name;
    QComboBox *category;
    QRadioButton *collects;
    QRadioButton *pays;
    QRadioButton *withdraws;
    QComboBox *account;
    QLineEdit *minAmount;
    QLineEdit *maxAmount;
    QLineEdit *presets;
    QLineEdit *feeFixed;
    QLineEdit *feeRate;
    QCheckBox *feeEditable;
    QComboBox *feeVat;
    QLineEdit *commissionFixed;
    QLineEdit *commissionRate;
    QLabel *example;
    QTableWidget *fields;
    QLabel *error;
};

#endif // SERVICEDIALOG_H
