// ----------------------------------------------------------
/*!
    \headerfile %{CN}
    \title
    \brief Template file files/cppheader/file.h

    \list
    \li @notice Template file classes/file.h
    \li @copyright Arboreus (http://arboreus.systems)
    \li @author Alexandr Kirilov (http://alexandr.kirilov.me)
    \li @created 23/09/2026 at 13:49:43
    \endlist
*/
// ----------------------------------------------------------

#ifndef APRIVATECREENNATIVEIOSHANDLER_H
#define APRIVATECREENNATIVEIOSHANDLER_H

// Precompiled includes

// System includes

// iOS includes
#import <UIKit/UIKit.h>

// Application includes

// Constants and defintions

// Class definitions
@interface APrivateScreenNativeIOSHandler : NSObject

	@property (nonatomic, strong) UIView* pPrivateScreen;
	@property (nonatomic,assign) BOOL pAction;

@end

#endif // APRIVATECREENNATIVEIOSHANDLER_H
