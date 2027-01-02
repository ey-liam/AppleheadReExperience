#pragma once

#define APPLEHEAD_VERSION_MAJOR 0
#define APPLEHEAD_VERSION_MINOR 2
#define APPLEHEAD_VERSION_PATCH 0
#define APPLEHEAD_VERSION_TWEAK 1

#if defined(APPLEHEAD_PUBLIC_RELEASE) && APPLEHEAD_PUBLIC_RELEASE
#define APPLEHEAD_IS_PUBLIC_RELEASE 1
#define APPLEHEAD_VERSION_STR "0.2.0"
#define APPLEHEAD_RELEASE_CHANNEL "Public Beta"
#define APPLEHEAD_PRODUCT_NAME "Applehead Re-Experience"
#define APPLEHEAD_WINDOW_TITLE "Applehead Re-Experience [Public Beta v0.2.0]"
#else
#define APPLEHEAD_IS_PUBLIC_RELEASE 0
#define APPLEHEAD_VERSION_STR "0.2.0-alpha.1"
#define APPLEHEAD_RELEASE_CHANNEL "Local Alpha"
#define APPLEHEAD_PRODUCT_NAME "Applehead Re-Experience"
#define APPLEHEAD_WINDOW_TITLE "Applehead Re-Experience [Alpha v0.2.0-alpha.1]"
#endif
