#include "StyleTokensBackend.h"

#include <Qt>

namespace {
QColor hex(const char *value)
{
    return QColor(QString::fromLatin1(value));
}
}

#define STYLE_COLOR(name, value) \
    QColor StyleTokensBackend::name() const \
    { \
        static const QColor color = hex(value); \
        return color; \
    }

#define STYLE_GLOBAL_COLOR(name, value) \
    QColor StyleTokensBackend::name() const \
    { \
        return value; \
    }

StyleTokensBackend::StyleTokensBackend(QObject *parent)
    : QObject(parent)
{
}

STYLE_GLOBAL_COLOR(transparent, Qt::transparent)
STYLE_GLOBAL_COLOR(black, Qt::black)
STYLE_GLOBAL_COLOR(white, Qt::white)
QColor StyleTokensBackend::clearBlack() const { return QColor(0, 0, 0, 0); }
STYLE_GLOBAL_COLOR(panel, Qt::black)
STYLE_COLOR(module, "#66141418")
STYLE_COLOR(moduleHover, "#881e1e24")
STYLE_COLOR(track, "#33ffffff")
STYLE_COLOR(cardFillActive, "#881e1e24")
STYLE_COLOR(cardFillHover, "#661a1a20")
STYLE_COLOR(connectivityCard, "#441a1a20")
STYLE_COLOR(connectivityCardHover, "#6624242a")
STYLE_COLOR(prompt, "#88141418")
STYLE_COLOR(input, "#550a0a0e")
STYLE_COLOR(inputBorder, "#33ffffff")
STYLE_COLOR(secondaryButton, "#33ffffff")
STYLE_COLOR(textPrimary, "#f5f5f7")
STYLE_COLOR(textPrimaryBright, "#f7f8fb")
STYLE_COLOR(textSecondary, "#a1a1aa")
STYLE_COLOR(textMuted, "#a1a1aa")
STYLE_COLOR(textSoft, "#a1a1aa")
STYLE_COLOR(textTertiary, "#71717a")
STYLE_COLOR(textDisabled, "#71717a")
STYLE_COLOR(textSubtle, "#8e8e93")
STYLE_COLOR(textDim, "#d4d4d8")
STYLE_COLOR(accent, "#ffffff")
STYLE_COLOR(accentPressed, "#d4d4d8")
STYLE_COLOR(accentSoft, "#e4e4e7")
STYLE_COLOR(success, "#ffffff")
STYLE_COLOR(warning, "#d4d4d8")
STYLE_COLOR(danger, "#e4e4e7")
STYLE_COLOR(error, "#d4d4d8")
STYLE_COLOR(disabledControl, "#71717a")
STYLE_COLOR(switchOff, "#52525b")
STYLE_COLOR(buttonFill, "#f5f5f7")
STYLE_GLOBAL_COLOR(buttonFillHover, Qt::white)
STYLE_COLOR(buttonFillPressed, "#e4e4e7")
STYLE_COLOR(overviewCard, "#880a0a0e")
STYLE_COLOR(overviewBorder, "#33ffffff")
STYLE_COLOR(overviewInnerBorder, "#18ffffff")
STYLE_COLOR(workspaceCell, "#66141418")
STYLE_COLOR(workspaceCellHover, "#881e1e24")
STYLE_COLOR(workspaceCellBorder, "#22ffffff")
STYLE_COLOR(workspaceCellBorderHover, "#66ffffff")
STYLE_COLOR(workspaceOverlay, "#420a0a0e")
STYLE_COLOR(workspaceOverlayHover, "#28141418")
STYLE_COLOR(workspaceActiveBorder, "#ffffff")

int StyleTokensBackend::radiusPanel() const { return 28; }
int StyleTokensBackend::radiusModule() const { return 24; }
int StyleTokensBackend::radiusPrompt() const { return 16; }
int StyleTokensBackend::radiusButton() const { return 12; }
int StyleTokensBackend::durationFast() const { return 120; }
int StyleTokensBackend::durationControl() const { return 130; }
int StyleTokensBackend::durationQuick() const { return 140; }
int StyleTokensBackend::durationStandard() const { return 280; }

#undef STYLE_COLOR
#undef STYLE_GLOBAL_COLOR
