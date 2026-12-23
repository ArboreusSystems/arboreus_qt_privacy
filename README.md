[![YouTube](https://img.shields.io/badge/YouTube-@ArboreusSystems-FF0000?style=flat&logo=youtube&logoColor=white)](https://www.youtube.com/@ArboreusSystems) [![Telegram](https://img.shields.io/badge/Telegram-@ArboreusSystems-26A5E4?style=flat&logo=telegram&logoColor=white)](https://t.me/ArboreusSystems)
====================
# Arboreus Qt Privacy module for Qt 6+ mobile iOS or Android applications

Arboreus Qt Privacy is a set of static Qt 6 libraries that protect secrets (passwords, PINs, keys, recovery phrases) while they live in the memory and on the screen of iOS and Android applications. It ships with `APrivateHardening`, a source-less CMake library that applies compiler and linker hardening to every target of a Qt 6 CMake project, and `APrivateObfuscation`, a header-only library that hides selected string literals in release binaries.

| Library | Purpose | Status |
| --- | --- | --- |
| [`APrivateBuffer`](APrivateBuffer) | Protected memory for secrets | Available |
| [`APrivateQML`](APrivateQML) | Secure text input items for QML | Available |
| [`APrivateScreen`](APrivateScreen) | Screenshot and screen recording protection | Available |
| [`APrivateHardening`](APrivateHardening) | Compiler and linker hardening | Available |
| [`APrivateObfuscation`](APrivateObfuscation) | Compile-time string obfuscation | Available |
| [`APrivateShare`](APrivateShare) | Secure sharing | **In progress** |
| [`APrivateClipboard`](APrivateClipboard) | Secure clipboard | **In progress** |

The module is developed for Qt 6.12+ on iOS and Android. macOS is supported by the memory protection, hardening and obfuscation parts (screen protection is a no-op there). Other platforms are not supported: `APrivateHardening` and `APrivateObfuscation` stop the configure step on them, so a build can never ship without hardening.

Under the hood `APrivateBuffer` uses the OpenSSL secure heap (`CRYPTO_secure_*`, `OPENSSL_cleanse`) https://www.openssl.org. OpenSSL 3 is under the Apache 2.0 license.

`APrivateObfuscation` uses `ay::obfuscate` https://github.com/adamyaxley/Obfuscate (public domain, Unlicense) and `jm::xorstr` https://github.com/JustasMasiulis/xorstr (Apache 2.0 license).

## Security Architecture

### Protected Memory — `APrivateBuffer` library (`APrivateBufferStorage`, `APrivateBuffer`)

Secrets are kept in `APrivateBufferStorage`, built on the OpenSSL secure heap, and handled through `APrivateBuffer`, an implicitly shared (copy-on-write) UTF-8 buffer:

* **Secure Heap First:** Storage comes from the OpenSSL secure heap — one `mmap()`'ed arena surrounded by `PROT_NONE` guard pages, `mlock()`'ed and cleansed with `OPENSSL_cleanse()` on every free. The heap is sized to fit `RLIMIT_MEMLOCK` (usually 64 KiB on Android), and the soft limit is raised to the hard limit first.
* **Hardened Fallback:** When the secure heap is not initialised or is exhausted, a private `mmap()` region with the same properties is used: guard pages, `mlock`, `MADV_DONTDUMP` / `MADV_NOCORE` and `MADV_WIPEONFORK` where the OS supports them. Data ends exactly at the trailing guard page, so a linear overflow faults immediately.
* **Canaries & Fail-Closed Corruption Handling:** A per-process random canary guards every block. It is checked on release and by `mIsIntact()`; on mismatch the data is cleansed and the process is aborted. If no entropy source is available for the canary, the process aborts as well.
* **Strict Locking Mode:** `APrivateBufferStorage::mStrictLockingSet(true)` makes allocation fail closed when storage cannot be locked into RAM or, where the OS supports it, excluded from dumps.
* **Global Wipe:** Every live storage is registered, so `APrivateBuffer::mWipeAll()` wipes all secrets at once — on logout, tamper or debugger detection.
* **Anti-Fork:** A forked child wipes its inherited copy of every secret (`pthread_atfork`), including secure-heap storage that `MADV_WIPEONFORK` cannot cover.
* **Wipe on Shrink, Grow and Free:** Growing reallocates into a new storage; the old one is cleansed as soon as no copy references it. Removed bytes are cleansed immediately. Comparisons are constant-time.
* **Anti-Dump & Anti-Debug:** `mDisableCoreDumps()` sets `RLIMIT_CORE` to 0 (and clears `PR_SET_DUMPABLE` on Android). `mDenyDebuggerAttach()` applies `ptrace(PT_DENY_ATTACH)` on macOS and `PR_SET_DUMPABLE` on Android. `mIsDebuggerAttached()` checks `TracerPid` on Android and `P_TRACED` via `sysctl(KERN_PROC_PID)` on iOS / macOS.
* **Store Compliance:** Only public, documented APIs are used (POSIX `mmap`, `mprotect`, `mlock`, `madvise`, `setrlimit`, `pthread_atfork`, `arc4random_buf`, `sysctl`, `prctl`, `ptrace` on macOS only). No `dlsym()`, no private symbols, no raw syscalls. None of these is an Apple "required reason" API. Page size is read at runtime, so 16 KB-page Android devices work.

### Secure Text Input — `APrivateQML` library (`APrivateTextInputMobile`, `APrivateTextEditMobile`)

QML items for entering secrets without ever creating a `QString` copy of them:

* **Zero-Heap, QString-Free Storage:** Typed symbols go straight into an `APrivateBuffer`. Key and input method events are scrubbed after use.
* **Masked Rendering:** The secret is drawn as dots by the scene graph; no text is ever laid out or rasterised.
* **No System Keyboard by Default:** `pAcceptSystemIme` is `false`, so input comes from an in-app keypad through `mInsertCodePoint()`, `mBackspace()` and `mDeleteForward()`. When enabled, sensitive input method hints are applied.
* **No Clipboard, No Context Menu:** Clipboard shortcuts are rejected and `pProhibitContextMenu` is `true` by default.
* **Clear on Suspend:** `pClearOnSuspend` (default `true`) wipes the secret when the application is hidden or suspended.
* `APrivateTextInputMobile` is single-line (passwords, PINs, keys). `APrivateTextEditMobile` is multi-line (recovery phrases, private notes).

### Screen Protection — `APrivateScreen` library

* **Android:** `mActivate(true)` sets `FLAG_SECURE` on the activity window, blocking screenshots, screen recording and the recent-apps preview.
* **iOS:** `mActivate(true)` places the window content inside a secure text field layer, so it is hidden from screenshots and screen recording. `sgScreenshotTaken()` and `sgScreenRecordingChanged(bool)` report capture events.

### Secure Sharing — `APrivateShare` library (in progress)

Under development. The library currently contains no functionality and should not be linked into applications yet.

### Secure Clipboard — `APrivateClipboard` library (in progress)

Under development. The library currently contains no functionality and should not be linked into applications yet.

### Build Hardening — `APrivateHardening` library

Applied automatically to every target of the including directory and its subdirectories, including targets created by Qt's deferred finalizers:

* **Stack Protection:** `-fstack-protector-strong`, `-fstack-clash-protection` (not on Android `armeabi-v7a`).
* **Position Independent Code:** `POSITION_INDEPENDENT_CODE ON`, `-pie` for executables.
* **Android ELF Hardening:** `-z relro`, `-z now`, `-z noexecstack`.
* **Fortify:** `_FORTIFY_SOURCE=3` (2 on Android `armeabi-v7a`) in `Release`, `MinSizeRel` and `RelWithDebInfo`.
* **Security Warnings as Errors:** `format-security`, `array-bounds`, `vla`, `return-type`, plus Objective-C safety warnings.
* **Qt Safety Definitions:** `QT_NO_CAST_FROM_ASCII`, `QT_NO_CAST_TO_ASCII`, `QT_NO_URL_CAST_FROM_STRING`, `QT_DISABLE_DEPRECATED_BEFORE`, `QT_STRICT_ITERATORS`.
* **Hidden Symbol Visibility**, hidden inline functions and **Objective-C ARC**.
* **Swift:** `-enforce-exclusivity=checked`, `-strict-memory-safety`, and a configure error for flags that disable runtime safety checks (`-Ounchecked`, `-enforce-exclusivity=unchecked`, `-remove-runtime-asserts`, `SWIFT_DISABLE_SAFETY_CHECKS`).
* **Optional Sanitizers:** AddressSanitizer + UndefinedBehaviorSanitizer for non-Release builds (`A_APrivateHardening_ENTERPRISE_SANITIZERS`).

### String Obfuscation — `APrivateObfuscation` library

Encrypts the string literals you wrap in a macro at compile time and decrypts them at runtime, so they are not readable in the release binary. The macros are available in every C++ and Objective-C++ file of the including directory and its subdirectories, without an `#include` and without linking the library:

| Macro | Engine | Lifetime of the result |
| --- | --- | --- |
| `A_OBFUSCATE("text")` | `ay::obfuscate` on every architecture | Valid until the calling thread exits |
| `A_OBFUSCATE_X("text")` | `jm::xorstr` (`ay::obfuscate` on Android `armeabi-v7a`) | Same statement only, never store it |

* **Only Wrapped Strings:** Literals outside the macros stay readable, and so do the class, signal, slot and property names generated by `moc`.
* **Release Configurations Only:** Active in `Release`, `MinSizeRel` and `RelWithDebInfo`. In `Debug` the macros expand to the plain literal, so the same code compiles in every configuration.
* **C++ and Objective-C++ Only:** The macros are not available in C, Objective-C, Swift, Java, Kotlin or QML.
* **Compatible with `APrivateHardening`:** The third-party headers are included as system headers, so their warnings do not break the build under the `-Werror` flags.

---

## Setup

### 1. Requirements

* Qt 6.12+ (`Core`, `CorePrivate`, `Gui`, `Quick`).
* Apple Clang (iOS / macOS) or NDK Clang (Android).
* CMake 3.30+.
* An OpenSSL build without `no-secure-memory`, exposed as the CMake target `AOpenSSL`.
* The Arboreus logger exposed as the CMake target `ALogger`.
* For `APrivateObfuscation`: local copies of [`obfuscate.h`](https://github.com/adamyaxley/Obfuscate) and [`xorstr.hpp`](https://github.com/JustasMasiulis/xorstr). Nothing is downloaded: `Obfuscation/obfuscate.h` and `Xorstr/xorstr.hpp` are symbolic links to `Tools/Obfuscate/obfuscate.h` and `Tools/Xorstr/include/xorstr.hpp`, where `Tools` is three levels above the repository root. Recreate the links if your copies are stored elsewhere.

### 2. CMake Configuration

Add `APrivateHardening` **after** `project()` and before your targets, then add the `APrivate*` libraries and link them to your application:

```cmake
cmake_minimum_required(VERSION 3.21)
project(YourApp VERSION 1.0 LANGUAGES CXX)

find_package(Qt6 6.12 REQUIRED COMPONENTS Core Gui Quick)
qt_standard_project_setup(REQUIRES 6.12)

# Hardens every target of this directory and its subdirectories
add_subdirectory(arboreus_qt_privacy/APrivateHardening)

# Makes the obfuscation macros available in every target of this directory and its subdirectories
add_subdirectory(arboreus_qt_privacy/APrivateObfuscation)

# Dependencies required by the APrivate* libraries: AOpenSSL and ALogger targets
# add_subdirectory(...)

add_subdirectory(arboreus_qt_privacy/APrivateBuffer)
add_subdirectory(arboreus_qt_privacy/APrivateQML)      # requires APrivateBuffer
add_subdirectory(arboreus_qt_privacy/APrivateScreen)

qt_add_executable(YourApp main.cpp)
qt_add_qml_module(YourApp URI YourApp QML_FILES Main.qml)

target_link_libraries(YourApp PRIVATE
    Qt6::Quick
    APrivateBuffer
    APrivateQML
    APrivateScreen
)
```

`APrivateShare` and `APrivateClipboard` are in progress and are not part of the setup yet.

To harden only selected targets, set `A_APrivateHardening_HARDENING_AUTO_APPLY` to `OFF` and call `fPrivateHardeningApply(YourApp)` after all `enable_language()` calls. Third-party targets can opt out with the `A_PRIVATE_HARDENING_SKIP` target or directory property. All options are documented at the top of [`APrivateHardening/CMakeLists.txt`](APrivateHardening/CMakeLists.txt).

`APrivateObfuscation` works the same way: `fPrivateObfuscationApply(YourApp)` sets up selected targets, and the `A_PRIVATE_OBFUSCATION_SKIP` target or directory property opts out. Its options are:

| Option | Default | Description |
| --- | --- | --- |
| `A_APrivateObfuscation_OBFUSCATION_AUTO_APPLY` | `ON` | Set up all targets automatically |
| `A_APrivateObfuscation_OBFUSCATION_FORCE_INCLUDE` | `ON` | Include `aprivateobfuscation.h` in every C++ and Objective-C++ file |
| `A_APrivateObfuscation_OBFUSCATION_USE_XORSTR` | `ON` | Use `jm::xorstr` for `A_OBFUSCATE_X`; `OFF` uses `ay::obfuscate` everywhere |

### 3. Application Startup (`main.cpp`)

Initialise the secure heap **at the very start of `main()`**, before any secret is stored:

```cpp
#include <QGuiApplication>
#include <QQmlApplicationEngine>

#include <aprivatebuffer.h>
#include <aprivatebufferstorage.h>
#include <aprivatescreen.h>
#include <aprivatetextinputmobile.h>
#include <aprivatetexteditmobile.h>

using namespace ARB;

int main(int argc, char* argv[]) {

    // 1. Protected memory BEFORE anything else
    if (APrivateBufferStorage::mHeapInit() == APrivateBufferStorageHeapState::Failed) {
        qFatal("Unable to initialise the secure heap.");
    }
    APrivateBufferStorage::mStrictLockingSet(true);   // optional: fail closed when memory cannot be locked
    APrivateBuffer::mDisableCoreDumps();

#ifdef QT_NO_DEBUG
    APrivateBuffer::mDenyDebuggerAttach();            // release builds only: blocks your own debugger too
    if (APrivateBuffer::mIsDebuggerAttached()) {
        APrivateBuffer::mWipeAll();
        return -1;
    }
#endif

    if (!APrivateBuffer::mSelfTest()) {
        qFatal("APrivate self-test failed.");
    }

    QGuiApplication app(argc, argv);

    // 2. Screen protection
    APrivateScreen screen;
    screen.mInit();
    screen.mActivate(true);

    // 3. Secure text items for QML
    qmlRegisterType<APrivateTextInputMobile>("APrivate", 1, 0, "APrivateTextInputMobile");
    qmlRegisterType<APrivateTextEditMobile>("APrivate", 1, 0, "APrivateTextEditMobile");

    QQmlApplicationEngine engine;
    engine.loadFromModule("YourApp", "Main");

    const int result = app.exec();
    APrivateBuffer::mWipeAll();
    return result;
}
```

### 4. Secure Input in QML

```qml
import QtQuick
import APrivate

APrivateTextInputMobile {
    width: 280
    height: 44
    pMaximumLength: 64
    pDotColor: "white"
    onSgAccepted: backend.mUnlock(this)   // pass the item, never its text
}
```

On the C++ side read the secret with `mPrivateBuffer()` — it returns an `APrivateBuffer` sharing the protected storage, without a `QString` copy:

```cpp
void Backend::mUnlock(ARB::APrivateTextItem* inItem) {
    const ARB::APrivateBuffer secret = inItem->mPrivateBuffer();
    // use secret.mView() / secret.mConstData() with your KDF or cipher
    inItem->mClear();
}
```

`mPrivate()` and `mSetPrivate()` exist for QML interop but convert through `QVariant`; prefer `mPrivateBuffer()` wherever possible.

### 5. Inspecting Protection State (Optional)

```cpp
#include <aprivatebufferstorage.h>

qDebug() << "Heap state:" << int(ARB::APrivateBufferStorage::mHeapState())
         << "Heap used (bytes):" << ARB::APrivateBufferStorage::mHeapUsed();

ARB::APrivateBuffer secret(QByteArray("value"));
qDebug() << "Locked:" << secret.mIsLocked()
         << "Secure heap:" << secret.mIsSecureHeap()
         << "Intact:" << secret.mIsIntact();
```

### 6. String Obfuscation

```cpp
// Recommended with Qt: QString owns its copy, safe to store and to pass to another thread
const QString host = QString::fromUtf8(A_OBFUSCATE("api.example.com"));

// A_OBFUSCATE: may be stored, valid until the calling thread exits
const char* key = A_OBFUSCATE("api_key");

// A_OBFUSCATE_X: use it in the same statement only
const QByteArray token(A_OBFUSCATE_X("token"));

// Never pass a macro as a format string: with APrivateHardening it is an error in Release
printf("%s", A_OBFUSCATE("text"));
```

`QStringLiteral`, `u"..."_s`, `tr()`, `SIGNAL()`, `SLOT()` and `Q_CLASSINFO` need a plain literal and do not accept the macros.

Strip debug information from release binaries: with `-g` the text of `A_OBFUSCATE_X` strings can be readable in it. Keep unstripped `.so` and `.dSYM` files private.

## Limitations

These protections are defence in depth. Root or jailbroken devices, patched binaries and a compromised OS can bypass them. Secrets that the application itself copies into `QString`, `QByteArray`, QML properties or third-party APIs leave the protected storage and are outside the control of this module.

String obfuscation only hides text from static inspection of the binary. The key is stored in the binary and the string is decrypted in memory, so do not embed passwords, private keys or other real secrets in the application.

## Security

See [SECURITY.md](SECURITY.md) for how to report a vulnerability.

## Support developing 

If you like this module, you could be supporting it:
* via [![Tribute](https://img.shields.io/badge/Tribute-Donate-2CA5E0?style=flat)](https://web.tribute.tg/d/W0E)
* via [![Telegram](https://img.shields.io/badge/Telegram-Donate-26A5E4?style=flat&logo=telegram&logoColor=white)](https://t.me/tribute/app?startapp=dW0E)
* just by giving the star to this repository

## Author

* **Arboreus Systems** – [arboreus.systems](https://arboreus.systems)
* **Alexandr Kirilov** – [alexandr.kirilov.center](https://alexandr.kirilov.center/)

## License

GNU Lesser General Public License v2.1 — see [License](License).