#include "servicesfactory.h"
#include "servicespage.h"

#include <version.h>

ServicesFactory::ServicesFactory(QObject *parent) : QObject(parent)
{
}

ModuleInfo ServicesFactory::moduleInfo() const
{
    ModuleInfo info;
    info.id          = "services";
    info.name        = "Servicios";
    info.description = "Recargas, pagos y giros con sus cargos y comisiones; saldos de proveedores y contadores";
    info.version     = VERSION_STRING;
    info.iconName    = "receipt";   // theme icon (AguaraStyle::icon)
    return info;
}

bool ServicesFactory::initialize(AguaraHost *host)
{
    services = host->service<ServiceCatalog>();
    users = host->service<UserService>();
    reports = host->service<ReportService>();
    products = host->service<ProductService>();
    meters = host->service<MeterService>();     // without it, no counters tab
    return services && users && reports && products;
}

QList<PermissionInfo> ServicesFactory::permissions() const
{
    return {
        { modulePermission(QStringLiteral("services")), QStringLiteral("Abrir Servicios"), QStringLiteral("Módulos") },
        { QStringLiteral("servicios.editar"), QStringLiteral("Crear, modificar y dar de baja servicios, sus cargos y comisiones, y las cuentas de proveedores"),
          QStringLiteral("Servicios") },
        { QStringLiteral("servicios.saldos"), QStringLiteral("Registrar pagos, comisiones, ajustes y controles de los saldos de proveedores"),
          QStringLiteral("Servicios") },
        { QStringLiteral("servicios.contadores"), QStringLiteral("Configurar los contadores de las fotocopiadoras y anotar lecturas"),
          QStringLiteral("Servicios") },
    };
}

QWidget *ServicesFactory::createWidget(QWidget *parent)
{
    return new ServicesPage(services, users, reports, products, meters, parent);
}
