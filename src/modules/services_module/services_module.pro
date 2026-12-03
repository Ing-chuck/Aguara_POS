# The name puts it after Promociones: modules load by file name and that order
# gives the Ctrl+1, Ctrl+2... shortcuts, so the others keep theirs.
TARGET = modulo_ventas_servicios
include(../module.pri)

SOURCES   += servicedialog.cpp \
             balancetabs.cpp \
             servicesfactory.cpp \
             servicespage.cpp
HEADERS   += servicedialog.h \
             balancetabs.h \
             servicesfactory.h \
             servicespage.h
DISTFILES += module.json
