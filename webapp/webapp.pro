QT += widgets network sql
TEMPLATE = app
TARGET = webapp
win32:RC_ICONS = icons/webapp.ico
CONFIG += release c++17 lrelease embed_translations
CONFIG -= debug debug_and_release debug_and_release_target

SOURCES += main.cpp \
           mainwindow.cpp \
           database.cpp \
           webcommunication.cpp \
           licencemanager.cpp \
           logger.cpp \
           filemanager.cpp \
           languagemanager.cpp \
           applicationsettings.cpp \
           connectionmonitor.cpp \
           traycontroller.cpp \
           usermanager.cpp

HEADERS += mainwindow.h \
           database.h \
           webcommunication.h \
           licencemanager.h \
           logger.h \
           filemanager.h \
           languagemanager.h \
           uimessage.h \
           applicationsettings.h \
           connectionmonitor.h \
           traycontroller.h \
           usermanager.h

TRANSLATIONS += translations/webapp_en.ts \
                translations/webapp_hu.ts

FORMS += mainwindow.ui
RESOURCES += webapp.qrc
