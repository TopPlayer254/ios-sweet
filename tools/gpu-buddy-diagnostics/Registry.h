/* SPDX-License-Identifier: MIT */
#import <Foundation/Foundation.h>
#include "GPUStatus.h"
/* Returns retained-by-ARC property data; never waits for a GPU or invokes Metal. */
id GPDCopyRootProperty(const char *name, NSString **error);
NSString *GPDHashString(id value);
uint64_t GPDMonotonicNS(void);
