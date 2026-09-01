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

/* wrapper for the system fm radio */
static int fm_radio_app_func(void)
{
    if (!android_fm_radio_launch())
        splash(2 * HZ, "Could not open FM radio");
    return 0;
}

/* FM Radio app menu item */
#if (CONFIG_PLATFORM & PLATFORM_ANDROID)
MENUITEM_FUNCTION(fm_radio_app_item, 0, ID2P(LANG_FM_RADIO_APP),
                  fm_radio_app_func, NULL, Icon_Radio_screen);
#endif
