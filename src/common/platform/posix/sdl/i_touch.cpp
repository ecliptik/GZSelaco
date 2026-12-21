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
#include <algorithm>

#include "c_cvars.h"
#include "c_dispatch.h"
#include "d_eventbase.h"
#include "m_joy.h"
#include "v_video.h"
#include "v_draw.h"
#include "v_font.h"
#include "v_2ddrawer.h"
#include "keydef.h"
#include "d_gui.h"
#include "c_bind.h"
#include "version.h"
#include "menu.h"
#include "gamestate.h"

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

// The layout is read from touchlayout.txt in the game's Documents folder (the
// Files app can edit it); with no file there, DefaultLayout is written out to
// start from. touch_reloadlayout rereads it.
const char *DefaultLayout = R"(# Selaco touch controls layout.
#
# One button per line:  LABEL  COMMAND  PLACE  A  B  SIZE  [toggle]
#
#   LABEL    the text on the button (no spaces).
#   COMMAND  a console command or alias. "+name" buttons are held while
#            touched; others run once per tap. "menu" opens the menu.
#            "back" makes a button that shows only in menus and other
#            full-screen panels (the codex), and goes back like Escape.
#            The button presses a key bound to the command when there is
#            one, so things that wait for a key (tooltips) see it.
#   PLACE    where A and B measure from:
#              topleft, topright, bottomleft, bottomright:
#                A = from that side of the screen to the button's centre,
#                B = from the top or bottom edge to the centre;
#              fire: around the +attack button,
#                A = angle in degrees (0 = right of it, 90 = below,
#                    180 = left, 270 = above), B = distance from its centre.
#   SIZE     the button's radius.
#   toggle   optional: a tap holds the button down, the next tap lets go.
#
# All distances and sizes are fractions of the screen height. The left half of
# the screen is the move stick; a +attack button looks when dragged and fires
# when held still. On screens squarer than a phone's (an iPad), topright
# buttons move closer to the corner so none reaches past the middle. Lines
# starting with # are ignored. Delete this file to get the default layout back.

FIRE    +attack            bottomright  0.42  0.34   0.085
ALT     +altattack         fire         195   0.215  0.074
MELEE   meleeButton        fire         242   0.215  0.074
RELOAD  reload             fire         155   0.215  0.074
DASH    +DashMode          fire         115   0.215  0.074
USE     +usereload         fire         290   0.215  0.074
JUMP    +jump              fire         330   0.215  0.074
THROW   useGadget          fire         10    0.215  0.074

WPN     weapnext           topright     0.16  0.09   0.05
LIGHT   Toggle_Flashlight  topright     0.285 0.09   0.05
CROUCH  +crouch            topright     0.41  0.09   0.05   toggle
MEDS    usemeds            topright     0.535 0.09   0.05
CODEX   codex              topright     0.66  0.09   0.05
MENU    menu               topright     0.785 0.09   0.05

BACK    back               topleft      0.09  0.09   0.05
)";

enum class Place { TopLeft, TopRight, BottomLeft, BottomRight, AroundFire };

struct TouchButton
{
	FString label;
	FString command;	// "+cmd" sends -cmd on release; "menu" presses Escape
	Place place;
	float a, b;			// see DefaultLayout
	float radius;		// as a fraction of screen height
	bool toggle;
	bool menuOnly;		// "back": shown and pressed only in menus
};

constexpr int MaxButtons = 32;
TouchButton Buttons[MaxButtons];
int NumButtons = 0;
int FireIndex = -1;		// the +attack button, which also looks when dragged
bool LayoutLoaded = false;

FString LayoutPath()
{
	const char *home = getenv("HOME");
	return FStringf("%s/Documents/%s/touchlayout.txt", home ? home : ".", GAME_DIR);
}

int ParseLayout(const char *text)
{
	int n = 0;
	FString all = text;
	for (auto &line : all.Split("\n"))
	{
		int hash = line.IndexOf('#');
		if (hash >= 0) line.Truncate(hash);
		char label[64], command[128], place[16], toggle[16] = "";
		float a, b, size;
		if (sscanf(line.GetChars(), "%63s %127s %15s %f %f %f %15s", label, command, place, &a, &b, &size, toggle) < 6)
			continue;
		static const struct { const char *name; Place place; } places[] = {
			{ "topleft", Place::TopLeft }, { "topright", Place::TopRight }, { "bottomleft", Place::BottomLeft },
			{ "bottomright", Place::BottomRight }, { "fire", Place::AroundFire } };
		int p = -1;
		for (int k = 0; k < 5; k++) if (!stricmp(place, places[k].name)) p = k;
		if (p < 0 || n >= MaxButtons)
		{
			Printf("touchlayout.txt: skipped \"%s\"\n", line.GetChars());
			continue;
		}
		Buttons[n++] = { label, command, places[p].place, a, b, size, !stricmp(toggle, "toggle"), !stricmp(command, "back") };
	}
	return n;
}

void LoadLayout()
{
	LayoutLoaded = true;
	FString path = LayoutPath();
	FString text;
	if (FILE *f = fopen(path.GetChars(), "rb"))
	{
		char buf[4096];
		size_t got;
		while ((got = fread(buf, 1, sizeof(buf), f)) > 0) text.AppendCStrPart(buf, got);
		fclose(f);
	}
	else if (FILE *f = fopen(path.GetChars(), "wb"))
	{
		fputs(DefaultLayout, f);	// a starting point to edit
		fclose(f);
	}
	NumButtons = text.IsNotEmpty() ? ParseLayout(text.GetChars()) : 0;
	if (NumButtons == 0)
		NumButtons = ParseLayout(DefaultLayout);
	// Layouts saved before BACK existed still get one, or the codex can't be closed.
	bool hasBack = false;
	for (int i = 0; i < NumButtons; i++) hasBack |= Buttons[i].menuOnly;
	if (!hasBack && NumButtons < MaxButtons)
		Buttons[NumButtons++] = { "BACK", "back", Place::TopLeft, 0.09f, 0.09f, 0.05f, false, true };
	FireIndex = -1;
	for (int i = 0; i < NumButtons && FireIndex < 0; i++)
		if (Buttons[i].command.CompareNoCase("+attack") == 0) FireIndex = i;
}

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
bool ButtonHeld[MaxButtons];
float ButtonX[MaxButtons], ButtonY[MaxButtons];	// centres in pixels for the current layout
int LayoutW = 0, LayoutH = 0;
// A finger on FIRE that starts moving within this time looks without shooting;
// one held still this long starts firing (and can then aim while firing).
constexpr uint32_t FireHoldMs = 120;

void Layout(int w, int h)
{
	if (!LayoutLoaded) { LoadLayout(); LayoutW = 0; }
	if (w == LayoutW && h == LayoutH) return;
	LayoutW = w; LayoutH = h;
	// On screens squarer than a phone's (an iPad), the top-right buttons could
	// reach into the move-stick half: pull them towards the corner so none
	// crosses the middle. Phone-shaped screens keep the layout as written.
	float squeeze = 1.f;
	for (int i = 0; i < NumButtons; i++)
	{
		const auto &b = Buttons[i];
		if (b.place != Place::TopRight || b.menuOnly || b.a <= 0) continue;
		if ((b.a + b.radius) * h > w * 0.5f)
			squeeze = std::min(squeeze, std::max(0.f, (w * 0.5f - b.radius * h) / (b.a * h)));
	}
	// Corner buttons first, so buttons placed around FIRE can use its position.
	for (int i = 0; i < NumButtons; i++)
	{
		const auto &b = Buttons[i];
		switch (b.place)
		{
		case Place::TopLeft:     ButtonX[i] = b.a * h;     ButtonY[i] = b.b * h; break;
		case Place::TopRight:    ButtonX[i] = w - b.a * (b.menuOnly ? 1.f : squeeze) * h; ButtonY[i] = b.b * h; break;
		case Place::BottomLeft:  ButtonX[i] = b.a * h;     ButtonY[i] = h - b.b * h; break;
		case Place::BottomRight: ButtonX[i] = w - b.a * h; ButtonY[i] = h - b.b * h; break;
		default: break;
		}
	}
	const float fx = FireIndex >= 0 ? ButtonX[FireIndex] : w - h * 0.42f;
	const float fy = FireIndex >= 0 ? ButtonY[FireIndex] : h * 0.66f;
	for (int i = 0; i < NumButtons; i++)
	{
		if (Buttons[i].place != Place::AroundFire) continue;
		float a = Buttons[i].a * float(M_PI) / 180.f;
		ButtonX[i] = fx + Buttons[i].b * h * cosf(a);
		ButtonY[i] = fy + Buttons[i].b * h * sinf(a);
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

// BACK only where there's something to go back from: a submenu, or a menu or
// screen (the codex, the pause menu) opened during play. Not on the title
// menu, where Escape would only close it, and not over the intro video.
static bool BackAvailable()
{
	return CurrentMenu != nullptr && (CurrentMenu->mParentMenu != nullptr || gamestate == GS_LEVEL);
}

int HitButton(float px, float py, int w, int h, bool inMenu = false)
{
	Layout(w, h);
	int best = -1;
	float bestd = 1e9f;
	for (int i = 0; i < NumButtons; i++)
	{
		if (Buttons[i].menuOnly != inMenu) continue;
		float r = Buttons[i].radius * h * 1.05f;	// about the drawn circle, so a look drag beside one doesn't press it
		float dx = px - ButtonX[i], dy = py - ButtonY[i], d = dx * dx + dy * dy;
		if (d <= r * r && d < bestd) { best = i; bestd = d; }
	}
	return best;
}

// The game samples input once per tic. A press and release inside one tic would
// cancel out, so a quick tap's release waits for the next tic.
int TicCount = 0;
int PressTic[MaxButtons];
bool ReleasePending[MaxButtons];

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
	// A toggle (CROUCH by default): a tap holds it, the next tap lets go.
	if (Buttons[i].toggle)
	{
		if (!down) return;
		ButtonHeld[i] = !ButtonHeld[i];
		SendCommand(Buttons[i].command.GetChars(), ButtonHeld[i]);
		return;
	}
	if (ButtonHeld[i] == down) return;
	const auto &b = Buttons[i];
	if (down)
	{
		PressTic[i] = TicCount;
		ReleasePending[i] = false;
	}
	else if (b.command[0] == '+' && PressTic[i] == TicCount)
	{
		ReleasePending[i] = true;	// let go next tic
		return;
	}
	ButtonHeld[i] = down;
	if (b.command.CompareNoCase("menu") == 0)
	{
		event_t ev = {};
		ev.type = down ? EV_KeyDown : EV_KeyUp;
		ev.data1 = KEY_ESCAPE;
		D_PostEvent(&ev);
	}
	else
	{
		SendCommand(b.command.GetChars(), down);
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

		if (GUICapture && touch_controls && BackAvailable() && HitButton(px, py, w, h, true) >= 0)
		{
			// BACK: Escape, as a keyboard sends it to menus.
			f->role = Role::None;
			event_t ev = {};
			ev.type = EV_GUI_Event;
			ev.subtype = EV_GUI_KeyDown;
			ev.data1 = GK_ESCAPE;
			D_PostEvent(&ev);
			ev.subtype = EV_GUI_KeyUp;
			D_PostEvent(&ev);
			return;
		}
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
		if (b >= 0 && b == FireIndex)
		{
			f->role = Role::Button;
			f->button = 0;
			f->firePending = true;	// see FireHoldMs
		}
		else if (b >= 0)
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
			if (b != f->button && f->button != FireIndex)
			{
				// The thumb slid off: let go and keep looking with it.
				PressButton(f->button, false);
				f->role = Role::Look;
				f->button = -1;
			}
			else if (f->button == FireIndex)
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
			PressButton(FireIndex, true);	// a quick tap on FIRE: one shot (released next tic)
		PressButton(f->button, false);
		break;
	case Role::Look:
		// A quick tap that barely moved fires once.
		if (SDL_GetTicks() - f->downTime < 220 && f->travel < h * 0.02f)
		{
			if (FireIndex >= 0)
			{
				PressButton(FireIndex, true);
				PressButton(FireIndex, false);
			}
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
			PressButton(FireIndex, true);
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
	if (!touch_controls || twod == nullptr) return;
	const bool inMenu = GUICapture;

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
		if (b.menuOnly != inMenu) continue;
		if (b.menuOnly && !BackAvailable()) continue;
		float r = b.radius * dh * ky, cx = ButtonX[i] * kx, cy = ButtonY[i] * ky;
		FillCircle(cx, cy, r, ButtonHeld[i] ? PalEntry(255, 200, 210, 230) : PalEntry(255, 15, 18, 28), ButtonHeld[i] ? alpha * 1.6f : alpha);
		FFont *font = NewSmallFont;
		double ts = textScale * (b.radius >= 0.06f ? 1.0 : 0.8);
		double tw = font->StringWidth(b.label.GetChars()) * ts, th = font->GetHeight() * ts;
		DrawText(twod, font, CR_WHITE, cx - tw / 2, cy - th / 2, b.label.GetChars(),
			DTA_ScaleX, ts, DTA_ScaleY, ts, DTA_Alpha, double(fminf(1.f, alpha * 2.5f)), TAG_DONE);
	}

	if (inMenu) return;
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

CCMD(touch_reloadlayout)
{
	for (int i = 0; i < NumButtons; i++) if (!Buttons[i].toggle) PressButton(i, false);
	LoadLayout();
	LayoutW = LayoutH = 0;
	Printf("Touch layout: %d buttons from %s\n", NumButtons, LayoutPath().GetChars());
}
