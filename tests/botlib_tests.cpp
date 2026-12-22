// Exercise the engine's actual botlib against in-memory files and tracked imports.
#include "../code/qcommon/q_shared.h"
#include "l_script.h"
#include "l_precomp.h"
#include "l_struct.h"
#include "l_libvar.h"
#include "aasfile.h"
#include "botlib.h"
#include "be_aas.h"
#include "be_aas_def.h"
#include "be_ai_weap.h"

#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <set>
#include <string>
#include <vector>

extern "C" {
void QDECL Com_Printf(const char *, ...) {}
void QDECL Com_Error(errorParm_t, const char *format, ...)
{
	va_list args;
	va_start(args, format);
	std::vfprintf(stderr, format, args);
	va_end(args);
	std::abort();
}
const char *Cvar_VariableString(const char *) { return ""; }
char *FS_BuildOSPath(const char *, const char *, const char *) { return nullptr; }
FILE *Sys_FOpen(const char *, const char *) { return nullptr; }
}

namespace {

#define CHECK(expr) do { if (!(expr)) { \
	std::fprintf(stderr, "%s:%d: %s failed\n", __FILE__, __LINE__, #expr); \
	std::exit(1); \
} } while (false)

std::set<void *> zone;
std::vector<void *> hunk;
std::map<std::string, std::string> files;
std::string *current;
size_t pos;
botlib_export_t *lib;

int Open(const char *name, fileHandle_t *handle, fsMode_t mode)
{
	CHECK(!current);
	*handle = 0;
	if (mode == FS_READ && files.find(name) == files.end()) return -1;
	current = &files[name];
	if (mode == FS_WRITE) current->clear();
	pos = 0;
	*handle = 1;
	return static_cast<int>(current->size());
}

int Read(void *out, int length, fileHandle_t handle)
{
	CHECK(handle == 1 && current && length >= 0 && pos <= current->size());
	const int n = static_cast<int>(current->copy(static_cast<char *>(out), length, pos));
	pos += n;
	return n;
}

int Write(const void *data, int length, fileHandle_t handle)
{
	CHECK(handle == 1 && current && length >= 0);
	current->replace(pos, length, static_cast<const char *>(data), length);
	pos += length;
	return length;
}

void QDECL Print(int type, const char *format, ...)
{
	if (type == PRT_MESSAGE) return;
	va_list args;
	va_start(args, format);
	std::vfprintf(stderr, format, args);
	va_end(args);
}

void Setup()
{
	botlib_import_t imports = {};
	imports.Print = Print;
	imports.GetMemory = [](int bytes) {
		CHECK(bytes > 0);
		void *p = std::malloc(bytes);
		CHECK(p && zone.insert(p).second);
		return p;
	};
	imports.FreeMemory = [](void *p) {
		CHECK(zone.erase(p) == 1);
		std::free(p);
	};
	imports.HunkAlloc = [](int bytes) {
		CHECK(bytes > 0);
		hunk.push_back(std::calloc(1, bytes));
		CHECK(hunk.back());
		return hunk.back();
	};
	imports.FS_FOpenFile = Open;
	imports.FS_Read = Read;
	imports.FS_Write = Write;
	imports.FS_Seek = [](fileHandle_t handle, long offset, fsOrigin_t origin) {
		CHECK(handle == 1 && current && origin == FS_SEEK_SET);
		if (offset < 0 || static_cast<size_t>(offset) > current->size()) return -1;
		pos = offset;
		return 0;
	};
	imports.FS_FCloseFile = [](fileHandle_t handle) {
		CHECK(handle == 1 && current);
		current = nullptr;
	};
	imports.BSPEntityData = []() -> char * { static char empty[] = ""; return empty; };
	lib = GetBotLibAPI(BOTLIB_API_VERSION, &imports);
	CHECK(lib);
	files["botfiles/weapons.c"] = R"(
		projectileinfo { name "shot" }
		weaponinfo { number 1 name "test" projectile "shot" }
	)";
	files["botfiles/items.c"] = R"(iteminfo "test" { })";
	files["botfiles/weights.c"] = R"(weight "test" switch(255) { default: return 5; })";
	files["botfiles/chat.c"] = R"(chat "test" { type "hello" { "hello"; } })";
	for (const char *name : {"syn.c", "rnd.c", "match.c", "rchat.c"})
		files[std::string("botfiles/") + name] = "\n";
	lib->BotLibVarSet("maxclients", "2");
	lib->BotLibVarSet("maxentities", "4");
	lib->BotLibVarSet("max_messages", "1");
	lib->BotLibVarSet("max_levelitems", "0");
	lib->BotLibVarSet("max_aaslinks", "1");
	CHECK(lib->BotLibSetup() == BLERR_NOERROR);
	CHECK(reinterpret_cast<uintptr_t>(aasworld.entities) % alignof(aas_entity_t) == 0);
}

void TestInputs()
{
	lib->BotLibVarSet("test", "12.");
	CHECK(LibVarGetValue("test") == 12);
	lib->BotLibVarSet("test", ".25");
	CHECK(LibVarGetValue("test") == 0.25f);
	lib->BotLibVarSet("test", "1..5");
	CHECK(LibVarGetValue("test") == 0);
	lib->BotLibVarSet("test", "99999999999999999");
	CHECK(LibVarCount("test", "4", 10) == 4);
	CHECK(lib->BotLibUpdateEntity(4, nullptr) == BLERR_INVALIDENTITYNUMBER);
	CHECK(lib->BotLibUpdateEntity(-1, nullptr) == BLERR_INVALIDENTITYNUMBER);
	CHECK(lib->BotLibUpdateEntity(3, nullptr) == BLERR_NOAASFILE);

	const auto &ea = lib->ea;
	bot_input_t input = {};
	vec3_t dir = {1, 0, 0};
	int area = -1;
	CHECK(!AAS_TraceAreas(dir, dir, &area, nullptr, 0) && area == -1);
	CHECK(!AAS_TraceAreas(dir, dir, nullptr, nullptr, 1));
	CHECK(!AAS_BBoxAreas(dir, dir, &area, -1) && area == -1);
	ea.EA_Attack(1);
	ea.EA_Move(1, dir, 600);
	ea.EA_SelectWeapon(1, 5);
	ea.EA_Jump(1);
	ea.EA_Attack(-1);
	ea.EA_ResetInput(2);
	ea.EA_GetInput(1, 0.5f, &input);
	CHECK(input.speed == 400 && input.dir[0] == 1 && input.thinktime == 0.5f);
	CHECK(input.actionflags == (ACTION_ATTACK | ACTION_JUMP));
	ea.EA_ResetInput(1);
	ea.EA_Jump(1);
	ea.EA_GetInput(1, 0, &input);
	CHECK(input.weapon == 5 && input.speed == 0 && input.actionflags == ACTION_JUMPEDLASTFRAME);
	ea.EA_GetInput(2, 1, &input);
	CHECK(!input.actionflags && !input.weapon && !input.thinktime);
}

void TestResources()
{
	const auto &ai = lib->ai;
	int inventory[256] = {};
	const int ws = ai.BotAllocWeaponState();
	const int gs = ai.BotAllocGoalState(1);
	weaponinfo_t info = {};
	ai.BotGetWeaponInfo(ws, 1, &info);
	CHECK(info.valid && info.number == 1);
	ai.BotGetWeaponInfo(ws, 32, &info);
	CHECK(info.number == 1);
	CHECK(ai.BotLoadWeaponWeights(ws, "weights.c") == BLERR_NOERROR);
	CHECK(ai.BotChooseBestFightWeapon(ws, inventory) == 1);
	CHECK(ai.BotLoadItemWeights(gs, "weights.c") == BLERR_NOERROR);
	const size_t loaded = zone.size();
	CHECK(ai.BotLoadItemWeights(gs, "weights.c") == BLERR_NOERROR);
	CHECK(zone.size() == loaded);
	lib->BotLibVarSet("bot_reloadcharacters", "1");
	ai.BotFreeItemWeights(gs);
	ai.BotFreeItemWeights(gs);
	CHECK(ai.BotChooseBestFightWeapon(ws, inventory) == 1);
	CHECK(ai.BotLoadItemWeights(gs, "weights.c") == BLERR_NOERROR);
	lib->BotLibVarSet("bot_reloadcharacters", "0");
	ai.BotFreeGoalState(gs);
	CHECK(ai.BotLoadWeaponWeights(ws, "missing.c") == BLERR_CANNOTLOADWEAPONWEIGHTS);
	CHECK(ai.BotChooseBestFightWeapon(ws, inventory) == 0);
	for (const char *invalid : {
		R"(weight "bad" switch(256) { default: return 3; })",
		R"(weight "valid" return 2; weight "bad" switch(0) { case 0: bogus })",
		R"(weight "incomplete" { return 3; )"})
	{
		files["botfiles/bad.c"] = invalid;
		const size_t before = zone.size();
		CHECK(ai.BotLoadWeaponWeights(ws, "bad.c") == BLERR_CANNOTLOADWEAPONWEIGHTS);
		CHECK(zone.size() == before);
	}
	ai.BotFreeWeaponState(ws);

	for (int i = 1; i <= MAX_CLIENTS; ++i) CHECK(ai.BotAllocChatState() == i);
	CHECK(!ai.BotAllocChatState());
	CHECK(!ai.BotNumInitialChats(1, "hello"));
	CHECK(ai.BotLoadChatFile(1, "chat.c", "test") == BLERR_NOERROR);
	CHECK(ai.BotLoadChatFile(2, "chat.c", "test") == BLERR_NOERROR);
	lib->BotLibVarSet("bot_reloadcharacters", "1");
	CHECK(ai.BotLoadChatFile(1, "chat.c", "test") == BLERR_NOERROR);
	CHECK(ai.BotNumInitialChats(2, "hello") == 1);
	ai.BotFreeChatState(2);
	lib->BotLibVarSet("bot_reloadcharacters", "0");
	CHECK(ai.BotLoadChatFile(1, "missing.c", "test") == BLERR_CANNOTLOADICHAT);
	CHECK(!ai.BotNumInitialChats(1, "hello"));
	CHECK(ai.BotLoadChatFile(1, "chat.c", "test") == BLERR_NOERROR);
	CHECK(ai.BotNumInitialChats(1, "hello") == 1);
	ai.BotQueueConsoleMessage(MAX_CLIENTS, CMS_CHAT, "last slot");
	CHECK(ai.BotNumConsoleMessages(MAX_CLIENTS) == 1);
}

void Shutdown()
{
	CHECK(lib->BotLibShutdown() == BLERR_NOERROR);
	CHECK(!current);
	CHECK(zone.empty());
	for (void *p : hunk) std::free(p);
	hunk.clear();
}

} // namespace

int main()
{
	Setup();
	TestInputs();
	TestResources();
	Shutdown();
	return 0;
}
