#include "serverwindow.h"
#ifdef Q_OS_WIN
KeyboardHook *KeyboardHook::instance = nullptr;
#endif
int main(int argc, char *argv[]) { QApplication app(argc, argv); ServerWindow window; window.show(); return app.exec(); }
