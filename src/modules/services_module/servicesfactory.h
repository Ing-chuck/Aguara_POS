#ifndef SERVICESFACTORY_H
#define SERVICESFACTORY_H

#include <interfaces.h>

#include <QObject>

/// Plugin root object: the page where services are set up. The till sells them.
class ServicesFactory : public QObject,
                        public AguaraModuleInterface,
                        public WidgetModuleInterface,
                        public PermissionProvider
{
    Q_OBJECT
    Q_PLUGIN_METADATA(IID AguaraModuleInterface_iid FILE "module.json")
    Q_INTERFACES(AguaraModuleInterface WidgetModuleInterface PermissionProvider)

public:
    explicit ServicesFactory(QObject *parent = nullptr);

    ModuleInfo moduleInfo() const override;
    bool initialize(AguaraHost *host) override;
    QWidget *createWidget(QWidget *parent = nullptr) override;
    QList<PermissionInfo> permissions() const override;

private:
    ServiceCatalog *services = nullptr;
    UserService *users = nullptr;
    ReportService *reports = nullptr;
    ProductService *products = nullptr;
    MeterService *meters = nullptr;
};

#endif // SERVICESFACTORY_H
