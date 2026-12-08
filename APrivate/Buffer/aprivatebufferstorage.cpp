// ----------------------------------------------------------
/*!
	\class APrivateBufferStorage
	\title
	\brief Locked, non-dumpable, guarded storage for secret data
	(keys, passwords, plaintext) built on the OpenSSL secure heap.

	Primary storage is the OpenSSL secure heap (CRYPTO_secure_*):
	a single mmap()'ed arena surrounded by PROT_NONE guard pages,
	mlock()'ed, excluded from core dumps (where the OS allows) and
	cleansed with OPENSSL_cleanse() on every free.

	If the secure heap was not initialised (see mSecureHeapInit())
	or is exhausted, a private mmap() region with the same properties
	(guard pages, mlock, no-dump, wipe-on-fork where supported) is used,
	and it is wiped with OPENSSL_cleanse() as well.

	Hardening against memory corruption and hostile environments:
	\list
	\li Fallback data ends exactly at the trailing guard page, so a
		linear overflow faults immediately (like libsodium's sodium_malloc).
	\li A per-process random canary sits before fallback data and after
		secure-heap data (where blocks have no guard pages). It is checked
		on release and by mIsIntact(); a broken canary means corruption or
		tampering, and the process is aborted after the data is cleansed.
	\li Every live storage is registered, so mWipeAll() can wipe all
		secrets at once (e.g. on tamper / debugger detection or logout),
		and a forked child wipes its inherited copy (mForkWipeSet()),
		including secure-heap storage, which MADV_WIPEONFORK cannot cover.
	\li Strict mode (mStrictLockingSet()) fails closed when storage
		cannot be locked or, where the OS supports it, excluded from dumps.
	\endlist

	Platforms: iOS, Android, macOS (any POSIX target OpenSSL is built for
	without "no-secure-memory").

	\list
	\li @notice Template file classes/file.h
	\li @copyright Arboreus (http://arboreus.systems)
	\li @author Alexandr Kirilov (http://alexandr.kirilov.me)
	\li @created 21/11/2026 at 20:20:19
	\endlist
*/
// ----------------------------------------------------------

// Class header
#include "aprivatebufferstorage.h"

// Namespace
using namespace ARB;

// Constant and efinitions
std::atomic<int> APrivateBufferStorage::pHeapState{int(_A_ENUMS_PRIVATE_BUFFER_STATE::Failed)};
std::atomic<bool> APrivateBufferStorage::pStrictLocking{false};
std::atomic<bool> APrivateBufferStorage::pForkWipe{true};
APrivateBufferStorage* APrivateBufferStorage::pRegistryHead = nullptr;

#if !defined(MAP_ANONYMOUS) && defined(MAP_ANON)
# define MAP_ANONYMOUS MAP_ANON
#endif


// -----------
/*!
	\fn size_t APrivateBufferStorage::mPageSize(void) noexcept

	Returns the system memory page size (16 KiB on Apple Silicon / iOS,
	4 KiB or 16 KiB on Android).
*/

size_t APrivateBufferStorage::mPageSize(void) noexcept {

	static const size_t oPageSize = [] {
		const long oValue = sysconf(_SC_PAGESIZE);
		return oValue > 0 ? size_t(oValue) : size_t(16384);
	}();
	return oPageSize;
}


// -----------
/*!
	\fn APrivateBufferStorage::APrivateBufferStorage(qsizetype inCapacity)

	Allocates zero-filled storage of at least \a inCapacity bytes.
	Throws std::bad_alloc (qBadAlloc()) on failure.
*/

APrivateBufferStorage::APrivateBufferStorage(qsizetype inCapacity) {

	if (inCapacity <= 0) return;

	const size_t oCapacity = size_t(inCapacity);
	if (oCapacity > size_t(std::numeric_limits<qsizetype>::max()) - pCanarySize) qBadAlloc();

	const bool oStrict = mStrictLocking();

	const auto oUsable = [oStrict](_A_ENUMS_PRIVATE_BUFFER_STATE inState) {
		if (inState == _A_ENUMS_PRIVATE_BUFFER_STATE::Failed) return false;
		return !oStrict || inState == _A_ENUMS_PRIVATE_BUFFER_STATE::Locked;
	};

	if (oUsable(mHeapState())) {

		std::lock_guard<std::mutex> oLock(mHeapMutex());

		const _A_ENUMS_PRIVATE_BUFFER_STATE oState = mHeapState();
		if (oUsable(oState)) {

			const size_t oRequest = oCapacity + pCanarySize;
			void* oPointer = CRYPTO_secure_zalloc(oRequest,OPENSSL_FILE,OPENSSL_LINE);
			if (oPointer && CRYPTO_secure_allocated(oPointer)) {
				pPointer = static_cast<char*>(oPointer);
				const size_t oActual = std::max(CRYPTO_secure_actual_size(oPointer),oRequest);
				OPENSSL_cleanse(pPointer,oActual);
				pAllocated = oActual - pCanarySize;
				pHeap = true;
				pMemoryLocked = oState == _A_ENUMS_PRIVATE_BUFFER_STATE::Locked;
				mCanaryWrite();
				mRegister();
				return;
			}

			if (oPointer) CRYPTO_clear_free(oPointer,oRequest,OPENSSL_FILE,OPENSSL_LINE);
		}
	}

	mAllocateFallback(oCapacity);

#if defined(MADV_DONTDUMP) || defined(MADV_NOCORE)
	const bool oDumpOk = pDumpExcluded;
#else
	const bool oDumpOk = true;
#endif
	if (oStrict && (!pMemoryLocked || !oDumpOk)) {
		mReleaseFallback();
		pPointer = nullptr;
		pAllocated = 0;
		qBadAlloc();
	}

	mRegister();
}


// -----------
/*!
	\fn APrivateBufferStorage::~APrivateBufferStorage(void)

	Cleanses the whole storage and releases it.
*/

APrivateBufferStorage::~APrivateBufferStorage(void) {

	if (!pPointer) return;

	mUnregister();
	if (!mIsIntact()) mCorruptionDetected();

	if (pHeap) {
		std::lock_guard<std::mutex> oLock(mHeapMutex());
		CRYPTO_secure_clear_free(pPointer,pAllocated + pCanarySize,OPENSSL_FILE,OPENSSL_LINE);
	} else {
		mReleaseFallback();
	}

	pPointer = nullptr;
	pAllocated = 0;
	pSize = 0;
}


// -----------
/*!
	\fn void APrivateBufferStorage::mAllocateFallback(size_t inCapacity)

	Private anonymous mapping:
	[guard page][slack | canary | data][guard page]
	The data is right-aligned so its last byte touches the trailing guard
	page: writing even one byte past the capacity faults (SIGSEGV).
	The canary in front detects underflow.
*/

void APrivateBufferStorage::mAllocateFallback(size_t inCapacity) {

	const size_t oPageSize = mPageSize();

	constexpr size_t oMaxQSize = size_t(std::numeric_limits<qsizetype>::max());
	if (oMaxQSize < 3 * oPageSize || inCapacity > oMaxQSize - 3 * oPageSize - pCanarySize) qBadAlloc();

	const size_t oAllocated = (inCapacity + pCanarySize + oPageSize - 1) / oPageSize * oPageSize;
	const size_t oMapped = oAllocated + 2 * oPageSize;

	void* oBase = mmap(nullptr,oMapped,PROT_READ|PROT_WRITE,MAP_PRIVATE|MAP_ANONYMOUS,-1,0);
	if (oBase == MAP_FAILED) qBadAlloc();

	char* oBytes = static_cast<char*>(oBase);
	if (mprotect(oBytes,oPageSize,PROT_NONE) != 0
		|| mprotect(oBytes + oPageSize + oAllocated,oPageSize,PROT_NONE) != 0) {
		munmap(oBase,oMapped);
		qBadAlloc();
	}

	char* oRegion = oBytes + oPageSize;
	pMapBase = oBytes;
	pMapSize = oMapped;
	pPointer = oRegion + oAllocated - inCapacity;
	pAllocated = inCapacity;
	mCanaryWrite();

#if defined(MADV_DONTDUMP)
	pDumpExcluded = madvise(oRegion,oAllocated,MADV_DONTDUMP) == 0;
#elif defined(MADV_NOCORE)
	pDumpExcluded = madvise(oRegion,oAllocated,MADV_NOCORE) == 0;
#endif

#if defined(MADV_WIPEONFORK)
	pWipeOnFork = madvise(oRegion,oAllocated,MADV_WIPEONFORK) == 0;
#endif

	pMemoryLocked = mlock(oRegion,oAllocated) == 0;
}


// -----------
/*!
	\fn void APrivateBufferStorage::mReleaseFallback(void) noexcept

	Cleanses, unlocks and unmaps the fallback mapping including guard pages.
*/

void APrivateBufferStorage::mReleaseFallback(void) noexcept {

	const size_t oPageSize = mPageSize();
	char* oRegion = pMapBase + oPageSize;
	const size_t oRegionSize = pMapSize - 2 * oPageSize;

	OPENSSL_cleanse(oRegion,oRegionSize); // data, canary and slack
	if (pMemoryLocked) munlock(oRegion,oRegionSize);
	munmap(pMapBase,pMapSize);
	pMapBase = nullptr;
	pMapSize = 0;
	pMemoryLocked = false;
	pDumpExcluded = false;
	pWipeOnFork = false;
}


// -----------
/*!
	\fn char* APrivateBufferStorage::mData(void) noexcept
*/

char* APrivateBufferStorage::mData(void) noexcept {

	return pPointer;
}


// -----------
/*!
	\fn const char* APrivateBufferStorage::mConstData(void) const noexcept
*/

const char* APrivateBufferStorage::mConstData(void) const noexcept {

	return pPointer;
}


// -----------
/*!
	\fn qsizetype APrivateBufferStorage::mSize(void) const noexcept
*/

qsizetype APrivateBufferStorage::mSize(void) const noexcept {

	return pSize;
}


// -----------
/*!
	\fn void APrivateBufferStorage::mSizeSet(qsizetype inSize) noexcept

	Sets the used size. When shrinking, the released tail is cleansed.
	Out-of-range values are clamped to [0, capacity].
*/

void APrivateBufferStorage::mSizeSet(qsizetype inSize) noexcept {

	Q_ASSERT(inSize >= 0 && size_t(inSize) <= pAllocated);

	if (inSize < 0) inSize = 0;
	if (size_t(inSize) > pAllocated) inSize = qsizetype(pAllocated);

	if (inSize < pSize) OPENSSL_cleanse(pPointer + inSize,size_t(pSize - inSize));
	pSize = inSize;
}


// -----------
/*!
	\fn size_t APrivateBufferStorage::mCapacity(void) const noexcept
*/

size_t APrivateBufferStorage::mCapacity(void) const noexcept {

	return pAllocated;
}


// -----------
/*!
	\fn bool APrivateBufferStorage::mIsLocked(void) const noexcept

	True if the storage is pinned in RAM (cannot be swapped out).
*/

bool APrivateBufferStorage::mIsLocked(void) const noexcept {

	return pMemoryLocked;
}


// -----------
/*!
	\fn bool APrivateBufferStorage::mIsSecureHeap(void) const noexcept

	True if the storage lives in the OpenSSL secure heap.
*/

bool APrivateBufferStorage::mIsHeap(void) const noexcept {

	return pHeap;
}


// -----------
/*!
	\fn bool APrivateBufferStorage::mIsDumpExcluded(void) const noexcept

	True if the fallback mapping is excluded from core dumps
	(MADV_DONTDUMP / MADV_NOCORE succeeded). False for secure-heap
	storage: OpenSSL applies MADV_DONTDUMP to its arena itself on Linux.
*/

bool APrivateBufferStorage::mIsDumpExcluded(void) const noexcept {

	return pDumpExcluded;
}


// -----------
/*!
	\fn bool APrivateBufferStorage::mIsWipeOnFork(void) const noexcept

	True if MADV_WIPEONFORK succeeded for the fallback mapping.
*/

bool APrivateBufferStorage::mIsWipeOnFork(void) const noexcept {

	return pWipeOnFork;
}


// -----------
/*!
	\fn void APrivateBufferStorage::mWipe(void) noexcept

	Cleanses the whole storage and resets the size.
*/

void APrivateBufferStorage::mWipe(void) noexcept {

	mZeroing(pPointer,pAllocated);
	pSize = 0;
}


// -----------
/*!
	\fn bool APrivateBufferStorage::mIsEqual(const void* inData,qsizetype inSize) const noexcept

	Constant-time comparison of the stored data with \a inData.
	Only the length is leaked through timing.
*/

bool APrivateBufferStorage::mIsEqual(const void* inData,qsizetype inSize) const noexcept {

	if (inSize != pSize) return false;
	if (pSize == 0) return true;
	if (!inData || !pPointer) return false;
	return mConstTimeEqual(pPointer,inData,size_t(pSize));
}


// -----------
/*!
	\fn bool APrivateBufferStorage::mIsEqual(const APrivateBufferStorage& inOther) const noexcept
*/

bool APrivateBufferStorage::mIsEqual(const APrivateBufferStorage& inOther) const noexcept {

	return mIsEqual(inOther.mConstData(),inOther.mSize());
}


// -----------
/*!
	\fn void APrivateBufferStorage::mZeroing(void* inPointer,size_t inSize) noexcept

	Zeroes memory in a way the compiler cannot optimise away.
*/

void APrivateBufferStorage::mZeroing(void* inPointer,size_t inSize) noexcept {

	if (!inPointer || !inSize) return;
	OPENSSL_cleanse(inPointer,inSize);
}


// -----------
/*!
	\fn bool APrivateBufferStorage::mConstTimeEqual(const void* inA,const void* inB,size_t inSize) noexcept

	Constant-time memory comparison (CRYPTO_memcmp).
*/

bool APrivateBufferStorage::mConstTimeEqual(const void* inA,const void* inB,size_t inSize) noexcept {

	if (!inSize) return true;
	if (!inA || !inB) return false;
	return CRYPTO_memcmp(inA,inB,inSize) == 0;
}


// -----------
/*!
	\fn APrivateBufferStorage::SecureHeapState APrivateBufferStorage::mSecureHeapInit(size_t inHeapSize,size_t inMinSize) noexcept

	Initialises the process-wide OpenSSL secure heap. Call once at startup.
	Size the heap to fit RLIMIT_MEMLOCK: on Android it is usually 64 KiB,
	so the default of 32 KiB is safe; on macOS a larger value is fine.
	Returns the resulting state; repeated calls return the current state.
*/

_A_ENUMS_PRIVATE_BUFFER_STATE APrivateBufferStorage::mHeapInit(size_t inHeapSize,size_t inMinSize) noexcept {

	std::lock_guard<std::mutex> oLock(mHeapMutex());

	if (CRYPTO_secure_malloc_initialized()) {
		return _A_ENUMS_PRIVATE_BUFFER_STATE(pHeapState.load(std::memory_order_acquire));
	}

	if (inHeapSize > size_t(std::numeric_limits<qsizetype>::max())) {
		return _A_ENUMS_PRIVATE_BUFFER_STATE::Failed;
	}
	if (!mIsPowerOfTwo(inHeapSize) || !mIsPowerOfTwo(inMinSize) || inMinSize >= inHeapSize) {
		return _A_ENUMS_PRIVATE_BUFFER_STATE::Failed;
	}

	mRaiseMemlockLimit();

	int oResult = CRYPTO_secure_malloc_init(inHeapSize,inMinSize);
	if (oResult != 1 && oResult != 2) oResult = 0;
	pHeapState.store(oResult,std::memory_order_release);
	return _A_ENUMS_PRIVATE_BUFFER_STATE(oResult);
}


// -----------
/*!
	\fn APrivateBufferStorage::SecureHeapState APrivateBufferStorage::mSecureHeapState(void) noexcept
*/

_A_ENUMS_PRIVATE_BUFFER_STATE APrivateBufferStorage::mHeapState(void) noexcept {

	const int oState = pHeapState.load(std::memory_order_acquire);
	if (oState != int(_A_ENUMS_PRIVATE_BUFFER_STATE::Failed)) return _A_ENUMS_PRIVATE_BUFFER_STATE(oState);

	return CRYPTO_secure_malloc_initialized()
		? _A_ENUMS_PRIVATE_BUFFER_STATE::NotLocked
		: _A_ENUMS_PRIVATE_BUFFER_STATE::Failed;
}


// -----------
/*!
	\fn size_t APrivateBufferStorage::mSecureHeapUsed(void) noexcept

	Bytes currently allocated from the secure heap.
*/

size_t APrivateBufferStorage::mHeapUsed(void) noexcept {

	std::lock_guard<std::mutex> oLock(mHeapMutex());
	return CRYPTO_secure_malloc_initialized() ? CRYPTO_secure_used() : 0;
}


// -----------
/*!
	\fn bool APrivateBufferStorage::mSecureHeapDone(void) noexcept

	Releases the secure heap. Fails (returns false) while any
	secure-heap backed APrivateBufferStorage still exists.
*/

bool APrivateBufferStorage::mHeapDone(void) noexcept {

	std::lock_guard<std::mutex> oLock(mHeapMutex());

	if (!CRYPTO_secure_malloc_initialized()) return true;
	if (CRYPTO_secure_malloc_done() != 1) return false;
	pHeapState.store(int(_A_ENUMS_PRIVATE_BUFFER_STATE::Failed),std::memory_order_release);
	return true;
}


// -----------
/*!
	\fn bool APrivateBufferStorage::mRaiseMemlockLimit(void) noexcept

	Raises the soft RLIMIT_MEMLOCK to the hard limit (an unprivileged
	process may do this). Called by mHeapInit(). Returns true if the soft
	limit now equals the hard limit. On Android the hard limit is usually
	the same as the soft one (64 KiB), so this often changes nothing.
*/

bool APrivateBufferStorage::mRaiseMemlockLimit(void) noexcept {

	rlimit oLimit;
	if (::getrlimit(RLIMIT_MEMLOCK,&oLimit) != 0) return false;
	if (oLimit.rlim_cur == oLimit.rlim_max) return true;
	oLimit.rlim_cur = oLimit.rlim_max;
	return ::setrlimit(RLIMIT_MEMLOCK,&oLimit) == 0;
}


// -----------
/*!
	\fn void APrivateBufferStorage::mStrictLockingSet(bool inStrict) noexcept

	Fail-closed mode (off by default). When on, new storage must be
	mlock()'ed: an unlocked secure heap is bypassed, and if the fallback
	mapping cannot be locked either, the constructor throws
	std::bad_alloc instead of returning swappable memory.
	Where the OS supports excluding memory from core dumps
	(MADV_DONTDUMP / MADV_NOCORE), that must succeed as well.
	Existing storage is not affected.
*/

void APrivateBufferStorage::mStrictLockingSet(bool inStrict) noexcept {

	pStrictLocking.store(inStrict,std::memory_order_release);
}


// -----------
/*!
	\fn bool APrivateBufferStorage::mStrictLocking(void) noexcept
*/

bool APrivateBufferStorage::mStrictLocking(void) noexcept {

	return pStrictLocking.load(std::memory_order_acquire);
}


// -----------
/*!
	\fn bool APrivateBufferStorage::mIsIntact(void) const noexcept

	True if the canary next to the data is unchanged (or nothing is
	allocated). False means an out-of-bounds write hit this storage:
	memory corruption or tampering. Checked automatically on release,
	where a failure aborts the process after the data is cleansed.
*/

bool APrivateBufferStorage::mIsIntact(void) const noexcept {

	if (!pPointer) return true;
	return CRYPTO_memcmp(mCanaryPointer(),mCanary(),pCanarySize) == 0;
}


// -----------
/*!
	\fn qsizetype APrivateBufferStorage::mWipeAll(void) noexcept

	Emergency wipe: cleanses every live storage in the process and sets
	its size to 0 (every APrivateBuffer becomes empty; the 2-byte pending
	surrogate of an APrivateBuffer is not covered). Use on tamper or
	debugger detection, logout, or when the app is backgrounded.
	Returns the number of storages wiped.

	Buffers that another thread is reading or writing at that moment
	race with the wipe; call it from a point where secrets are not in
	active use, or accept the race as the cost of an emergency wipe.
*/

qsizetype APrivateBufferStorage::mWipeAll(void) noexcept {

	std::lock_guard<std::mutex> oLock(mRegistryMutex());
	qsizetype oCount = 0;
	for (APrivateBufferStorage* oItem = pRegistryHead; oItem; oItem = oItem->pNext) {
		oItem->mWipe();
		++oCount;
	}
	return oCount;
}


// -----------
/*!
	\fn void APrivateBufferStorage::mForkWipeSet(bool inEnabled) noexcept

	When enabled (default), a child created with fork() wipes all
	storages it inherited before fork() returns in the child, so secrets
	never live on in helper processes. The parent is not affected.
	Covers secure-heap storage, which MADV_WIPEONFORK cannot (it is
	only applied to fallback mappings, and only on Linux >= 4.14).
	Disable only if a forked child must use the parent's secrets.
*/

void APrivateBufferStorage::mForkWipeSet(bool inEnabled) noexcept {

	pForkWipe.store(inEnabled,std::memory_order_release);
}


// -----------
/*!
	\fn bool APrivateBufferStorage::mForkWipe(void) noexcept
*/

bool APrivateBufferStorage::mForkWipe(void) noexcept {

	return pForkWipe.load(std::memory_order_acquire);
}


// -----------
/*!
	\fn unsigned char* APrivateBufferStorage::mCanaryPointer(void) const noexcept

	Private: fallback canary sits right before the data (the guard page
	follows the data); secure-heap canary sits right after it.
*/

unsigned char* APrivateBufferStorage::mCanaryPointer(void) const noexcept {

	char* oPosition = pHeap ? pPointer + pAllocated : pPointer - pCanarySize;
	return reinterpret_cast<unsigned char*>(oPosition);
}


// -----------
/*!
	\fn void APrivateBufferStorage::mCanaryWrite(void) noexcept
*/

void APrivateBufferStorage::mCanaryWrite(void) noexcept {

	std::memcpy(mCanaryPointer(),mCanary(),pCanarySize);
}


// -----------
/*!
	\fn const unsigned char* APrivateBufferStorage::mCanary(void) noexcept

	Private: per-process random canary, generated once (thread-safe).
	Taken from the OS (arc4random_buf on Apple / Android, getentropy on
	Linux, /dev/urandom as last resort), not from OpenSSL's RAND: the
	OpenSSL DRBG would place its state in the secure heap for the rest
	of the process, using heap space and making mHeapDone() fail.
	If no entropy source works the process aborts (fail closed).
*/

const unsigned char* APrivateBufferStorage::mCanary(void) noexcept {

	static const struct Canary {
		unsigned char pBytes[pCanarySize];
		Canary(void) noexcept {
#if defined(__APPLE__) || defined(__ANDROID__)
			::arc4random_buf(pBytes,sizeof(pBytes));
#else
			if (::getentropy(pBytes,sizeof(pBytes)) != 0) {
				size_t oDone = 0;
				const int oFile = ::open("/dev/urandom",O_RDONLY|O_CLOEXEC);
				while (oFile >= 0 && oDone < sizeof(pBytes)) {
					const ssize_t oRead = ::read(oFile,pBytes + oDone,sizeof(pBytes) - oDone);
					if (oRead <= 0) break;
					oDone += size_t(oRead);
				}
				if (oFile >= 0) ::close(oFile);
				if (oDone != sizeof(pBytes)) std::abort();
			}
#endif
		}
	} oCanary;
	return oCanary.pBytes;
}


// -----------
/*!
	\fn void APrivateBufferStorage::mCorruptionDetected(void) noexcept

	Private: canary mismatch. The data is cleansed (the trusted bounds
	are still known) and the process is aborted: continuing after a
	detected heap overflow is how exploits succeed.
*/

void APrivateBufferStorage::mCorruptionDetected(void) noexcept {

	if (pPointer) OPENSSL_cleanse(pPointer,pAllocated);
	std::abort();
}


// -----------
/*!
	\fn void APrivateBufferStorage::mRegister(void) noexcept

	Private: links this storage into the process-wide registry and
	installs the fork handlers on first use.
*/

void APrivateBufferStorage::mRegister(void) noexcept {

	static const bool oForkHandlers = [] {
		return ::pthread_atfork(&mForkPrepare,&mForkParent,&mForkChild) == 0;
	}();
	(void)oForkHandlers;

	std::lock_guard<std::mutex> oLock(mRegistryMutex());
	pPrevious = nullptr;
	pNext = pRegistryHead;
	if (pRegistryHead) pRegistryHead->pPrevious = this;
	pRegistryHead = this;
}


// -----------
/*!
	\fn void APrivateBufferStorage::mUnregister(void) noexcept
*/

void APrivateBufferStorage::mUnregister(void) noexcept {

	std::lock_guard<std::mutex> oLock(mRegistryMutex());
	if (pPrevious) pPrevious->pNext = pNext;
	else if (pRegistryHead == this) pRegistryHead = pNext;
	if (pNext) pNext->pPrevious = pPrevious;
	pPrevious = nullptr;
	pNext = nullptr;
}


// -----------
/*!
	\fn void APrivateBufferStorage::mForkPrepare(void) noexcept

	Private: holds the registry lock across fork() so the child sees a
	consistent list.
*/

void APrivateBufferStorage::mForkPrepare(void) noexcept {

	mRegistryMutex().lock();
}


// -----------
/*!
	\fn void APrivateBufferStorage::mForkParent(void) noexcept
*/

void APrivateBufferStorage::mForkParent(void) noexcept {

	mRegistryMutex().unlock();
}


// -----------
/*!
	\fn void APrivateBufferStorage::mForkChild(void) noexcept

	Private: in the child only one thread exists; wiping uses only
	OPENSSL_cleanse (memset-like), which is safe at this point. Only
	user data is touched, never OpenSSL's secure-heap metadata.
*/

void APrivateBufferStorage::mForkChild(void) noexcept {

	if (pForkWipe.load(std::memory_order_acquire)) {
		for (APrivateBufferStorage* oItem = pRegistryHead; oItem; oItem = oItem->pNext) {
			oItem->mWipe();
		}
	}
	mRegistryMutex().unlock();
}


// -----------
/*!
	\fn std::mutex& APrivateBufferStorage::mRegistryMutex(void) noexcept

	Private: never destroyed, like mHeapMutex(). Lock order: the heap
	mutex and this one are never held together.
*/

std::mutex& APrivateBufferStorage::mRegistryMutex(void) noexcept {

	alignas(std::mutex) static unsigned char oStorage[sizeof(std::mutex)];
	static std::mutex* oMutex = ::new (static_cast<void*>(oStorage)) std::mutex();
	return *oMutex;
}


// -----------
/*!
	\fn bool APrivateBufferStorage::mIsPowerOfTwo(size_t inValue) noexcept

	Private: true if \a inValue is a non-zero power of two.
*/

bool APrivateBufferStorage::mIsPowerOfTwo(size_t inValue) noexcept {

	return inValue && !(inValue & (inValue - 1));
}


// -----------
/*!
	\fn std::mutex& APrivateBufferStorage::mHeapMutex(void) noexcept

	Private: the heap mutex, created on first use (thread-safe since
	C++11) and never destroyed. Safe to use from static / global
	objects in any construction or destruction order, and from
	libraries loaded before this file's static initialisers ran.
	Lives in static storage, not on the heap.
*/

std::mutex& APrivateBufferStorage::mHeapMutex(void) noexcept {

	alignas(std::mutex) static unsigned char oStorage[sizeof(std::mutex)];
	static std::mutex* oMutex = ::new (static_cast<void*>(oStorage)) std::mutex();
	return *oMutex;
}
