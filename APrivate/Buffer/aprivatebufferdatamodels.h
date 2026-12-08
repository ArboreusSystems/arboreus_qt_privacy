// ----------------------------------------------------------
/*!
	\headerfile %{CN}
	\title
	\brief Template file files/cppheader/file.h

	\list
	\li @notice Template file classes/file.h
	\li @copyright Arboreus (http://arboreus.systems)
	\li @author Alexandr Kirilov (http://alexandr.kirilov.me)
	\li @created 02/12/2026 at 11:31:00
	\endlist
*/
// ----------------------------------------------------------

#ifndef APRIVATEBUFFERDATAMODELS_H
#define APRIVATEBUFFERDATAMODELS_H

// Precompiled includes

// System includes

// Application includes

// Constants and defintions

// Namespace
namespace ARB {

// Enum definitions
enum class APrivateBufferStorageHeapState : int {

	Failed = 0,
	Locked = 1,
	NotLocked = 2
};

} // namespace ARB

#endif // APRIVATEBUFFERDATAMODELS_H
