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

	// A window created fullscreen is shown as a normal window, then animates
	// into its fullscreen space for about half a second; until the animation
	// ends macOS shows its title bar (caption and all) over the black screen.
	// Keep it transparent until it has arrived, with a fallback in case it
	// never does.
	if (SDL_GetWindowFlags(window) & SDL_WINDOW_FULLSCREEN)
	{
		nswindow.alphaValue = 0.0;
		__block id observer = [[NSNotificationCenter defaultCenter] addObserverForName:NSWindowDidEnterFullScreenNotification object:nswindow queue:nil usingBlock:^(NSNotification *) {
			nswindow.alphaValue = 1.0;
			[[NSNotificationCenter defaultCenter] removeObserver:observer];
		}];
		dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 3 * NSEC_PER_SEC), dispatch_get_main_queue(), ^{ nswindow.alphaValue = 1.0; });
	}
}
#endif
