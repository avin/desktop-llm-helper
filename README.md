<div align="center">
  <img src=".github/img/icon.png" alt="Desktop LLM Helper icon" width="128" height="128">

# Desktop LLM Helper

**Select text in any Windows app, press a hotkey, pick a task.**<br>
Translate, fix, rewrite or explain it with any LLM, without switching windows.

[![Latest release](https://img.shields.io/github/v/release/avin/desktop-llm-helper?label=release)](https://github.com/avin/desktop-llm-helper/releases/latest)
[![Platform: Windows 10/11](https://img.shields.io/badge/platform-Windows%2010%20%7C%2011-0078d4)](https://github.com/avin/desktop-llm-helper/releases/latest)
[![License: GPL-3.0](https://img.shields.io/github/license/avin/desktop-llm-helper)](LICENSE)

### [⬇ Download for Windows](https://github.com/avin/desktop-llm-helper/releases/latest)

<img src=".github/img/promo.gif" alt="Demo: translate, fix grammar and explain code from any app" width="800">
</div>

## Why

- **Works where you already type.** Chat, email, IDE, browser, terminal: if you can select text there, you can use it. No plugins, no copy-pasting into a chat tab.
- **Your model, your keys.** OpenAI, Anthropic, Gemini, OpenRouter, DeepSeek, Groq, Mistral, xAI, or a local model in Ollama or LM Studio. Any OpenAI-compatible API works.
- **Small and native.** C++ and Qt, no Electron or Python. The menu does not take focus from the app you are working in.

## Features

- **Replace the selection.** The result is pasted in place of the selected text. Good for translation, grammar and rewording.
- **Open a chat window.** The answer streams in, and you can ask follow-up questions. Good for explanations, summaries and code review.
- **Your own tasks.** Write a prompt or start from a ready-made template, and give frequent tasks their own hotkey.

## Privacy

- Text goes only to the provider you set up. With Ollama or LM Studio it never leaves your computer.
- No account, no telemetry, no servers of ours in between.
- API keys are encrypted with Windows DPAPI and stored in your user profile.

## Getting started

1. [Download the installer](https://github.com/avin/desktop-llm-helper/releases/latest) and run it. The installer is not code-signed, so Windows SmartScreen may warn you: click **More info → Run anyway**.
2. Open **Settings** from the tray icon.

   ![Tray icon](.github/img/icon-small.png)

3. On **Providers**, click the arrow next to **Add**, pick a preset and paste your API key. **Test Connection** checks the key, the URL and the model in one go.

   ![Providers](.github/img/providers.png)

4. On **General Settings**, choose the default model and the menu hotkey.

   ![General settings](.github/img/main.png)

5. Select text anywhere, press `Ctrl+Shift+Space` and pick a task.

   ![Task menu](.github/img/menu.png)

   ![Response window](.github/img/response.png)

To add your own tasks, open **Tasks**. The arrow on the **+** tab lists the templates.

![Task editor](.github/img/task.png)

## Build from source

Requires Windows, Qt 6 (MinGW) with Widgets and Network, CMake and Ninja.

```
cmake -S . -B build -G Ninja -DCMAKE_PREFIX_PATH=C:/Qt/6.8.1/mingw_64
cmake --build build
ctest --test-dir build --output-on-failure
```

`build_and_installer.bat [version]` builds a release and an installer (needs Qt Installer Framework).

## License

[GPL-3.0](LICENSE)
