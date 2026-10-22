TEMPLATE = app
TARGET = keyboard_client
include(../common/common.pri)
SOURCES += client.cpp
HEADERS += clientwindow.h
HEADERS += keyboardinput.h
win32:LIBS += -luser32

