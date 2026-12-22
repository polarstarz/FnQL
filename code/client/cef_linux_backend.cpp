// Copyright (C) 2026 FnQL contributors. GPL-2.0-or-later.
// CEF 156 offscreen adapter for the optional Linux AMD64 client.
#include "cef_linux_app.hpp"
#include "include/cef_parser.h"
#include "include/cef_task.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <dlfcn.h>
#include <filesystem>
#include <memory>
#include <thread>
#include <vector>
#include <unistd.h>

namespace fnql::webui::cef {
namespace {

using namespace std::chrono_literals;
namespace fs = std::filesystem;

constexpr size_t kMaxBytes = 64 * 1024 * 1024;

bool Fits(SurfaceSize size) {
	return size.IsValid() && size.width <= 8192 && size.height <= 8192 &&
		size_t(size.width) * size.height <= kMaxBytes / 4;
}

template<class Predicate>
bool WaitFor(Predicate done, std::chrono::milliseconds budget) {
	const auto deadline = std::chrono::steady_clock::now() + budget;
	while (!done()) {
		CefDoMessageLoopWork();
		if (done()) break;
		if (std::chrono::steady_clock::now() >= deadline) return false;
		std::this_thread::sleep_for(1ms);
	}
	return true;
}

// All fields are exclusively accessed on the game's main thread (CEF UI).
// Pending I/O retains the session, never the engine's borrowed buffers.
struct Session {
	HostServices services;
	BackendStatus status;
	std::vector<uint8_t> pixels;
	bool closing = false;
	int pending = 0;
	CefRefPtr<CefListValue> result;
};

class Resource final : public CefResourceHandler {
public:
	Resource(std::shared_ptr<Session> session, std::string url)
		: session_(std::move(session)), url_(std::move(url)) {}

	bool Open(CefRefPtr<CefRequest>, bool& ready, CefRefPtr<CefCallback> callback) override {
		ready = false;
		return CefPostTask(TID_UI, new ResolveTask(this, callback));
	}

	void GetResponseHeaders(CefRefPtr<CefResponse> response, int64_t& length, CefString&) override {
		response->SetStatus(bytes_.empty() ? 404 : 200);
		response->SetMimeType(mime_);
		response->SetHeaderByName("Cache-Control", "no-store", true);
		response->SetHeaderByName("Access-Control-Allow-Origin", "asset://ql", true);
		response->SetHeaderByName("Content-Security-Policy",
			"default-src 'self' data: blob: asset:; script-src 'self' 'unsafe-inline' 'unsafe-eval'; "
			"object-src 'none'; style-src 'self' 'unsafe-inline'; frame-src 'none'; "
			"form-action 'none'; base-uri 'self'", true);
		length = static_cast<int64_t>(bytes_.size());
	}

	bool Read(void* output, int count, int& read, CefRefPtr<CefResourceReadCallback>) override {
		read = 0;
		if (count <= 0 || offset_ >= bytes_.size()) return false;
		read = static_cast<int>(std::min(size_t(count), bytes_.size() - offset_));
		std::memcpy(output, bytes_.data() + offset_, read);
		offset_ += read;
		return true;
	}

	void Cancel() override { cancelled_ = true; }

private:
	class ResolveTask final : public CefTask {
	public:
		ResolveTask(CefRefPtr<Resource> owner, CefRefPtr<CefCallback> callback)
			: owner_(owner), callback_(callback) {}
		void Execute() override { owner_->Resolve(callback_); }
	private:
		CefRefPtr<Resource> owner_;
		CefRefPtr<CefCallback> callback_;
		IMPLEMENT_REFCOUNTING(ResolveTask);
	};

	void Resolve(CefRefPtr<CefCallback> callback) {
		if (cancelled_ || session_->closing) {
			callback->Cancel();
			return;
		}
		constexpr std::string_view wake = "asset://fnqlbridge/pending/";
		if (url_.starts_with(wake)) {
			auto id = std::string_view(url_).substr(wake.size());
			auto dash = id.find('-');
			if (id.size() <= 41 && dash > 0 && dash <= 20 && dash + 1 < id.size() &&
					id.size() - dash <= 21 && id.find_last_of('-') == dash &&
					id.find_first_not_of("0123456789-") == id.npos) {
				session_->status.nativeRequestNotificationsReady = true;
				session_->status.nativeRequestsPending = true;
				bytes_.push_back('1');
			}
		} else {
			const auto& host = session_->services;
			ResourceBuffer resource{};
			if (host.requestResource(host.context, url_, &resource)) {
				if (resource.bytes && resource.size && resource.size <= kMaxBytes) {
					try {
						bytes_.assign(resource.bytes, resource.bytes + resource.size);
					} catch (const std::bad_alloc&) {
						bytes_.clear();
					}
				}
				host.releaseResource(host.context, &resource);
			}
			if (url_.starts_with("asset://steam/avatar/")) mime_ = "image/png";
			else if (auto dot = url_.rfind('.'); dot != url_.npos) {
				auto ext = url_.substr(dot + 1);
				auto mime = CefGetMimeType(ext);
				if (!mime.empty()) mime_ = mime;
			}
		}
		callback->Continue();
	}

	std::shared_ptr<Session> session_;
	const std::string url_;
	CefString mime_ = "text/plain";
	std::vector<uint8_t> bytes_;
	size_t offset_ = 0;
	std::atomic_bool cancelled_{false};
	IMPLEMENT_REFCOUNTING(Resource);
};

class View final : public CefClient, public CefRenderHandler, public CefLifeSpanHandler,
		public CefRequestHandler, public CefResourceRequestHandler, public CefLoadHandler,
		public CefJSDialogHandler, public CefDialogHandler {
public:
	explicit View(std::shared_ptr<Session> session) : session_(std::move(session)) {}
	CefRefPtr<CefRenderHandler> GetRenderHandler() override { return this; }
	CefRefPtr<CefLifeSpanHandler> GetLifeSpanHandler() override { return this; }
	CefRefPtr<CefRequestHandler> GetRequestHandler() override { return this; }
	CefRefPtr<CefLoadHandler> GetLoadHandler() override { return this; }
	CefRefPtr<CefJSDialogHandler> GetJSDialogHandler() override { return this; }
	CefRefPtr<CefDialogHandler> GetDialogHandler() override { return this; }

	void GetViewRect(CefRefPtr<CefBrowser>, CefRect& rect) override {
		auto size = session_->status.surface;
		rect = CefRect(0, 0, size.width, size.height);
	}
	void OnPaint(CefRefPtr<CefBrowser>, PaintElementType type, const RectList&,
			const void* pixels, int width, int height) override {
		auto& state = session_->status;
		if (type != PET_VIEW || session_->closing || !pixels ||
				state.surface != SurfaceSize{width, height} || !Fits(state.surface)) return;
		auto& output = session_->pixels;
		try {
			output.resize(size_t(width) * height * 4);
		} catch (const std::bad_alloc&) {
			state.crashed = true;
			return;
		}
		auto src = static_cast<const uint8_t*>(pixels);
		for (size_t i = 0; i < output.size(); i += 4) {
			output[i] = src[i + 2];
			output[i + 1] = src[i + 1];
			output[i + 2] = src[i];
			output[i + 3] = src[i + 3];
		}
		state.surfaceDirty = true;
	}

	// Deny navigation outside the local main document. Disable Chromium's
	// default network and file handlers even when a request is rejected.
	bool OnBeforeBrowse(CefRefPtr<CefBrowser>, CefRefPtr<CefFrame> frame,
			CefRefPtr<CefRequest> request, bool, bool) override {
		return !frame->IsMain() || !IsTrustedNavigationUrl(request->GetURL().ToString());
	}

	CefRefPtr<CefResourceRequestHandler> GetResourceRequestHandler(CefRefPtr<CefBrowser>,
			CefRefPtr<CefFrame>, CefRefPtr<CefRequest>, bool, bool, const CefString&,
			bool& disableDefault) override {
		disableDefault = true;
		return this;
	}

	CefRefPtr<CefResourceHandler> GetResourceHandler(CefRefPtr<CefBrowser>, CefRefPtr<CefFrame>,
			CefRefPtr<CefRequest> request) override {
		if (request->GetMethod() != "GET") return nullptr;
		auto url = request->GetURL().ToString();
		if (url.empty() || url.size() >= 1024) return nullptr;
		if (auto end = url.find_first_of("?#"); end != url.npos) url.resize(end);
		if (!IsTrustedNavigationUrl(url) && !url.starts_with("asset://steam/avatar/") &&
				!url.starts_with("asset://fnqlbridge/pending/")) return nullptr;
		return new Resource(session_, std::move(url));
	}

	bool OnBeforePopup(CefRefPtr<CefBrowser>, CefRefPtr<CefFrame>, int, const CefString&,
			const CefString&, CefLifeSpanHandler::WindowOpenDisposition, bool, const CefPopupFeatures&, CefWindowInfo&,
			CefRefPtr<CefClient>&, CefBrowserSettings&, CefRefPtr<CefDictionaryValue>&, bool*) override {
		return true;
	}
	bool OnJSDialog(CefRefPtr<CefBrowser>, const CefString&, JSDialogType, const CefString&,
			const CefString&, CefRefPtr<CefJSDialogCallback>, bool& suppress) override {
		suppress = true;
		return false;
	}
	bool OnFileDialog(CefRefPtr<CefBrowser>, FileDialogMode, const CefString&, const CefString&,
			const std::vector<CefString>&, const std::vector<CefString>&, const std::vector<CefString>&,
			CefRefPtr<CefFileDialogCallback> callback) override {
		callback->Cancel();
		return true;
	}

	void OnBeforeClose(CefRefPtr<CefBrowser>) override { session_->status.viewAlive = false; }
	void OnRenderProcessTerminated(CefRefPtr<CefBrowser>, TerminationStatus, int code,
			const CefString&) override {
		session_->status.crashed = true;
		session_->status.nativeErrorCode = code;
	}
	void OnLoadingStateChange(CefRefPtr<CefBrowser>, bool loading, bool, bool) override {
		session_->status.loading = loading;
	}
	void OnLoadEnd(CefRefPtr<CefBrowser>, CefRefPtr<CefFrame> frame, int code) override {
		if (TrustedFrame(frame)) {
			session_->status.windowObjectBound = code == 200;
			if (code != 200) session_->status.nativeErrorCode = code;
		}
	}
	bool OnProcessMessageReceived(CefRefPtr<CefBrowser>, CefRefPtr<CefFrame> frame,
			CefProcessId source, CefRefPtr<CefProcessMessage> message) override {
		if (source != PID_RENDERER || message->GetName() != kResult || !TrustedFrame(frame)) return false;
		auto data = message->GetArgumentList();
		if (data->GetSize() == 2 && data->GetInt(0) == session_->pending) session_->result = data->Copy();
		return true;
	}
private:
	const std::shared_ptr<Session> session_;
	IMPLEMENT_REFCOUNTING(View);
};

constexpr BackendResult Failure(std::string_view detail) {
	return BackendResult::Failure(BackendError::OperationFailed, detail);
}

class Browser final : public Backend {
public:
	BackendDescriptor Describe() const noexcept override {
		return { kBackendInterfaceVersion, "Linux CEF (offscreen)",
			Capability::SoftwareSurface | Capability::TransparentView | Capability::ResourceRequests |
			Capability::IntegerScriptResult | Capability::StringScriptResult |
			Capability::NativeRequestNotifications, true };
	}

	BackendResult Start(const StartupParameters& parameters) noexcept override {
		Shutdown();
		if (!Fits(parameters.initialSurface) || !parameters.hostServices.CanRequestResources())
			return Failure("CEF needs a bounded view and an installed resource provider");
		try {
			if (!Initialize()) return Failure("CEF failed to initialize its browser or renderer helper");
			session_ = std::make_shared<Session>();
			session_->status.surface = parameters.initialSurface;
			session_->services = parameters.hostServices;
			CefWindowInfo info;
			info.SetAsWindowless(0);
			CefBrowserSettings settings;
			settings.windowless_frame_rate = 60;
			settings.background_color = 0;
			settings.javascript_access_clipboard = STATE_DISABLED;
			settings.javascript_dom_paste = STATE_DISABLED;
			settings.local_storage = STATE_DISABLED;
			auto extra = CefDictionaryValue::Create();
			extra->SetString(kPreload, std::string(parameters.startupScript));
			browser_ = CefBrowserHost::CreateBrowserSync(info, new View(session_), "", settings, extra, nullptr);
			if (!browser_) return Failure("CEF could not create an offscreen browser");
			session_->status.viewAlive = true;
			return SetFocus(true);
		} catch (...) {
			Shutdown();
			return Failure("CEF startup failed");
		}
	}

	void Shutdown() noexcept override {
		if (session_) {
			session_->closing = true;
			session_->services = {};
			if (browser_) {
				browser_->GetHost()->CloseBrowser(true);
				WaitFor([&] { return !session_->status.viewAlive; }, 2s);
				browser_ = nullptr;
			}
			session_.reset();
		}
		mouse_ = {};
	}

	BackendStatus Status() const noexcept override {
		BackendStatus snapshot = session_ ? session_->status : BackendStatus{};
		if (snapshot.crashed) snapshot.viewAlive = snapshot.windowObjectBound = false;
		return snapshot;
	}
	BackendResult Pump() noexcept override {
		CefDoMessageLoopWork();
		if (session_->status.crashed) return BackendResult::Failure(BackendError::Crashed, "CEF renderer stopped");
		return {};
	}
	BackendResult Navigate(std::string_view url) noexcept override {
		if (!IsTrustedNavigationUrl(url)) return Failure("CEF refused non-local navigation");
		session_->status.loading = true;
		session_->status.windowObjectBound = false;
		session_->status.nativeRequestsPending = false;
		session_->status.nativeRequestNotificationsReady = false;
		browser_->GetMainFrame()->LoadURL(std::string(url));
		return {};
	}
	BackendResult Resize(SurfaceSize size) noexcept override {
		if (!Fits(size)) return Failure("CEF surface exceeds the view budget");
		if (size != session_->status.surface) {
			session_->status.surface = size;
			session_->status.surfaceDirty = false;
			session_->pixels.clear();
			browser_->GetHost()->WasResized();
		}
		return {};
	}
	BackendResult CopySurface(const MutableSurface& target) noexcept override {
		if (!target.IsValid() || target.size != session_->status.surface || session_->pixels.empty())
			return BackendResult::Failure(BackendError::SurfaceMismatch, "CEF has no paint at this size");
		const size_t stride = size_t(target.size.width) * 4;
		for (int row = 0; row < target.size.height; ++row)
			std::memcpy(target.pixels + row * target.rowStride, session_->pixels.data() + row * stride, stride);
		session_->status.surfaceDirty = false;
		return {};
	}
	BackendResult ExecuteScript(const ScriptRequest& request) noexcept override {
		auto frame = browser_->GetMainFrame();
		if (!request.frame.empty() || !TrustedFrame(frame)) return Failure("CEF document is not ready");
		frame->ExecuteJavaScript(std::string(request.source), frame->GetURL(), 1);
		return {};
	}
	IntegerScriptResult EvaluateInteger(const ScriptRequest& request) noexcept override {
		auto data = Evaluate(request);
		if (!data || data->GetType(1) != VTYPE_INT) return { Failure("CEF returned no integer"), 0 };
		return { {}, data->GetInt(1) };
	}
	StringScriptResult EvaluateString(const ScriptRequest& request, char* buffer, size_t capacity) noexcept override {
		if (buffer && capacity) buffer[0] = 0;
		auto data = Evaluate(request);
		if (!data || data->GetType(1) != VTYPE_STRING) return { Failure("CEF returned no string"), 0 };
		auto value = data->GetString(1).ToString();
		if (!buffer || value.size() >= capacity || value.find('\0') != value.npos)
			return { Failure("CEF string does not fit the destination"), 0 };
		std::memcpy(buffer, value.c_str(), value.size() + 1);
		return { {}, value.size() };
	}
	BackendResult AcknowledgeNativeRequests() noexcept override {
		session_->status.nativeRequestsPending = false;
		return {};
	}
	BackendResult SetZoom(int percent) noexcept override {
		if (percent <= 0 || percent > 1000) return Failure("Invalid CEF zoom");
		browser_->GetHost()->SetZoomLevel(std::log(percent / 100.0) / std::log(1.2));
		return {};
	}
	BackendResult SetRenderingPaused(bool pause) noexcept override {
		if (session_->status.renderingPaused != pause) browser_->GetHost()->WasHidden(pause);
		session_->status.renderingPaused = pause;
		return {};
	}
	BackendResult SetFocus(bool focus) noexcept override {
		browser_->GetHost()->SetFocus(focus);
		session_->status.focused = focus;
		return {};
	}
	BackendResult InjectMouseMove(const MouseMoveEvent& event) noexcept override {
		mouse_.x = event.x;
		mouse_.y = event.y;
		browser_->GetHost()->SendMouseMoveEvent(mouse_, false);
		return {};
	}
	BackendResult InjectMouseButton(const MouseButtonEvent& event) noexcept override {
		const bool up = event.action == ButtonAction::Release;
		const auto button = event.button == MouseButton::Left ? MBT_LEFT :
			event.button == MouseButton::Middle ? MBT_MIDDLE : MBT_RIGHT;
		const uint32_t flag = button == MBT_LEFT ? EVENTFLAG_LEFT_MOUSE_BUTTON :
			button == MBT_MIDDLE ? EVENTFLAG_MIDDLE_MOUSE_BUTTON : EVENTFLAG_RIGHT_MOUSE_BUTTON;
		if (up) mouse_.modifiers &= ~flag;
		else mouse_.modifiers |= flag;
		browser_->GetHost()->SendMouseClickEvent(mouse_, button, up, 1);
		return {};
	}
	BackendResult InjectMouseWheel(const MouseWheelEvent& event) noexcept override {
		browser_->GetHost()->SendMouseWheelEvent(mouse_, std::clamp(event.horizontalTicks, -100, 100) * 120,
			std::clamp(event.verticalTicks, -100, 100) * 120);
		return {};
	}
	BackendResult InjectKeyboard(const KeyboardEvent& event) noexcept override {
		CefKeyEvent key;
		key.type = event.type == KeyboardEventType::Character ? KEYEVENT_CHAR :
			event.type == KeyboardEventType::KeyDown ? KEYEVENT_RAWKEYDOWN : KEYEVENT_KEYUP;
		key.windows_key_code = int(event.virtualKey);
		key.native_key_code = int(event.nativeKey);
		if (key.type == KEYEVENT_CHAR) key.character = key.unmodified_character = char16_t(event.virtualKey);
		browser_->GetHost()->SendKeyEvent(key);
		return {};
	}
	BackendResult StopLoading() noexcept override { browser_->StopLoad(); return {}; }
	BackendResult ClearCache() noexcept override {
		// All local responses are no-store. No HTTP or disk cache is exposed.
		browser_->ReloadIgnoreCache();
		return {};
	}
	BackendResult Reload(bool bypass) noexcept override {
		if (bypass) browser_->ReloadIgnoreCache();
		else browser_->Reload();
		return {};
	}

private:
	bool Initialize();
	CefRefPtr<CefListValue> Evaluate(const ScriptRequest& request) {
		auto frame = browser_->GetMainFrame();
		if (!request.frame.empty() || !TrustedFrame(frame) || session_->closing || session_->status.crashed) return nullptr;
		auto message = CefProcessMessage::Create(kEvaluate);
		auto args = message->GetArgumentList();
		// No stale reply can satisfy a subsequent evaluation after timeout or reload.
		session_->pending = session_->pending == INT_MAX ? 1 : session_->pending + 1;
		args->SetInt(0, session_->pending);
		args->SetString(1, std::string(request.source));
		session_->result = nullptr;
		frame->SendProcessMessage(PID_RENDERER, message);
		WaitFor([&] { return session_->result || session_->status.crashed; }, 100ms);
		return session_->result;
	}

	std::shared_ptr<Session> session_;
	CefRefPtr<CefBrowser> browser_;
	CefMouseEvent mouse_;
	bool initialized_ = false;
};

// CEF only supports one initialization per process. Renderer restarts close
// the browser and create a fresh view on the existing main-thread runtime.
Browser backend;

bool Browser::Initialize() {
	if (initialized_) return true;
	if (geteuid() == 0) return false; // Do not run Chromium without its sandbox.
	const fs::path helper = fs::read_symlink("/proc/self/exe").parent_path() / "fnql-cef";
	// Chromium itself looks up ICU relative to the loaded shared object before
	// applying settings. Reject an incomplete runtime before it aborts.
	Dl_info module{};
	if (!dladdr(dlsym(RTLD_DEFAULT, "cef_initialize"), &module) || !module.dli_fname) return false;
	const fs::path resources = fs::canonical(module.dli_fname).parent_path();
	const auto* home = std::getenv("HOME");
	if (!home || !fs::path(home).is_absolute() || access(helper.c_str(), X_OK)) return false;
	for (auto file : {"icudtl.dat", "v8_context_snapshot.bin", "resources.pak", "locales/en-US.pak",
			"chrome_100_percent.pak", "chrome_200_percent.pak"}) {
		if (!fs::is_regular_file(resources / file)) return false;
	}
	CefSettings settings;
	settings.windowless_rendering_enabled = true;
	settings.command_line_args_disabled = true;
	settings.log_severity = LOGSEVERITY_WARNING;
	CefString(&settings.browser_subprocess_path) = helper.string();
	CefString(&settings.resources_dir_path) = resources.string();
	CefString(&settings.locales_dir_path) = (resources / "locales").string();
	CefString(&settings.root_cache_path) = (fs::path(home) / ".cache/fnql/cef").string();
	std::string name = fs::read_symlink("/proc/self/exe").string();
	char* argv[] = {name.data(), nullptr};
	if (!CefInitialize(CefMainArgs(1, argv), settings, new Application, nullptr)) return false;
	initialized_ = true;
	std::atexit([] {
		backend.Shutdown();
		CefShutdown();
	});
	return true;
}

} // anonymous namespace
} // namespace fnql::webui::cef

namespace fnql::webui {
void InstallLinuxCefBackend(BackendHost& host) noexcept {
	host.InstallBackend(cef::backend);
}
}
