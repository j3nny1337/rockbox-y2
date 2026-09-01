package org.rockbox;

import java.io.BufferedReader;
import java.io.InputStreamReader;

/** Reads the fixed route published by the init file selected by LK. */
public final class Y2FirmwareRouteProperty {
    private static final String PROPERTY = "y2.firmware.route";
    private static final String EFFECTIVE_PROPERTY =
            "y2.firmware.effective_route";
    private static final String BOOT_SAVE_READY_PROPERTY =
            "y2.boot_save.ready";

    private Y2FirmwareRouteProperty() {
    }

    public static String read() {
        return readProperty(PROPERTY);
    }

    /**
     * Returns the mapped destination published by the current root route
     * process. Unlike the physical property, this value reflects the saved
     * Boot Settings map and is non-persistent across Linux boots.
     */
    public static String readEffectiveRoute() {
        return readProperty(EFFECTIVE_PROPERTY);
    }

    public static boolean isAndroidBootCompleted() {
        return "1".equals(readProperty("sys.boot_completed"));
    }

    /**
     * The root save helper publishes the current Linux boot ID only after its
     * real provider health probe succeeds. Binding readiness to the boot ID
     * prevents a stale value from another boot from enabling Save.
     */
    public static boolean isBootSaveBrokerReady() {
        String bootId = Y2BootState.currentBootId();
        return bootId.length() > 0
                && bootId.equals(readProperty(BOOT_SAVE_READY_PROPERTY));
    }

    private static String readProperty(String property) {
        Process process = null;
        BufferedReader reader = null;
        try {
            process = Runtime.getRuntime().exec(new String[] {"getprop", property});
            reader = new BufferedReader(new InputStreamReader(process.getInputStream()));
            String value = reader.readLine();
            process.waitFor();
            return value == null ? "" : value.trim();
        } catch (Throwable ignored) {
            return "";
        } finally {
            if (reader != null) {
                try {
                    reader.close();
                } catch (Throwable ignored) {
                }
            }
            if (process != null)
                process.destroy();
        }
    }
}
