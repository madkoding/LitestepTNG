// The $Wallpaper...$ variables: colours taken from the current wallpaper (PaletteLogic.h),
// set before the configuration files are read so that any theme can use them.
//
//   $WallpaperAccent$ $WallpaperAccentLight$ $WallpaperAccentDark$
//   $WallpaperDark$ $WallpaperLight$ $WallpaperOnAccent$ $WallpaperAverage$   "#FFRRGGBB"
//   $WallpaperIsDark$                                                          true | false
//
// The picture is read once per wallpaper: the result is kept in
// HKCU\Software\LiteStepTNG\Palette under the wallpaper's path, size and time.
#if !defined(WALLPAPERPALETTE_H)
#define WALLPAPERPALETTE_H

#include <string>

class SettingsManager;

namespace WallpaperPalette {
    // Sets the variables from the current wallpaper (or from Windows' desktop colour when
    // there is none) and remembers which wallpaper that was.
    void SetVariables(SettingsManager* pSM);

    // True when the wallpaper is no longer the one SetVariables last read.
    bool IsStale();
}

#endif // WALLPAPERPALETTE_H
