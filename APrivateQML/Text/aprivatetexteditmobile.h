// ----------------------------------------------------------
/*!
	\headerfile APrivateTextEditMobile
	\title
	\brief Multi-line, zero-heap, QString-free secret editor
	(recovery phrases, private notes).

	\list
	\li @notice Template file classes/file.h
	\li @copyright Arboreus (http://arboreus.systems)
	\li @author Alexandr Kirilov (http://alexandr.kirilov.me)
	\li @created 30/11/2026 at 12:00:00
	\endlist
*/
// ----------------------------------------------------------

#ifndef APRIVATETEXTEDITMOBILE_H
#define APRIVATETEXTEDITMOBILE_H

// Precompiled includes
#include <aprivateqml_pch.h>

// Application includes
#include "aprivatetextitem.h"

// Namespace
namespace ARB {

// Class definitions
class APrivateTextEditMobile : public APrivateTextItem {

	Q_OBJECT
	QML_ELEMENT

	public:

		explicit APrivateTextEditMobile(QQuickItem* inParent = nullptr);
		~APrivateTextEditMobile(void) override;

	signals:

		void sgEditingFinished(void);

	protected:

		static constexpr qsizetype pReserveBytes = 1024;

		void mReturnPressed(void) override;
		void focusOutEvent(QFocusEvent* inEvent) override;
};

} // namespace ARB

#endif // APRIVATETEXTEDITMOBILE_H
