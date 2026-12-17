TEMPLATE = app
TARGET = keyboard_server
include(../common/common.pri)
SOURCES += server.cpp
HEADERS += serverwindow.h
HEADERS += mousehook.h
win32:LIBS += -luser32

