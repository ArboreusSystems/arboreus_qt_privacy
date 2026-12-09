/* -------------------------------------------------------------------
 *  @doc
 *  @notice Template file apch.h
 *
 *  @copyright Arboreus (http://arboreus.systems)
 *  @author Alexandr Kirilov (http://alexandr.kirilov.me)
 *  @created 09/12/2026 at 09:07:39
 * */// --------------------------------------------------------------

#ifndef APRIVATEBUFFER_H_PCH
#define APRIVATEBUFFER_H_PCH

#if defined __cplusplus

#pragma once

// Qt includes
#include <QByteArray>
#include <QByteArrayView>
#include <QMetaType>
#include <QObject>
#include <QString>
#include <QStringDecoder>
#include <QStringEncoder>
#include <QVariant>

#if defined(Q_OS_ANDROID)
#include <QJniObject>
#endif

// C++ Standard Library includes
#include <algorithm>
#include <atomic>
#include <cstddef>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <limits>
#include <memory>
#include <mutex>
#include <new>
#include <utility>

// OpenSSL includes
#include <openssl/crypto.h>

// POSIX & Platform-specific includes
#include <fcntl.h>
#include <pthread.h>
#include <sys/mman.h>
#include <sys/resource.h>
#include <unistd.h>

#if defined(__linux__)
#include <sys/prctl.h>
#endif

#if defined(__APPLE__)
#include <sys/sysctl.h>
#include <sys/types.h>
#if defined(ARB_PRIVATE_BUFFER_MACOS)
#include <sys/ptrace.h>
#endif
#endif

#endif // defined __cplusplus

#endif // APRIVATEBUFFER_H_PCH
