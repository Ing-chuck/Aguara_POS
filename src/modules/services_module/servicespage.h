#ifndef SERVICESPAGE_H
#define SERVICESPAGE_H

#include <interfaces.h>

class AccountsTab;
class MetersTab;
class QCheckBox;
class QLabel;
class QTabWidget;
class QLineEdit;
class QTableWidget;

/// The services the till offers, with what each one charges and earns.
class ServicesPage : public AguaraWidget
{
    Q_OBJECT
public:
    ServicesPage(ServiceCatalog *services, UserService *users, ReportService *reports, ProductService *products,
                 MeterService *meters, QWidget *parent = nullptr);

protected:
    void showEvent(QShowEvent *event) override;

private:
    void reload();
    const ServiceInfo *selected() const;
    void add();
    void editSelected();
    void copySelected();
    void toggleSelected();

    ServiceCatalog *services;
    UserService *users;
    QList<ServiceInfo> list;
    QLineEdit *search;
    QCheckBox *inactive;
    QTableWidget *table;
    QLabel *problem;
    QTabWidget *tabs;
    AccountsTab *accounts;
    MetersTab *counters = nullptr;
};

#endif // SERVICESPAGE_H
