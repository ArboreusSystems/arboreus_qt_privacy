// ----------------------------------------------------------
/*!
	\headerfile APrivateTextInputMobile
	\title
	\brief Single-line, zero-heap, QString-free secret input
	(passwords, PINs, keys).

	\list
	\li @notice Template file classes/file.h
	\li @copyright Arboreus (http://arboreus.systems)
	\li @author Alexandr Kirilov (http://alexandr.kirilov.me)
	\li @created 30/11/2026 at 12:00:00
	\endlist
*/
// ----------------------------------------------------------

#ifndef APRIVATETEXTINPUTMOBILE_H
#define APRIVATETEXTINPUTMOBILE_H

// Precompiled includes
#include <aprivateqml_pch.h>

// Application includes
#include <aprivatetextitem.h>

// Namespace
namespace ARB {

// Class definitions
class APrivateTextInputMobile : public APrivateTextItem {

	Q_OBJECT
	QML_ELEMENT

	public:

		explicit APrivateTextInputMobile(QQuickItem* inParent = nullptr);
		~APrivateTextInputMobile(void) override;

	signals:

		void sgAccepted(void);
		void sgEditingFinished(void);

	protected:

		static constexpr qsizetype pReserveBytes = 256;

		void mReturnPressed(void) override;
		void focusOutEvent(QFocusEvent* inEvent) override;
};

} // namespace ARB

#endif // APRIVATETEXTINPUTMOBILE_H
