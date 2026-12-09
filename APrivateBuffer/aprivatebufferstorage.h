// ----------------------------------------------------------
/*!
	\headerfile APrivateBufferStorage
	\title
	\brief Locked, non-dumpable, guarded storage for secret data
	(keys, passwords, plaintext) built on the OpenSSL secure heap.

	\list
	\li @notice Template file classes/file.h
	\li @copyright Arboreus (http://arboreus.systems)
	\li @author Alexandr Kirilov (http://alexandr.kirilov.me)
	\li @created 21/11/2026 at 20:20:19
	\endlist
*/
// ----------------------------------------------------------

#ifndef APRIVATEBUFFERSTORAGE_H
#define APRIVATEBUFFERSTORAGE_H

// Precompiled includes
#include <aprivatebuffer_pch.h>

// System includes

// Application includes
#include <aprivatebufferdatamodels.h>

// Namesapces

// Constants and definitions
#define _A_ENUMS_PRIVATE_BUFFER_STATE ARB::APrivateBufferStorageHeapState

// Namespace
namespace ARB {

// Class definitions
class APrivateBufferStorage {

	public:

		explicit APrivateBufferStorage(qsizetype inCapacity);
		~APrivateBufferStorage(void);

		Q_DISABLE_COPY_MOVE(APrivateBufferStorage)

		char* mData(void) noexcept;
		const char* mConstData(void) const noexcept;
		qsizetype mSize(void) const noexcept;
		void mSizeSet(qsizetype inSize) noexcept;
		size_t mCapacity(void) const noexcept;
		bool mIsLocked(void) const noexcept;
		bool mIsHeap(void) const noexcept;
		bool mIsDumpExcluded(void) const noexcept;
		bool mIsWipeOnFork(void) const noexcept;
		bool mIsIntact(void) const noexcept;
		void mWipe(void) noexcept;
		bool mIsEqual(const void* inData,qsizetype inSize) const noexcept;
		bool mIsEqual(const APrivateBufferStorage& inOther) const noexcept;

		static void mZeroing(void* inPointer,size_t inSize) noexcept;
		static bool mConstTimeEqual(const void* inA,const void* inB,size_t inSize) noexcept;
		static size_t mPageSize(void) noexcept;
		static _A_ENUMS_PRIVATE_BUFFER_STATE mHeapInit(size_t inHeapSize = 32768,size_t inMinSize = 16) noexcept;
		static _A_ENUMS_PRIVATE_BUFFER_STATE mHeapState(void) noexcept;
		static size_t mHeapUsed(void) noexcept;
		static bool mHeapDone(void) noexcept;
		static bool mRaiseMemlockLimit(void) noexcept;
		static void mStrictLockingSet(bool inStrict) noexcept;
		static bool mStrictLocking(void) noexcept;
		static qsizetype mWipeAll(void) noexcept;
		static void mForkWipeSet(bool inEnabled) noexcept;
		static bool mForkWipe(void) noexcept;

	private:

		static constexpr size_t pCanarySize = 16;

		char* pPointer = nullptr;
		size_t pAllocated = 0;
		qsizetype pSize = 0;
		bool pMemoryLocked = false;
		bool pHeap = false;
		bool pDumpExcluded = false;
		bool pWipeOnFork = false;
		char* pMapBase = nullptr;
		size_t pMapSize = 0;
		APrivateBufferStorage* pPrevious = nullptr;
		APrivateBufferStorage* pNext = nullptr;
		static std::atomic<int> pHeapState;
		static std::atomic<bool> pStrictLocking;
		static std::atomic<bool> pForkWipe;
		static APrivateBufferStorage* pRegistryHead;

		void mAllocateFallback(size_t inCapacity);
		void mReleaseFallback(void) noexcept;
		unsigned char* mCanaryPointer(void) const noexcept;
		void mCanaryWrite(void) noexcept;
		void mRegister(void) noexcept;
		void mUnregister(void) noexcept;
		[[noreturn]] void mCorruptionDetected(void) noexcept;
		static const unsigned char* mCanary(void) noexcept;
		static std::mutex& mRegistryMutex(void) noexcept;
		static void mForkPrepare(void) noexcept;
		static void mForkParent(void) noexcept;
		static void mForkChild(void) noexcept;
		static bool mIsPowerOfTwo(size_t inValue) noexcept;
		static std::mutex& mHeapMutex(void) noexcept;
};

} // namespace ARB

#endif // APRIVATEBUFFERSTORAGE_H
