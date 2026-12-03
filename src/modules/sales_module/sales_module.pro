TARGET = modulo_sales_module
include(../module.pri)

QT += printsupport

SOURCES   += cashdialogs.cpp \
             controldialogs.cpp \
             closingsheet.cpp \
             invoicedialogs.cpp \
             saledialogs.cpp \
             salesmodule.cpp \
             salesmodulefactory.cpp \
             servicedialogs.cpp \
             tilldialogs.cpp
HEADERS   += cashdialogs.h \
             controldialogs.h \
             closingsheet.h \
             invoicedialogs.h \
             saledialogs.h \
             salesmodule.h \
             salesmodulefactory.h \
             servicedialogs.h \
             tilldialogs.h
DISTFILES += module.json
