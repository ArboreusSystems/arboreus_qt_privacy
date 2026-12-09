// ----------------------------------------------------------
/*!
	\class APrivateTextSupport
	\title
	\brief Zero-heap helpers for the secure text items: UTF-8 cursor
	arithmetic on APrivateBuffer views, event scrubbing, IME hints.

	Nothing here creates a QString holding secret data. Qt delivers
	typed text inside QKeyEvent / QInputMethodEvent strings; those are
	read through QStringView (no copy) and cleansed in place after use.
	The only QString created is the bullet mask for the IME protocol,
	which carries nothing but the length.

	\list
	\li @notice Template file classes/file.h
	\li @copyright Arboreus (http://arboreus.systems)
	\li @author Alexandr Kirilov (http://alexandr.kirilov.me)
	\li @created 30/11/2026 at 12:00:00
	\endlist
*/
// ----------------------------------------------------------

// Class header
#include <aprivatetextsupport.h>


// Namespace
using namespace ARB;

// Legal access to the protected QKeyEvent::m_text through a
// pointer-to-member formed inside a derived class (never instantiated).
// QKeyEvent::text() would return a copy.
struct AKeyEventTextAccess : public QKeyEvent {

	static QString QKeyEvent::* mTextMember(void) noexcept { return &AKeyEventTextAccess::m_text; }
};


// -----------
/*!
	\fn inline bool mIsContinuation(char inByte) noexcept

	Doc.
*/

inline bool mIsContinuation(char inByte) noexcept {

	return (static_cast<unsigned char>(inByte) & 0xC0) == 0x80;
}


// -----------
/*!
	\fn qsizetype APrivateTextSupport::mEncodeUtf8(char32_t inCodePoint,char* outBytes) noexcept

	Encodes one code point into \a outBytes (at least 4 bytes).
	Invalid values become U+FFFD.
*/

qsizetype APrivateTextSupport::mEncodeUtf8(char32_t inCodePoint,char* outBytes) noexcept {

	if (inCodePoint > 0x10FFFF || (inCodePoint >= 0xD800 && inCodePoint <= 0xDFFF)) {
		inCodePoint = pReplacementCharacter;
	}

	if (inCodePoint < 0x80) {
		outBytes[0] = char(inCodePoint);
		return 1;
	}

	if (inCodePoint < 0x800) {
		outBytes[0] = char(0xC0 | (inCodePoint >> 6));
		outBytes[1] = char(0x80 | (inCodePoint & 0x3F));
		return 2;
	}

	if (inCodePoint < 0x10000) {
		outBytes[0] = char(0xE0 | (inCodePoint >> 12));
		outBytes[1] = char(0x80 | ((inCodePoint >> 6) & 0x3F));
		outBytes[2] = char(0x80 | (inCodePoint & 0x3F));
		return 3;
	}

	outBytes[0] = char(0xF0 | (inCodePoint >> 18));
	outBytes[1] = char(0x80 | ((inCodePoint >> 12) & 0x3F));
	outBytes[2] = char(0x80 | ((inCodePoint >> 6) & 0x3F));
	outBytes[3] = char(0x80 | (inCodePoint & 0x3F));

	return 4;
}


// -----------
/*!
	\fn char32_t APrivateTextSupport::mDecodeUtf8(QByteArrayView inView,qsizetype& inOutPosition) noexcept

	Decodes the code point at \a inOutPosition and advances it.
	Malformed, overlong or surrogate sequences yield U+FFFD.
*/

char32_t APrivateTextSupport::mDecodeUtf8(QByteArrayView inView,qsizetype& inOutPosition) noexcept {

	static constexpr char32_t oMinimum[5] = {0,0,0x80,0x800,0x10000};

	if (inOutPosition < 0 || inOutPosition >= inView.size()) {
		inOutPosition = inView.size();
		return pReplacementCharacter;
	}

	const unsigned char oLead = static_cast<unsigned char>(inView[inOutPosition]);
	if (oLead < 0x80) {
		++inOutPosition;
		return oLead;
	}

	int oLength = 0;
	char32_t oCodePoint = 0;
	if ((oLead & 0xE0) == 0xC0) {
		oLength = 2; oCodePoint = oLead & 0x1F;
	} else if ((oLead & 0xF0) == 0xE0) {
		oLength = 3; oCodePoint = oLead & 0x0F;
	} else if ((oLead & 0xF8) == 0xF0) {
		oLength = 4; oCodePoint = oLead & 0x07;
	} else {
		++inOutPosition;
		return pReplacementCharacter;
	}

	if (inOutPosition + oLength > inView.size()) {
		inOutPosition = inView.size();
		return pReplacementCharacter;
	}

	for (int i = 1; i < oLength; ++i) {
		const unsigned char oByte = static_cast<unsigned char>(inView[inOutPosition + i]);
		if ((oByte & 0xC0) != 0x80) {
			inOutPosition += i;
			return pReplacementCharacter;
		}
		oCodePoint = (oCodePoint << 6) | (oByte & 0x3F);
	}
	inOutPosition += oLength;

	if (
		oCodePoint < oMinimum[oLength] ||
		oCodePoint > 0x10FFFF ||
		(oCodePoint >= 0xD800 && oCodePoint <= 0xDFFF)
	) {
		return pReplacementCharacter;
	}

	return oCodePoint;
}


// -----------
/*!
	\fn qsizetype APrivateTextSupport::mPrevBoundary(QByteArrayView inView,qsizetype inByteOffset) noexcept
*/

qsizetype APrivateTextSupport::mPrevBoundary(QByteArrayView inView,qsizetype inByteOffset) noexcept {

	if (inByteOffset <= 0) return 0;
	qsizetype oPosition = std::min(inByteOffset,inView.size()) - 1;
	while (oPosition > 0 && mIsContinuation(inView[oPosition])) --oPosition;
	return oPosition;
}


// -----------
/*!
	\fn qsizetype APrivateTextSupport::mNextBoundary(QByteArrayView inView,qsizetype inByteOffset) noexcept
*/

qsizetype APrivateTextSupport::mNextBoundary(QByteArrayView inView,qsizetype inByteOffset) noexcept {

	if (inByteOffset >= inView.size()) return inView.size();
	qsizetype oPosition = std::max<qsizetype>(inByteOffset,0) + 1;
	while (oPosition < inView.size() && mIsContinuation(inView[oPosition])) ++oPosition;
	return oPosition;
}


// -----------
/*!
	\fn qsizetype APrivateTextSupport::mByteOffsetOfSymbol(QByteArrayView inView,qsizetype inSymbol) noexcept

	Byte offset of symbol (code point) \a inSymbol, clamped to the end.
*/

qsizetype APrivateTextSupport::mByteOffsetOfSymbol(QByteArrayView inView,qsizetype inSymbol) noexcept {

	if (inSymbol <= 0) return 0;
	qsizetype oSymbol = 0;
	for (qsizetype i = 0; i < inView.size(); ++i) {
		if (mIsContinuation(inView[i])) continue;
		if (oSymbol == inSymbol) return i;
		++oSymbol;
	}
	return inView.size();
}


// -----------
/*!
	\fn qsizetype APrivateTextSupport::mSymbolOfByteOffset(QByteArrayView inView,qsizetype inByteOffset) noexcept

	Number of symbols in [0, inByteOffset).
*/

qsizetype APrivateTextSupport::mSymbolOfByteOffset(QByteArrayView inView,qsizetype inByteOffset) noexcept {

	const qsizetype oLimit = std::min(inByteOffset,inView.size());
	qsizetype oSymbols = 0;
	for (qsizetype i = 0; i < oLimit; ++i) {
		if (!mIsContinuation(inView[i])) ++oSymbols;
	}
	return oSymbols;
}


// -----------
/*!
	\fn bool APrivateTextSupport::mIsAllowedCodePoint(char32_t inCodePoint,bool inMultiLine) noexcept

	Rejects C0/C1 controls, DEL, surrogates and out-of-range values.
	Line feed is allowed only in multi-line items.
*/

bool APrivateTextSupport::mIsAllowedCodePoint(char32_t inCodePoint,bool inMultiLine) noexcept {

	if (inCodePoint == U'\n') return inMultiLine;
	if (inCodePoint < 0x20 || inCodePoint == 0x7F) return false;
	if (inCodePoint >= 0x80 && inCodePoint < 0xA0) return false;
	if (inCodePoint >= 0xD800 && inCodePoint <= 0xDFFF) return false;
	return inCodePoint <= 0x10FFFF;
}


// -----------
/*!
	\fn QStringView APrivateTextSupport::mKeyEventText(const QKeyEvent* inEvent) noexcept

	View on the key event's own text, without the copy text() makes.
*/

QStringView APrivateTextSupport::mKeyEventText(const QKeyEvent* inEvent) noexcept {

	if (!inEvent) return {};
	return QStringView(inEvent->*AKeyEventTextAccess::mTextMember());
}


// -----------
/*!
	\fn void APrivateTextSupport::mScrubKeyEvent(QKeyEvent* inEvent) noexcept

	Cleanses the key event's text in place, including the copy the
	window-system event shares with it. Call only for a key press /
	release the item consumed (accepted, not propagated).
	Never call it for ShortcutOverride: that event shares its text
	with the KeyPress that follows.
*/

void APrivateTextSupport::mScrubKeyEvent(QKeyEvent* inEvent) noexcept {

	if (!inEvent) return;
	mZeroString(inEvent->*AKeyEventTextAccess::mTextMember());
}


// -----------
/*!
	\fn void APrivateTextSupport::mScrubInputMethodEvent(QInputMethodEvent* inEvent) noexcept

	Cleanses the commit string in place. The preedit string is not
	touched: platform input contexts keep sharing it (e.g. Android's
	composing text) and commit it later.
*/

void APrivateTextSupport::mScrubInputMethodEvent(QInputMethodEvent* inEvent) noexcept {

	if (!inEvent) return;
	mZeroString(const_cast<QString&>(inEvent->commitString()));
}


// -----------
/*!
	\fn bool APrivateTextSupport::mIsClipboardShortcut(const QKeyEvent* inEvent) noexcept

	Copy / Cut / Paste. The iOS and Android edit menus arrive as
	these shortcuts too.
*/

bool APrivateTextSupport::mIsClipboardShortcut(const QKeyEvent* inEvent) noexcept {

	return
		inEvent && (inEvent->matches(QKeySequence::Copy) ||
		inEvent->matches(QKeySequence::Cut) ||
		inEvent->matches(QKeySequence::Paste));
}


// -----------
/*!
	\fn Qt::InputMethodHints APrivateTextSupport::mSensitiveHints(bool inMultiLine) noexcept

	ImhHiddenText switches iOS to secure text entry and Android to
	a password keyboard: no learning, suggestions or clipboard bar.
*/

Qt::InputMethodHints APrivateTextSupport::mSensitiveHints(bool inMultiLine) noexcept {

	Qt::InputMethodHints oHints =
		Qt::ImhHiddenText |
		Qt::ImhSensitiveData |
		Qt::ImhNoAutoUppercase |
		Qt::ImhNoPredictiveText;

	if (inMultiLine) oHints |= Qt::ImhMultiLine;

	return oHints;
}


// -----------
/*!
	\fn QVariant APrivateTextSupport::mMask(qsizetype inLength)

	Bullet string of \a inLength UTF-16 units (one per symbol) for
	IME text queries; carries the length only, never content.
*/

QVariant APrivateTextSupport::mMask(qsizetype inLength) {

	return QVariant(QString(std::max<qsizetype>(inLength,0),QChar(pMaskCharacter)));
}


// -----------
/*!
	\fn void APrivateTextSupport::mZeroString(QString& inText) noexcept

	Private: cleanses the whole heap allocation of \a inText in place
	(every sharer sees zeros, size is kept). Static / raw data is
	never written to.
*/

void APrivateTextSupport::mZeroString(QString& inText) noexcept {

	QStringPrivate& oData = inText.data_ptr();
	if (!oData.d_ptr()) return;

	char16_t* oBegin = oData.data() - oData.freeSpaceAtBegin();
	APrivateBufferStorage::mZeroing(oBegin,size_t(oData.constAllocatedCapacity()) * sizeof(char16_t));
}
