// ----------------------------------------------------------
/*!
	\headerfile APrivateTextSupport
	\title
	\brief Zero-heap helpers for the secure text items: UTF-8 cursor
	arithmetic on APrivateBuffer views, event scrubbing, IME hints.

	\list
	\li @notice Template file classes/file.h
	\li @copyright Arboreus (http://arboreus.systems)
	\li @author Alexandr Kirilov (http://alexandr.kirilov.me)
	\li @created 30/11/2026 at 12:00:00
	\endlist
*/
// ----------------------------------------------------------

#ifndef APRIVATETEXTSUPPORT_H
#define APRIVATETEXTSUPPORT_H

// Precompiled includes
#include <aprivateqml_pch.h>

// System includes

// Application includes
#include <aprivatebuffer.h>
#include <aprivatebufferstorage.h>

// Namespace
namespace ARB {

// -----------
// Cleanses a stack variable when the scope ends (also on exceptions)
template<typename tType>
class APrivateScopedWipe {

	public:

		explicit APrivateScopedWipe(tType& inValue) noexcept : pValue(&inValue) {}
		~APrivateScopedWipe(void) { APrivateBufferStorage::mZeroing(pValue,sizeof(tType)); }
		Q_DISABLE_COPY_MOVE(APrivateScopedWipe)

	private:

		tType* pValue;
};

// Class definitions
class APrivateTextSupport {

	public:

		static constexpr char16_t pMaskCharacter = u'•';
		static constexpr char32_t pReplacementCharacter = U'�';

		APrivateTextSupport(void) = delete;

		// UTF-8 on secure-buffer views (no allocation)
		static qsizetype mEncodeUtf8(char32_t inCodePoint,char* outBytes) noexcept;
		static char32_t mDecodeUtf8(QByteArrayView inView,qsizetype& inOutPosition) noexcept;
		static qsizetype mPrevBoundary(QByteArrayView inView,qsizetype inByteOffset) noexcept;
		static qsizetype mNextBoundary(QByteArrayView inView,qsizetype inByteOffset) noexcept;
		static qsizetype mByteOffsetOfSymbol(QByteArrayView inView,qsizetype inSymbol) noexcept;
		static qsizetype mSymbolOfByteOffset(QByteArrayView inView,qsizetype inByteOffset) noexcept;
		static bool mIsAllowedCodePoint(char32_t inCodePoint,bool inMultiLine) noexcept;

		// Events: read Qt's own strings by view, then cleanse them in place
		static QStringView mKeyEventText(const QKeyEvent* inEvent) noexcept;
		static void mScrubKeyEvent(QKeyEvent* inEvent) noexcept;
		static void mScrubInputMethodEvent(QInputMethodEvent* inEvent) noexcept;
		static bool mIsClipboardShortcut(const QKeyEvent* inEvent) noexcept;

		// Input method
		static Qt::InputMethodHints mSensitiveHints(bool inMultiLine) noexcept;
		static QVariant mMask(qsizetype inLength);

	private:

		static void mZeroString(QString& inText) noexcept;
};

} // namespace ARB

#endif // APRIVATETEXTSUPPORT_H
