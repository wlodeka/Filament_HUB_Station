#pragma once

#if defined(FILAMENT_HUB_U1) && defined(SPOOLMANSCALE_GUITION)
#define FHS_SIGNATURE_ENABLED 1
#else
#define FHS_SIGNATURE_ENABLED 0
#endif

#if FHS_SIGNATURE_ENABLED
// Hex triplets shared by LVGL's RGB constants and the flash-resident CSS.
#define FHS_SIG_GROUND  0A131D
#define FHS_SIG_SURFACE 101F2D
#define FHS_SIG_CARD    152838
#define FHS_SIG_HOVER   1E394A
#define FHS_SIG_LINE    37566C
#define FHS_SIG_RULE    293F53
#define FHS_SIG_INK     EDF6FF
#define FHS_SIG_MUTED   B4CBDB
#define FHS_SIG_QUIET   91ADC2
#define FHS_SIG_DIM     6C879A
#define FHS_SIG_MINT    79E1CD
#define FHS_SIG_TEAL    183D43
#define FHS_SIG_ON_MINT 072321
#define FHS_SIG_GOOD    82E4A9
#define FHS_SIG_AMBER   FFCB82
#define FHS_SIG_RED     FF9299
#define FHS_SIG_BLUE    8CCDF8
#define FHS_SIG_LILAC   C8BCF2
#define FHS_SIG_GO_BG   163C33
#define FHS_SIG_WARN_BG 372A1E
#define FHS_SIG_BAD_BG  3B2530
#define FHS_SIG_OFF_BG  172533
#define FHS_SIG_RGB(token) FHS_SIG_RGB_IMPL(FHS_SIG_##token)
#define FHS_SIG_RGB_IMPL(hex) FHS_SIG_RGB_VALUE(hex)
#define FHS_SIG_RGB_VALUE(hex) 0x##hex
#define FHS_SIG_CSS_VALUE(hex) "#" #hex
#define FHS_SIG_CSS_IMPL(hex) FHS_SIG_CSS_VALUE(hex)
#define FHS_SIG_CSS(token) FHS_SIG_CSS_IMPL(FHS_SIG_##token)
#endif
