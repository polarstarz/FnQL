// Copyright (C) 2026 FnQL contributors. GPL-2.0-or-later.
// A browser integration test with no retail, network or Steam dependency.
#include "webui_backend.hpp"
#include <chrono>
#include <cstdio>
#include <thread>
#include <vector>

namespace fnql::webui { void InstallLinuxCefBackend(BackendHost&) noexcept; }

namespace {
using namespace fnql::webui;
using namespace std::chrono_literals;

struct Fixture {
	int received = 0;
	int released = 0;
	bool unexpected = false;
};

constexpr std::string_view page = R"html(<!doctype html>
<style>body { background:#123456; margin:0 }</style>
<input id="entry" style="width:200px;height:30px">
<script>
window.atLoad = window.fixtureValue || 0;
window.clicks = 0;
document.addEventListener('click', function(){ window.clicks++ });
fetch('asset://fnqlbridge/pending/42-1').catch(function(){});
</script>)html";

bool Request(void* context, std::string_view path, ResourceBuffer* out) noexcept {
	auto& f = *static_cast<Fixture*>(context);
	if (path == "asset://ql/favicon.ico") return false;
	if (path != "asset://ql/index.html") {
		f.unexpected = true;
		return false;
	}
	++f.received;
	*out = {reinterpret_cast<const uint8_t*>(page.data()), page.size(), context};
	return true;
}

void Release(void* context, ResourceBuffer* buffer) noexcept {
	auto& f = *static_cast<Fixture*>(context);
	if (buffer->releaseToken != context) f.unexpected = true;
	++f.released;
	*buffer = {};
}

template<class Predicate>
bool Wait(BackendHost& host, Predicate condition) {
	const auto until = std::chrono::steady_clock::now() + 5s;
	while (std::chrono::steady_clock::now() < until) {
		if (!host.Pump() || host.Status().crashed) return false;
		if (condition()) return true;
		std::this_thread::sleep_for(4ms);
	}
	return false;
}

bool Matches(BackendHost& host, std::string_view expression, int expected) {
	const auto result = host.EvaluateInteger({expression, ""});
	return result.result && result.value == expected;
}

bool Painted(BackendHost& host, SurfaceSize size) {
	const size_t stride = size_t(size.width) * 4 + 8;
	std::vector<uint8_t> copy(stride * size.height, 0xab);
	return Wait(host, [&] {
		if (!host.Status().surfaceDirty || !host.CopySurface({copy.data(), copy.size(), stride, size})) return false;
		const auto* row = copy.data() + (size.height - 1) * stride;
		return row[0] == 0x12 && row[1] == 0x34 && row[2] == 0x56 && row[3] == 0xff && row[stride - 1] == 0xab;
	});
}
}

#define CHECK(expr) do { if (!(expr)) { \
	std::fprintf(stderr, "Failed on line %d: %s\n", __LINE__, #expr); return 1; } } while (false)

int main() {
	Fixture fixture;
	BackendHost host;
	InstallLinuxCefBackend(host);
	StartupParameters params;
	params.initialSurface = {320, 180};
	params.hostServices = {&fixture, Request, Release};
	params.startupScript = "window.fixtureValue=73;";
	for (int run = 0; run < 2; ++run) {
		CHECK(host.Start(params));
		CHECK(!host.Navigate("https://invalid.example/"));
		CHECK(!host.Navigate("file:///etc/hosts"));
		CHECK(!host.Navigate("asset://other/index.html"));
		CHECK(host.Navigate("asset://ql/index.html?version=1#test"));
		CHECK(Wait(host, [&] { return host.Status().windowObjectBound && Matches(host, "window.atLoad", 73); }));
		CHECK(Painted(host, params.initialSurface));
		CHECK(Wait(host, [&] { return host.Status().nativeRequestsPending; }));
		CHECK(host.AcknowledgeNativeRequests() && !host.Status().nativeRequestsPending);
		CHECK(host.InjectMouseMove({20, 12}));
		CHECK(host.InjectMouseButton({MouseButton::Left, ButtonAction::Press}));
		CHECK(host.InjectMouseButton({MouseButton::Left, ButtonAction::Release}));
		CHECK(Wait(host, [&] { return Matches(host, "window.clicks", 1); }));
		CHECK(host.InjectKeyboard({KeyboardEventType::KeyDown, 'A'}));
		CHECK(host.InjectKeyboard({KeyboardEventType::Character, 'a'}));
		CHECK(host.InjectKeyboard({KeyboardEventType::KeyUp, 'A'}));
		CHECK(Wait(host, [&] { return Matches(host, "document.getElementById('entry').value==='a'?1:0", 1); }));
		char value[8] = {};
		CHECK(host.EvaluateString({"'text'", ""}, value, sizeof(value)).result && std::string_view(value) == "text");
		CHECK(!host.EvaluateString({"'oversize'", ""}, value, sizeof(value)).result && value[0] == 0);
		CHECK(!host.EvaluateInteger({"1", "subframe"}).result);
		CHECK(host.ExecuteScript({"window.changed=19;", ""}));
		CHECK(Wait(host, [&] { return Matches(host, "window.changed", 19); }));
		CHECK(host.SetRenderingPaused(true) && host.SetRenderingPaused(false));
		CHECK(!host.Resize({8192, 8192}));
		CHECK(host.Resize({400, 240}));
		CHECK(Painted(host, {400, 240}));
		const auto previous = fixture.received;
		CHECK(host.Reload(true));
		CHECK(Wait(host, [&] { return fixture.received > previous && Matches(host, "window.atLoad+window.clicks", 73); }));
		host.Shutdown();
		CHECK(!host.Status().viewAlive && fixture.received == fixture.released && !fixture.unexpected);
	}
	return 0;
}
