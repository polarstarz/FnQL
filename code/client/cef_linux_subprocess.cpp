// Copyright (C) 2026 FnQL contributors. GPL-2.0-or-later.
#include "cef_linux_app.hpp"

// A sandboxed renderer must never enter the engine, open a game module or
// initialize Steam. CEF starts this small executable for its child processes.
int main(int argc, char** argv) {
	return CefExecuteProcess(CefMainArgs(argc, argv), new fnql::webui::cef::Application, nullptr);
}
