#include "clipboardutils.h"

#include "hotkeymanager.h"

#include <QClipboard>
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QGuiApplication>
#include <QMimeData>
#include <QUrl>

#include <cstring>

#include <windows.h>

namespace ClipboardUtils {

namespace {
constexpr const char kClipboardHistoryExcludeMime[] =
    "application/x-qt-windows-mime;value=\"ExcludeClipboardContentFromMonitorProcessing\"";
constexpr const wchar_t kClipboardHistoryExcludeFormat[] =
    L"ExcludeClipboardContentFromMonitorProcessing";
constexpr int kModifierReleaseTimeoutMs = 1500;
constexpr int kPollIntervalMs = 10;

bool hasClipboardData(const QMimeData *mimeData) {
    return mimeData && !mimeData->formats().isEmpty();
}

void addClipboardHistoryExclusion(QMimeData *mimeData) {
    mimeData->setData(QLatin1String(kClipboardHistoryExcludeMime), QByteArray(1, '\0'));
}

std::unique_ptr<QMimeData> cloneMimeData(const QMimeData *source) {
    auto clone = std::make_unique<QMimeData>();
    if (!source)
        return clone;
    for (const QString &format : source->formats())
        clone->setData(format, source->data(format));
    if (source->hasText())
        clone->setText(source->text());
    if (source->hasHtml())
        clone->setHtml(source->html());
    if (source->hasUrls())
        clone->setUrls(source->urls());
    if (source->hasImage())
        clone->setImageData(source->imageData());
    if (source->hasColor())
        clone->setColorData(source->colorData());
    return clone;
}

void pumpEvents(int sleepMs) {
    QCoreApplication::processEvents(QEventLoop::AllEvents, sleepMs);
    Sleep(static_cast<DWORD>(sleepMs));
}

bool isKeyDown(int vk) {
    return (GetAsyncKeyState(vk) & 0x8000) != 0;
}

// Shift, Alt и Win меняют смысл Ctrl+C (Ctrl+Shift+C, AltGr и т. п.), поэтому ждем их отпускания.
void waitForModifierRelease() {
    QElapsedTimer timer;
    timer.start();
    while (timer.elapsed() < kModifierReleaseTimeoutMs) {
        if (!isKeyDown(VK_SHIFT) && !isKeyDown(VK_MENU) && !isKeyDown(VK_LWIN) && !isKeyDown(VK_RWIN))
            return;
        pumpEvents(kPollIntervalMs);
    }
}

void sendCtrlShortcut(WORD key) {
    INPUT inputs[4] = {};
    const WORD keys[4] = {VK_CONTROL, key, key, VK_CONTROL};
    for (int i = 0; i < 4; ++i) {
        inputs[i].type = INPUT_KEYBOARD;
        inputs[i].ki.wVk = keys[i];
        inputs[i].ki.dwFlags = i >= 2 ? KEYEVENTF_KEYUP : 0;
        inputs[i].ki.dwExtraInfo = HotkeyManager::ClipboardInputTag;
    }
    SendInput(4, inputs, sizeof(INPUT));
}

// Читает CF_UNICODETEXT напрямую. false, если буфер сейчас занят другим процессом.
bool readClipboardText(QString *text) {
    if (!OpenClipboard(nullptr))
        return false;
    text->clear();
    if (HANDLE handle = GetClipboardData(CF_UNICODETEXT)) {
        if (const auto *data = static_cast<const wchar_t *>(GlobalLock(handle))) {
            const SIZE_T maxChars = GlobalSize(handle) / sizeof(wchar_t);
            SIZE_T length = 0;
            while (length < maxChars && data[length] != L'\0')
                ++length;
            *text = QString::fromWCharArray(data, static_cast<qsizetype>(length));
            GlobalUnlock(handle);
        }
    }
    CloseClipboard();
    return true;
}

bool setWindowsClipboardText(const QString &text, bool excludeFromHistory) {
    if (!OpenClipboard(nullptr))
        return false;

    bool success = false;
    HGLOBAL textHandle = nullptr;
    do {
        if (!EmptyClipboard())
            break;

        const SIZE_T byteCount = static_cast<SIZE_T>(text.size() + 1) * sizeof(wchar_t);
        textHandle = GlobalAlloc(GMEM_MOVEABLE, byteCount);
        if (!textHandle)
            break;
        void *textMemory = GlobalLock(textHandle);
        if (!textMemory)
            break;
        std::memcpy(textMemory, text.utf16(), byteCount);
        GlobalUnlock(textHandle);

        if (!SetClipboardData(CF_UNICODETEXT, textHandle))
            break;
        textHandle = nullptr; // теперь памятью владеет система

        if (excludeFromHistory) {
            const UINT excludeFormat = RegisterClipboardFormatW(kClipboardHistoryExcludeFormat);
            HGLOBAL excludeHandle = excludeFormat ? GlobalAlloc(GMEM_MOVEABLE, sizeof(DWORD)) : nullptr;
            if (excludeHandle) {
                if (void *excludeMemory = GlobalLock(excludeHandle)) {
                    *static_cast<DWORD *>(excludeMemory) = 0;
                    GlobalUnlock(excludeHandle);
                    if (SetClipboardData(excludeFormat, excludeHandle))
                        excludeHandle = nullptr;
                }
                if (excludeHandle)
                    GlobalFree(excludeHandle);
            }
        }
        success = true;
    } while (false);

    if (textHandle)
        GlobalFree(textHandle);
    CloseClipboard();
    return success;
}
} // namespace

Snapshot::Snapshot() = default;
Snapshot::~Snapshot() = default;

void Snapshot::save() {
    const QClipboard *clipboard = QGuiApplication::clipboard();
    const QMimeData *current = clipboard ? clipboard->mimeData(QClipboard::Clipboard) : nullptr;
    wasEmpty = !hasClipboardData(current);
    data = cloneMimeData(current);
    valid = true;
}

void Snapshot::restore() const {
    QClipboard *clipboard = QGuiApplication::clipboard();
    if (!clipboard || !valid)
        return;
    if (wasEmpty) {
        clipboard->clear(QClipboard::Clipboard);
        return;
    }
    std::unique_ptr<QMimeData> restored = cloneMimeData(data.get());
    addClipboardHistoryExclusion(restored.get());
    clipboard->setMimeData(restored.release(), QClipboard::Clipboard);
}

void Snapshot::clear() {
    data.reset();
    wasEmpty = true;
    valid = false;
}

bool setText(const QString &text, bool excludeFromHistory) {
    if (setWindowsClipboardText(text, excludeFromHistory))
        return true;

    QClipboard *clipboard = QGuiApplication::clipboard();
    if (!clipboard)
        return false;
    auto mimeData = std::make_unique<QMimeData>();
    mimeData->setText(text);
    if (excludeFromHistory)
        addClipboardHistoryExclusion(mimeData.get());
    clipboard->setMimeData(mimeData.release(), QClipboard::Clipboard);
    return true;
}

QString captureSelectedText(int timeoutMs) {
    waitForModifierRelease();

    // Номер последовательности меняется при любой записи в буфер. Опрашиваем его, а не сам
    // буфер: частое открытие буфера мешает приложению-источнику записать в него выделение.
    const DWORD initialSequence = GetClipboardSequenceNumber();
    sendCtrlShortcut('C');

    QElapsedTimer timer;
    timer.start();
    while (timer.elapsed() < timeoutMs) {
        pumpEvents(kPollIntervalMs);
        if (GetClipboardSequenceNumber() == initialSequence)
            continue;
        QString text;
        if (readClipboardText(&text) && !text.isEmpty())
            return text;
    }
    return QString();
}

void sendPasteShortcut() {
    sendCtrlShortcut('V');
}

} // namespace ClipboardUtils
