TEMPLATE = app
TARGET = keyboard_tests
include(../common/common.pri)
QT += testlib
CONFIG += testcase console
CONFIG -= app_bundle
SOURCES += tests.cpp
HEADERS += ../server/serverwindow.h ../client/clientwindow.h ../client/keyboardinput.h
win32:LIBS += -luser32
