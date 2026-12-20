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

extern bool GUICapture;

CVAR(Bool, touch_controls, true, CVAR_ARCHIVE | CVAR_GLOBALCONFIG)
CVAR(Float, touch_looksensitivity, 1.0f, CVAR_ARCHIVE | CVAR_GLOBALCONFIG)
CVAR(Float, touch_alpha, 0.35f, CVAR_ARCHIVE | CVAR_GLOBALCONFIG)

namespace
{

struct TouchButton
{
	const char *label;
	const char *command;	// "+cmd" sends -cmd on release; KEY_ESCAPE if null
	float x, y;				// centre, as fractions of width and height
	float size;				// side, as a fraction of height
};

// Commands are Selaco's own (KEYCONF): +usereload is the gamepad's use/reload,
// +DashMode, meleeButton, useGadget and usemeds are its aliases.
const TouchButton Buttons[] =
{
	{ "MENU",   nullptr,       0.05f, 0.10f, 0.11f },
	{ "WPN",    "weapnext",    0.70f, 0.10f, 0.11f },
	{ "GADGET", "useGadget",   0.79f, 0.10f, 0.11f },
	{ "MEDS",   "usemeds",     0.88f, 0.10f, 0.11f },
	{ "MELEE",  "meleeButton", 0.62f, 0.40f, 0.12f },
	{ "DASH",   "+DashMode",   0.62f, 0.64f, 0.12f },
	{ "USE",    "+usereload",  0.77f, 0.42f, 0.13f },
	{ "JUMP",   "+jump",       0.90f, 0.36f, 0.14f },
	{ "CROUCH", "+crouch",     0.93f, 0.58f, 0.11f },
	{ "ALT",    "+altattack",  0.71f, 0.80f, 0.14f },
	{ "FIRE",   "+attack",     0.85f, 0.76f, 0.20f },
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
};

constexpr int MaxFingers = 10;
Finger Fingers[MaxFingers];
bool ButtonHeld[NumButtons];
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
	for (int i = 0; i < NumButtons; i++)
	{
		const auto &b = Buttons[i];
		float half = b.size * h * 0.5f * 1.15f;	// a little slack around each button
		if (fabsf(px - b.x * w) <= half && fabsf(py - b.y * h) <= half)
			return i;
	}
	return -1;
}

void PressButton(int i, bool down)
{
	if (ButtonHeld[i] == down) return;
	ButtonHeld[i] = down;
	const auto &b = Buttons[i];
	if (b.command == nullptr)
	{
		event_t ev = {};
		ev.type = down ? EV_KeyDown : EV_KeyUp;
		ev.data1 = KEY_ESCAPE;
		D_PostEvent(&ev);
	}
	else if (b.command[0] == '+')
	{
		FString cmd = b.command;
		if (!down) cmd.ReplaceChars('+', '-');
		AddCommandString(cmd.GetChars());
	}
	else if (down)
	{
		AddCommandString(b.command);
	}
}

void ReleaseAll()
{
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
		if (b >= 0)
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
			// Sliding off a button lets it go; FIRE stays held while dragging so you can aim.
			int b = HitButton(px, py, w, h);
			if (b != f->button && strcmp(Buttons[f->button].label, "FIRE") != 0)
			{
				PressButton(f->button, false);
				f->role = Role::None;
			}
			else if (b != f->button)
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
		PressButton(f->button, false);
		break;
	default:
		break;
	}
	f->role = Role::None;
}

void I_TouchAddAxes(float axes[NUM_JOYAXIS])
{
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

void I_DrawTouchControls()
{
	if (GUICapture || !touch_controls || twod == nullptr) return;

	const int w = twod->GetWidth(), h = twod->GetHeight();
	const float alpha = touch_alpha;
	const double textScale = h / 540.0;

	for (int i = 0; i < NumButtons; i++)
	{
		const auto &b = Buttons[i];
		int side = int(b.size * h);
		int x = int(b.x * w) - side / 2, y = int(b.y * h) - side / 2;
		Dim(twod, ButtonHeld[i] ? PalEntry(255, 200, 200, 255) : PalEntry(255, 20, 20, 30), ButtonHeld[i] ? alpha * 1.5f : alpha, x, y, side, side);
		FFont *font = NewSmallFont;
		double tw = font->StringWidth(b.label) * textScale, th = font->GetHeight() * textScale;
		DrawText(twod, font, CR_WHITE, b.x * w - tw / 2, b.y * h - th / 2, b.label,
			DTA_ScaleX, textScale, DTA_ScaleY, textScale, DTA_Alpha, double(fminf(1.f, alpha * 2.5f)), TAG_DONE);
	}

	for (auto &f : Fingers)
	{
		if (f.role != Role::Move) continue;
		// The display's 2D size can differ from the drawable's pixels; map between them.
		int dw, dh;
		DrawableSize(dw, dh);
		float kx = float(w) / dw, ky = float(h) / dh;
		int r = int(StickRadius(dh) * ky);
		int cx = int(f.startX * kx), cy = int(f.startY * ky);
		Dim(twod, PalEntry(255, 20, 20, 30), alpha, cx - r, cy - r, 2 * r, 2 * r);
		float sx = f.x - f.startX, sy = f.y - f.startY, len = sqrtf(sx * sx + sy * sy), maxl = StickRadius(dh);
		if (len > maxl) { sx *= maxl / len; sy *= maxl / len; }
		int k = r / 3;
		Dim(twod, PalEntry(255, 220, 220, 230), alpha * 1.6f, int((f.startX + sx) * kx) - k, int((f.startY + sy) * ky) - k, 2 * k, 2 * k);
	}
}
