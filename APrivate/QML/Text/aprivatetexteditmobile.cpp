// ----------------------------------------------------------
/*!
	\class APrivateEditMobile
	\title
	\brief Multi-line, zero-heap, QString-free secret editor
	(recovery phrases, private notes).

	Return / Enter inserts a line feed (stored as '\n' in the secure
	buffer). Dots wrap to the item width; implicitHeight grows with
	the rows, so put it in a Flickable / ScrollView for long input.
	Up / Down move between rows. Context menus are blocked by default
	(pProhibitContextMenu). See APrivateTextItem for storage, input
	and zeroing details.

	\list
	\li @notice Template file classes/file.h
	\li @copyright Arboreus (http://arboreus.systems)
	\li @author Alexandr Kirilov (http://alexandr.kirilov.me)
	\li @created 30/11/2026 at 12:00:00
	\endlist
*/
// ----------------------------------------------------------

// Class header
#include "aprivatetexteditmobile.h"

// Namespace
using namespace ARB;


// -----------
/*!
	\fn APrivateTextEditMobile::APrivateTextEditMobile(QQuickItem* inParent)
*/

APrivateTextEditMobile::APrivateTextEditMobile(QQuickItem* inParent)
: APrivateTextItem(true,pReserveBytes,inParent) {}


// -----------
/*!
	\fn APrivateTextEditMobile::~APrivateTextEditMobile(void)
*/

APrivateTextEditMobile::~APrivateTextEditMobile(void) {}


// -----------
/*!
	\fn void APrivateTextEditMobile::mReturnPressed(void)
*/

void APrivateTextEditMobile::mReturnPressed(void) {

	mInsertCodePoint(uint(U'\n'));
}


// -----------
/*!
	\fn void APrivateTextEditMobile::focusOutEvent(QFocusEvent* inEvent)
*/

void APrivateTextEditMobile::focusOutEvent(QFocusEvent* inEvent) {

	APrivateTextItem::focusOutEvent(inEvent);
	emit sgEditingFinished();
}
