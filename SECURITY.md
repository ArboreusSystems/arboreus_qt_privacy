# Arboreus Qt Privacy module Security Policy

## Reporting a Vulnerability

The security of [Arboreus Qt Privacy module](https://github.com/ArboreusSystems/arboreus_qt_privacy) is taken seriously.

If you believe you have discovered a security vulnerability in this project, please report it using [GitHub's private vulnerability reporting](https://github.com/ArboreusSystems/arboreus_qt_privacy/security/advisories/new) feature. Please **do not create a public issue** for _security-related reports_.

### What to Include

To help with triage and analysis, please include as much information as possible:

- A clear description of the issue
- Steps to reproduce the problem
- Affected versions, platforms (iOS, Android, macOS), OS versions and device models
- Qt, OpenSSL, Xcode or Android NDK versions used
- Potential security impact
- Any proof-of-concept code, test case, memory dump or minimal example application (if applicable)

### Response Policy

Reports are reviewed on a best-effort basis.

While reasonable effort will be made to assess and address valid security issues in a timely manner, no specific response time or remediation schedule can be guaranteed.

## Scope

[Arboreus Qt Privacy module](https://github.com/ArboreusSystems/arboreus_qt_privacy) protects secrets in memory and on screen in Qt 6 applications. It builds on the [OpenSSL](https://www.openssl.org) secure heap, operating system memory and process controls, the [Qt Quick](https://doc.qt.io/qt-6/qtquick-index.html) scene graph and native screen protection of [iOS](https://developer.apple.com/documentation/uikit) and [Android](https://developer.android.com/reference/android/view/WindowManager.LayoutParams#FLAG_SECURE). The module consists of the `APrivateBuffer`, `APrivateQML` and `APrivateScreen` libraries, and the `APrivateHardening` CMake library, which applies compiler and linker hardening to Qt 6 CMake application projects.

The `APrivateShare` and `APrivateClipboard` libraries are **in progress** and contain no functionality yet. Reports for them will be accepted once they are released.

Security reports should focus on vulnerabilities introduced by this project, particularly in relation to its protection of secrets or functionality of this module inside of Qt 6 CMake application projects.

### In Scope

The following types of issues are generally considered in scope:

- Secret data leaking out of `APrivateBuffer` / `APrivateBufferStorage` protected storage (unwiped copies, missed cleansing on free, shrink, grow or fork)
- Failures of memory locking, dump exclusion, guard pages, canaries or strict locking mode to behave as documented, including fail-open behavior where fail-closed is documented
- Memory safety issues (overflows, use-after-free, double free) in the module's code
- Non-constant-time comparison of secrets
- Secret data leaking from `APrivateTextInputMobile` / `APrivateTextEditMobile` into `QString`, the clipboard, the input method, accessibility, rendering or event objects
- Failures of `APrivateScreen` to block screenshots or screen recording where documented as supported
- Hardening settings of `APrivateHardening` that are silently not applied, or can be bypassed without an explicit opt-out
- Sensitive information leakage caused by this project

### Out of Scope

The following types of issues are generally considered out of scope:

- Vulnerabilities in upstream OpenSSL, Qt 6, iOS, Android, macOS or the compiler toolchain that are not introduced or modified by this project
- Attacks that require root access, a jailbroken or rooted device, a compromised operating system or a modified application binary
- Physical attacks on device memory or hardware, and capture of the screen by external cameras
- Platform limitations documented in the README, such as Android's `RLIMIT_MEMLOCK` cap or screen protection being unavailable on macOS
- Application-level misuse, insecure configuration, or incorrect integration of the module, including secrets copied out of protected storage by the application itself
- Builds where hardening options were disabled or targets were explicitly excluded with `A_PRIVATE_HARDENING_SKIP`
- The in-progress `APrivateShare` and `APrivateClipboard` libraries, until they are released

## Upstream Vulnerabilities

[Arboreus Qt Privacy module](https://github.com/ArboreusSystems/arboreus_qt_privacy) is built on top of [OpenSSL](https://www.openssl.org) and [Qt 6](https://www.qt.io), and relies on public APIs of iOS, Android and macOS.

Security issues originating from OpenSSL, Qt 6 framework or the operating systems themselves should generally be reported directly to those respective projects or vendors unless there is clear evidence that Arboreus Qt Privacy module introduces, modifies, or significantly amplifies the vulnerability.

For OpenSSL vulnerabilities, see: [https://openssl-library.org/news/vulnerabilities/](https://openssl-library.org/news/vulnerabilities/). For Qt security issues, see: [https://wiki.qt.io/Qt_Security_Policy](https://wiki.qt.io/Qt_Security_Policy).

Reports should clearly explain how a given [OpenSSL](https://www.openssl.org), [Qt 6](https://www.qt.io) or platform issue affects [Arboreus Qt Privacy module](https://github.com/ArboreusSystems/arboreus_qt_privacy), particularly with respect to its _secret protection_ functionality.

Reports that merely reference a published issue of [OpenSSL](https://www.openssl.org), [Qt 6](https://www.qt.io) or an operating system without demonstrating relevance to this project are generally considered out of scope.

## Supported Versions

Security fixes are generally applied only to the most recent release and the current development branch.

Older versions may not receive security updates.

## Coordinated Disclosure

Please do not publicly disclose security vulnerabilities before they have been reviewed and addressed.

Responsible disclosure helps protect users and ensures that fixes can be prepared before details are made public.

Thank you for helping improve the security of [Arboreus Qt Privacy module](https://github.com/ArboreusSystems/arboreus_qt_privacy).
