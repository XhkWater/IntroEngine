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

    // Code editor surface and syntax colours.
    Color codeBg;
    Color codeGutterBg;
    Color codeLineHighlight;
    Color codeSelection;
    Color codeTabBarBg;
    Color codeTabActiveBg;
    Color codeTabHoverBg;
    Color codeStatusBg;
    Color codeStatusText;
    Color syntaxText;
    Color syntaxKeyword;
    Color syntaxString;
    Color syntaxNumber;
    Color syntaxComment;
    Color syntaxFunction;
    Color syntaxType;
    Color syntaxPunctuation;
    Color syntaxHeading;
    Color syntaxLink;
    Color syntaxTag;
    Color syntaxAttribute;
    Color syntaxProperty;
};

Theme MakeTheme(bool dark);

} // namespace intro
