#include "serverwindow.h"
KeyboardHook *KeyboardHook::instance = nullptr;
int main(int argc, char *argv[]) { QApplication app(argc, argv); ServerWindow window; window.show(); return app.exec(); }
