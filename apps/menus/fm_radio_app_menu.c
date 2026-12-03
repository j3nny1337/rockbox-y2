#include "config.h"
#include "system.h"
#include "lang.h"
#include "menu.h"
#include "list.h"
#include "action.h"
#include "screens.h"
#include "yesno.h"
#include "settings.h"
#include "splash.h"
#include "external-apps-android.h"

#if (CONFIG_PLATFORM & PLATFORM_ANDROID)
/* wrapper for the system fm radio (Android only: the simulator has no
   android_fm_radio_launch, and newer GCCs refuse the implicit declaration) */
static int fm_radio_app_func(void)
{
    if (!android_fm_radio_launch())
        splash(2 * HZ, "Could not open FM radio");
    return 0;
}

/* FM Radio app menu item */
MENUITEM_FUNCTION(fm_radio_app_item, 0, ID2P(LANG_FM_RADIO_APP),
                  fm_radio_app_func, NULL, Icon_Radio_screen);
#endif
