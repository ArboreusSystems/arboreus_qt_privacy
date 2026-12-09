// ----------------------------------------------------------
/*!
	\class APrivateNative
	\title
	\brief Template file files/cppheader/file.h

	\list
	\li @notice Template file classes/file.h
	\li @copyright Arboreus (http://arboreus.systems)
	\li @author Alexandr Kirilov (http://alexandr.kirilov.me)
	\li @created 21/09/2026 at 20:40:04
	\endlist
*/
// ----------------------------------------------------------

// Class header
#include "aprivatescreennative.h"

// Namesapce
using namespace ARB;


// -----------
/*!
	\fn

	Doc.
*/

APrivateScreenNative::APrivateScreenNative(QObject* parent) : QObject(parent) {

	_A_DEBUG << "APrivateScreenNative created";
}


// -----------
/*!
	\fn

	Doc.
*/

APrivateScreenNative::~APrivateScreenNative(void) {

	_A_DEBUG << "APrivateScreenNative deleted";
}


// -----------
/*!
	\fn

	Doc.
*/

void APrivateScreenNative::mActivate(bool inMode) {

	Q_UNUSED(inMode);

	_A_DEBUG << "There are no screen privacy activation for unspecified platform";
}
