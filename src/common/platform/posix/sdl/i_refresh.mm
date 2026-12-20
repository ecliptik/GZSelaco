/*
** i_refresh.mm
** iOS: the frame rate the display can show right now, for dynamic
** resolution's target. 120 on ProMotion screens, 60 elsewhere, and 60 when
** Low Power Mode is on or the device is hot, since iOS then caps the
** display at 60 Hz and aiming higher would only lower the resolution for
** nothing.
*/

#import <Foundation/Foundation.h>
#include "SDL.h"

int I_DisplayTargetFps()
{
	static int maxFps = 0;
	if (maxFps == 0)
	{
		SDL_DisplayMode mode;
		maxFps = SDL_GetCurrentDisplayMode(0, &mode) == 0 && mode.refresh_rate > 0 ? mode.refresh_rate : 60;
	}
	NSProcessInfo *info = NSProcessInfo.processInfo;
	if (maxFps > 60 && (info.lowPowerModeEnabled || info.thermalState >= NSProcessInfoThermalStateSerious))
		return 60;
	return maxFps;
}
