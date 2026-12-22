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
#include <climits>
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
int shortReadAt = -1, shortWriteAt = -1;
enum class SeekMode { Loose, Archive, Fail };
SeekMode seekMode = SeekMode::Loose;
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
	if (length && static_cast<int>(pos) == shortReadAt) --length;
	const int n = static_cast<int>(current->copy(static_cast<char *>(out), length, pos));
	pos += n;
	return n;
}

int Write(const void *data, int length, fileHandle_t handle)
{
	CHECK(handle == 1 && current && length >= 0);
	if (length && static_cast<int>(pos) == shortWriteAt) --length;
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
		if (seekMode == SeekMode::Fail || offset < 0 || static_cast<size_t>(offset) > current->size()) return -1;
		pos = offset;
		return seekMode == SeekMode::Archive ? static_cast<int>(offset) : 0;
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
	ai.BotGetWeaponInfo(ws, 0, &info);
	CHECK(info.number == 1);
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

// Version 4 keeps the directory readable. The writer converts it to version
// 5. Areas 1..129 lead into 130. Portal 131 links clusters 1 and 2,
// and adjacent portal 133 links clusters 2 and 3.
struct Map
{
	aas_header_t header;
	aas_plane_t planes[2];
	aas_area_t areas[134];
	aas_areasettings_t settings[134];
	aas_reachability_t reach[137];
	aas_node_t nodes[2];
	aas_portal_t portals[3];
	int index[4];
	aas_cluster_t clusters[4];

	void Build()
	{
		header.ident = LittleLong(AASID);
		header.version = LittleLong(AASVERSION_OLD);
		auto lump = [&](int id, const auto &array) {
			const int offset = static_cast<int>(reinterpret_cast<const char *>(&array) -
				reinterpret_cast<const char *>(this));
			header.lumps[id] = {LittleLong(offset), LittleLong(static_cast<int>(sizeof(array)))};
		};
		lump(AASLUMP_PLANES, planes);
		lump(AASLUMP_AREAS, areas);
		lump(AASLUMP_AREASETTINGS, settings);
		lump(AASLUMP_REACHABILITY, reach);
		lump(AASLUMP_NODES, nodes);
		lump(AASLUMP_PORTALS, portals);
		lump(AASLUMP_PORTALINDEX, index);
		lump(AASLUMP_CLUSTERS, clusters);
		float one = 1;
		planes[0].normal[0] = LittleFloat(one);
		nodes[1].children[0] = LittleLong(-1);
		nodes[1].children[1] = LittleLong(-2);
		int next = 1;
		auto link = [&](int target) {
			auto &r = reach[next++];
			r.areanum = LittleLong(target);
			r.traveltype = LittleLong(TRAVEL_WALK);
			r.traveltime = LittleShort(10);
		};
		for (int i = 1; i <= 132; ++i)
		{
			areas[i].areanum = LittleLong(i);
			auto &s = settings[i];
			s.presencetype = LittleLong(PRESENCE_NORMAL);
			s.cluster = LittleLong(i == 131 ? -1 : i == 132 ? 2 : 1);
			s.clusterareanum = LittleLong(i == 132 ? 1 : i - 1);
			s.firstreachablearea = LittleLong(next);
			if (i == 130) link(1);
			if (i == 131) link(132);
			link(i == 130 || i == 132 ? 131 : 130);
			s.numreachableareas = LittleLong(i == 130 || i == 131 ? 2 : 1);
		}
		areas[133].areanum = LittleLong(133);
		settings[133].cluster = LittleLong(-2);
		settings[133].presencetype = LittleLong(PRESENCE_NORMAL);
		settings[133].firstreachablearea = LittleLong(next);
		settings[133].numreachableareas = LittleLong(2);
		link(132);
		link(131);
		portals[1] = {LittleLong(131), LittleLong(1), LittleLong(2), {LittleLong(130), 0}};
		portals[2] = {LittleLong(133), LittleLong(2), LittleLong(3), {LittleLong(2), 0}};
		index[0] = index[1] = LittleLong(1);
		index[2] = index[3] = LittleLong(2);
		clusters[1] = {LittleLong(131), LittleLong(131), LittleLong(1), 0};
		clusters[2] = {LittleLong(3), LittleLong(3), LittleLong(2), LittleLong(1)};
		clusters[3] = {LittleLong(1), LittleLong(1), LittleLong(1), LittleLong(3)};
	}

	std::string Bytes() const { return {reinterpret_cast<const char *>(this), sizeof(*this)}; }
};

void TestMap()
{
	Map map = {};
	map.Build();
	const char *path = "maps/test.aas";
	auto reject = [&](const std::string &data, int error = BLERR_CANNOTREADAASLUMP) {
		files[path] = data;
		CHECK(AAS_LoadAASFile(path) == error);
		CHECK(!current && !AAS_Loaded() && !AAS_Initialized());
		CHECK(!aasworld.areas && !aasworld.numareas && !aasworld.clusters && !aasworld.numclusters);
	};
	CHECK(AAS_LoadAASFile(path) == BLERR_CANNOTOPENAASFILE);
	const size_t before = hunk.size();
	reject("EAAS");
	reject(map.Bytes().substr(0, sizeof(map) - 1));
	auto bad = map;
	bad.header.ident = 0;
	reject(bad.Bytes(), BLERR_WRONGAASFILEID);
	bad = map;
	bad.header.version = 0;
	reject(bad.Bytes(), BLERR_WRONGAASFILEVERSION);
	bad = map;
	bad.header.bspchecksum = LittleLong(1);
	reject(bad.Bytes(), BLERR_WRONGAASFILEVERSION);
	for (int length : {-1, 1, INT_MAX})
	{
		bad = map;
		bad.header.lumps[AASLUMP_CLUSTERS].filelen = LittleLong(length);
		reject(bad.Bytes());
	}
	bad = map;
	bad.header.lumps[AASLUMP_NODES].fileofs = LittleLong(INT_MAX);
	reject(bad.Bytes());
	bad = map;
	bad.header.lumps[AASLUMP_AREASETTINGS].filelen = 0;
	reject(bad.Bytes());
	CHECK(hunk.size() == before);

	// Put the nodes after the clusters to exercise forward and backward
	// seeks. A straight descent can exceed the trace stack's split limit.
	aas_node_t chain[250] = {};
	for (int i = 1; i < 249; ++i) chain[i].children[0] = LittleLong(i + 1);
	chain[249].children[0] = LittleLong(-1);
	bad = map;
	bad.header.lumps[AASLUMP_NODES] = {LittleLong(static_cast<int>(sizeof(map))),
		LittleLong(static_cast<int>(sizeof(chain)))};
	vec3_t point = {1, 0, 0};
	auto withNodes = [&]() {
		return bad.Bytes() + std::string(reinterpret_cast<const char *>(chain), sizeof(chain));
	};
	seekMode = SeekMode::Fail;
	reject(withNodes());
	for (auto mode : {SeekMode::Archive, SeekMode::Loose})
	{
		seekMode = mode;
		files[path] = withNodes();
		CHECK(AAS_LoadAASFile(path) == BLERR_NOERROR && AAS_PointAreaNum(point) == 1);
	}
	chain[1].children[0] = LittleLong(249);
	chain[249].children[0] = LittleLong(2);
	chain[2].children[0] = LittleLong(-2);
	files[path] = withNodes();
	CHECK(AAS_LoadAASFile(path) == BLERR_NOERROR && AAS_PointAreaNum(point) == 2);
	chain[2].children[1] = LittleLong(249);
	reject(withNodes());

	bad = map;
	bad.nodes[1].children[0] = LittleLong(1);
	reject(bad.Bytes());
	bad = map;
	bad.nodes[1].children[0] = LittleLong(-134);
	reject(bad.Bytes());
	bad = map;
	bad.areas[1].numfaces = LittleLong(1);
	reject(bad.Bytes());
	bad = map;
	bad.settings[0].numreachableareas = LittleLong(1);
	reject(bad.Bytes());
	bad = map;
	bad.settings[1].firstreachablearea = LittleLong(INT_MAX);
	reject(bad.Bytes());
	bad = map;
	bad.reach[1].areanum = LittleLong(134);
	reject(bad.Bytes());
	bad = map;
	bad.portals[1].frontcluster = LittleLong(4);
	reject(bad.Bytes());
	bad = map;
	bad.index[0] = LittleLong(-1);
	reject(bad.Bytes());

	// All individual ranges fit, but combining the entrances and exits of
	// area 130 would overflow the signed allocation size for travel times.
	bad = map;
	std::vector<aas_reachability_t> links(1);
	for (int i = 1; i <= 133; ++i)
	{
		const int count = i == 130 ? 65536 : 128;
		bad.settings[i].firstreachablearea = LittleLong(static_cast<int>(links.size()));
		bad.settings[i].numreachableareas = LittleLong(count);
		links.insert(links.end(), count, map.reach[1]);
	}
	const int bytes = static_cast<int>(links.size() * sizeof(links[0]));
	bad.header.lumps[AASLUMP_REACHABILITY] = {LittleLong(static_cast<int>(sizeof(map))), LittleLong(bytes)};
	reject(bad.Bytes() + std::string(reinterpret_cast<const char *>(links.data()), bytes));

	shortReadAt = sizeof(aas_header_t);
	reject(map.Bytes());
	shortReadAt = -1;
	CHECK(AAS_LoadAASFile(path) == BLERR_NOERROR);
	shortWriteAt = sizeof(aas_header_t);
	CHECK(!AAS_WriteAASFile("maps/short.aas") && !current);
	shortWriteAt = -1;
	CHECK(aasworld.areasettings[130].numreachableareas == 2);
	CHECK(AAS_WriteAASFile(path) && !current);
	CHECK(lib->BotLibLoadMap("test") == BLERR_NOERROR);
	CHECK(AAS_Loaded() && !AAS_Initialized());
	CHECK(lib->BotLibStartFrame(1) == BLERR_NOERROR && AAS_Initialized());
	int area = 0;
	CHECK(AAS_TraceAreas(point, point, &area, nullptr, 1) == 1 && area == 1);
	CHECK(AAS_BBoxAreas(point, point, &area, 1) == 1 && area == 1);
	CHECK(AAS_BBoxAreas(point, point, &area, 1) == 1 && area == 1);
	CHECK(aasworld.reversedreachability[130].numlinks == 130);
	for (int i = 1; i <= 129; ++i)
		CHECK(AAS_AreaTravelTimeToGoalArea(i, nullptr, 130, TFL_DEFAULT) == 11);
	// A portal outside cluster 1 must not overwrite area 1's cache slot.
	CHECK(AAS_AreaTravelTimeToGoalArea(1, nullptr, 131, TFL_DEFAULT) == 22);
}

int ReadInt(const std::string &bytes, size_t at)
{
	int result;
	CHECK(at + sizeof(result) <= bytes.size());
	std::memcpy(&result, bytes.data() + at, sizeof(result));
	return result;
}

void WriteInt(std::string &bytes, size_t at, int value)
{
	CHECK(at + sizeof(value) <= bytes.size());
	std::memcpy(bytes.data() + at, &value, sizeof(value));
}

void TestCache()
{
	const char *path = "maps/test.rcd";
	const int time = AAS_AreaTravelTimeToGoalArea(1, nullptr, 132, TFL_DEFAULT);
	CHECK(time > 0 && aasworld.portalcache[132]);
	AAS_WriteRouteCache();
	const auto saved = files.at(path);
	constexpr int header = 32;
	const int count = ReadInt(saved, 24) + ReadInt(saved, 28);
	CHECK(ReadInt(saved, 4) == 2 && ReadInt(saved, 24) == 1 && count > 1);
	CHECK(ReadInt(saved, header + 8) == 64 + 3 * aasworld.numportals);

	auto reload = [&](const std::string &bytes, bool expected) {
		AAS_FreeRoutingCaches();
		CHECK(!aasworld.oldestcache && !aasworld.newestcache);
		files[path] = bytes;
		AAS_InitRouting();
		CHECK(!current);
		int entries = 0;
		aas_routingcache_t *previous = nullptr;
		for (auto *c = aasworld.oldestcache; c; c = c->time_next)
		{
			CHECK(c->time_prev == previous && ++entries <= count);
			previous = c;
		}
		CHECK(previous == aasworld.newestcache);
		CHECK(entries == (expected ? count : 0));
		CHECK((aasworld.portalcache[132] != nullptr) == expected);
		CHECK(AAS_AreaTravelTimeToGoalArea(1, nullptr, 132, TFL_DEFAULT) == time);
		CHECK(AAS_AreaTravelTimeToGoalArea(1, nullptr, 130, TFL_DEFAULT) == 11);
	};
	reload(saved, true);

	// Old native dumps contained process addresses. Use nonzero placeholders
	// and verify that both record widths get fresh links and accounting.
	std::string wide = saved.substr(0, header);
	for (size_t p = header; p < saved.size(); )
	{
		const int size = ReadInt(saved, p + 8);
		CHECK(size >= 64 && p + size <= saved.size());
		CHECK(saved.substr(p + 40, 20) == std::string(20, '\0'));
		const int n = (size - 64) / 3;
		const size_t base = wide.size();
		wide.append(saved, p, 40);
		WriteInt(wide, base + 8, size + 24);
		wide.append(40, 'x');
		wide.append(saved, p + 60, 2 * n);
		wide.append(8, '\0');
		wide.append(saved, p + 64 + 2 * n, n);
		p += size;
	}
	reload(wide, true);
	CHECK(AAS_EnableRoutingArea(130, 0));
	CHECK(!aasworld.portalcache[132]);
	CHECK(!AAS_EnableRoutingArea(130, 1));
	reload("short", false);
	reload(saved.substr(0, saved.size() - 1), false);
	for (int offset : {0, 4, 16, 20, 24, 28, header + 8, header + 12, header + 16})
	{
		auto bad = saved;
		WriteInt(bad, offset, INT_MAX);
		reload(bad, false);
	}
	auto bad = saved;
	bad.back() = static_cast<char>(255);
	reload(bad, false);
	shortReadAt = header + 60;
	reload(saved, false);
	shortReadAt = -1;
	lib->BotLibVarSet("max_routingcache", "0");
	reload(saved, false);
	lib->BotLibVarSet("max_routingcache", "12288");
	reload(saved, true);
	shortWriteAt = header;
	AAS_WriteRouteCache();
	CHECK(!current && files.at(path).size() == header + 59);
	shortWriteAt = -1;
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
	TestMap();
	TestCache();
	Shutdown();
	return 0;
}
