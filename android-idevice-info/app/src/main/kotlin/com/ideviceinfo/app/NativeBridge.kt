package com.ideviceinfo.app

/**
 * JNI bridge to native C code that uses libimobiledevice to communicate
 * with an iPhone connected via USB OTG.
 */
object NativeBridge {

    init {
        System.loadLibrary("idevice-bridge")
    }

    /**
     * Retrieve device information from an iPhone connected via USB.
     *
     * @param usbFd       USB file descriptor from Android UsbDeviceConnection
     * @param bulkInEp    Bulk IN endpoint address (e.g. 0x85)
     * @param bulkOutEp   Bulk OUT endpoint address (e.g. 0x04)
     * @return JSON string with device info, or JSON with "error" key on failure
     */
    external fun getDeviceInfoJSON(usbFd: Int, bulkInEp: Int, bulkOutEp: Int): String
}
