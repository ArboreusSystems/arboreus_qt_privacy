// ----------------------------------------------------------
/*!
	\class APrivateTextInputMobile
	\title
	\brief Single-line, zero-heap, QString-free secret input
	(passwords, PINs, keys).

	Line feeds are rejected. Return / Enter emits sgAccepted() and
	sgEditingFinished(); losing focus emits sgEditingFinished().
	The content scrolls horizontally to keep the caret visible.
	See APrivateTextItem for storage, input and zeroing details.

	\list
	\li @notice Template file classes/file.h
	\li @copyright Arboreus (http://arboreus.systems)
	\li @author Alexandr Kirilov (http://alexandr.kirilov.me)
	\li @created 30/11/2026 at 12:00:00
	\endlist
*/
// ----------------------------------------------------------

// Class header
#include <aprivatetextinputmobile.h>

// Namespace
using namespace ARB;


// -----------
/*!
	\fn APrivateTextInputMobile::APrivateTextInputMobile(QQuickItem* inParent)
*/

APrivateTextInputMobile::APrivateTextInputMobile(QQuickItem* inParent)
: APrivateTextItem(false,pReserveBytes,inParent) {}


// -----------
/*!
	\fn APrivateTextInputMobile::~APrivateTextInputMobile(void)
*/

APrivateTextInputMobile::~APrivateTextInputMobile(void) {}


// -----------
/*!
	\fn void APrivateTextInputMobile::mReturnPressed(void)
*/

void APrivateTextInputMobile::mReturnPressed(void) {

	emit sgAccepted();
	emit sgEditingFinished();
}


// -----------
/*!
	\fn void APrivateTextInputMobile::focusOutEvent(QFocusEvent* inEvent)
*/

void APrivateTextInputMobile::focusOutEvent(QFocusEvent* inEvent) {

	APrivateTextItem::focusOutEvent(inEvent);
	emit sgEditingFinished();
}
