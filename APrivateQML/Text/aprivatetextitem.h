// ----------------------------------------------------------
/*!
	\headerfile APrivateTextItem
	\title
	\brief Zero-heap, QString-free secret text editor item (base of
	APrivateTextInputMobile and APrivateTextEditMobile).

	\list
	\li @notice Template file classes/file.h
	\li @copyright Arboreus (http://arboreus.systems)
	\li @author Alexandr Kirilov (http://alexandr.kirilov.me)
	\li @created 30/11/2026 at 12:00:00
	\endlist
*/
// ----------------------------------------------------------

#ifndef APRIVATETEXTITEM_H
#define APRIVATETEXTITEM_H

// Precompiled includes
#include <aprivateqml_pch.h>

// System includes

// Application includes
#include <aprivatebuffer.h>
#include <aprivatetextsupport.h>

// Namespace
namespace ARB {

// Class definitions
class APrivateTextItem : public QQuickItem {

	Q_OBJECT
	QML_ELEMENT
	QML_UNCREATABLE("Base type: use APrivateTextInputMobile or APrivateTextEditMobile")
	Q_PROPERTY(int pLength READ mLength NOTIFY sgTextChanged)
	Q_PROPERTY(bool pEmpty READ mIsEmpty NOTIFY sgTextChanged)
	Q_PROPERTY(int pCursorPosition READ mCursorPosition WRITE mSetCursorPosition NOTIFY sgCursorChanged)
	Q_PROPERTY(int pMaximumLength READ mMaximumLength WRITE mSetMaximumLength NOTIFY sgPMaximumLengthChanged)
	Q_PROPERTY(bool pReadOnly READ mIsReadOnly WRITE mSetReadOnly NOTIFY sgPReadOnlyChanged)
	Q_PROPERTY(bool pAcceptSystemIme READ mIsSystemImeAccepted WRITE mSetAcceptSystemIme NOTIFY sgPAcceptSystemImeChanged)
	Q_PROPERTY(bool pProhibitContextMenu READ mIsContextMenuProhibited WRITE mSetProhibitContextMenu NOTIFY sgPProhibitContextMenuChanged)
	Q_PROPERTY(bool pClearOnSuspend READ mIsClearOnSuspend WRITE mSetClearOnSuspend NOTIFY sgPClearOnSuspendChanged)
	Q_PROPERTY(QColor pDotColor READ mDotColor WRITE mSetDotColor NOTIFY sgPDotColorChanged)
	Q_PROPERTY(qreal pDotRadius READ mDotRadius WRITE mSetDotRadius NOTIFY sgPDotGeometryChanged)
	Q_PROPERTY(qreal pDotSpacing READ mDotSpacing WRITE mSetDotSpacing NOTIFY sgPDotGeometryChanged)
	Q_PROPERTY(qreal pPadding READ mPadding WRITE mSetPadding NOTIFY sgPDotGeometryChanged)

	public:

		~APrivateTextItem(void) override;

		int mLength(void) const;
		bool mIsEmpty(void) const;
		int mCursorPosition(void) const;
		void mSetCursorPosition(int inSymbol);
		int mMaximumLength(void) const;
		void mSetMaximumLength(int inLength);
		bool mIsReadOnly(void) const;
		void mSetReadOnly(bool inReadOnly);
		bool mIsSystemImeAccepted(void) const;
		void mSetAcceptSystemIme(bool inAccept);
		bool mIsContextMenuProhibited(void) const;
		void mSetProhibitContextMenu(bool inProhibit);
		bool mIsClearOnSuspend(void) const;
		void mSetClearOnSuspend(bool inClear);
		QColor mDotColor(void) const;
		void mSetDotColor(const QColor& inColor);
		qreal mDotRadius(void) const;
		void mSetDotRadius(qreal inRadius);
		qreal mDotSpacing(void) const;
		void mSetDotSpacing(qreal inSpacing);
		qreal mPadding(void) const;
		void mSetPadding(qreal inPadding);

		APrivateBuffer mPrivateBuffer(void) const;
		Q_INVOKABLE QVariant mPrivate(void) const;
		Q_INVOKABLE bool mSetPrivate(const QVariant& inSecret);
		Q_INVOKABLE bool mIsPrivateEqual(const QVariant& inOther) const;
		Q_INVOKABLE bool mIsPrivateEqualToItem(ARB::APrivateTextItem* inOther) const;

		// Direct input, e.g. from an in-app keypad (no string involved)
		Q_INVOKABLE void mInsertCodePoint(uint inCodePoint);
		Q_INVOKABLE void mBackspace(void);
		Q_INVOKABLE void mDeleteForward(void);
		Q_INVOKABLE void mMoveCursor(int inDeltaSymbols);
		Q_INVOKABLE void mClear(void);

		QVariant inputMethodQuery(Qt::InputMethodQuery inQuery) const override;
		Q_INVOKABLE QVariant inputMethodQuery(Qt::InputMethodQuery inQuery,const QVariant& inArgument) const;

	signals:

		void sgTextChanged(void);
		void sgCursorChanged(void);
		void sgPMaximumLengthChanged(void);
		void sgPReadOnlyChanged(void);
		void sgPAcceptSystemImeChanged(void);
		void sgPProhibitContextMenuChanged(void);
		void sgPClearOnSuspendChanged(void);
		void sgPDotColorChanged(void);
		void sgPDotGeometryChanged(void);

	protected:

		explicit APrivateTextItem(bool inMultiLine,qsizetype inReserveBytes,QQuickItem* inParent);

		virtual void mReturnPressed(void);

		bool event(QEvent* inEvent) override;
		void keyPressEvent(QKeyEvent* inEvent) override;
		void keyReleaseEvent(QKeyEvent* inEvent) override;
		void inputMethodEvent(QInputMethodEvent* inEvent) override;
		void focusInEvent(QFocusEvent* inEvent) override;
		void focusOutEvent(QFocusEvent* inEvent) override;
		void mousePressEvent(QMouseEvent* inEvent) override;
		void mouseReleaseEvent(QMouseEvent* inEvent) override;
		void geometryChange(const QRectF& inNewGeometry,const QRectF& inOldGeometry) override;
		QSGNode* updatePaintNode(QSGNode* inOldNode,UpdatePaintNodeData* inData) override;

	private:

		enum class APrivateSlotKind {

			Symbol,
			NewLine,
			End
		};

		struct APrivateSlot {

			int row = 0;
			int column = 0;
		};

		static constexpr int pBlinkInterval = 530;
		static constexpr int pCircleSegments = 16;
		static constexpr qreal pCaretWidth = 2.0;

		const bool pMultiLine;
		APrivateBuffer pBuffer;
		qsizetype pCursorByte = 0;
		qreal pScrollX = 0.0;
		int pMaximumLengthValue = 32767;
		bool pReadOnly = false;
		bool pAcceptSystemIme = false; // false: in-app keypad only (max security)
		bool pProhibitContextMenu = true;
		bool pClearOnSuspend = true; // wipe when the app is hidden / suspended
		bool pCaretVisible = true;
		QColor pDotColorValue = Qt::white;
		qreal pDotRadiusValue = 5.5;
		qreal pDotSpacingValue = 12.0;
		qreal pPaddingValue = 6.0;
		QTimer pBlinkTimer;

		bool mInsertCodePointInternal(char32_t inCodePoint);
		bool mIngest(QStringView inText);
		bool mEraseSymbols(qsizetype inFirstSymbol,qsizetype inEndSymbol);
		void mSetCursorByte(qsizetype inByteOffset);
		void mTextEdited(void);
		void mCursorMoved(void);
		void mNotifyInputMethod(void);
		void mRestartBlink(void);
		void mUpdateImplicitSize(void);
		void mUpdateScroll(void);
		void mOnApplicationStateChanged(Qt::ApplicationState inState);

		template<typename inVisitor> void mWalk(inVisitor&& inVisit) const;
		int mColumnsPerRow(void) const;
		qreal mStep(void) const;
		qreal mLineHeight(void) const;
		qreal mCaretHeight(void) const;
		qreal mSlotLeft(const APrivateSlot& inSlot) const;
		qreal mRowCenter(int inRow) const;
		APrivateSlot mSlotOfSymbol(qsizetype inSymbol) const;
		qsizetype mSymbolAtSlot(int inRow,int inColumn) const;
		qsizetype mSymbolAtPoint(const QPointF& inPoint) const;
		QRectF mCaretRectangle(void) const;
};

} // namespace ARB

#endif // APRIVATETEXTITEM_H
