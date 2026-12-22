// Copyright (C) 2026 FnQL contributors. GPL-2.0-or-later.
// Both browser and renderer must agree on the origin of the installed document.
#pragma once

#include "webui_backend.hpp"
#include "include/cef_app.h"
#include "include/cef_scheme.h"
#include "include/cef_v8.h"
#include <map>
#include <string>

namespace fnql::webui::cef {

inline constexpr char kEvaluate[] = "FnQL.Evaluate";
inline constexpr char kResult[] = "FnQL.Result";
inline constexpr char kPreload[] = "FnQL.Preload";
inline constexpr size_t kMaxResult = 16384;

inline bool TrustedFrame(CefRefPtr<CefFrame> frame) {
	return frame && frame->IsMain() && IsTrustedNavigationUrl(frame->GetURL().ToString());
}

class Application final : public CefApp, public CefRenderProcessHandler {
public:
	void OnRegisterCustomSchemes(CefRawPtr<CefSchemeRegistrar> registrar) override {
		registrar->AddCustomScheme("asset", CEF_SCHEME_OPTION_STANDARD |
			CEF_SCHEME_OPTION_SECURE | CEF_SCHEME_OPTION_CORS_ENABLED | CEF_SCHEME_OPTION_FETCH_ENABLED);
	}

	void OnBeforeCommandLineProcessing(const CefString& type,
			CefRefPtr<CefCommandLine> command) override {
		if (type.empty()) {
			command->AppendSwitch("disable-gpu");
			command->AppendSwitch("disable-background-networking");
			command->AppendSwitch("disable-extensions");
			command->AppendSwitch("disable-component-update");
		}
	}

	CefRefPtr<CefRenderProcessHandler> GetRenderProcessHandler() override { return this; }

	void OnBrowserCreated(CefRefPtr<CefBrowser> browser, CefRefPtr<CefDictionaryValue> info) override {
		if (info) preload_[browser->GetIdentifier()] = info->GetString(kPreload);
	}
	void OnBrowserDestroyed(CefRefPtr<CefBrowser> browser) override {
		preload_.erase(browser->GetIdentifier());
	}

	// The retail scripts read qz_instance during their first require(). Install
	// the engine's existing synchronous snapshot before any document script.
	void OnContextCreated(CefRefPtr<CefBrowser> browser, CefRefPtr<CefFrame> frame,
			CefRefPtr<CefV8Context> context) override {
		auto it = preload_.find(browser->GetIdentifier());
		if (!TrustedFrame(frame) || it == preload_.end() || it->second.empty()) return;
		CefRefPtr<CefV8Value> value;
		CefRefPtr<CefV8Exception> error;
		context->Eval(it->second, frame->GetURL(), 1, value, error);
	}

	bool OnProcessMessageReceived(CefRefPtr<CefBrowser>, CefRefPtr<CefFrame> frame,
			CefProcessId source, CefRefPtr<CefProcessMessage> message) override {
		if (source != PID_BROWSER || message->GetName() != kEvaluate || !frame) return false;
		auto args = message->GetArgumentList();
		auto reply = CefProcessMessage::Create(kResult);
		auto data = reply->GetArgumentList();
		data->SetInt(0, args->GetInt(0));
		data->SetNull(1);
		auto context = TrustedFrame(frame) ? frame->GetV8Context() : nullptr;
		if (context && context->Enter()) {
			CefRefPtr<CefV8Value> value;
			CefRefPtr<CefV8Exception> error;
			if (context->Eval(args->GetString(1), frame->GetURL(), 1, value, error) && value) {
				if (value->IsInt() || value->IsBool()) {
					data->SetInt(1, value->IsBool() ? int(value->GetBoolValue()) : value->GetIntValue());
				} else if (value->IsString()) {
					auto result = value->GetStringValue();
					if (result.length() <= kMaxResult) data->SetString(1, result);
				}
			}
			context->Exit();
		}
		frame->SendProcessMessage(PID_BROWSER, reply);
		return true;
	}
private:
	std::map<int, CefString> preload_;
	IMPLEMENT_REFCOUNTING(Application);
};

} // namespace fnql::webui::cef
