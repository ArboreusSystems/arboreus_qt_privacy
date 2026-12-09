// ----------------------------------------------------------
/*!
	\headerfile APrivateScreenNativeIOS
	\title
	\brief Template file wizard/classes/cpp/file.h

	\list
	\li @notice Template file classes/file.h
	\li @copyright Arboreus (http://arboreus.systems)
	\li @author Alexandr Kirilov (http://alexandr.kirilov.me)
	\li @created 21/09/2026 at 21:49:03
	\endlist
*/
// ----------------------------------------------------------
#ifndef APRIVATESCREENNATIVEIOS_H
#define APRIVATESCREENNATIVEIOS_H

// Precompiled includes
#include <aprivatescreen_pch.h>

// System includes

// Application includes
#include <alogger.h>
#include <aprivatescreennative.h>

// Constants and definitions

// Namespace
namespace ARB {

// Class definitions
class APrivateScreenNativeIOS : public APrivateScreenNative {

	Q_OBJECT

	public:

		explicit APrivateScreenNativeIOS(QObject* parent = nullptr);
		virtual ~APrivateScreenNativeIOS(void);

		virtual void mActivate(bool inMode) override;

		void mScreenshotTakenHandler(void);
		void mScreenRecordingHandler(bool isCaptured);
};

} // namespace ARB

#endif // APRIVATESCREENNATIVEIOS_H
