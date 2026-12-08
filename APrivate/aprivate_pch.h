/* -------------------------------------------------------------------
 *  @doc
 *  @notice Template file apch.h
 *
 *  @copyright Arboreus (http://arboreus.systems)
 *  @author Alexandr Kirilov (http://alexandr.kirilov.me)
 *  @created 08/12/2026 at 09:46:00
 * */// --------------------------------------------------------------

#ifndef APRIVATE_H_PCH
#define APRIVATE_H_PCH

#if defined __cplusplus

#pragma once

// System includes
#include <QtCore/qtimer.h>
#include <QtCore/qglobal.h>
#include <QtCore/qmath.h>
#include <QtQuick/qquickitem.h>
#include <QtQuick/qsgnode.h>
#include <QtQuick/qsgflatcolormaterial.h>
#include <QtGui/qcolor.h>
#include <QtGui/qguiapplication.h>
#include <QtGui/qinputmethod.h>
#include <QtGui/qevent.h>

#include <QObject>
#include <QByteArray>
#include <QByteArrayView>
#include <QMetaType>
#include <QString>
#include <QVariant>

#include <cstddef>
#include <string.h>
#include <limits>
#include <sys/mman.h>
#include <sys/resource.h>
#include <unistd.h>
#include <memory>
#include <algorithm>
#include <cstring>
#include <functional>
#include <utility>
#include <new>
#include <fcntl.h>
#include <pthread.h>
#include <cstdlib>
#include <cstdint>
#include <atomic>
#include <climits>
#include <cmath>

#if !defined(__APPLE__) && !defined(__ANDROID__)
# include <sys/random.h>
#endif

// OpenSSL includes
#include <openssl/crypto.h>

// Apple includes
#if defined(__APPLE__)
#include <TargetConditionals.h>
#include <sys/sysctl.h>
#if TARGET_OS_OSX && !(defined(TARGET_OS_MACCATALYST) && TARGET_OS_MACCATALYST)
#define ARB_PRIVATE_BUFFER_MACOS 1
#include <sys/ptrace.h>
#endif
#endif

// #if defined(Q_OS_IOS) || defined(Q_OS_MACOS)
// # include <dlfcn.h>
// # include <sys/sysctl.h>
// #endif

//Android includes
#ifdef Q_OS_ANDROID
#include <QtCore/private/qandroidextras_p.h>
#include <QJniObject>
# include <sys/prctl.h>
#endif

// Application includes

// Constants and defintions

// Namespace

#endif // defined __cplusplus

#endif // APRIVATE_H_PCH
