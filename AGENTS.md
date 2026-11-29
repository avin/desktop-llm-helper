# DesktopLLMHelper Rules

Scope: Windows-only Qt 6 Widgets application.

- Target Windows only. CMake must fail on non-WIN32. Do not add cross-platform guards or stubs.
- User-visible strings must be English. Russian is allowed only in comments.
- Keep configuration persistence in ConfigStore. Do not duplicate JSON parsing/formatting elsewhere.
- UI logic stays in MainWindow, ProvidersWidget (provider list), ModelSetupWidget (provider + model + parameters editor), TaskWidget, TaskWindow (task menu and insert mode), ChatWindow (response window) and MarkdownView. Pass data via AppConfig/AppSettings/ProviderDefinition/ModelSetup/TaskDefinition.
- A task uses either the default ModelSetup or its own ModelSetup as a whole; never merge the two.
- Only the OpenAI-compatible protocol exists today. A new provider type gets its own ProviderType value and its protocol functions in LlmApi.
- LLM protocol logic (URLs, proxy parsing, request bodies, SSE parsing, error extraction, retry policy) stays in LlmApi as pure functions. Network I/O goes through LlmRequest (chat) and ModelListLoader (model list).
- Clipboard and synthetic key input go through ClipboardUtils.
- Use Qt ownership and parenting for memory management. Avoid manual deletes unless required.
- Keep network calls async with QNetworkAccessManager in the UI thread. Do not block the UI thread, do not add worker threads or nested event loops for networking.
- Preserve hotkey behavior: low-level hook in HotkeyManager; do not use RegisterHotKey.
- Low-level hook procedures must return quickly: defer any real work with a queued invocation.
- Follow SOLID and KISS. Prefer small focused functions and minimal includes.
- Use ASCII by default. Introduce non-ASCII only when required by existing UI strings.

## Build and tests

- All application code except `main.cpp` is built into the `DesktopLLMHelperCore` static library; the executable and the tests link it.
- Tests use QtTest and live in `tests/`. Run them with `ctest --test-dir <build-dir> --output-on-failure`; window tests run with `QT_QPA_PLATFORM=offscreen`.
- `tests/tst_desktop.cpp` drives the real desktop (SendInput, clipboard, low-level hooks, menu, insert and chat flows). It is skipped unless `DESKTOPLLMHELPER_DESKTOP_TESTS=1`; run it locally after touching TaskWindow, ClipboardUtils or HotkeyManager. It takes focus and restores the clipboard afterwards.
- `tests/fakehttpserver.h` is a scripted local HTTP server for testing LlmRequest and ChatWindow end to end. Add a test there for any change to the request, streaming, retry or chat flow.
