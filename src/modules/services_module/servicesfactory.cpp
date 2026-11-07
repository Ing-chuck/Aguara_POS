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
    info.description = "Recargas, pagos de servicios y giros: lo que pide cada uno, sus cargos y comisiones";
    info.version     = VERSION_STRING;
    info.iconName    = "receipt";   // theme icon (AguaraStyle::icon)
    return info;
}

bool ServicesFactory::initialize(AguaraHost *host)
{
    services = host->service<ServiceCatalog>();
    users = host->service<UserService>();
    return services && users;
}

QList<PermissionInfo> ServicesFactory::permissions() const
{
    return {
        { modulePermission(QStringLiteral("services")), QStringLiteral("Abrir Servicios"), QStringLiteral("Módulos") },
        { QStringLiteral("servicios.editar"), QStringLiteral("Crear, modificar y dar de baja servicios, sus cargos y comisiones"),
          QStringLiteral("Servicios") },
    };
}

QWidget *ServicesFactory::createWidget(QWidget *parent)
{
    return new ServicesPage(services, users, parent);
}
