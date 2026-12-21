/*
** i_macwindow.mm
** macOS: keep the menu bar and title bar off the game in fullscreen.
**
** SDL lets macOS auto-hide the menu bar in a fullscreen space, so the menu bar
** and the window's title bar (caption included: in fullscreen macOS draws it
** in a separate window that ignores titleVisibility) slide in while the game
** enters fullscreen, and whenever the pointer touches the top edge. Asking for
** a hidden menu bar and Dock instead keeps them away; Cmd-Q and Cmd-Tab still
** work. In a window, the title text is hidden and the title bar transparent.
*/

#include <TargetConditionals.h>
#if !TARGET_OS_IPHONE
#import <AppKit/AppKit.h>
#include <objc/runtime.h>
#include "SDL.h"
#include "SDL_syswm.h"

static NSApplicationPresentationOptions FullscreenOptions(id self, SEL _cmd, NSWindow *window, NSApplicationPresentationOptions proposed)
{
	return NSApplicationPresentationFullScreen | NSApplicationPresentationHideDock | NSApplicationPresentationHideMenuBar;
}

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

	// SDL's window delegate answers this with the auto-hide options; replace
	// its answer (once per class; SDL uses one delegate class for all windows).
	id delegate = nswindow.delegate;
	SEL sel = @selector(window:willUseFullScreenPresentationOptions:);
	if (delegate != nil)
		class_replaceMethod([delegate class], sel, (IMP)FullscreenOptions, "Q@:@Q");
}
#endif
