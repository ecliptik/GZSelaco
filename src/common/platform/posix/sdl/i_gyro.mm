/*
** i_gyro.mm
** iOS gyro aiming: reads CoreMotion's bias-corrected rotation rate, so the
** view doesn't drift while the phone is held still.
*/

#import <CoreMotion/CoreMotion.h>

static CMMotionManager *MotionManager;

// Starts or stops device-motion updates; returns whether data is available.
bool I_GyroEnable(bool on)
{
	if (MotionManager == nil)
	{
		MotionManager = [[CMMotionManager alloc] init];
		MotionManager.deviceMotionUpdateInterval = 1.0 / 120.0;
	}
	if (!MotionManager.deviceMotionAvailable)
		return false;
	if (on && !MotionManager.deviceMotionActive)
		[MotionManager startDeviceMotionUpdates];
	else if (!on && MotionManager.deviceMotionActive)
		[MotionManager stopDeviceMotionUpdates];
	return true;
}

// The latest rotation rate in radians per second, about the device's
// portrait axes (x to the right, y up, z out of the screen).
bool I_GyroRead(double &x, double &y, double &z)
{
	CMDeviceMotion *motion = MotionManager.deviceMotion;
	if (motion == nil)
		return false;
	CMRotationRate r = motion.rotationRate;
	x = r.x; y = r.y; z = r.z;
	return true;
}
