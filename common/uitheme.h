#pragma once
#include <QtWidgets>

namespace UiTheme {
inline void setup(QWidget *window, QVBoxLayout *layout)
{
    window->setObjectName("appWindow");
    layout->setContentsMargins(8, 8, 8, 8);
    layout->setSpacing(8);
    window->setStyleSheet(QStringLiteral(R"(
        QWidget#appWindow { background: #f1f5f9; color: #1e293b; font-size: 13px; }
        QLabel { color: #334155; background: transparent; }
        QFrame#hero { background: #17324d; border: 1px solid #244664; border-radius: 14px; }
        QLabel[role="brand"] { color: #7dd3fc; font-size: 11px; font-weight: bold; }
        QLabel[role="heroTitle"] { color: #ffffff; font-size: 25px; font-weight: bold; }
        QLabel[role="heroText"] { color: #cbddeb; font-size: 13px; }
        QFrame#panel { background: #ffffff; border: 1px solid #dbe4ee; border-radius: 12px; }
        QLabel[role="sectionTitle"] { color: #17324d; font-size: 16px; font-weight: bold; }
        QLabel[role="hint"] { color: #64748b; font-size: 12px; }
        QLabel[role="status"] { color: #475569; background: #eaf0f6; border-radius: 7px; padding: 8px 11px; }
        QLabel[role="status"][active="true"] { color: #166534; background: #dcfce7; }
        QPushButton { background: #e8eef5; color: #24415c; border: 1px solid #d2deea;
            border-radius: 7px; padding: 7px 15px; font-weight: bold; }
        QPushButton:hover { background: #dbe8f3; }
        QPushButton[role="primary"] { background: #087ea4; color: white; border-color: #087ea4; }
        QPushButton[role="primary"]:hover { background: #066a8a; }
        QPushButton:pressed { background: #155e75; color: white; }
        QPushButton:disabled { background: #edf2f7; color: #94a3b8; border-color: #dbe4ee; }
        QLineEdit, QComboBox, QSpinBox { background: #f8fafc; color: #1e293b;
            border: 1px solid #cbd5e1; border-radius: 7px; padding: 6px 9px; min-height: 20px; }
        QComboBox, QSpinBox { min-height: 32px; padding: 0 30px 0 10px; }
        QComboBox::drop-down { subcontrol-origin: border; subcontrol-position: top right;
            width: 27px; background: #eaf0f6; border-left: 1px solid #d2deea;
            border-top-right-radius: 7px; border-bottom-right-radius: 7px; }
        QComboBox::drop-down:hover { background: #dbe8f3; }
        QComboBox::down-arrow { image: url(:/theme/down.png); width: 12px; height: 8px; }
        QComboBox QLineEdit { border: none; background: transparent; padding: 0; min-height: 0; }
        QComboBox QAbstractItemView { background: #ffffff; color: #1e293b;
            border: 1px solid #cbd5e1; selection-background-color: #dbeafe; selection-color: #17324d;
            outline: 0; padding: 3px; }
        QSpinBox::up-button, QSpinBox::down-button { subcontrol-origin: border;
            width: 23px; height: 16px; background: #eaf0f6; border-left: 1px solid #d2deea; }
        QSpinBox::up-button { subcontrol-position: top right; border-top-right-radius: 7px;
            border-bottom: 1px solid #d2deea; }
        QSpinBox::down-button { subcontrol-position: bottom right; border-bottom-right-radius: 7px; }
        QSpinBox::up-button:hover, QSpinBox::down-button:hover { background: #dbe8f3; }
        QSpinBox::up-arrow { image: url(:/theme/up.png); width: 9px; height: 6px; }
        QSpinBox::down-arrow { image: url(:/theme/down.png); width: 9px; height: 6px; }
        QLineEdit:focus, QComboBox:focus, QSpinBox:focus { border: 1px solid #0891b2; }
        QLineEdit:disabled, QComboBox:disabled, QSpinBox:disabled { color: #94a3b8; background: #f1f5f9; }
        QCheckBox { color: #334155; spacing: 8px; padding: 3px 0; }
        QCheckBox:disabled { color: #94a3b8; }
        QPlainTextEdit { background: #14283b; color: #dbeafe; border: 1px solid #244664;
            border-radius: 9px; padding: 9px; selection-background-color: #087ea4;
            font-family: "Consolas", "DejaVu Sans Mono", monospace; font-size: 12px; }
    )"));
}
inline QLabel *label(const QString &text, const char *role)
{
    auto result = new QLabel(text);
    result->setProperty("role", role);
    return result;
}
inline void hero(QVBoxLayout *layout, const QString &brand, const QString &title, const QString &description)
{
    auto frame = new QFrame;
    frame->setObjectName("hero");
    auto row = new QHBoxLayout(frame);
    row->setContentsMargins(20, 15, 20, 16);
    row->setSpacing(16);
    auto box = new QVBoxLayout;
    box->setSpacing(4);
    box->addWidget(label(brand, "brand"));
    box->addWidget(label(title, "heroTitle"));
    row->addLayout(box);
    row->addStretch(1);
    auto hint = label(description, "heroText");
    hint->setWordWrap(true);
    hint->setAlignment(Qt::AlignRight | Qt::AlignBottom);
    row->addWidget(hint, 1, Qt::AlignBottom);
    layout->addWidget(frame);
}
inline QVBoxLayout *panel(QVBoxLayout *layout, const QString &title)
{
    auto frame = new QFrame;
    frame->setObjectName("panel");
    auto box = new QVBoxLayout(frame);
    box->setContentsMargins(16, 13, 16, 15);
    box->setSpacing(9);
    box->addWidget(label(title, "sectionTitle"));
    layout->addWidget(frame);
    return box;
}
inline void status(QLabel *label, bool active)
{
    label->setProperty("role", "status");
    label->setProperty("active", active);
    label->style()->unpolish(label);
    label->style()->polish(label);
}
}
