// ----------------------------------------------------------
/*!
	\headerfile APrivateScreen
	\title
	\brief Template file wizard/classes/cpp/file.h

	\list
	\li @notice Template file classes/file.h
	\li @copyright Arboreus (http://arboreus.systems)
	\li @author Alexandr Kirilov (http://alexandr.kirilov.me)
	\li @created 21/09/2026 at 20:33:09
	\endlist
*/
// ----------------------------------------------------------

#ifndef APRIVATESCREEN_H
#define APRIVATESCREEN_H

// Precompiled includes
#include <aprivatescreen_pch.h>

// System includes

// Application includes
#include <alogger.h>
#include <aprivatescreennative.h>

// iOS includes
#ifdef Q_OS_IOS
#include <aprivatescreennativeios.h>
#endif

// Android includes
#ifdef Q_OS_ANDROID
#include <aprivatescreennativeandroid.h>
#endif


// Namespace
namespace ARB {

// Class definitions
class APrivateScreen : public QObject {

	Q_OBJECT

	public:

		explicit APrivateScreen(QObject* parent = nullptr);
		virtual ~APrivateScreen(void);

		void mInit(void);

	public slots:

		void mActivate(bool inMode);

	signals:

		void sgInitiated(void);

		void sgScreenshotTaken(void);
		void sgScreenRecordingChanged(bool inCaptured);

	private:

		APrivateScreenNative* pNative = nullptr;

	private slots:

		void slScreenshotTaken(void);
		void slScreenRecordingChanged(bool inCaptured);
};

} // namespace ARB

#endif // APRIVATESCREEN_H
