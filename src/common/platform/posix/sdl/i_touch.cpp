/*
** i_touch.cpp
** On-screen touch controls for iOS: a twin-stick layout.
**
** In menus (GUICapture) a finger acts as the mouse pointer. In play, a finger
** that lands on the left half is a floating move stick, a finger on the right
** half drags to look, and the buttons on the right run Selaco's commands.
** SDL's own touch-to-mouse events are turned off (see i_main.cpp).
*/

#include <SDL.h>
#include <SDL_vulkan.h>
#include <math.h>

#include "c_cvars.h"
#include "c_dispatch.h"
#include "d_eventbase.h"
#include "m_joy.h"
#include "v_video.h"
#include "v_draw.h"
#include "v_font.h"
#include "v_2ddrawer.h"
#include "keydef.h"
#include "c_bind.h"

extern bool GUICapture;

CVAR(Bool, touch_controls, true, CVAR_ARCHIVE | CVAR_GLOBALCONFIG)
CVAR(Float, touch_looksensitivity, 1.0f, CVAR_ARCHIVE | CVAR_GLOBALCONFIG)
CVAR(Float, touch_alpha, 0.35f, CVAR_ARCHIVE | CVAR_GLOBALCONFIG)
// Gyro aiming: turning or tilting the phone turns the view, this many times the real angle.
CVAR(Bool, touch_gyro, true, CVAR_ARCHIVE | CVAR_GLOBALCONFIG)
CVAR(Bool, touch_gyroinvert, false, CVAR_ARCHIVE | CVAR_GLOBALCONFIG)
CVAR(Float, touch_gyrosensitivity, 2.0f, CVAR_ARCHIVE | CVAR_GLOBALCONFIG)
EXTERN_CVAR(Float, m_yaw)
EXTERN_CVAR(Float, m_pitch)

bool I_GyroEnable(bool on);
bool I_GyroRead(double &x, double &y, double &z);

namespace
{

struct TouchButton
{
	const char *label;
	const char *command;	// "+cmd" sends -cmd on release; KEY_ESCAPE if null
	float radius;			// as a fraction of screen height
	bool primary;			// the thumb arc around FIRE; the rest sit along the top
};

// Commands are Selaco's own (KEYCONF): +usereload is the gamepad's use/reload,
// +DashMode, meleeButton, useGadget and usemeds are its aliases.
const TouchButton Buttons[] =
{
	{ "FIRE",   "+attack",     0.085f, true  },
	{ "ALT",    "+altattack",  0.074f, true  },
	{ "USE",    "+usereload",  0.074f, true  },
	{ "JUMP",   "+jump",       0.074f, true  },
	{ "CROUCH", "+crouch",     0.074f, true  },	// a toggle: see PressButton
	{ "LIGHT",  "Toggle_Flashlight", 0.074f, true },
	{ "RELOAD", "reload",      0.074f, true  },
	{ "MENU",   nullptr,       0.050f, false },
	{ "WPN",    "weapnext",    0.050f, false },
	{ "MELEE",  "meleeButton", 0.050f, false },
	{ "DASH",   "+DashMode",   0.050f, false },
	{ "GADGET", "useGadget",   0.050f, false },
	{ "MEDS",   "usemeds",     0.050f, false },
};
constexpr int NumButtons = sizeof(Buttons) / sizeof(Buttons[0]);

enum class Role { None, Gui, Move, Look, Button };

struct Finger
{
	SDL_FingerID id = 0;
	Role role = Role::None;
	int button = -1;
	float startX = 0, startY = 0;	// pixels
	float x = 0, y = 0;				// pixels
	uint32_t downTime = 0;
	float travel = 0;				// pixels moved since touching down
	bool firePending = false;		// on FIRE, not yet decided between shooting and looking
};

constexpr int MaxFingers = 10;
Finger Fingers[MaxFingers];
bool ButtonHeld[NumButtons];
float ButtonX[NumButtons], ButtonY[NumButtons];	// centres in pixels for the current layout
int LayoutW = 0, LayoutH = 0;
// A finger on FIRE that starts moving within this time looks without shooting;
// one held still this long starts firing (and can then aim while firing).
constexpr uint32_t FireHoldMs = 120;

// FIRE sits low on the right; ALT, USE, JUMP and CROUCH fan around it within
// reach of the right thumb. The secondary buttons run along the top: MENU on
// the left, the others on the right.
void Layout(int w, int h)
{
	if (w == LayoutW && h == LayoutH) return;
	LayoutW = w; LayoutH = h;
	const float fx = w - h * 0.42f, fy = h * 0.66f, arc = h * 0.215f;
	// Degrees from FIRE (0 is to its right, 90 straight down). The space up and to
	// the left of FIRE is left empty, for the thumb to look in.
	const float angles[] = { 0, 195, 115, 370, 330, 290, 155 };	// FIRE, ALT, USE, JUMP, CROUCH, LIGHT, RELOAD
	int top = 0;
	for (int i = 0; i < NumButtons; i++)
	{
		if (i == 0) { ButtonX[i] = fx; ButtonY[i] = fy; }
		else if (Buttons[i].primary)
		{
			float a = angles[i] * float(M_PI) / 180.f;
			ButtonX[i] = fx + arc * cosf(a);
			ButtonY[i] = fy + arc * sinf(a);
		}
		else if (Buttons[i].command == nullptr)
		{
			ButtonX[i] = h * 0.12f; ButtonY[i] = h * 0.09f;
		}
		else
		{
			ButtonX[i] = w - h * 0.16f - top * h * 0.125f; ButtonY[i] = h * 0.09f;
			top++;
		}
	}
}
bool WasGui = true;

void DrawableSize(int &w, int &h)
{
	w = h = 0;
	SDL_Window *window = SDL_GL_GetCurrentWindow();
	if (window == nullptr) window = SDL_GetKeyboardFocus();
	if (window != nullptr) SDL_Vulkan_GetDrawableSize(window, &w, &h);
	if (w <= 0 || h <= 0) { w = screen->GetWidth(); h = screen->GetHeight(); }
}

float StickRadius(int h) { return h * 0.13f; }

int HitButton(float px, float py, int w, int h)
{
	Layout(w, h);
	int best = -1;
	float bestd = 1e9f;
	for (int i = 0; i < NumButtons; i++)
	{
		float r = Buttons[i].radius * h * 1.05f;	// about the drawn circle, so a look drag beside one doesn't press it
		float dx = px - ButtonX[i], dy = py - ButtonY[i], d = dx * dx + dy * dy;
		if (d <= r * r && d < bestd) { best = i; bestd = d; }
	}
	return best;
}

bool CrouchLocked = false;
// The game samples input once per tic. A press and release inside one tic would
// cancel out, so a quick tap's release waits for the next tic.
int TicCount = 0;
int PressTic[NumButtons];
bool ReleasePending[NumButtons];

// Press the key bound to a command, so the game sees a real key event (Selaco's
// tooltips wait for a key bound to +use or +usereload). With no key bound, run
// the command instead.
void SendCommand(const char *command, bool down)
{
	auto keys = Bindings.GetKeysForCommand(command);
	if (keys.Size() > 0)
	{
		event_t ev = {};
		ev.type = down ? EV_KeyDown : EV_KeyUp;
		ev.data1 = keys[0];
		D_PostEvent(&ev);
	}
	else if (command[0] == '+')
	{
		FString cmd = command;
		if (!down) cmd.ReplaceChars('+', '-');
		AddCommandString(cmd.GetChars());
	}
	else if (down)
	{
		AddCommandString(command);
	}
}

void PressButton(int i, bool down)
{
	// CROUCH locks: a tap crouches, the next tap stands up.
	if (Buttons[i].command && !strcmp(Buttons[i].command, "+crouch"))
	{
		if (!down) return;
		CrouchLocked = !CrouchLocked;
		ButtonHeld[i] = CrouchLocked;
		SendCommand("+crouch", CrouchLocked);
		return;
	}
	if (ButtonHeld[i] == down) return;
	const auto &b = Buttons[i];
	if (down)
	{
		PressTic[i] = TicCount;
		ReleasePending[i] = false;
	}
	else if (b.command && b.command[0] == '+' && PressTic[i] == TicCount)
	{
		ReleasePending[i] = true;	// let go next tic
		return;
	}
	ButtonHeld[i] = down;
	if (b.command == nullptr)
	{
		event_t ev = {};
		ev.type = down ? EV_KeyDown : EV_KeyUp;
		ev.data1 = KEY_ESCAPE;
		D_PostEvent(&ev);
	}
	else
	{
		SendCommand(b.command, down);
	}
}

void ReleaseAll()
{
	// Held buttons let go; a locked crouch stays.
	for (int i = 0; i < NumButtons; i++) PressButton(i, false);
	for (auto &f : Fingers) f.role = Role::None;
}

Finger *FindFinger(SDL_FingerID id, bool create)
{
	for (auto &f : Fingers) if (f.role != Role::None && f.id == id) return &f;
	if (!create) return nullptr;
	for (auto &f : Fingers) if (f.role == Role::None) { f = Finger{}; f.id = id; return &f; }
	return nullptr;
}

void PostGuiMouse(EGUIEvent subtype, float px, float py)
{
	int16_t x = int16_t(px), y = int16_t(py);
	screen->ScaleCoordsFromWindow(x, y);
	event_t ev = {};
	ev.type = EV_GUI_Event;
	ev.subtype = subtype;
	ev.data1 = x;
	ev.data2 = y;
	D_PostEvent(&ev);
}

} // namespace

void I_TouchEvent(const SDL_Event &sev)
{
	if (sev.type != SDL_FINGERDOWN && sev.type != SDL_FINGERMOTION && sev.type != SDL_FINGERUP)
		return;

	int w, h;
	DrawableSize(w, h);
	const float px = sev.tfinger.x * w, py = sev.tfinger.y * h;

	// Switching between menus and play lets go of everything held.
	if (GUICapture != WasGui)
	{
		ReleaseAll();
		WasGui = GUICapture;
	}

	if (sev.type == SDL_FINGERDOWN)
	{
		Finger *f = FindFinger(sev.tfinger.fingerId, true);
		if (f == nullptr) return;
		f->startX = f->x = px;
		f->startY = f->y = py;
		f->downTime = SDL_GetTicks();
		f->travel = 0;

		if (GUICapture || !touch_controls)
		{
			// Only the first finger drives the pointer.
			for (auto &o : Fingers) if (&o != f && o.role == Role::Gui) { f->role = Role::None; return; }
			f->role = Role::Gui;
			PostGuiMouse(EV_GUI_MouseMove, px, py);
			PostGuiMouse(EV_GUI_LButtonDown, px, py);
			return;
		}

		int b = HitButton(px, py, w, h);
		if (b == 0)
		{
			f->role = Role::Button;
			f->button = 0;
			f->firePending = true;	// see FireHoldMs
		}
		else if (b > 0)
		{
			f->role = Role::Button;
			f->button = b;
			PressButton(b, true);
		}
		else if (px < w * 0.5f)
		{
			for (auto &o : Fingers) if (&o != f && o.role == Role::Move) { f->role = Role::None; return; }
			f->role = Role::Move;
		}
		else
		{
			f->role = Role::Look;
		}
		return;
	}

	Finger *f = FindFinger(sev.tfinger.fingerId, false);
	if (f == nullptr) return;

	if (sev.type == SDL_FINGERMOTION)
	{
		float dx = px - f->x, dy = py - f->y;
		f->travel += fabsf(dx) + fabsf(dy);
		f->x = px;
		f->y = py;
		switch (f->role)
		{
		case Role::Gui:
			PostGuiMouse(EV_GUI_MouseMove, px, py);
			break;
		case Role::Look:
		{
			// Scale by height so a drag turns the same on any screen.
			float scale = 1600.f / h * touch_looksensitivity;
			PostMouseMove(int(dx * scale), int(dy * scale));
			break;
		}
		case Role::Button:
		{
			// Sliding off a button lets it go. FIRE stays held and a drag on it
			// aims, on or off the button.
			if (f->firePending)
			{
				if (f->travel > h * 0.015f)
				{
					// Started dragging: look, don't shoot.
					f->firePending = false;
					f->role = Role::Look;
					f->button = -1;
					float scale = 1600.f / h * touch_looksensitivity;
					PostMouseMove(int(dx * scale), int(dy * scale));
				}
				break;
			}
			int b = HitButton(px, py, w, h);
			if (b != f->button && f->button != 0)
			{
				// The thumb slid off: let go and keep looking with it.
				PressButton(f->button, false);
				f->role = Role::Look;
				f->button = -1;
			}
			else if (f->button == 0)
			{
				float scale = 1600.f / h * touch_looksensitivity;
				PostMouseMove(int(dx * scale), int(dy * scale));
			}
			break;
		}
		default:
			break;
		}
		return;
	}

	// SDL_FINGERUP
	switch (f->role)
	{
	case Role::Gui:
		PostGuiMouse(EV_GUI_LButtonUp, px, py);
		break;
	case Role::Button:
		if (f->firePending)
			PressButton(0, true);	// a quick tap on FIRE: one shot (released next tic)
		PressButton(f->button, false);
		break;
	case Role::Look:
		// A quick tap that barely moved fires once.
		if (SDL_GetTicks() - f->downTime < 220 && f->travel < h * 0.02f)
		{
			PressButton(0, true);
			PressButton(0, false);
		}
		break;
	default:
		break;
	}
	f->role = Role::None;
	f->firePending = false;
}

void I_TouchAddAxes(float axes[NUM_JOYAXIS])
{
	// Called once per tic: let go of quick taps from the previous tic.
	TicCount++;
	for (int i = 0; i < NumButtons; i++)
	{
		if (ReleasePending[i])
		{
			ReleasePending[i] = false;
			PressButton(i, false);
		}
	}
	// A finger held still on FIRE long enough starts firing.
	for (auto &f : Fingers)
	{
		if (f.role == Role::Button && f.firePending && SDL_GetTicks() - f.downTime >= FireHoldMs)
		{
			f.firePending = false;
			PressButton(0, true);
		}
	}
	if (GUICapture || !touch_controls) return;
	for (auto &f : Fingers)
	{
		if (f.role != Role::Move) continue;
		int w, h;
		DrawableSize(w, h);
		float r = StickRadius(h);
		float sx = (f.x - f.startX) / r, sy = (f.y - f.startY) / r;
		float len = sqrtf(sx * sx + sy * sy);
		if (len > 1.f) { sx /= len; sy /= len; len = 1.f; }
		if (len < 0.12f) return;	// dead zone
		axes[JOYAXIS_Forward] += -sy;
		axes[JOYAXIS_Side] += -sx;	// positive Side moves left
		return;
	}
}

static void FillCircle(float cx, float cy, float r, PalEntry color, float alpha)
{
	const int step = max(2, int(r / 24));
	for (float y = -r; y < r; y += step)
	{
		float mid = y + step * 0.5f;
		float half = sqrtf(fmaxf(0.f, r * r - mid * mid));
		Dim(twod, color, alpha, int(cx - half), int(cy + y), int(2 * half), step);
	}
}

void I_DrawTouchControls()
{
	if (GUICapture || !touch_controls || twod == nullptr) return;

	const int w = twod->GetWidth(), h = twod->GetHeight();
	const float alpha = touch_alpha;
	const double textScale = h / 540.0;

	int dw, dh;
	DrawableSize(dw, dh);
	Layout(dw, dh);
	const float kx = float(w) / dw, ky = float(h) / dh;	// drawable pixels -> 2D canvas

	for (int i = 0; i < NumButtons; i++)
	{
		const auto &b = Buttons[i];
		float r = b.radius * dh * ky, cx = ButtonX[i] * kx, cy = ButtonY[i] * ky;
		FillCircle(cx, cy, r, ButtonHeld[i] ? PalEntry(255, 200, 210, 230) : PalEntry(255, 15, 18, 28), ButtonHeld[i] ? alpha * 1.6f : alpha);
		FFont *font = NewSmallFont;
		double ts = textScale * (b.primary ? 1.0 : 0.8);
		double tw = font->StringWidth(b.label) * ts, th = font->GetHeight() * ts;
		DrawText(twod, font, CR_WHITE, cx - tw / 2, cy - th / 2, b.label,
			DTA_ScaleX, ts, DTA_ScaleY, ts, DTA_Alpha, double(fminf(1.f, alpha * 2.5f)), TAG_DONE);
	}

	for (auto &f : Fingers)
	{
		if (f.role != Role::Move) continue;
		int r = int(StickRadius(dh) * ky);
		int cx = int(f.startX * kx), cy = int(f.startY * ky);
		FillCircle(cx, cy, r, PalEntry(255, 15, 18, 28), alpha);
		float sx = f.x - f.startX, sy = f.y - f.startY, len = sqrtf(sx * sx + sy * sy), maxl = StickRadius(dh);
		if (len > maxl) { sx *= maxl / len; sy *= maxl / len; }
		FillCircle((f.startX + sx) * kx, (f.startY + sy) * ky, r / 2.5f, PalEntry(255, 220, 225, 235), alpha * 1.6f);
	}
}

// Called once a frame: turn the view by how far the phone turned since the
// last frame. Holding the phone in landscape, turning it left or right is a
// rotation about its portrait x axis, and tilting it up or down is about its
// portrait y axis; which way is which depends on the landscape side.
void I_GyroFrame()
{
	static uint64_t lastNs = 0;
	static bool enabled = false;
	const bool want = touch_gyro && !GUICapture;
	if (want != enabled)
	{
		enabled = want && I_GyroEnable(true);
		if (!want) I_GyroEnable(false);
		lastNs = 0;
	}
	if (!enabled) return;

	const uint64_t now = SDL_GetTicks64() * 1000000ull;
	const double dt = lastNs ? (now - lastNs) / 1e9 : 0;
	lastNs = now;
	double rx, ry, rz;
	if (dt <= 0 || dt > 0.1 || !I_GyroRead(rx, ry, rz)) return;

	// SDL_ORIENTATION_LANDSCAPE: the device's right side is up, its top to the left.
	const double side = SDL_GetDisplayOrientation(0) == SDL_ORIENTATION_LANDSCAPE_FLIPPED ? -1 : 1;
	const double toUnits = 65536.0 / (2 * M_PI) * touch_gyrosensitivity * dt;	// radians -> view-angle units
	const double yaw = -side * rx * toUnits;	// positive turns right
	const double pitch = -side * ry * toUnits * (touch_gyroinvert ? -1 : 1);	// positive looks up

	// Sent as mouse motion, so menus, pause and the game's own input handlers apply.
	event_t ev = {};
	ev.type = EV_Mouse;
	ev.x = float(yaw / (16.0 * (m_yaw != 0 ? (float)m_yaw : 1.f)));
	ev.y = float(pitch / (16.0 * (m_pitch != 0 ? (float)m_pitch : 1.f)));
	if (ev.x != 0 || ev.y != 0) D_PostEvent(&ev);
}
