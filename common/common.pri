QT += core gui widgets network
CONFIG += c++11
INCLUDEPATH += $$PWD
HEADERS += $$PWD/protocol.h
HEADERS += $$PWD/mouseprotocol.h
HEADERS += $$PWD/kvmprotocol.h
HEADERS += $$PWD/uitheme.h
RESOURCES += $$PWD/theme.qrc
unix:!macx {
    packagesExist(x11 xtst) {
        CONFIG += link_pkgconfig
        PKGCONFIG += x11 xtst
        DEFINES += HAVE_XTEST
    }
}
win32:QMAKE_CXXFLAGS += -finput-charset=UTF-8 -fexec-charset=UTF-8
