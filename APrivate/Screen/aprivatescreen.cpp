/* -------------------------------------------------------------------
 *  @doc
 *  @notice Template file tablemodel.h
 *
 *  @copyright Arboreus (http://arboreus.systems)
 *  @author Alexandr Kirilov (http://alexandr.kirilov.me)
 *  @created 21/09/2026 at 20:33:09
 * */// --------------------------------------------------------------

// Class header
#include "aprivatescreen.h"

// Namesapce
using namespace ARB;


// -----------
/*!
	\fn

	Doc.
*/

APrivateScreen::APrivateScreen(QObject* parent) : QObject(parent) {

#ifdef Q_OS_IOS
	pNative = qobject_cast<APrivateScreenNative*>(new APrivateScreenNativeIOS(this));
#elif defined(Q_OS_ANDROID)
	pNative = qobject_cast<APrivateScreenNative*>(new APrivateScreenNativeAndroid(this));
#elif defined(Q_OS_MACOS)
	pNative = new APrivateScreenNative(this);
#endif

	QObject::connect(
		pNative,&APrivateScreenNative::sgScreenshotTaken,
		this,&APrivateScreen::slScreenshotTaken
	);
	QObject::connect(
		pNative,&APrivateScreenNative::sgScreenRecordingChanged,
		this,&APrivateScreen::slScreenRecordingChanged
	);

	_A_DEBUG << "APrivateScreen created";
}


// -----------
/*!
	\fn

	Doc.
*/

APrivateScreen::~APrivateScreen(void) {

	_A_DEBUG << "APrivateScreen deleted";
}


// -----------
/*!
	\fn

	Doc.
*/

void APrivateScreen::mInit(void) {

	_A_DEBUG << "APrivate initiated";

	emit sgInitiated();
}


// -----------
/*!
	\fn

	Doc.
*/

void APrivateScreen::mActivate(bool inMode) {

	pNative->mActivate(inMode);
}


// -----------
/*!
	\fn

	Doc.
*/

void APrivateScreen::slScreenshotTaken(void) {

	_A_DEBUG << "Screenshot taken";

	emit this->sgScreenshotTaken();
}


// -----------
/*!
	\fn

	Doc.
*/

void APrivateScreen::slScreenRecordingChanged(bool inCaptured) {

	_A_DEBUG << "Screens recording status changed" << inCaptured;

	emit this->sgScreenRecordingChanged(inCaptured);
}
