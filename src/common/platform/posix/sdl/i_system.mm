#include <CoreFoundation/CoreFoundation.h>
#include <TargetConditionals.h>
#include "SDL.h"
#if TARGET_OS_IPHONE
#import <AVFoundation/AVFoundation.h>

// Play the game's sound even with the Ring/Silent switch on silent, like a
// video app; other apps' audio is paused while the game is open.
void I_iOSSetupAudioSession()
{
	AVAudioSession *session = [AVAudioSession sharedInstance];
	[session setCategory:AVAudioSessionCategoryPlayback error:nil];
	[session setActive:YES error:nil];
}
#endif

void Mac_I_FatalError(const char* errortext)
{
#if TARGET_OS_IPHONE
	SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Fatal Error", errortext, nullptr);
	SDL_Quit();
#else
	// Close window or exit fullscreen and release mouse capture
	SDL_Quit();

	const CFStringRef errorString = CFStringCreateWithCStringNoCopy( kCFAllocatorDefault, 
		errortext, kCFStringEncodingASCII, kCFAllocatorNull );
	if ( NULL != errorString )
	{
		CFOptionFlags dummy;

		CFUserNotificationDisplayAlert( 0, kCFUserNotificationStopAlertLevel, NULL, NULL, NULL, 
			CFSTR( "Fatal Error" ), errorString, CFSTR( "Exit" ), NULL, NULL, &dummy );
		CFRelease( errorString );
	}
#endif
}
