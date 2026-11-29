<div align="center">
  <img src=".github/img/icon.png" alt="Desktop LLM Helper Icon" width="192" height="192">

# Desktop LLM Helper

Select text in any Windows application, press a hotkey and pick a task: the LLM response either replaces
the selection or opens in a chat window.

  <img src=".github/img/inline.gif" alt="Demo" width="547">
</div>

## Features

- Global hotkey for the task menu, plus optional hotkeys for individual tasks
- Ready-made task templates; `{{text}}` in a prompt marks where the selection goes
- Any OpenAI-compatible provider, with presets for popular ones and a separate model per task
- Chat window with streaming, Markdown and follow-up questions

## How to Use

1. Open Settings from the tray icon.

   ![Tray icon in the system tray](.github/img/icon-small.png)

2. Add a provider on **Providers**, then pick the default model and the hotkey on **General Settings**.

   ![Providers](.github/img/providers.png)

   ![General settings](.github/img/main.png)

3. Create tasks on **Tasks**. The arrow on the **+** tab offers templates.

   ![Tasks configuration](.github/img/task.png)

4. Select text anywhere, press the hotkey (`Ctrl+Shift+Space` by default) and choose a task.

   ![Task menu](.github/img/menu.png)

   ![Response dialog](.github/img/response.png)

## Build

Requires Windows, Qt 6 (MinGW) with Widgets and Network, CMake and Ninja.

```
cmake -S . -B build -G Ninja -DCMAKE_PREFIX_PATH=C:/Qt/6.8.1/mingw_64
cmake --build build
ctest --test-dir build --output-on-failure
```

`build_and_installer.bat [version]` builds a release and an installer (needs Qt Installer Framework).
