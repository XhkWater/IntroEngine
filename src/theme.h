#pragma once

#include "common.h"

namespace intro {

struct Theme {
    bool dark = true;

    Color windowBg;
    Color contentBg;
    Color navBg;
    Color divider;

    Color text;
    Color textDim;
    Color textFaint;

    Color accent;
    Color accentHover;
    Color accentPressed;
    Color accentText;
    Color navHover;
    Color navSelectedBg;
    Color navSelectedText;
    Color navSelectedIcon;

    Color fieldBg;
    Color fieldBorder;
    Color fieldBorderFocus;

    Color headerBg;
    Color headerText;
    Color rowHover;
    Color rowSeparator;

    Color starIdle;
    Color starActive;

    Color menuBg;
    Color menuBorder;
    Color menuHover;

    Color overlay;
    Color dialogBg;
    Color dialogBorder;
    Color danger;

    Color shadow;
    Color scrollThumb;

    Color editorBg;
};

Theme MakeTheme(bool dark);

} // namespace intro
