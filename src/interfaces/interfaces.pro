include($$AGUARA_SRC_ROOT/aguara.pri)

TEMPLATE = lib
TARGET   = aguara_interfaces
QT      += core gui widgets svg
DEFINES += AGUARA_INTERFACES_LIBRARY

# The import library goes to lib/ (linking); the DLL goes next to aguara.exe.
DESTDIR    = $$AGUARA_LIB_DIR
DLLDESTDIR = $$AGUARA_BIN_DIR

SOURCES += aguarastyle.cpp \
           barcode.cpp \
           interfaces.cpp \
           money.cpp \
           promotionservice.cpp \
           quantity.cpp \
           salesservice.cpp \
           customerservice.cpp \
           customerdialog.cpp \
           formcheck.cpp \
           livesearch.cpp \
           returnservice.cpp \
           servicecatalog.cpp \
           invoiceservice.cpp \
           cashservice.cpp \
           reportservice.cpp
HEADERS += aguara_global.h \
           aguarastyle.h \
           aguarahost.h \
           barcode.h \
           cashservice.h \
           customerdialog.h \
           formcheck.h \
           livesearch.h \
           customerservice.h \
           returnservice.h \
           servicecatalog.h \
           invoiceservice.h \
           meterservice.h \
           reportservice.h \
           printservice.h \
           inventoryservice.h \
           quantity.h \
           interfaces.h \
           messages.h \
           money.h \
           productservice.h \
           promotionservice.h \
           salesservice.h \
           userservice.h \
           apiversion.h \
           version.h

# The theme (style sheet, icons, logo), shared by the core and the modules.
RESOURCES += theme/theme.qrc
