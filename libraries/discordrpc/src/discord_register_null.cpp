// Protocol registration for platforms without a Discord client (iOS): nothing to register.
#include "discord_rpc.h"
#include "discord_register.h"

extern "C" DISCORD_EXPORT void Discord_Register(const char*, const char*) {}
extern "C" DISCORD_EXPORT void Discord_RegisterSteamGame(const char*, const char*) {}
