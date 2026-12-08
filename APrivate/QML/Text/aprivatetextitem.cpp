// ----------------------------------------------------------
/*!
	\class APrivateTextItem
	\title
	\brief Zero-heap, QString-free secret text editor item (base of
	APrivateTextInputMobile and APrivateTextEditMobile).

	The text lives only in an APrivateBuffer (OpenSSL secure heap /
	locked, non-dumpable mmap) as UTF-8. The cursor is a byte offset
	into it. The item draws one dot per symbol on the scene graph,
	so no glyphs, text layout or QString ever exist for the secret.

	Where the text comes from, and what happens to it:
	\list
	\li In-app keypad: mInsertCodePoint() / mBackspace() ... take
		code points, so no string exists at all.
	\li Hardware keys / system IME (pAcceptSystemIme): Qt's own event
		string is read through a QStringView (no copy), encoded into
		the buffer on the stack (wiped), then the event string is
		cleansed in place.
	\li Reading: mSecret() / mSecretBuffer() return an independent
		APrivateBuffer; the caller mClear()s it.
	\endlist

	The only QString created is the bullet mask answering the IME's
	text queries; it carries the length only.

	Not stored: IME preedit (composition) text. With the sensitive
	hints, iOS and Android commit every character directly; a
	composing IME (CJK) shows nothing until it commits.
	Clipboard: copy, cut and paste are refused.

	Suspend: pClearOnSuspend is true by default, so switching apps or
	locking the screen wipes the field (set it to false to keep input).

	Accessibility: the item exposes no text interface, name or value,
	so TalkBack / VoiceOver read nothing from it. Give it at most a
	neutral \c Accessible.name in QML (e.g. "Password, 8 characters"
	built from pLength), never anything derived from the content.

	\list
	\li @notice Template file classes/file.h
	\li @copyright Arboreus (http://arboreus.systems)
	\li @author Alexandr Kirilov (http://alexandr.kirilov.me)
	\li @created 30/11/2026 at 12:00:00
	\endlist
*/
// ----------------------------------------------------------

// Class header
#include <aprivatetextitem.h>

// Namespace
using namespace ARB;


// -----------
/*!
	\fn template<typename inVisitor> void APrivateTextItem::mWalk(inVisitor&& inVisit) const

	Lays the symbols out on a grid of slots. Calls
	\c inVisit(symbolIndex, slot, kind) for every symbol and finally
	for the end position; the visitor returns false to stop.
	A line feed occupies the slot at the end of its row.
*/

template<typename inVisitor>
void APrivateTextItem::mWalk(inVisitor&& inVisit) const {

	const QByteArrayView oView = pBuffer.mView();
	const int oColumns = mColumnsPerRow();

	APrivateSlot oSlot;
	qsizetype oSymbol = 0;
	for (qsizetype i = 0; i < oView.size(); ++i) {
		const unsigned char oByte = static_cast<unsigned char>(oView[i]);
		if ((oByte & 0xC0) == 0x80) continue;

		const bool oNewLine = oByte == '\n';
		if (!oNewLine && oSlot.column >= oColumns) {
			++oSlot.row;
			oSlot.column = 0;
		}
		if (!inVisit(oSymbol,oSlot,oNewLine ? APrivateSlotKind::NewLine : APrivateSlotKind::Symbol)) return;

		if (oNewLine) {
			++oSlot.row;
			oSlot.column = 0;
		} else {
			++oSlot.column;
		}
		++oSymbol;
	}

	if (oSlot.column >= oColumns) {
		++oSlot.row;
		oSlot.column = 0;
	}
	inVisit(oSymbol,oSlot,APrivateSlotKind::End);
}


// -----------
/*!
	\fn APrivateTextItem::APrivateTextItem(bool inMultiLine,qsizetype inReserveBytes,QQuickItem* inParent)

	\a inReserveBytes is allocated up front and should cover normal
	input, so typing never reallocates: growing briefly needs the old
	and the new storage at once, which may push a nearly full secure
	heap into the page-sized mmap fallback (and past RLIMIT_MEMLOCK
	on Android, leaving it unlocked).
*/

APrivateTextItem::APrivateTextItem(bool inMultiLine,qsizetype inReserveBytes,QQuickItem* inParent)
: QQuickItem(inParent), pMultiLine(inMultiLine) {

	setFlag(ItemHasContents,true);
	setFlag(ItemAcceptsInputMethod,pAcceptSystemIme);
	setAcceptedMouseButtons(Qt::LeftButton);
	setActiveFocusOnTab(true);
	setClip(true);

	pBuffer.mReserve(inReserveBytes);

	pBlinkTimer.setInterval(pBlinkInterval);
	QObject::connect(&pBlinkTimer,&QTimer::timeout,this,[this]() {
		pCaretVisible = !pCaretVisible;
		update();
	});

	if (qGuiApp) {
		QObject::connect(
			qGuiApp,&QGuiApplication::applicationStateChanged,
			this,&APrivateTextItem::mOnApplicationStateChanged
		);
	}

	mUpdateImplicitSize();
}


// -----------
/*!
	\fn APrivateTextItem::~APrivateTextItem(void)

	The buffer is never shared (mSecret() hands out copies), so this
	wipes and releases the only storage. No signals are emitted.
*/

APrivateTextItem::~APrivateTextItem(void) {

	pBuffer.mClear();
	pCursorByte = 0;
}


// -----------
/*!
	\fn int APrivateTextItem::mLength(void) const

	Number of symbols (Unicode code points).
*/

int APrivateTextItem::mLength(void) const {

	return int(pBuffer.mSymbolCount());
}


// -----------
/*!
	\fn bool APrivateTextItem::mIsEmpty(void) const
*/

bool APrivateTextItem::mIsEmpty(void) const {

	return pBuffer.mIsEmpty();
}


// -----------
/*!
	\fn int APrivateTextItem::mCursorPosition(void) const

	Cursor as a symbol index.
*/

int APrivateTextItem::mCursorPosition(void) const {

	return int(APrivateTextSupport::mSymbolOfByteOffset(pBuffer.mView(),pCursorByte));
}


// -----------
/*!
	\fn void APrivateTextItem::mSetCursorPosition(int inSymbol)
*/

void APrivateTextItem::mSetCursorPosition(int inSymbol) {

	mSetCursorByte(APrivateTextSupport::mByteOffsetOfSymbol(pBuffer.mView(),inSymbol));
}


// -----------
/*!
	\fn int APrivateTextItem::mMaximumLength(void) const
*/

int APrivateTextItem::mMaximumLength(void) const {

	return pMaximumLengthValue;
}


// -----------
/*!
	\fn void APrivateTextItem::mSetMaximumLength(int inLength)

	Like TextInput: a shorter limit truncates the text.
*/

void APrivateTextItem::mSetMaximumLength(int inLength) {

	inLength = std::max(inLength,0);
	if (pMaximumLengthValue == inLength) return;

	pMaximumLengthValue = inLength;
	emit sgPMaximumLengthChanged();

	const int oLength = mLength();
	if (oLength > inLength) {
		pBuffer.mPopBack(oLength - inLength);
		pCursorByte = std::min(pCursorByte,pBuffer.mSize());
		mTextEdited();
	}
}


// -----------
/*!
	\fn bool APrivateTextItem::mIsReadOnly(void) const
*/

bool APrivateTextItem::mIsReadOnly(void) const {

	return pReadOnly;
}


// -----------
/*!
	\fn void APrivateTextItem::mSetReadOnly(bool inReadOnly)
*/

void APrivateTextItem::mSetReadOnly(bool inReadOnly) {

	if (pReadOnly != inReadOnly) {
		pReadOnly = inReadOnly;
		emit sgPReadOnlyChanged();
		mNotifyInputMethod();
	}
}


// -----------
/*!
	\fn bool APrivateTextItem::mIsSystemImeAccepted(void) const
*/

bool APrivateTextItem::mIsSystemImeAccepted(void) const {

	return pAcceptSystemIme;
}


// -----------
/*!
	\fn void APrivateTextItem::mSetAcceptSystemIme(bool inAccept)

	false (default): only hardware keys and the in-app keypad
	(mInsertCodePoint() ...) can enter text; the OS keyboard never
	sees the field. true: the system keyboard is used with the
	sensitive hints and masked text queries.
*/

void APrivateTextItem::mSetAcceptSystemIme(bool inAccept) {

	if (pAcceptSystemIme == inAccept) return;

	if (!inAccept && hasActiveFocus() && QGuiApplication::inputMethod()) {
		QGuiApplication::inputMethod()->reset();
		QGuiApplication::inputMethod()->hide();
	}

	pAcceptSystemIme = inAccept;
	setFlag(ItemAcceptsInputMethod,pAcceptSystemIme);
	emit sgPAcceptSystemImeChanged();

	if (hasActiveFocus() && QGuiApplication::inputMethod()) {
		QGuiApplication::inputMethod()->update(Qt::ImEnabled | Qt::ImHints);
	}
}


// -----------
/*!
	\fn bool APrivateTextItem::mIsContextMenuProhibited(void) const
*/

bool APrivateTextItem::mIsContextMenuProhibited(void) const {

	return pProhibitContextMenu;
}


// -----------
/*!
	\fn void APrivateTextItem::mSetProhibitContextMenu(bool inProhibit)
*/

void APrivateTextItem::mSetProhibitContextMenu(bool inProhibit) {

	if (pProhibitContextMenu != inProhibit) {
		pProhibitContextMenu = inProhibit;
		emit sgPProhibitContextMenuChanged();
	}
}


// -----------
/*!
	\fn bool APrivateTextItem::mIsClearOnSuspend(void) const
*/

bool APrivateTextItem::mIsClearOnSuspend(void) const {

	return pClearOnSuspend;
}


// -----------
/*!
	\fn void APrivateTextItem::mSetClearOnSuspend(bool inClear)
*/

void APrivateTextItem::mSetClearOnSuspend(bool inClear) {

	if (pClearOnSuspend != inClear) {
		pClearOnSuspend = inClear;
		emit sgPClearOnSuspendChanged();
	}
}


// -----------
/*!
	\fn QColor APrivateTextItem::mDotColor(void) const
*/

QColor APrivateTextItem::mDotColor(void) const {

	return pDotColorValue;
}


// -----------
/*!
	\fn void APrivateTextItem::mSetDotColor(const QColor& inColor)
*/

void APrivateTextItem::mSetDotColor(const QColor& inColor) {

	if (pDotColorValue != inColor) {
		pDotColorValue = inColor;
		update();
		emit sgPDotColorChanged();
	}
}


// -----------
/*!
	\fn qreal APrivateTextItem::mDotRadius(void) const
*/

qreal APrivateTextItem::mDotRadius(void) const {

	return pDotRadiusValue;
}


// -----------
/*!
	\fn void APrivateTextItem::mSetDotRadius(qreal inRadius)
*/

void APrivateTextItem::mSetDotRadius(qreal inRadius) {

	inRadius = std::max<qreal>(inRadius,0.5);
	if (qFuzzyCompare(pDotRadiusValue,inRadius)) return;
	pDotRadiusValue = inRadius;
	mUpdateImplicitSize();
	mUpdateScroll();
	update();
	emit sgPDotGeometryChanged();
}


// -----------
/*!
	\fn qreal APrivateTextItem::mDotSpacing(void) const
*/

qreal APrivateTextItem::mDotSpacing(void) const {

	return pDotSpacingValue;
}


// -----------
/*!
	\fn void APrivateTextItem::mSetDotSpacing(qreal inSpacing)
*/

void APrivateTextItem::mSetDotSpacing(qreal inSpacing) {

	inSpacing = std::max<qreal>(inSpacing,0.0);
	if (qFuzzyCompare(pDotSpacingValue + 1.0,inSpacing + 1.0)) return;
	pDotSpacingValue = inSpacing;
	mUpdateImplicitSize();
	mUpdateScroll();
	update();
	emit sgPDotGeometryChanged();
}


// -----------
/*!
	\fn qreal APrivateTextItem::mPadding(void) const
*/

qreal APrivateTextItem::mPadding(void) const {

	return pPaddingValue;
}


// -----------
/*!
	\fn void APrivateTextItem::mSetPadding(qreal inPadding)
*/

void APrivateTextItem::mSetPadding(qreal inPadding) {

	inPadding = std::max<qreal>(inPadding,0.0);
	if (qFuzzyCompare(pPaddingValue + 1.0,inPadding + 1.0)) return;
	pPaddingValue = inPadding;
	mUpdateImplicitSize();
	mUpdateScroll();
	update();
	emit sgPDotGeometryChanged();
}


// -----------
/*!
	\fn APrivateBuffer APrivateTextItem::mPrivateBuffer(void) const

	C++ access: an independent copy in its own secure storage, so the
	caller's mClear() never wipes the field and vice versa.
*/

APrivateBuffer APrivateTextItem::mPrivateBuffer(void) const {

	APrivateBuffer oCopy;
	if (!pBuffer.mIsEmpty()) {
		oCopy.mReserve(pBuffer.mSize());
		oCopy.mAppend(pBuffer);
	}
	return oCopy;
}


// -----------
/*!
	\fn QVariant APrivateTextItem::mPrivate(void) const

	QML access: a QVariant holding an independent APrivateBuffer.
	Pass it to C++ unchanged; never convert it to a string in JS.

	The JS engine keeps its QVariant until the garbage collector runs,
	and it shares storage with the APrivateBuffer the C++ side builds
	from it. So the C++ consumer must call mClear() explicitly when
	done: that wipes the shared storage, including the copy still held
	by JS. Relying on the destructor is not enough (the JS reference
	keeps the storage alive and unwiped until GC).
	For comparisons use mIsSecretEqualToItem(), which makes no copy.
*/

QVariant APrivateTextItem::mPrivate(void) const {

	return QVariant::fromValue(mPrivateBuffer());
}


// -----------
/*!
	\fn bool APrivateTextItem::mSetPrivate(const QVariant& inSecret)

	Replaces the text with the content of an APrivateBuffer (no other
	type is accepted: no QString path). The content is decoded and
	re-inserted symbol by symbol, so pMaximumLength and the
	control / line-feed rules apply. Cursor goes to the end.

	Only committed UTF-8 is taken: a pending high surrogate in the
	source (half-entered character) is dropped. The item itself never
	holds one, because it inserts whole code points only.
	The source is not cleared: the caller owns it and mClear()s it.
*/

bool APrivateTextItem::mSetPrivate(const QVariant& inSecret) {

	const APrivateBuffer* oSource = get_if<APrivateBuffer>(&inSecret);
	if (!oSource) return false;

	// Hold the source storage for the whole loop (it may be ours)
	const APrivateBuffer oHold = *oSource;
	const QByteArrayView oView = oHold.mView();

	if (!pBuffer.mIsEmpty()) pBuffer.mPopBack(pBuffer.mSymbolCount());
	pCursorByte = 0;

	char32_t oCodePoint = 0;
	APrivateScopedWipe<char32_t> oWipeCodePoint(oCodePoint);
	qsizetype oPosition = 0;
	while (oPosition < oView.size()) {
		oCodePoint = APrivateTextSupport::mDecodeUtf8(oView,oPosition);
		if (oCodePoint == U'\r') oCodePoint = U'\n';
		mInsertCodePointInternal(oCodePoint);
	}

	mTextEdited();
	return true;
}


// -----------
/*!
	\fn bool APrivateTextItem::mIsPrivateEqual(const QVariant& inOther) const

	Constant-time comparison with another APrivateBuffer, e.g.
	\c confirm.mIsPrivateEqual(password.mSecret()).
*/

bool APrivateTextItem::mIsPrivateEqual(const QVariant& inOther) const {

	const APrivateBuffer* oOther = get_if<APrivateBuffer>(&inOther);
	return oOther && pBuffer.mIsEqual(*oOther);
}


// -----------
/*!
	\fn bool APrivateTextItem::mIsPrivateEqualToItem(ARB::APrivateTextItem* inOther) const

	Constant-time comparison with another secure item, directly between
	the two secure buffers: no copy, nothing left for the JS GC, no
	secure-heap churn per keystroke. Use it for "repeat password":
	\c confirm.mIsPrivateEqualToItem(password).
*/

bool APrivateTextItem::mIsPrivateEqualToItem(ARB::APrivateTextItem* inOther) const {

	return inOther && pBuffer.mIsEqual(inOther->pBuffer);
}


// -----------
/*!
	\fn void APrivateTextItem::mInsertCodePoint(uint inCodePoint)

	Inserts one code point at the cursor (in-app keypad entry point).
*/

void APrivateTextItem::mInsertCodePoint(uint inCodePoint) {

	if (pReadOnly) return;
	if (mInsertCodePointInternal(char32_t(inCodePoint))) mTextEdited();
}


// -----------
/*!
	\fn void APrivateTextItem::mBackspace(void)

	Removes the symbol before the cursor; removed bytes are cleansed.
*/

void APrivateTextItem::mBackspace(void) {

	if (pReadOnly || pCursorByte == 0) return;

	const qsizetype oPrevious = APrivateTextSupport::mPrevBoundary(pBuffer.mView(),pCursorByte);
	pBuffer.mEraseRange(oPrevious,pCursorByte - oPrevious);
	pCursorByte = oPrevious;
	mTextEdited();
}


// -----------
/*!
	\fn void APrivateTextItem::mDeleteForward(void)
*/

void APrivateTextItem::mDeleteForward(void) {

	if (pReadOnly || pCursorByte >= pBuffer.mSize()) return;

	const qsizetype oNext = APrivateTextSupport::mNextBoundary(pBuffer.mView(),pCursorByte);
	pBuffer.mEraseRange(pCursorByte,oNext - pCursorByte);
	mTextEdited();
}


// -----------
/*!
	\fn void APrivateTextItem::mMoveCursor(int inDeltaSymbols)
*/

void APrivateTextItem::mMoveCursor(int inDeltaSymbols) {

	const QByteArrayView oView = pBuffer.mView();
	qsizetype oPosition = pCursorByte;

	if (inDeltaSymbols < 0) {
		for (int i = 0; i < -inDeltaSymbols && oPosition > 0; ++i) {
			oPosition = APrivateTextSupport::mPrevBoundary(oView,oPosition);
		}
	} else {
		for (int i = 0; i < inDeltaSymbols && oPosition < oView.size(); ++i) {
			oPosition = APrivateTextSupport::mNextBoundary(oView,oPosition);
		}
	}

	mSetCursorByte(oPosition);
}


// -----------
/*!
	\fn void APrivateTextItem::mClear(void)

	Empties the field; the bytes are cleansed in place and the locked
	slab is kept for further typing. Copies from mSecret() stay valid.
*/

void APrivateTextItem::mClear(void) {

	if (hasActiveFocus() && pAcceptSystemIme && QGuiApplication::inputMethod()) {
		QGuiApplication::inputMethod()->reset();
	}

	const bool oHadText = !pBuffer.mIsEmpty();
	if (oHadText) pBuffer.mPopBack(pBuffer.mSymbolCount());
	pCursorByte = 0;
	pScrollX = 0.0;

	if (oHadText) {
		mTextEdited();
	} else {
		mCursorMoved();
	}
}


// -----------
/*!
	\fn QVariant APrivateTextItem::inputMethodQuery(Qt::InputMethodQuery inQuery) const

	Path used by QInputMethodQueryEvent (platform plugins).
*/

QVariant APrivateTextItem::inputMethodQuery(Qt::InputMethodQuery inQuery) const {

	return inputMethodQuery(inQuery,QVariant());
}


// -----------
/*!
	\fn QVariant APrivateTextItem::inputMethodQuery(Qt::InputMethodQuery inQuery,const QVariant& inArgument) const

	Invokable variant (Android reaches it by name through
	QInputMethod::queryFocusObject()). Text queries are answered with
	bullets: one UTF-16 unit per symbol, so positions stay valid for
	the IME while it never sees a character.
*/

QVariant APrivateTextItem::inputMethodQuery(Qt::InputMethodQuery inQuery,const QVariant& inArgument) const {

	const int oLength = mLength();
	const int oCursor = mCursorPosition();

	switch (inQuery) {

		case Qt::ImEnabled:
			return pAcceptSystemIme;

		case Qt::ImHints:
			return int(APrivateTextSupport::mSensitiveHints(pMultiLine));

		case Qt::ImReadOnly:
			return pReadOnly;

		case Qt::ImMaximumTextLength:
			return pMaximumLengthValue;

		case Qt::ImCursorPosition:
		case Qt::ImAnchorPosition:
		case Qt::ImAbsolutePosition:
			return oCursor;

		case Qt::ImSurroundingText:
			return APrivateTextSupport::mMask(oLength);

		case Qt::ImCurrentSelection:
			return APrivateTextSupport::mMask(0);

		case Qt::ImTextBeforeCursor: {
			int oCount = oCursor;
			if (inArgument.isValid()) oCount = std::min(oCount,std::max(inArgument.toInt(),0));
			return APrivateTextSupport::mMask(oCount);
		}

		case Qt::ImTextAfterCursor: {
			int oCount = std::max(0,oLength - oCursor);
			if (inArgument.isValid()) oCount = std::min(oCount,std::max(inArgument.toInt(),0));
			return APrivateTextSupport::mMask(oCount);
		}

		case Qt::ImCursorRectangle:
		case Qt::ImAnchorRectangle:
#ifdef Q_OS_IOS
			// Same as ATextInputMobile / ATextEditMobile on iOS
			return QRectF();
#else
			return mCaretRectangle();
#endif

		default:
			return QQuickItem::inputMethodQuery(inQuery);
	}
}


// -----------
/*!
	\fn void APrivateTextItem::mReturnPressed(void)

	Return / Enter hook for subclasses.
*/

void APrivateTextItem::mReturnPressed(void) {}


// -----------
/*!
	\fn bool APrivateTextItem::event(QEvent* inEvent)

	Claims ShortcutOverride for editing keys (so application shortcuts
	do not steal typed characters) and blocks context menus.
	ShortcutOverride shares its text with the following KeyPress, so
	it is never scrubbed here.
*/

bool APrivateTextItem::event(QEvent* inEvent) {

	switch (inEvent->type()) {

		case QEvent::ShortcutOverride: {
			auto* oKey = static_cast<QKeyEvent*>(inEvent);
			const bool oCommand = oKey->modifiers().testAnyFlags(Qt::ControlModifier | Qt::MetaModifier);

			bool oClaim = APrivateTextSupport::mIsClipboardShortcut(oKey);
			switch (oKey->key()) {
				case Qt::Key_Backspace: case Qt::Key_Delete:
				case Qt::Key_Left: case Qt::Key_Right:
				case Qt::Key_Home: case Qt::Key_End:
				case Qt::Key_Return: case Qt::Key_Enter:
					oClaim = true;
					break;
				case Qt::Key_Up: case Qt::Key_Down:
					oClaim = oClaim || pMultiLine;
					break;
				default:
					if (!oCommand && !APrivateTextSupport::mKeyEventText(oKey).isEmpty()) oClaim = true;
					break;
			}
			if (oClaim) {
				inEvent->accept();
				return true;
			}
			break;
		}

		case QEvent::ContextMenu:
			if (pProhibitContextMenu) {
				inEvent->accept();
				return true;
			}
			break;

		default:
			break;
	}

	return QQuickItem::event(inEvent);
}


// -----------
/*!
	\fn void APrivateTextItem::keyPressEvent(QKeyEvent* inEvent)

	Consumed keys are accepted and their text is cleansed. Keys the
	item does not handle (Tab, Escape, shortcuts ...) propagate
	untouched.
*/

void APrivateTextItem::keyPressEvent(QKeyEvent* inEvent) {

	auto oConsume = [inEvent]() {
		APrivateTextSupport::mScrubKeyEvent(inEvent);
		inEvent->accept();
	};

	if (APrivateTextSupport::mIsClipboardShortcut(inEvent)) {
		oConsume();
		return;
	}

	switch (inEvent->key()) {

		case Qt::Key_Backspace:
			mBackspace();
			oConsume();
			return;

		case Qt::Key_Delete:
			mDeleteForward();
			oConsume();
			return;

		case Qt::Key_Left:
			mMoveCursor(-1);
			oConsume();
			return;

		case Qt::Key_Right:
			mMoveCursor(1);
			oConsume();
			return;

		case Qt::Key_Home:
			mSetCursorByte(0);
			oConsume();
			return;

		case Qt::Key_End:
			mSetCursorByte(pBuffer.mSize());
			oConsume();
			return;

		case Qt::Key_Up:
		case Qt::Key_Down:
			if (pMultiLine) {
				const APrivateSlot oSlot = mSlotOfSymbol(mCursorPosition());
				const int oRow = oSlot.row + (inEvent->key() == Qt::Key_Up ? -1 : 1);
				const qsizetype oSymbol = oRow < 0 ? 0 : mSymbolAtSlot(oRow,oSlot.column);
				mSetCursorPosition(int(oSymbol));
				oConsume();
				return;
			}
			break;

		case Qt::Key_Return:
		case Qt::Key_Enter:
			oConsume();
			mReturnPressed();
			return;

		default: {
			const bool oCommand = inEvent->modifiers().testAnyFlags(Qt::ControlModifier | Qt::MetaModifier);
			const QStringView oText = APrivateTextSupport::mKeyEventText(inEvent);
			if (!oCommand && !oText.isEmpty()) {
				if (!pReadOnly && mIngest(oText)) mTextEdited();
				oConsume();
				return;
			}
			break;
		}
	}

	QQuickItem::keyPressEvent(inEvent);
}


// -----------
/*!
	\fn void APrivateTextItem::keyReleaseEvent(QKeyEvent* inEvent)

	Release events carry the same text; consume and cleanse them.
*/

void APrivateTextItem::keyReleaseEvent(QKeyEvent* inEvent) {

	const bool oCommand = inEvent->modifiers().testAnyFlags(Qt::ControlModifier | Qt::MetaModifier);
	if (!oCommand && !APrivateTextSupport::mKeyEventText(inEvent).isEmpty()) {
		APrivateTextSupport::mScrubKeyEvent(inEvent);
		inEvent->accept();
		return;
	}
	QQuickItem::keyReleaseEvent(inEvent);
}


// -----------
/*!
	\fn void APrivateTextItem::inputMethodEvent(QInputMethodEvent* inEvent)

	Applies the replacement range (relative to the cursor, in symbols
	because the IME only ever saw one bullet per symbol), inserts the
	commit string, applies a Selection attribute as cursor move, then
	cleanses the commit string. Preedit text is not stored.
*/

void APrivateTextItem::inputMethodEvent(QInputMethodEvent* inEvent) {

	if (pReadOnly || !pAcceptSystemIme) {
		APrivateTextSupport::mScrubInputMethodEvent(inEvent);
		inEvent->accept();
		return;
	}

	bool oChanged = false;
	bool oMoved = false;

	// 1. Replacement range around the cursor
	const qsizetype oLength = mLength();
	const qsizetype oCursor = mCursorPosition();
	if (inEvent->replacementStart() != 0 || inEvent->replacementLength() > 0) {
		const qsizetype oStart = std::clamp<qsizetype>(oCursor + inEvent->replacementStart(),0,oLength);
		const qsizetype oEnd = std::clamp<qsizetype>(oStart + std::max(inEvent->replacementLength(),0),oStart,oLength);
		if (oEnd > oStart) oChanged = mEraseSymbols(oStart,oEnd);
		pCursorByte = APrivateTextSupport::mByteOffsetOfSymbol(pBuffer.mView(),oStart);
		oMoved = true;
	}

	// 2. Commit string, read in place
	if (!inEvent->commitString().isEmpty()) {
		oChanged = mIngest(QStringView(inEvent->commitString())) || oChanged;
	}

	// 3. Cursor placement requested by the IME
	for (const QInputMethodEvent::Attribute& oAttribute : inEvent->attributes()) {
		if (oAttribute.type == QInputMethodEvent::Selection) {
			const qsizetype oTarget = std::clamp<qsizetype>(oAttribute.start + oAttribute.length,0,mLength());
			pCursorByte = APrivateTextSupport::mByteOffsetOfSymbol(pBuffer.mView(),oTarget);
			oMoved = true;
		}
	}

	APrivateTextSupport::mScrubInputMethodEvent(inEvent);
	inEvent->accept();

	if (oChanged) {
		mTextEdited();
	} else if (oMoved) {
		mCursorMoved();
	}
}


// -----------
/*!
	\fn void APrivateTextItem::focusInEvent(QFocusEvent* inEvent)
*/

void APrivateTextItem::focusInEvent(QFocusEvent* inEvent) {

	pCaretVisible = true;
	pBlinkTimer.start();
	update();
	QQuickItem::focusInEvent(inEvent);
}


// -----------
/*!
	\fn void APrivateTextItem::focusOutEvent(QFocusEvent* inEvent)
*/

void APrivateTextItem::focusOutEvent(QFocusEvent* inEvent) {

	pBlinkTimer.stop();
	pCaretVisible = false;
	update();
	QQuickItem::focusOutEvent(inEvent);
}


// -----------
/*!
	\fn void APrivateTextItem::mousePressEvent(QMouseEvent* inEvent)

	Focuses the item and puts the cursor at the tapped dot.
*/

void APrivateTextItem::mousePressEvent(QMouseEvent* inEvent) {

	forceActiveFocus(Qt::MouseFocusReason);
	mSetCursorPosition(int(mSymbolAtPoint(inEvent->position())));
	inEvent->accept();
}


// -----------
/*!
	\fn void APrivateTextItem::mouseReleaseEvent(QMouseEvent* inEvent)

	Opens the system keyboard (only when pAcceptSystemIme).
*/

void APrivateTextItem::mouseReleaseEvent(QMouseEvent* inEvent) {

	if (pAcceptSystemIme && !pReadOnly && hasActiveFocus() && QGuiApplication::inputMethod()) {
		QGuiApplication::inputMethod()->show();
	}
	inEvent->accept();
}


// -----------
/*!
	\fn void APrivateTextItem::geometryChange(const QRectF& inNewGeometry,const QRectF& inOldGeometry)
*/

void APrivateTextItem::geometryChange(const QRectF& inNewGeometry,const QRectF& inOldGeometry) {

	QQuickItem::geometryChange(inNewGeometry,inOldGeometry);
	if (inNewGeometry.size() != inOldGeometry.size()) {
		mUpdateImplicitSize();
		mUpdateScroll();
		update();
	}
}


// -----------
/*!
	\fn QSGNode* APrivateTextItem::updatePaintNode(QSGNode* inOldNode,UpdatePaintNodeData* inData)

	Draws one filled circle per symbol (line feeds excepted) and the
	caret. Runs while the GUI thread is blocked; the buffer is only
	scanned for symbol boundaries, never copied.
*/

QSGNode* APrivateTextItem::updatePaintNode(QSGNode* inOldNode,UpdatePaintNodeData* inData) {

	Q_UNUSED(inData);

	int oDots = 0;
	mWalk([&oDots](qsizetype,const APrivateSlot&,APrivateSlotKind inKind) {
		if (inKind == APrivateSlotKind::Symbol) ++oDots;
		return true;
	});

	const bool oDrawCaret = hasActiveFocus() && pCaretVisible;
	constexpr int oVerticesPerDot = pCircleSegments * 3;
	const int oCaretVertices = oDrawCaret ? 6 : 0;
	const int oTotal = oDots * oVerticesPerDot + oCaretVertices;

	if (oTotal == 0) {
		delete inOldNode;
		return nullptr;
	}

	auto* oNode = static_cast<QSGGeometryNode*>(inOldNode);
	if (!oNode) {
		oNode = new QSGGeometryNode();
		auto* oMaterial = new QSGFlatColorMaterial();
		oMaterial->setColor(pDotColorValue);
		oNode->setMaterial(oMaterial);
		oNode->setFlag(QSGNode::OwnsMaterial);
	} else {
		auto* oMaterial = static_cast<QSGFlatColorMaterial*>(oNode->material());
		if (oMaterial->color() != pDotColorValue) {
			oMaterial->setColor(pDotColorValue);
			oNode->markDirty(QSGNode::DirtyMaterial);
		}
	}

	QSGGeometry* oGeometry = oNode->geometry();
	if (!oGeometry || oGeometry->vertexCount() != oTotal) {
		oGeometry = new QSGGeometry(QSGGeometry::defaultAttributes_Point2D(),oTotal);
		oGeometry->setDrawingMode(QSGGeometry::DrawTriangles);
		oNode->setGeometry(oGeometry);
		oNode->setFlag(QSGNode::OwnsGeometry);
	}

	QSGGeometry::Point2D* oVertices = oGeometry->vertexDataAsPoint2D();
	const float oRadius = float(pDotRadiusValue);
	int oIndex = 0;

	mWalk([&](qsizetype,const APrivateSlot& inSlot,APrivateSlotKind inKind) {
		if (inKind != APrivateSlotKind::Symbol) return true;
		const float oCenterX = float(mSlotLeft(inSlot)) + oRadius;
		const float oCenterY = float(mRowCenter(inSlot.row));
		for (int s = 0; s < pCircleSegments; ++s) {
			const float oA1 = (2.0f * float(M_PI) * float(s)) / float(pCircleSegments);
			const float oA2 = (2.0f * float(M_PI) * float(s + 1)) / float(pCircleSegments);
			oVertices[oIndex++].set(oCenterX,oCenterY);
			oVertices[oIndex++].set(oCenterX + oRadius * std::cos(oA1),oCenterY + oRadius * std::sin(oA1));
			oVertices[oIndex++].set(oCenterX + oRadius * std::cos(oA2),oCenterY + oRadius * std::sin(oA2));
		}
		return true;
	});

	if (oDrawCaret) {
		const QRectF oCaret = mCaretRectangle();
		const float oLeft = float(oCaret.left());
		const float oRight = float(oCaret.right());
		const float oTop = float(oCaret.top());
		const float oBottom = float(oCaret.bottom());
		oVertices[oIndex++].set(oLeft,oTop);
		oVertices[oIndex++].set(oRight,oTop);
		oVertices[oIndex++].set(oLeft,oBottom);
		oVertices[oIndex++].set(oRight,oTop);
		oVertices[oIndex++].set(oRight,oBottom);
		oVertices[oIndex++].set(oLeft,oBottom);
	}

	oNode->markDirty(QSGNode::DirtyGeometry);
	return oNode;
}


// -----------
/*!
	\fn bool APrivateTextItem::mInsertCodePointInternal(char32_t inCodePoint)

	Encodes on the stack (wiped on exit) and inserts at the cursor.
	No signals; the caller batches them via mTextEdited().
*/

bool APrivateTextItem::mInsertCodePointInternal(char32_t inCodePoint) {

	if (!APrivateTextSupport::mIsAllowedCodePoint(inCodePoint,pMultiLine)) return false;
	if (mLength() >= pMaximumLengthValue) return false;

	char oBytes[4] = {0,0,0,0};
	APrivateScopedWipe<char[4]> oWipeBytes(oBytes);

	const qsizetype oCount = APrivateTextSupport::mEncodeUtf8(inCodePoint,oBytes);
	if (!pBuffer.mInsertUtf8At(pCursorByte,QByteArrayView(oBytes,oCount))) return false;

	pCursorByte += oCount;
	return true;
}


// -----------
/*!
	\fn bool APrivateTextItem::mIngest(QStringView inText)

	Inserts UTF-16 text read in place from a Qt event. Surrogate
	pairs are combined, CR becomes LF, disallowed symbols are dropped.
*/

bool APrivateTextItem::mIngest(QStringView inText) {

	bool oChanged = false;
	char32_t oCodePoint = 0;
	APrivateScopedWipe<char32_t> oWipeCodePoint(oCodePoint);

	for (qsizetype i = 0; i < inText.size(); ++i) {
		oCodePoint = inText[i].unicode();
		if (QChar::isHighSurrogate(oCodePoint) && i + 1 < inText.size()
			&& QChar::isLowSurrogate(inText[i + 1].unicode())) {
			oCodePoint = QChar::surrogateToUcs4(char16_t(oCodePoint),inText[++i].unicode());
		}
		if (oCodePoint == U'\r') oCodePoint = U'\n';
		if (mInsertCodePointInternal(oCodePoint)) oChanged = true;
	}

	return oChanged;
}


// -----------
/*!
	\fn bool APrivateTextItem::mEraseSymbols(qsizetype inFirstSymbol,qsizetype inEndSymbol)

	Erases symbols [inFirstSymbol, inEndSymbol) and fixes the cursor.
*/

bool APrivateTextItem::mEraseSymbols(qsizetype inFirstSymbol,qsizetype inEndSymbol) {

	const QByteArrayView oView = pBuffer.mView();
	const qsizetype oBegin = APrivateTextSupport::mByteOffsetOfSymbol(oView,inFirstSymbol);
	const qsizetype oEnd = APrivateTextSupport::mByteOffsetOfSymbol(oView,inEndSymbol);
	if (oEnd <= oBegin) return false;

	pBuffer.mEraseRange(oBegin,oEnd - oBegin);
	if (pCursorByte >= oEnd) {
		pCursorByte -= (oEnd - oBegin);
	} else if (pCursorByte > oBegin) {
		pCursorByte = oBegin;
	}
	return true;
}


// -----------
/*!
	\fn void APrivateTextItem::mSetCursorByte(qsizetype inByteOffset)
*/

void APrivateTextItem::mSetCursorByte(qsizetype inByteOffset) {

	inByteOffset = std::clamp<qsizetype>(inByteOffset,0,pBuffer.mSize());
	if (inByteOffset == pCursorByte) return;
	pCursorByte = inByteOffset;
	mCursorMoved();
}


// -----------
/*!
	\fn void APrivateTextItem::mTextEdited(void)
*/

void APrivateTextItem::mTextEdited(void) {

	pCursorByte = std::clamp<qsizetype>(pCursorByte,0,pBuffer.mSize());
	mRestartBlink();
	mUpdateImplicitSize();
	mUpdateScroll();
	update();
	emit sgTextChanged();
	emit sgCursorChanged();
	mNotifyInputMethod();
}


// -----------
/*!
	\fn void APrivateTextItem::mCursorMoved(void)
*/

void APrivateTextItem::mCursorMoved(void) {

	mRestartBlink();
	mUpdateScroll();
	update();
	emit sgCursorChanged();
	mNotifyInputMethod();
}


// -----------
/*!
	\fn void APrivateTextItem::mNotifyInputMethod(void)

	Keeps the system keyboard's idea of length / cursor in sync.
*/

void APrivateTextItem::mNotifyInputMethod(void) {

	if (pAcceptSystemIme && hasActiveFocus() && QGuiApplication::inputMethod()) {
		QGuiApplication::inputMethod()->update(Qt::ImQueryInput | Qt::ImReadOnly);
	}
}


// -----------
/*!
	\fn void APrivateTextItem::mRestartBlink(void)
*/

void APrivateTextItem::mRestartBlink(void) {

	pCaretVisible = true;
	if (pBlinkTimer.isActive()) pBlinkTimer.start();
}


// -----------
/*!
	\fn void APrivateTextItem::mUpdateImplicitSize(void)

	Width: longest line without wrapping. Height: one line, or all
	(wrapped) rows for the multi-line item.
*/

void APrivateTextItem::mUpdateImplicitSize(void) {

	const QByteArrayView oView = pBuffer.mView();
	qsizetype oLongest = 0;
	qsizetype oCurrent = 0;
	for (const char oChar : oView) {
		if ((static_cast<unsigned char>(oChar) & 0xC0) == 0x80) continue;
		if (oChar == '\n') {
			oLongest = std::max(oLongest,oCurrent);
			oCurrent = 0;
		} else {
			++oCurrent;
		}
	}
	oLongest = std::max(oLongest,oCurrent);

	setImplicitWidth(2.0 * pPaddingValue + qreal(oLongest) * mStep());

	if (pMultiLine) {
		const APrivateSlot oEnd = mSlotOfSymbol(mLength());
		setImplicitHeight(2.0 * pPaddingValue + qreal(oEnd.row + 1) * mLineHeight());
	} else {
		setImplicitHeight(2.0 * pPaddingValue + mCaretHeight());
	}
}


// -----------
/*!
	\fn void APrivateTextItem::mUpdateScroll(void)

	Single-line: scrolls horizontally so the caret stays visible.
*/

void APrivateTextItem::mUpdateScroll(void) {

	if (pMultiLine) {
		pScrollX = 0.0;
		return;
	}

	const APrivateSlot oSlot = mSlotOfSymbol(mCursorPosition());
	const qreal oCaret = pPaddingValue + qreal(oSlot.column) * mStep();
	const qreal oWidth = width();

	if (implicitWidth() <= oWidth) {
		pScrollX = 0.0;
		return;
	}
	if (oCaret - pScrollX > oWidth - pPaddingValue) pScrollX = oCaret - (oWidth - pPaddingValue);
	if (oCaret - pScrollX < pPaddingValue) pScrollX = oCaret - pPaddingValue;
	pScrollX = std::clamp<qreal>(pScrollX,0.0,implicitWidth() - oWidth);
}


// -----------
/*!
	\fn void APrivateTextItem::mOnApplicationStateChanged(Qt::ApplicationState inState)
*/

void APrivateTextItem::mOnApplicationStateChanged(Qt::ApplicationState inState) {

	if (!pClearOnSuspend) return;
	if (inState == Qt::ApplicationSuspended || inState == Qt::ApplicationHidden) mClear();
}


// -----------
/*!
	\fn int APrivateTextItem::mColumnsPerRow(void) const
*/

int APrivateTextItem::mColumnsPerRow(void) const {

	if (!pMultiLine || width() <= 0.0) return INT_MAX;
	const qreal oAvailable = width() - 2.0 * pPaddingValue + pDotSpacingValue;
	return std::max(1,int(std::floor(oAvailable / mStep())));
}


// -----------
/*!
	\fn qreal APrivateTextItem::mStep(void) const
*/

qreal APrivateTextItem::mStep(void) const {

	return 2.0 * pDotRadiusValue + pDotSpacingValue;
}


// -----------
/*!
	\fn qreal APrivateTextItem::mLineHeight(void) const
*/

qreal APrivateTextItem::mLineHeight(void) const {

	return std::max(mCaretHeight(),2.0 * pDotRadiusValue) + pDotSpacingValue * 0.5;
}


// -----------
/*!
	\fn qreal APrivateTextItem::mCaretHeight(void) const
*/

qreal APrivateTextItem::mCaretHeight(void) const {

	return 4.0 * pDotRadiusValue;
}


// -----------
/*!
	\fn qreal APrivateTextItem::mSlotLeft(const ASlot& inSlot) const
*/

qreal APrivateTextItem::mSlotLeft(const APrivateSlot& inSlot) const {

	return pPaddingValue + qreal(inSlot.column) * mStep() - pScrollX;
}


// -----------
/*!
	\fn qreal APrivateTextItem::mRowCenter(int inRow) const
*/

qreal APrivateTextItem::mRowCenter(int inRow) const {

	if (!pMultiLine) return height() * 0.5;
	return pPaddingValue + qreal(inRow) * mLineHeight() + mLineHeight() * 0.5;
}


// -----------
/*!
	\fn APrivateTextItem::APrivateSlot APrivateTextItem::mSlotOfSymbol(qsizetype inSymbol) const

	Slot of the caret placed before \a inSymbol.
*/

APrivateTextItem::APrivateSlot APrivateTextItem::mSlotOfSymbol(qsizetype inSymbol) const {

	APrivateSlot oResult;
	mWalk([&](qsizetype inIndex,const APrivateSlot& inSlot,APrivateSlotKind) {
		oResult = inSlot;
		return inIndex != inSymbol;
	});
	return oResult;
}


// -----------
/*!
	\fn qsizetype APrivateTextItem::mSymbolAtSlot(int inRow,int inColumn) const

	Caret position (symbol index) closest to the given grid slot.
*/

qsizetype APrivateTextItem::mSymbolAtSlot(int inRow,int inColumn) const {

	qsizetype oResult = -1;
	mWalk([&](qsizetype inIndex,const APrivateSlot& inSlot,APrivateSlotKind inKind) {
		const bool oInRow = inSlot.row == inRow
			&& (inSlot.column >= inColumn || inKind == APrivateSlotKind::NewLine);
		if (oInRow || inSlot.row > inRow) {
			oResult = inIndex;
			return false;
		}
		return true;
	});
	return oResult < 0 ? qsizetype(mLength()) : oResult;
}


// -----------
/*!
	\fn qsizetype APrivateTextItem::mSymbolAtPoint(const QPointF& inPoint) const
*/

qsizetype APrivateTextItem::mSymbolAtPoint(const QPointF& inPoint) const {

	const int oColumn = std::max(0,qRound((inPoint.x() - pPaddingValue + pScrollX) / mStep()));
	const int oRow = pMultiLine ? std::max(0,int(std::floor((inPoint.y() - pPaddingValue) / mLineHeight()))) : 0;
	return mSymbolAtSlot(oRow,oColumn);
}


// -----------
/*!
	\fn QRectF APrivateTextItem::mCaretRectangle(void) const
*/

QRectF APrivateTextItem::mCaretRectangle(void) const {

	const APrivateSlot oSlot = mSlotOfSymbol(mCursorPosition());
	const qreal oHeight = mCaretHeight();
	const qreal oLeft = mSlotLeft(oSlot) - pCaretWidth;
	return QRectF(oLeft,mRowCenter(oSlot.row) - oHeight * 0.5,pCaretWidth,oHeight);
}
