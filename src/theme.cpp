#include "theme.h"

namespace intro {

Theme MakeTheme(bool dark) {
    Theme t;
    t.dark = dark;
    if (dark) {
        t.windowBg = Hex(0x16161A);
        t.contentBg = Hex(0x16161A);
        t.navBg = Hex(0x1C1C21);
        t.divider = Hex(0x2A2A32);

        t.text = Hex(0xF4F5F8);
        t.textDim = Hex(0xA0A1AC);
        t.textFaint = Hex(0x6C6D78);

        t.accent = Hex(0x3B82F6);
        t.accentHover = Hex(0x4C8DF8);
        t.accentPressed = Hex(0x2F6FE0);
        t.accentText = Hex(0xFFFFFF);
        t.navHover = Hex(0x26262E);
        t.navSelectedBg = Hex(0x1E2B44);
        t.navSelectedText = Hex(0xE8F0FF);
        t.navSelectedIcon = Hex(0x6EA8FF);

        t.fieldBg = Hex(0x202027);
        t.fieldBorder = Hex(0x35353E);
        t.fieldBorderFocus = t.accent;

        t.headerBg = Hex(0x26262D);
        t.headerText = Hex(0xA6A7B2);
        t.rowHover = Hex(0x1E1E25);
        t.rowSeparator = Hex(0x27272E);

        t.starIdle = Hex(0x6A6B76);
        t.starActive = Hex(0xFFFFFF);

        t.menuBg = Hex(0x24242B);
        t.menuBorder = Hex(0x383842);
        t.menuHover = Hex(0x33333D);

        t.overlay = Hex(0x000000, 150);
        t.dialogBg = Hex(0x202027);
        t.dialogBorder = Hex(0x373741);
        t.danger = Hex(0xFF6B6B);

        t.shadow = Hex(0x000000, 110);
        t.scrollThumb = Hex(0x4A4A55);
        t.editorBg = Hex(0x141418);
    } else {
        t.windowBg = Hex(0xF4F5F8);
        t.contentBg = Hex(0xF4F5F8);
        t.navBg = Hex(0xFFFFFF);
        t.divider = Hex(0xE6E8EE);

        t.text = Hex(0x1B1C20);
        t.textDim = Hex(0x666A75);
        t.textFaint = Hex(0x9A9DA7);

        t.accent = Hex(0x2563EB);
        t.accentHover = Hex(0x3B7BF0);
        t.accentPressed = Hex(0x1D4ED8);
        t.accentText = Hex(0xFFFFFF);
        t.navHover = Hex(0xF1F3F7);
        t.navSelectedBg = Hex(0xE9F0FE);
        t.navSelectedText = Hex(0x174EA6);
        t.navSelectedIcon = Hex(0x2563EB);

        t.fieldBg = Hex(0xFFFFFF);
        t.fieldBorder = Hex(0xD9DCE3);
        t.fieldBorderFocus = t.accent;

        t.headerBg = Hex(0xE9EBF0);
        t.headerText = Hex(0x5F6470);
        t.rowHover = Hex(0xECEEF3);
        t.rowSeparator = Hex(0xE8EAF0);

        t.starIdle = Hex(0xB6BAC3);
        t.starActive = Hex(0xF5B301);

        t.menuBg = Hex(0xFFFFFF);
        t.menuBorder = Hex(0xE3E6EC);
        t.menuHover = Hex(0xF1F3F7);

        t.overlay = Hex(0x0F1219, 90);
        t.dialogBg = Hex(0xFFFFFF);
        t.dialogBorder = Hex(0xE3E6EC);
        t.danger = Hex(0xDC2626);

        t.shadow = Hex(0x0F1219, 60);
        t.scrollThumb = Hex(0xC3C7D0);
        t.editorBg = Hex(0xF4F5F8);
    }
    return t;
}

} // namespace intro
