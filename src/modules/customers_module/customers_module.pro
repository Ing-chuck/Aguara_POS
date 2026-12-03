TARGET = modulo_customers
include(../module.pri)

SOURCES   += customersfactory.cpp \
             accountdialog.cpp \
             customerspage.cpp
HEADERS   += customersfactory.h \
             accountdialog.h \
             customerspage.h
DISTFILES += module.json
