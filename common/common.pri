QT += core gui widgets network
CONFIG += c++11
INCLUDEPATH += $$PWD
HEADERS += $$PWD/protocol.h
win32:QMAKE_CXXFLAGS += -finput-charset=UTF-8 -fexec-charset=UTF-8
