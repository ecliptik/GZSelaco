/*
** i_macwindow.mm
** macOS: no title text or title-bar background on the game window. Native
** fullscreen shows the title bar while it animates in (and when the pointer
** touches the top edge); with these settings only the window buttons can
** appear there, over the game, instead of a strip with the window's caption.
*/

#include <TargetConditionals.h>
#if !TARGET_OS_IPHONE
#import <AppKit/AppKit.h>
#include "SDL.h"
#include "SDL_syswm.h"

void I_MacStyleWindow(SDL_Window *window)
{
	SDL_SysWMinfo info;
	SDL_VERSION(&info.version);
	if (window == nullptr || !SDL_GetWindowWMInfo(window, &info) || info.subsystem != SDL_SYSWM_COCOA)
		return;
	NSWindow *nswindow = info.info.cocoa.window;
	nswindow.titleVisibility = NSWindowTitleHidden;
	nswindow.titlebarAppearsTransparent = YES;
	nswindow.backgroundColor = NSColor.blackColor;
}
#endif
